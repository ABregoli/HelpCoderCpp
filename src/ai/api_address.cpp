#include <algorithm>
#include <charconv>

#include "ai/api_http.h"
#include "ai/local_http.h"
#include "utils/string_util.h"

namespace hc::ai {
namespace {
/// Indirizzo privato (RFC 1918) o nome che esiste solo nella rete locale.
bool isLan(std::string_view h) {
    const auto ends = [&](std::initializer_list<const char*> v) { return std::ranges::any_of(v, [&](const char* s) { return h.ends_with(s); }); };
    if (h.find_first_not_of("0123456789.") != std::string_view::npos) return h.find('.') == std::string_view::npos || ends({".local", ".lan", ".home.arpa", ".internal"});
    int part[4]{}, n = 0;
    for (;;) {
        const auto dot = h.find('.');
        const auto p = h.substr(0, dot);
        if (n == 4 || p.empty() || p.size() > 3) return false;
        std::from_chars(p.data(), p.data() + p.size(), part[n]);
        if (part[n++] > 255) return false;
        if (dot == std::string_view::npos) break;
        h.remove_prefix(dot + 1);
    }
    return n == 4 && (part[0] == 10 || (part[0] == 192 && part[1] == 168) || (part[0] == 172 && part[1] >= 16 && part[1] <= 31));
}
/// true per localhost, 127.x.x.x e ::1.
bool readLocal(const std::string& url, ApiAddress& a) {
    try {
        const auto l = parseLocalUrl(url);
        a.secure = false; a.local = true;
        a.host = l.host; a.port = l.port; a.basePath = l.basePath;
        return true;
    } catch (const AiError&) { return false; }
}
} // namespace
std::string ApiAddress::origin() const {
    const bool v6 = host.find(':') != std::string::npos;
    return std::string(secure ? "https://" : "http://") + (v6 ? "[" + host + "]" : host) + ":" + std::to_string(port);
}

ApiAddress parseApiUrl(const std::string& url) {
    const auto blocked = [&](const char* why) -> AiError { return {AiError::Kind::Blocked, "Indirizzo \"" + url + "\" non ammesso: " + why}; };
    std::string_view s = util::trim(url);
    ApiAddress a;
    if (!readLocal(url, a)) {
        const bool plain = util::toLower(s.substr(0, 7)) == "http://";
        if (!plain && util::toLower(s.substr(0, 8)) != "https://") throw blocked("deve iniziare con https://, oppure http:// per la rete locale");
        s.remove_prefix(plain ? 7 : 8);
        if (plain) { a.secure = false; a.port = 80; }
        if (s.find_first_of("?#") != std::string_view::npos) throw blocked("parametri non previsti");
        const auto slash = s.find('/');
        const auto authority = s.substr(0, slash);
        if (slash != std::string_view::npos) a.basePath = s.substr(slash);
        while (a.basePath.ends_with('/')) a.basePath.pop_back();
        if (std::ranges::any_of(a.basePath, [](unsigned char c) { return c <= ' ' || c > '~'; })) throw blocked("percorso non valido");
        if (authority.find('@') != std::string_view::npos) throw blocked("credenziali nell'indirizzo");
        const auto colon = authority.find(':');
        a.host = util::toLower(authority.substr(0, colon));
        const auto allowed = [](unsigned char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_'; };
        if (a.host.empty() || !std::ranges::all_of(a.host, allowed)) throw blocked("nome del server non valido");
        a.lan = isLan(a.host);
        if (plain && !a.lan) throw blocked("fuori dalla rete locale serve https://, altrimenti chiave e codice viaggerebbero in chiaro");
        if (colon != std::string_view::npos) {
            const auto port = authority.substr(colon + 1);
            const auto [end, ec] = std::from_chars(port.data(), port.data() + port.size(), a.port);
            if (ec != std::errc{} || end != port.data() + port.size() || a.port < 1 || a.port > 65535) throw blocked("porta non valida");
        }
    }
    if (a.basePath.empty()) a.basePath = "/v1";
    // Chi copia l'indirizzo completo dalla documentazione del servizio ottiene lo stesso risultato.
    if (constexpr std::string_view tail = "/chat/completions"; a.basePath.ends_with(tail)) a.basePath.resize(a.basePath.size() - tail.size());
    return a;
}
} // namespace hc::ai
