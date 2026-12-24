#include <algorithm>
#include <charconv>

#include "ai/api_http.h"
#include "ai/local_http.h"
#include "utils/string_util.h"

namespace hc::ai {
std::string ApiAddress::origin() const {
    const bool v6 = host.find(':') != std::string::npos;
    return std::string(secure ? "https://" : "http://") + (v6 ? "[" + host + "]" : host) + ":" + std::to_string(port);
}

ApiAddress parseApiUrl(const std::string& url) {
    const auto blocked = [&](const char* why) -> AiError { return {AiError::Kind::Blocked, "Indirizzo \"" + url + "\" non ammesso: " + why}; };
    std::string_view s = util::trim(url);
    ApiAddress a;
    if (util::toLower(s.substr(0, 7)) == "http://") {
        LocalAddress l;
        try { l = parseLocalUrl(url); }
        catch (const AiError&) { throw blocked("fuori da questo computer serve https://, altrimenti chiave e codice viaggerebbero in chiaro"); }
        a.secure = false; a.local = true;
        a.host = l.host; a.port = l.port; a.basePath = l.basePath;
    } else {
        if (util::toLower(s.substr(0, 8)) != "https://") throw blocked("deve iniziare con https://");
        s.remove_prefix(8);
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
