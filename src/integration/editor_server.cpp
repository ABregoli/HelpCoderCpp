#include "integration/editor_server.h"

#include <algorithm>
#include <random>

#include <nlohmann/json.hpp>

#include "utils/file_util.h"
#include "utils/hash.h"
#include "utils/logging.h"
#include "utils/string_util.h"

namespace hc::integration {
using nlohmann::json;
using Clock = std::chrono::steady_clock;
namespace {
constexpr std::size_t kMaxMessage = 32u * 1024 * 1024, kMaxClients = 16, kMaxAround = 64u * 1024;
std::string str(const json& j, const char* k) { const auto it = j.find(k); return it != j.end() && it->is_string() ? it->get<std::string>() : std::string{}; }
std::int64_t integer(const json& j, const char* k) { const auto it = j.find(k); return it != j.end() && it->is_number_integer() ? it->get<std::int64_t>() : 0; }
std::string wire(const json& j) { return j.dump(-1, ' ', false, json::error_handler_t::replace) + "\n"; }
/// Confronto a tempo costante.
bool sameToken(const std::string& a, const std::string& b) {
    unsigned diff = a.size() == b.size() ? 0u : 1u;
    for (std::size_t i = 0; i < std::min(a.size(), b.size()); ++i) diff |= static_cast<unsigned char>(a[i]) ^ static_cast<unsigned char>(b[i]);
    return diff == 0 && !b.empty();
}
std::vector<std::string_view> rawLines(std::string_view s) {
    std::vector<std::string_view> v;
    while (!s.empty()) { const auto n = s.find('\n'); const auto len = n == std::string_view::npos ? s.size() : n + 1; v.push_back(s.substr(0, len)); s.remove_prefix(len); }
    return v;
}
} // namespace

LineEdit minimalEdit(const std::string& before, const std::string& after) {
    const auto a = rawLines(before), b = rawLines(after);
    std::size_t p = 0, s = 0;
    while (p < a.size() && p < b.size() && a[p] == b[p]) ++p;
    while (s < a.size() - p && s < b.size() - p && a[a.size() - 1 - s] == b[b.size() - 1 - s]) ++s;
    LineEdit e{static_cast<int>(p), static_cast<int>(a.size() - s), {}};
    for (auto i = p; i < b.size() - s; ++i) e.text += b[i];
    return e;
}

void EditorServer::start(int port, std::string token) {
    stop();
    listener_ = Socket::listenLocal(port);
    port_ = listener_.port();
    token_ = std::move(token);
    thread_ = std::jthread([this](std::stop_token st) { run(std::move(st)); });
}
void EditorServer::stop() {
    if (!thread_.joinable()) return;
    thread_.request_stop();
    thread_.join();
    std::vector<std::int64_t> ids;
    { std::lock_guard lock(mutex_); for (const auto& [id, c] : clients_) ids.push_back(id); }
    for (const auto id : ids) disconnect(id);
    listener_.close();
}
bool EditorServer::owns(const std::string& path) const { std::lock_guard lock(mutex_); return buffers_.contains(path); }

void EditorServer::applyEdit(const std::string& path, const std::string& base, const std::string& next, EditDone done) {
    {
        std::lock_guard lock(mutex_);
        const auto b = buffers_.find(path);
        if (b != buffers_.end() && b->second.hash == util::sha256(base)) {
            const auto id = next_++;
            const auto e = minimalEdit(base, next);
            clients_.at(b->second.client).out += wire({{"type", "applyEdit"}, {"id", id}, {"path", b->second.rawPath}, {"version", b->second.version},
                                                       {"startLine", e.startLine}, {"endLine", e.endLine}, {"text", e.text}});
            edits_[id] = {b->second.client, std::move(done), Clock::now() + std::chrono::seconds(10)};
            return;
        }
    }
    done(false, "il testo nell'editor è cambiato");
}
void EditorServer::publish(const std::string& path, const std::vector<Suggestion>& v, const std::vector<InlineText>& inlined) {
    std::lock_guard lock(mutex_);
    const auto b = buffers_.find(path);
    if (b == buffers_.end()) return;
    json items = json::array();
    for (const auto& s : v) items.push_back({{"id", s.id}, {"line", s.line}, {"endLine", s.endLine}, {"severity", toString(s.severity)}, {"category", toString(s.category)},
                                             {"title", s.title}, {"description", s.description}, {"rule", s.ruleId}, {"hasPatch", s.hasPatch()}});
    json texts = json::array();
    b->second.inlined.clear();
    for (const auto& t : inlined) {
        texts.push_back({{"id", t.id}, {"line", t.line}, {"text", t.text}, {"severity", toString(t.severity)}, {"complete", t.complete}});
        b->second.inlined[t.id] = t.complete;
    }
    clients_.at(b->second.client).out += wire({{"type", "suggestions"}, {"path", b->second.rawPath}, {"items", std::move(items)}, {"inline", std::move(texts)}});
}
void EditorServer::completed(const CompletionQuery& q, const std::string& text) {
    std::lock_guard lock(mutex_);
    if (const auto c = clients_.find(q.client); c != clients_.end()) c->second.out += wire({{"type", "completion"}, {"id", q.id}, {"text", text}});
}
void EditorServer::finishEdits(const std::function<bool(const PendingEdit&)>& which, const std::string& error) {
    std::vector<EditDone> done;
    {
        std::lock_guard lock(mutex_);
        for (auto it = edits_.begin(); it != edits_.end();) if (which(it->second)) { done.push_back(std::move(it->second.done)); it = edits_.erase(it); } else ++it;
    }
    for (const auto& d : done) d(false, error);
}
void EditorServer::disconnect(std::int64_t id) {
    std::vector<std::string> closed;
    bool trusted = false;
    {
        std::lock_guard lock(mutex_);
        const auto c = clients_.find(id);
        if (c == clients_.end()) return;
        trusted = c->second.trusted;
        clients_.erase(c);
        for (auto it = buffers_.begin(); it != buffers_.end();) if (it->second.client == id) { closed.push_back(it->first); it = buffers_.erase(it); } else ++it;
    }
    finishEdits([id](const PendingEdit& e) { return e.client == id; }, "l'editor si è scollegato");
    for (const auto& p : closed) cb_.closed(p);
    if (trusted) cb_.clients(--count_);
}
void EditorServer::handle(std::int64_t id, Client& c, const std::string& line) {
    // Eseguita sul thread del server, unico a modificare la mappa dei client: c resta valido senza lock.
    const auto j = json::parse(line, nullptr, false);
    const auto reply = [&](const json& m) { std::lock_guard lock(mutex_); c.out += wire(m); };
    if (!j.is_object()) { c.drop = true; return; }
    const auto type = str(j, "type");
    if (!c.trusted) {
        if (type != "hello" || !sameToken(str(j, "token"), token_)) { reply({{"type", "error"}, {"message", "token non valido"}}); c.drop = true; return; }
        if (integer(j, "protocol") != kProtocol) { reply({{"type", "error"}, {"message", "versione del protocollo non supportata"}, {"protocol", kProtocol}}); c.drop = true; return; }
        c.trusted = true;
        log::get()->info("editor collegato: {}", util::ellipsize(str(j, "editor"), 60));
        reply({{"type", "welcome"}, {"protocol", kProtocol}, {"project", cb_.project ? cb_.project() : std::string{}}});
        cb_.clients(++count_);
        return;
    }
    if (type == "editResult") {
        EditDone done;
        {
            std::lock_guard lock(mutex_);
            const auto it = edits_.find(integer(j, "id"));
            if (it == edits_.end() || it->second.client != id) return;
            done = std::move(it->second.done);
            edits_.erase(it);
        }
        done(j.value("ok", json(false)) == true, util::ellipsize(str(j, "error"), 300));
        return;
    }
    if (type == "ping") { reply({{"type", "pong"}}); return; }
    const auto raw = str(j, "path");
    if (raw.empty() || raw.find('\0') != std::string::npos) return;
    const auto path = util::normalizePath(util::toPath(raw));
    const int cursor = static_cast<int>(std::clamp<std::int64_t>(integer(j, "cursorLine"), 0, 10'000'000));
    if (type == "buffer") {
        const auto it = j.find("text");
        if (it == j.end() || !it->is_string()) return;
        auto text = it->get<std::string>();
        const auto version = integer(j, "version");
        { std::lock_guard lock(mutex_); auto& b = buffers_[path]; b.client = id; b.rawPath = raw; b.hash = util::sha256(text); b.version = version; }
        cb_.buffer(path, std::move(text), version, cursor);
    } else if (type == "cursor") cb_.cursor(path, cursor);
    else if (type == "analyze") cb_.analyze(path);
    else if (type == "complete") {
        // Bastano le righe vicine: il resto del progetto arriva dal contesto.
        auto before = str(j, "before"), after = str(j, "after");
        if (before.size() > kMaxAround) before.erase(0, before.size() - kMaxAround);
        if (after.size() > kMaxAround) after.resize(kMaxAround);
        if (cb_.complete) cb_.complete({id, integer(j, "id"), path, std::move(before), std::move(after)});
    }
    else if (type == "accept" || type == "review" || type == "dismiss") {
        auto action = type == "accept" ? InlineAction::Apply : type == "review" ? InlineAction::Review : InlineAction::Dismiss;
        const auto suggestion = integer(j, "id");
        {
            // Valgono solo i suggerimenti che questo editor sta mostrando, e si accetta solo il testo visto dall'utente.
            std::lock_guard lock(mutex_);
            const auto it = buffers_.find(path);
            if (it == buffers_.end() || it->second.client != id) return;
            const auto t = it->second.inlined.find(suggestion);
            if (t == it->second.inlined.end()) return;
            if (action == InlineAction::Apply && !t->second) action = InlineAction::Review;
            if (action == InlineAction::Apply && integer(j, "version") != it->second.version) return;
        }
        if (cb_.act) cb_.act(suggestion, action);
    } else if (type == "close") {
        { std::lock_guard lock(mutex_); const auto it = buffers_.find(path); if (it == buffers_.end() || it->second.client != id) return; buffers_.erase(it); }
        cb_.closed(path);
    }
}
void EditorServer::run(std::stop_token st) {
    while (!st.stop_requested()) {
        std::vector<PollItem> items{{listener_.handle()}};
        std::vector<std::int64_t> ids;
        {
            std::lock_guard lock(mutex_);
            for (const auto& [id, c] : clients_) { items.push_back({c.socket.handle(), !c.out.empty()}); ids.push_back(id); }
        }
        poll(items, ids.empty() ? 250 : 40);
        if (items[0].readable) if (auto s = listener_.accept(); s.valid()) {
            std::lock_guard lock(mutex_);
            if (clients_.size() < kMaxClients) { auto& c = clients_[next_++]; c.socket = std::move(s); c.since = Clock::now(); }
        }
        for (std::size_t i = 0; i < ids.size(); ++i) {
            Client* c = nullptr;
            { std::lock_guard lock(mutex_); c = &clients_.at(ids[i]); }
            auto io = Socket::Io::Ok;
            if (items[i + 1].readable) {
                io = c->socket.receive(c->in);
                std::size_t from = 0;
                for (auto nl = c->in.find('\n'); nl != std::string::npos && !c->drop; nl = c->in.find('\n', from)) {
                    const auto line = c->in.substr(from, nl - from);
                    from = nl + 1;
                    if (!util::trim(line).empty()) handle(ids[i], *c, line);
                }
                c->in.erase(0, from);
                // Prima del riconoscimento basta poco spazio: evita di accumulare dati di estranei.
                if (c->in.size() > (c->trusted ? kMaxMessage : 4096)) c->drop = true;
            }
            {
                std::lock_guard lock(mutex_);
                if (!c->out.empty() && c->socket.send(c->out) == Socket::Io::Closed) io = Socket::Io::Closed;
            }
            if (io == Socket::Io::Closed || c->drop || (!c->trusted && Clock::now() - c->since > std::chrono::seconds(5))) disconnect(ids[i]);
        }
        const auto now = Clock::now();
        finishEdits([now](const PendingEdit& e) { return e.deadline < now; }, "l'editor non ha risposto");
    }
}

std::string prepareConnectionFile(const std::string& file, int port) {
    std::string token;
    const auto p = util::toPath(file);
    if (const auto text = util::readFile(p)) if (const auto j = json::parse(*text, nullptr, false); j.is_object()) token = str(j, "token");
    if (token.size() != 64) {
        std::random_device rd;
        token.clear();
        constexpr std::string_view hex = "0123456789abcdef";
        for (int i = 0; i < 8; ++i) for (auto v = rd(), k = 0u; k < 8; ++k, v >>= 4) token += hex[v & 15];
    }
    util::writeFileAtomic(p, json{{"protocol", EditorServer::kProtocol}, {"port", port}, {"token", token}}.dump(2) + "\n");
#ifndef _WIN32
    std::filesystem::permissions(p, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write);
#endif
    return token;
}
} // namespace hc::integration
