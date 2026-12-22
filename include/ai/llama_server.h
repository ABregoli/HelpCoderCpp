#pragma once
/// @file llama_server.h
/// Avvio e chiusura di llama-server con un modello GGUF locale.
#include <chrono>
#include <filesystem>
#include <memory>
#include <mutex>
#include <stop_token>
#include <string>

#include "utils/process.h"

namespace hc::ai {
/// Possiede il processo llama-server, in ascolto solo su 127.0.0.1. Non scarica nulla: usa programma e modello già presenti.
class LlamaServer {
public:
    struct Options {
        std::string server;              ///< programma, cartella che lo contiene o solo il nome
        std::string model;               ///< file .gguf
        int contextSize = 8192;
        std::filesystem::path logFile;   ///< messaggi dell'ultimo avvio
    };
    explicit LlamaServer(Options o) : options_(std::move(o)) {}

    /// Avvia il server se serve e attende che il modello sia caricato. Restituisce l'indirizzo.
    /// Dopo un caricamento fallito riprova solo con retry, per non ripetere a ogni analisi un'attesa lunga.
    /// Lancia AiError. L'annullamento interrompe l'attesa, non il caricamento.
    std::string ensureReady(std::stop_token st, bool retry);
    [[nodiscard]] bool ready() const;
    [[nodiscard]] std::string modelName() const;
private:
    void checkModel() const;
    void launch();
    [[nodiscard]] std::string failure(const std::string& what) const;

    const Options options_;
    std::mutex starting_;                ///< un solo avvio alla volta
    mutable std::mutex mutex_;           ///< campi seguenti
    std::unique_ptr<util::ChildProcess> process_;
    std::string url_, error_;
    bool ready_ = false;
    std::chrono::steady_clock::time_point started_;
};
/// Percorso di llama-server: PATH, cartella del programma e installazione di winget. Vuoto se non si trova.
std::string locateLlamaServer(const std::string& configured);
} // namespace hc::ai
