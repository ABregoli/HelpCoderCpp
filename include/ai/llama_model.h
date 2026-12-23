#pragma once
/// @file llama_model.h
/// Modello GGUF caricato in questo processo con la libreria llama.cpp.
#include <cstdint>
#include <functional>
#include <memory>
#include <stop_token>
#include <string>

#include "ai/backend.h"

namespace hc::ai {
/// Usa la scheda grafica se il programma è compilato con il suo supporto, altrimenti il processore.
/// Nel processo resta in memoria un solo modello alla volta: il successivo attende che il precedente sia liberato.
/// Le funzioni sono utilizzabili da più thread; le richieste vengono eseguite una per volta.
class LlamaModel {
public:
    struct Options {
        std::string file;        ///< modello .gguf
        int contextSize = 8192;  ///< token; ridotto al massimo previsto dal modello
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
    /// Dove gira il modello caricato, per l'utente.
    [[nodiscard]] std::string device() const;
    /// Carica il modello se serve, poi genera la risposta.
    ChatResult chat(const ChatRequest& r, const std::function<void(const std::string&)>& onChunk, std::stop_token st);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

/// Livelli da tenere sulla scheda grafica, da 0 a layers + 1 (l'ultimo è l'uscita), lasciando spazio per i calcoli.
/// @param free memoria libera della scheda  @param model dimensione del file  @param cachePerLayer contesto di ogni livello
int gpuLayers(std::uint64_t free, std::uint64_t model, std::uint64_t cachePerLayer, int layers) noexcept;
/// Byte iniziali che formano caratteri UTF-8 completi: un token può finire a metà di un carattere.
std::size_t completeUtf8(std::string_view s) noexcept;
} // namespace hc::ai
