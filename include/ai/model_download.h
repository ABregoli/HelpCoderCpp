#pragma once
/// @file model_download.h
/// Scaricamento di un modello, solo su richiesta esplicita dell'utente. È l'unico accesso a Internet del programma.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <stop_token>
#include <string>
#include <vector>

namespace hc::ai {
struct RemoteModel {
    std::string id, label, note;
    std::string page, url, file;   ///< url fissa anche la revisione
    std::string sha256;
    std::uintmax_t bytes = 0;
};
/// Modelli proposti: Qwen2.5-Coder in formato GGUF, pubblicati dal produttore con licenza Apache 2.0.
const std::vector<RemoteModel>& modelCatalog();

struct DownloadProgress { std::uintmax_t done = 0; bool verifying = false; };
struct DownloadOptions {
    std::filesystem::path folder, logFile;
    std::string protocols = "=https";   ///< protocolli ammessi, anche nei reindirizzamenti
};
/// Scarica il modello con curl, compreso in Windows, e ne verifica l'impronta SHA-256. Restituisce il file pronto.
/// Uno scaricamento interrotto riprende da dove era arrivato. Lancia AiError.
std::filesystem::path downloadModel(const RemoteModel& m, const DownloadOptions& o, const std::function<void(const DownloadProgress&)>& progress, std::stop_token st);
} // namespace hc::ai
