#pragma once
/// @file llama_model.h
/// Modello GGUF caricato in questo processo con la libreria llama.cpp.
#include <cstdint>
#include <functional>
#include <memory>
#include <stop_token>
#include <string>

#include "ai/backend.h"
#include "ai/gpu.h"

namespace hc::ai {
/// Usa la scheda grafica se il programma è compilato con il suo supporto, altrimenti il processore.
/// Nel processo resta in memoria un solo modello alla volta: il successivo attende che il precedente sia liberato.
/// Le funzioni sono utilizzabili da più thread; le richieste vengono eseguite una per volta, ma complete() si inserisce
/// fra un token e l'altro di chat(). Ognuna ha la propria parte di contesto, così nessuna fa rileggere il testo all'altra.
class LlamaModel {
public:
    struct Options {
        std::string file;        ///< modello .gguf
        int contextSize = 8192;  ///< token; ridotto al massimo previsto dal modello
        std::string device{kGpuAuto};       ///< kGpuAuto, kGpuNone o il nome di una scheda
        std::filesystem::path gpuMarker{};  ///< vedi GpuTrial; vuoto = nessuna protezione
    };
    /// Non carica nulla.
    explicit LlamaModel(Options o);
    /// Interrompe un caricamento in corso e libera la memoria.
    ~LlamaModel();
    LlamaModel(const LlamaModel&) = delete;
    LlamaModel& operator=(const LlamaModel&) = delete;

    /// Carica il modello, se serve, e attende. Dopo un errore riprova solo con retry, per non ripetere a ogni
    /// analisi un'attesa lunga. Lancia AiError. L'annullamento interrompe l'attesa, non il caricamento.
    void ensureLoaded(std::stop_token st, bool retry);
    [[nodiscard]] bool ready() const;
    /// Nome del file senza estensione.
    [[nodiscard]] std::string name() const;
    [[nodiscard]] DeviceInfo device() const;
    /// Carica il modello se serve, poi genera la risposta.
    ChatResult chat(const ChatRequest& r, const std::function<void(const std::string&)>& onChunk, std::stop_token st);
    /// Completa il codice con i token previsti dal modello per questo scopo. Non avvia il caricamento.
    std::string complete(const CompletionRequest& r, std::stop_token st);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

/// Byte iniziali che formano caratteri UTF-8 completi: un token può finire a metà di un carattere.
std::size_t completeUtf8(std::string_view s) noexcept;
} // namespace hc::ai
