#pragma once
#include <functional>
#include <stop_token>
#include <string>
#include "ai/backend.h"
namespace hc::ai {
/// Indirizzo HTTP di questo computer.
struct LocalAddress { std::string host; int port = 80; std::string basePath; };
/// Accetta solo http:// verso localhost, 127.0.0.0/8 o ::1. Lancia AiError::Blocked negli altri casi.
LocalAddress parseLocalUrl(const std::string& url);

/// Porta libera su 127.0.0.1.
int freeLocalPort();

/// Client HTTP limitato al computer locale: nessun DNS, proxy o reindirizzamento.
class LocalHttp {
public:
    LocalHttp(const std::string& url, int timeoutSeconds);
    std::string get(const std::string& path, std::stop_token st) const;
    std::string post(const std::string& path, const std::string& json, std::stop_token st) const;
    /// Consegna la risposta riga per riga. Il codice HTTP diverso da 200 diventa AiError.
    void postLines(const std::string& path, const std::string& json, const std::function<void(std::string_view)>& line, std::stop_token st) const;
private:
    LocalAddress address_;
    int timeout_;
};
} // namespace hc::ai
