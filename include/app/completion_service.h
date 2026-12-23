#pragma once
/// @file completion_service.h
/// Modalità "Realtime code": completa il codice nel punto del cursore mentre l'utente scrive nell'editor.
#include <functional>
#include <string>

#include "app/analysis_service.h"
#include "app/app_core.h"
#include "core/worker_queue.h"
#include "integration/editor_server.h"

namespace hc::app {
/// Ha un thread proprio: il modello integrato interrompe per un attimo l'analisi in corso, senza farla ripartire.
class CompletionService {
public:
    /// Chiamata dal thread del servizio, una volta per ogni richiesta non sostituita da una più recente.
    using Reply = std::function<void(const integration::CompletionQuery&, const std::string& text)>;
    CompletionService(AppCore& core, const AnalysisService& analysis, Reply reply) : core_(core), analysis_(analysis), reply_(std::move(reply)) {}
    ~CompletionService() { shutdown(); }
    CompletionService(const CompletionService&) = delete;
    CompletionService& operator=(const CompletionService&) = delete;

    /// Non blocca. Annulla la richiesta precedente dello stesso editor.
    void request(integration::CompletionQuery q);
    void cancel() { queue_.cancel(""); }
    void drain() { queue_.drain(); }
    void shutdown() { queue_.shutdown(); }
private:
    [[nodiscard]] std::string complete(const integration::CompletionQuery& q, std::stop_token st);
    AppCore& core_;
    const AnalysisService& analysis_;
    Reply reply_;
    std::string lastError_;   ///< solo sul thread della coda
    WorkerQueue queue_{"completion"};
};
} // namespace hc::app
