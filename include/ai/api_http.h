#pragma once
/// @file api_http.h
/// Collegamento a un'API esterna scelta dall'utente: indirizzo, chiave e trasporto cifrato.
#include <filesystem>
#include <functional>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ai/backend.h"

namespace hc::ai {
/// Indirizzo di base di un'API, per esempio https://api.openai.com/v1.
struct ApiAddress {
    bool secure = true;     ///< https
    bool local = false;     ///< questo computer: il codice non esce
    bool lan = false;       ///< altro computer della rete locale, per esempio un server AI in casa o in ufficio
    std::string host;
    int port = 443;
    std::string basePath;   ///< senza '/' finale
    /// Schema, nome e porta: la chiave API vale solo per questa origine.
    [[nodiscard]] std::string origin() const;
};
/// Accetta https:// verso qualsiasi server e http:// solo verso questo computer o la rete locale. Senza percorso usa /v1.
/// Lancia AiError::Blocked negli altri casi.
ApiAddress parseApiUrl(const std::string& url);

/// Chiavi API, una per origine, in un file cifrato con l'account Windows dell'utente (altrove leggibile solo da lui).
class ApiKeys {
public:
    explicit ApiKeys(std::filesystem::path file) : file_(std::move(file)) {}
    /// Vuota se manca o se il file appartiene a un altro utente.
    [[nodiscard]] std::string get(const std::string& origin) const;
    /// Una chiave vuota elimina quella salvata. Lancia std::runtime_error se la scrittura non riesce.
    void set(const std::string& origin, const std::string& key) const;
    /// false se contiene spazi, a capo o caratteri che non possono stare in una chiave.
    [[nodiscard]] static bool valid(std::string_view key);
private:
    std::filesystem::path file_;
};

/// Client HTTP per un solo server. Verifica il certificato e non segue i reindirizzamenti, così chiave e codice restano dove l'utente ha deciso.
class ApiHttp {
public:
    using Headers = std::vector<std::pair<std::string, std::string>>;
    struct Reply { int status = 0; std::string body; };   ///< body: vuoto se il contenuto è passato a onData
    ApiHttp(ApiAddress a, int timeoutSeconds) : address_(std::move(a)), timeout_(timeoutSeconds) {}
    /// POST se json non è vuoto, altrimenti GET. Con stato 200 onData, se c'è, riceve il contenuto man mano: false chiude il collegamento.
    /// Lancia AiError solo per i problemi di collegamento.
    Reply send(const std::string& path, const Headers& headers, const std::string& json, const std::function<bool(std::string_view)>& onData, std::stop_token st) const;
    [[nodiscard]] const ApiAddress& address() const noexcept { return address_; }
private:
    ApiAddress address_;
    int timeout_;
};
} // namespace hc::ai
