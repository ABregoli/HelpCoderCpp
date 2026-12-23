#include "app/completion_service.h"

#include <chrono>

#include "utils/file_util.h"
#include "utils/logging.h"
#include "utils/string_util.h"

namespace hc::app {
void CompletionService::request(integration::CompletionQuery q) {
    const auto key = "complete:" + std::to_string(q.client);
    queue_.submit(Priority::Critical, key, [this, q = std::move(q)](std::stop_token st) {
        const auto text = complete(q, st);
        if (!st.stop_requested()) reply_(q, text);
    });
}
std::string CompletionService::complete(const integration::CompletionQuery& q, std::stop_token st) {
    const auto settings = core_.settings();
    const auto project = core_.project();
    const auto& engine = analysis_.engine();
    if (!settings.realtimeCode || !engine.enabled() || !project || !project->filter.accepts(util::toPath(q.path)) || util::trim(q.before).empty()) return {};
    if (engine.needsLoading()) return {};  // il caricamento può durare minuti: intanto si scrive senza proposte
    const auto start = std::chrono::steady_clock::now();
    try {
        auto text = engine.complete({{}, q.before, q.after, q.path.substr(q.path.rfind('/') + 1), analysis_.completionContext(q.path), 128, {}}, st);
        lastError_.clear();
        log::get()->debug("[AI] completamento di {} caratteri in {} ms", text.size(), std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
        return text;
    } catch (const ai::AiError& e) {
        if (e.kind == ai::AiError::Kind::Cancelled || st.stop_requested()) return {};
        log::get()->warn("completamento non riuscito: {}", e.what());
        // Arriva una richiesta a ogni pausa: lo stesso problema si segnala una volta sola.
        if (lastError_ != e.what()) core_.events.onNotice(Severity::Warning, std::string("Realtime code: ") + e.what());
        lastError_ = e.what();
        return {};
    }
}
} // namespace hc::app
