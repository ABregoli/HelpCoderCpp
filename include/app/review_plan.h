#pragma once
/// @file review_plan.h
/// Decide che cosa inviare al modello e con quale urgenza. Funzioni pure.
#include <vector>

#include "ai/engine.h"
#include "analyzer/parsed_file.h"
#include "core/worker_queue.h"

namespace hc::app {
struct LineRange {
    int first = 1, last = 1;
    [[nodiscard]] bool overlaps(int a, int b) const { return a <= last && b >= first; }
};
struct ReviewPlan {
    ai::AiTask task = ai::AiTask::BugReview;
    Priority priority = Priority::Local;
    std::vector<LineRange> ranges;   ///< vuoto: nessuna richiesta al modello
};
/// maxTokens è lo spazio disponibile per il codice in una singola richiesta.
ReviewPlan planReview(const analyzer::ParsedFile& f, const ChangeEvent& e, AnalysisDepth depth, std::size_t maxTokens);
/// Divide il file in parti che non spezzano funzioni e classi, se queste rientrano nel limite.
std::vector<LineRange> splitFile(const analyzer::ParsedFile& f, std::size_t maxTokens);
} // namespace hc::app
