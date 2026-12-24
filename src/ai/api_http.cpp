#include "ai/api_http.h"

#ifdef _WIN32
#include <mutex>

#include <windows.h>
#include <winhttp.h>
#else
#include <httplib.h>
#endif

namespace hc::ai {
namespace {
using Kind = AiError::Kind;
constexpr std::size_t kMostErrorText = 64 * 1024;
[[noreturn]] void unreachable(const ApiAddress& a, const std::string& why) { throw AiError(Kind::Unreachable, "API esterna non raggiungibile su " + a.host + ": " + why); }
[[noreturn]] void timedOut(const ApiAddress& a, int timeout) {
    throw AiError(Kind::Timeout, "L'API esterna su " + a.host + " non ha risposto entro " + std::to_string(timeout) + " secondi o ha chiuso il collegamento");
}
/// Consegna il contenuto a chi lo aspetta oppure lo conserva; false per chiudere.
bool deliver(ApiHttp::Reply& r, std::string_view data, const std::function<bool(std::string_view)>& onData) {
    if (r.status == 200 && onData) return onData(data);
    if (r.status == 200) r.body.append(data);
    else r.body.append(data.substr(0, kMostErrorText - std::min(kMostErrorText, r.body.size())));
    return true;
}
} // namespace

#ifdef _WIN32
// WinHTTP usa i certificati e il proxy configurati in Windows. In modalità asincrona, perché solo così una richiesta in corso si può chiudere da un altro thread.
namespace {
std::wstring widen(const std::string& ascii) { return {ascii.begin(), ascii.end()}; }

/// Handle che si chiude da solo.
struct Handle {
    HINTERNET h = nullptr;
    explicit Handle(HINTERNET x) : h(x) {}
    ~Handle() { if (h) WinHttpCloseHandle(h); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};
struct Event {
    HANDLE h;
    explicit Event(bool manual) : h(CreateEventW(nullptr, manual, FALSE, nullptr)) {}
    ~Event() { CloseHandle(h); }
    Event(const Event&) = delete;
    Event& operator=(const Event&) = delete;
};
/// Una richiesta asincrona. WinHTTP può scrivere qui fino a HANDLE_CLOSING: il distruttore lo aspetta.
class Request {
public:
    Request(HINTERNET connection, const wchar_t* verb, const std::wstring& path, bool secure)
        : h_(WinHttpOpenRequest(connection, verb, path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, secure ? WINHTTP_FLAG_SECURE : 0)) {
        if (!h_) return;
        DWORD_PTR self = reinterpret_cast<DWORD_PTR>(this);
        WinHttpSetOption(h_, WINHTTP_OPTION_CONTEXT_VALUE, &self, sizeof self);
        tracked_ = WinHttpSetStatusCallback(h_, &Request::callback, WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES, 0) != WINHTTP_INVALID_STATUS_CALLBACK;
    }
    ~Request() {
        if (!h_) return;
        WinHttpCloseHandle(h_);
        if (tracked_) WaitForSingleObject(closed_.h, INFINITE);
    }
    Request(const Request&) = delete;
    Request& operator=(const Request&) = delete;
    [[nodiscard]] HINTERNET get() const { return tracked_ ? h_ : nullptr; }
    /// Attende l'esito dell'operazione appena avviata. Restituisce il codice di errore, 0 se è riuscita.
    DWORD wait(BOOL started, const Event& stop) {
        if (!started) return GetLastError();
        const HANDLE both[]{stop.h, done_.h};
        if (WaitForMultipleObjects(2, both, FALSE, INFINITE) == WAIT_OBJECT_0) return ERROR_CANCELLED;
        return error_;
    }
    [[nodiscard]] DWORD value() const { return value_; }
private:
    static void CALLBACK callback(HINTERNET, DWORD_PTR context, DWORD status, LPVOID info, DWORD length) {
        auto* r = reinterpret_cast<Request*>(context);
        if (!r) return;
        switch (status) {
            case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
            case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE: r->finish(0, 0); break;
            case WINHTTP_CALLBACK_STATUS_DATA_AVAILABLE: r->finish(0, *static_cast<DWORD*>(info)); break;
            case WINHTTP_CALLBACK_STATUS_READ_COMPLETE: r->finish(0, length); break;
            case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR: r->finish(static_cast<WINHTTP_ASYNC_RESULT*>(info)->dwError, 0); break;
            case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING: SetEvent(r->closed_.h); break;
            default: break;
        }
    }
    void finish(DWORD error, DWORD value) { error_ = error; value_ = value; SetEvent(done_.h); }
    Event done_{false}, closed_{true};
    DWORD error_ = 0, value_ = 0;
    HINTERNET h_;
    bool tracked_ = false;
};
std::string reason(DWORD e) {
    switch (e) {
        case ERROR_WINHTTP_NAME_NOT_RESOLVED: return "nome del server sconosciuto o Internet assente";
        case ERROR_WINHTTP_CANNOT_CONNECT: return "collegamento rifiutato";
        case ERROR_WINHTTP_SECURE_FAILURE: return "certificato del server non valido";
        case ERROR_WINHTTP_CONNECTION_ERROR: return "collegamento interrotto";
        default: return "errore di rete " + std::to_string(e);
    }
}
} // namespace

ApiHttp::Reply ApiHttp::send(const std::string& path, const Headers& headers, const std::string& json, const std::function<bool(std::string_view)>& onData, std::stop_token st) const {
    const auto fail = [&](DWORD e) {
        if (st.stop_requested() || e == ERROR_CANCELLED) throw AiError(Kind::Cancelled, "Richiesta annullata");
        if (e == ERROR_WINHTTP_TIMEOUT) timedOut(address_, timeout_);
        unreachable(address_, reason(e));
    };
    const Event stop(true);
    const std::stop_callback onStop(st, [&] { SetEvent(stop.h); });
    // L'ordine conta: la richiesta si chiude prima del collegamento e della sessione.
    std::vector<char> buffer(16 * 1024);
    const Handle session(WinHttpOpen(L"HelpCoderCpp", address_.local || address_.lan ? WINHTTP_ACCESS_TYPE_NO_PROXY : WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC));
    if (!session.h) fail(GetLastError());
    WinHttpSetTimeouts(session.h, 15'000, 15'000, 30'000, timeout_ * 1000);
    DWORD response = static_cast<DWORD>(timeout_) * 1000;
    WinHttpSetOption(session.h, WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT, &response, sizeof response);
    const Handle connection(WinHttpConnect(session.h, widen(address_.host).c_str(), static_cast<INTERNET_PORT>(address_.port), 0));
    if (!connection.h) fail(GetLastError());
    Request r(connection.h, json.empty() ? L"GET" : L"POST", widen(address_.basePath + path), address_.secure);
    if (!r.get()) fail(GetLastError());
    DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER, off = WINHTTP_DISABLE_COOKIES;
    if (!WinHttpSetOption(r.get(), WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof never)) fail(GetLastError());
    WinHttpSetOption(r.get(), WINHTTP_OPTION_DISABLE_FEATURE, &off, sizeof off);
    std::wstring lines;
    if (!json.empty()) lines += L"Content-Type: application/json\r\n";
    for (const auto& [k, v] : headers) lines += widen(k) + L": " + widen(v) + L"\r\n";
    if (!lines.empty() && !WinHttpAddRequestHeaders(r.get(), lines.c_str(), static_cast<DWORD>(lines.size()), WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE)) fail(GetLastError());
    const auto size = static_cast<DWORD>(json.size());
    if (const auto e = r.wait(WinHttpSendRequest(r.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, size ? const_cast<char*>(json.data()) : WINHTTP_NO_REQUEST_DATA, size, size, reinterpret_cast<DWORD_PTR>(&r)), stop)) fail(e);
    if (const auto e = r.wait(WinHttpReceiveResponse(r.get(), nullptr), stop)) fail(e);
    DWORD status = 0, length = sizeof status;
    if (!WinHttpQueryHeaders(r.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &length, WINHTTP_NO_HEADER_INDEX)) fail(GetLastError());
    Reply out{static_cast<int>(status), {}};
    for (;;) {
        // Prima si chiede quanto è pronto: WinHttpReadData da sola può aspettare di riempire il buffer.
        if (const auto e = r.wait(WinHttpQueryDataAvailable(r.get(), nullptr), stop)) fail(e);
        const auto ready = std::min<DWORD>(r.value(), static_cast<DWORD>(buffer.size()));
        if (ready == 0) break;
        if (const auto e = r.wait(WinHttpReadData(r.get(), buffer.data(), ready, nullptr), stop)) fail(e);
        if (r.value() == 0) break;
        if (!deliver(out, {buffer.data(), r.value()}, onData)) break;
    }
    return out;
}
#else
ApiHttp::Reply ApiHttp::send(const std::string& path, const Headers& headers, const std::string& json, const std::function<bool(std::string_view)>& onData, std::stop_token st) const {
    const auto cancelled = [] { return AiError(Kind::Cancelled, "Richiesta annullata"); };
    if (st.stop_requested()) throw cancelled();
#ifndef CPPHTTPLIB_OPENSSL_SUPPORT
    if (address_.secure) unreachable(address_, "questa versione è stata compilata senza OpenSSL");
#endif
    httplib::Client c(address_.origin());
    c.set_connection_timeout(15);
    c.set_read_timeout(timeout_);
    c.set_write_timeout(30);
    c.set_follow_location(false);
    httplib::Request req;
    req.method = json.empty() ? "GET" : "POST";
    req.path = address_.basePath + path;
    for (const auto& [k, v] : headers) req.set_header(k, v);
    if (!json.empty()) req.set_header("Content-Type", "application/json");
    req.body = json;
    Reply out;
    bool enough = false;
    std::exception_ptr failure;
    req.response_handler = [&](const httplib::Response& r) { out.status = r.status; return true; };
    req.content_receiver = [&](const char* data, std::size_t n, std::size_t, std::size_t) {
        try { enough = !deliver(out, {data, n}, onData); } catch (...) { failure = std::current_exception(); }
        return !enough && !failure && !st.stop_requested();
    };
    httplib::Result r;
    {
        // stop() agisce solo a socket aperto: finché la richiesta è attiva si insiste.
        const std::jthread guard([&](std::stop_token self) {
            while (!self.stop_requested()) { if (st.stop_requested()) c.stop(); std::this_thread::sleep_for(std::chrono::milliseconds(20)); }
        });
        r = c.send(req);
    }
    if (failure) std::rethrow_exception(failure);
    if (st.stop_requested()) throw cancelled();
    if (r || enough) return out;
    if (r.error() == httplib::Error::Read || r.error() == httplib::Error::Timeout) timedOut(address_, timeout_);
    unreachable(address_, httplib::to_string(r.error()));
}
#endif
} // namespace hc::ai
