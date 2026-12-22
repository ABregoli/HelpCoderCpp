#include "ai/local_http.h"

#include <atomic>
#include <charconv>
#include <condition_variable>
#include <mutex>
#include <thread>

#include <httplib.h>
#include <nlohmann/json.hpp>

#include "utils/string_util.h"

namespace hc::ai {
namespace {
/// true solo per quattro ottetti validi con il primo uguale a 127.
bool isLoopbackV4(std::string_view h) {
    int parts = 0;
    while (true) {
        const auto dot = h.find('.');
        const auto p = h.substr(0, dot);
        int v = -1;
        const auto [end, ec] = std::from_chars(p.data(), p.data() + p.size(), v);
        if (ec != std::errc{} || end != p.data() + p.size() || p.empty() || p.size() > 3 || v < 0 || v > 255 || (parts == 0 && v != 127)) return false;
        ++parts;
        if (dot == std::string_view::npos) return parts == 4;
        h.remove_prefix(dot + 1);
    }
}
std::string serverMessage(const std::string& body) {
    const auto j = nlohmann::json::parse(body, nullptr, false);
    if (j.is_object() && j.contains("error")) {
        const auto& e = j["error"];
        if (e.is_string()) return e.get<std::string>();
        if (e.is_object() && e.contains("message") && e["message"].is_string()) return e["message"].get<std::string>();
    }
    return util::ellipsize(util::sanitizeUtf8(body), 200);
}
[[noreturn]] void failStatus(int status, const std::string& body) {
    const auto msg = serverMessage(body);
    const auto low = util::toLower(msg);
    if (status == 404 && low.find("model") != std::string::npos) throw AiError(AiError::Kind::ModelMissing, "Modello non installato: " + msg);
    throw AiError(AiError::Kind::BadResponse, "Il server AI ha risposto " + std::to_string(status) + ": " + msg);
}
} // namespace

LocalAddress parseLocalUrl(const std::string& url) {
    const auto blocked = [&](const char* why) -> AiError { return {AiError::Kind::Blocked, "Indirizzo \"" + url + "\" non ammesso: " + why}; };
    std::string_view s = util::trim(url);
    if (util::toLower(s.substr(0, 7)) != "http://") throw blocked("serve un indirizzo http:// di questo computer");
    s.remove_prefix(7);
    const auto slash = s.find_first_of("/?#");
    auto authority = s.substr(0, slash);
    LocalAddress a;
    if (slash != std::string_view::npos) {
        if (s[slash] != '/') throw blocked("parametri non previsti");
        a.basePath = s.substr(slash);
        if (a.basePath.find_first_of("?#") != std::string::npos) throw blocked("parametri non previsti");
        while (!a.basePath.empty() && a.basePath.back() == '/') a.basePath.pop_back();
    }
    if (authority.find('@') != std::string_view::npos) throw blocked("credenziali nell'indirizzo");
    std::string_view port;
    if (authority.starts_with("[")) {
        const auto close = authority.find(']');
        if (authority.substr(0, close == std::string_view::npos ? close : close + 1) != "[::1]") throw blocked("non è questo computer");
        a.host = "::1";
        authority.remove_prefix(close + 1);
        if (!authority.empty()) { if (authority[0] != ':') throw blocked("formato non valido"); port = authority.substr(1); }
    } else {
        const auto colon = authority.find(':');
        const auto host = util::toLower(authority.substr(0, colon));
        if (colon != std::string_view::npos) port = authority.substr(colon + 1);
        if (host == "localhost") a.host = "127.0.0.1";  // senza passare dalla risoluzione dei nomi
        else if (isLoopbackV4(host)) a.host = host;
        else throw blocked("sono accettati solo localhost, 127.x.x.x e [::1]");
    }
    if (!port.empty()) {
        const auto [end, ec] = std::from_chars(port.data(), port.data() + port.size(), a.port);
        if (ec != std::errc{} || end != port.data() + port.size() || a.port < 1 || a.port > 65535) throw blocked("porta non valida");
    }
    return a;
}

int freeLocalPort() {
    httplib::Server s;
    const int port = s.bind_to_any_port("127.0.0.1");
    if (port <= 0) throw AiError(AiError::Kind::NotStarted, "Nessuna porta locale disponibile");
    // httplib chiude il socket solo dopo averlo messo in ascolto.
    std::thread t([&] { s.listen_after_bind(); });
    s.wait_until_ready();
    s.stop();
    t.join();
    return port;
}

LocalHttp::LocalHttp(const std::string& url, int timeoutSeconds) : address_(parseLocalUrl(url)), timeout_(timeoutSeconds) {}

namespace {
/// Esegue la richiesta collegando lo stop alla chiusura del socket.
template <class F>
httplib::Result perform(const LocalAddress& a, int timeout, const std::stop_token& st, F f) {
    if (st.stop_requested()) throw AiError(AiError::Kind::Cancelled, "Richiesta annullata");
    httplib::Client c(a.host, a.port);
    c.set_connection_timeout(3);
    c.set_read_timeout(timeout);
    c.set_write_timeout(30);
    c.set_follow_location(false);
    httplib::Result r;
    {
        // stop() agisce solo a socket aperto: finché la richiesta è attiva si insiste.
        std::atomic<bool> finished = false;
        std::jthread guard([&](std::stop_token self) {
            std::mutex m;
            std::condition_variable_any cv;
            // Prima di prendere il blocco: se lo stop è già arrivato la funzione viene eseguita subito, su questo thread.
            const std::stop_callback wakeOuter(st, [&] { std::lock_guard g(m); cv.notify_all(); });
            const std::stop_callback wakeSelf(self, [&] { std::lock_guard g(m); cv.notify_all(); });
            std::unique_lock lock(m);
            cv.wait(lock, [&] { return st.stop_requested() || self.stop_requested(); });
            lock.unlock();
            while (st.stop_requested() && !finished) { c.stop(); std::this_thread::sleep_for(std::chrono::milliseconds(20)); }
        });
        r = f(c);
        finished = true;
    }
    if (st.stop_requested()) throw AiError(AiError::Kind::Cancelled, "Richiesta annullata");
    return r;
}
void checkTransport(const httplib::Result& r, const LocalAddress& a, int timeout) {
    if (r) return;
    const auto where = a.host + ":" + std::to_string(a.port);
    switch (r.error()) {
        case httplib::Error::Read:
        case httplib::Error::Timeout:
            throw AiError(AiError::Kind::Timeout, "Il server AI su " + where + " non ha risposto entro " + std::to_string(timeout) + " secondi o ha chiuso il collegamento");
        default:
            throw AiError(AiError::Kind::Unreachable, "Server AI non raggiungibile su " + where + ". Avvialo e riprova.");
    }
}
} // namespace

std::string LocalHttp::get(const std::string& path, std::stop_token st) const {
    // Le interrogazioni di stato devono rispondere in fretta.
    const int t = std::min(timeout_, 10);
    const auto r = perform(address_, t, st, [&](httplib::Client& c) { return c.Get(address_.basePath + path); });
    checkTransport(r, address_, t);
    if (r->status != 200) failStatus(r->status, r->body);
    return r->body;
}
std::string LocalHttp::post(const std::string& path, const std::string& json, std::stop_token st) const {
    const auto r = perform(address_, timeout_, st, [&](httplib::Client& c) { return c.Post(address_.basePath + path, json, "application/json"); });
    checkTransport(r, address_, timeout_);
    if (r->status != 200) failStatus(r->status, r->body);
    return r->body;
}
void LocalHttp::postLines(const std::string& path, const std::string& json, const std::function<void(std::string_view)>& line, std::stop_token st) const {
    std::string pending, errorBody;
    std::exception_ptr failure;
    int status = 0;
    const auto r = perform(address_, timeout_, st, [&](httplib::Client& c) {
        httplib::Request req;
        req.method = "POST";
        req.path = address_.basePath + path;
        req.set_header("Content-Type", "application/json");
        req.body = json;
        req.response_handler = [&](const httplib::Response& res) { status = res.status; return true; };
        req.content_receiver = [&](const char* data, std::size_t n, std::size_t, std::size_t) {
            if (st.stop_requested()) return false;
            if (status != 200) { errorBody.append(data, std::min<std::size_t>(n, 4096)); return true; }
            pending.append(data, n);
            try {
                std::size_t from = 0;
                for (std::size_t nl; (nl = pending.find('\n', from)) != std::string::npos; from = nl + 1)
                    if (const auto l = util::trim(std::string_view(pending).substr(from, nl - from)); !l.empty()) line(l);
                pending.erase(0, from);
            } catch (...) { failure = std::current_exception(); return false; }
            return true;
        };
        return c.send(req);
    });
    if (failure) std::rethrow_exception(failure);
    checkTransport(r, address_, timeout_);
    if (status != 200) failStatus(status, errorBody);
    if (const auto l = util::trim(pending); !l.empty()) line(l);
}
} // namespace hc::ai
