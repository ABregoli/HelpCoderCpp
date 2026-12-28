#include "ai/engine.h"

#include <algorithm>

#include "ai/api_http.h"
#include "ai/completion.h"
#include "utils/logging.h"
#include "utils/string_util.h"

namespace hc::ai {

ModelTier ModelRouter::choose(AiTask task, const Workload& w) noexcept {
    const bool complex = w.complexity > 15 || w.lines > 250;
    const bool veryComplex = w.complexity > 30 || w.lines > 700;
    switch (task) {
        case AiTask::QuickReview: return complex ? ModelTier::Medium : ModelTier::Fast;
        case AiTask::BugReview: return veryComplex ? ModelTier::Advanced : ModelTier::Medium;
        case AiTask::Explain: return complex ? ModelTier::Advanced : ModelTier::Medium;
        case AiTask::DeepReview:
        case AiTask::Refactor: break;
    }
    return ModelTier::Advanced;
}
std::vector<std::string> ModelRouter::candidates(const ModelSettings& m, ModelTier tier) {
    std::vector<ModelTier> order{tier};
    for (int t = static_cast<int>(tier) - 1; t >= 0; --t) order.push_back(static_cast<ModelTier>(t));
    for (int t = static_cast<int>(tier) + 1; t <= static_cast<int>(ModelTier::Advanced); ++t) order.push_back(static_cast<ModelTier>(t));
    std::vector<std::string> out;
    for (const auto t : order) if (const auto n = m.model(t); !n.empty() && std::find(out.begin(), out.end(), n) == out.end()) out.push_back(n);
    return out;
}

AiEngine::AiEngine(BackendFactory f) : factory_(std::move(f)) {}

void AiEngine::configure(const ModelSettings& m, bool enabled) {
    State s;
    s.models = m;
    s.enabled = enabled;
    if (enabled) {
        s.endpoint = m.inProcess() ? BackendFactory::Endpoint{{}, 0, m.llamaModel, m.contextSize, m.llamaDevice}
                                 : BackendFactory::Endpoint{m.url(), m.timeoutSeconds, {}, 0};
        const auto old = state();
        if (old.backend && old.models.backend == m.backend && old.endpoint == s.endpoint && old.models.externalApproved == m.externalApproved) s.backend = old.backend;
        else try {
            if (m.external() && m.externalApproved != m.url() && !parseApiUrl(m.url()).local)
                throw AiError(AiError::Kind::Blocked, "API esterna non attiva: conferma l'invio del codice in Impostazioni, scheda Modello AI");
            s.backend = factory_.create(m.backend, s.endpoint);
        }
        catch (const AiError& e) { s.error = e.what(); log::get()->error("[AI] {}", e.what()); }
    }
    // Lo stato precedente si distrugge fuori dal blocco: può dover liberare il modello.
    { std::lock_guard lock(mutex_); std::swap(state_, s); }
}
AiEngine::State AiEngine::state() const { std::lock_guard lock(mutex_); return state_; }
bool AiEngine::enabled() const { return state().enabled; }
ModelSettings AiEngine::models() const { return state().models; }
std::string AiEngine::embeddingModel() const { const auto s = state(); return s.enabled && s.backend ? s.models.model(ModelTier::Embedding) : std::string{}; }

bool AiEngine::needsLoading() const { const auto s = state(); return s.enabled && s.backend && s.backend->needsLoading(); }
DeviceInfo AiEngine::device() const { const auto s = state(); return s.backend ? s.backend->device() : DeviceInfo{}; }
std::vector<Gpu> AiEngine::gpus() const {
    if (!gpuSupported() || GpuTrial::failedBefore(factory_.gpuMarker())) return {};
    const GpuTrial trial(factory_.gpuMarker());
    return findGpus();
}
void AiEngine::allowGpu() {
    if (!GpuTrial::failedBefore(factory_.gpuMarker())) return;
    GpuTrial::forget(factory_.gpuMarker());
    auto s = state();
    if (!s.backend || !s.models.inProcess()) return;
    s.backend = factory_.create(s.models.backend, s.endpoint);
    std::lock_guard lock(mutex_);
    std::swap(state_, s);
}

EngineHealth AiEngine::health(std::stop_token st) const {
    const auto s = state();
    if (!s.enabled) return {false, {}, "Motore AI disattivato"};
    if (!s.backend) return {false, {}, s.error};
    try { auto names = s.backend->listModels(st); return {true, std::move(names), "", s.backend->device()}; }
    catch (const std::exception& e) { return {false, {}, e.what()}; }
}
void AiEngine::withModel(const State& s, ModelTier tier, const std::function<void(const std::string&)>& f) {
    if (!s.enabled) throw AiError(AiError::Kind::Blocked, "Il motore AI è disattivato nelle impostazioni");
    if (!s.backend) throw AiError(AiError::Kind::Blocked, s.error);
    const auto names = ModelRouter::candidates(s.models, tier);
    if (names.empty()) throw AiError(AiError::Kind::ModelMissing, "Nessun modello configurato");
    for (std::size_t i = 0;; ++i) {
        try { f(names[i]); return; }
        catch (const AiError& e) {
            // Un modello mancante non blocca l'analisi se ne esiste un altro. Nessun download automatico.
            if (e.kind != AiError::Kind::ModelMissing || i + 1 == names.size()) throw;
            log::get()->warn("[AI] {} non disponibile, provo {}", names[i], names[i + 1]);
        }
    }
}
ChatResult AiEngine::ask(const State& s, ModelTier tier, ChatRequest req, const std::function<void(const std::string&)>& onChunk, std::stop_token st, std::string& used) const {
    req.temperature = s.models.temperature;
    req.contextSize = s.models.contextSize;
    req.maxTokens = s.models.maxOutputTokens;
    ChatResult out;
    withModel(s, tier, [&](const std::string& name) { req.model = used = name; out = s.backend->chat(req, onChunk, st); });
    return out;
}
std::string AiEngine::complete(CompletionRequest r, std::stop_token st) const {
    const auto s = state();
    const CompletionPoint point(std::move(r.before), std::move(r.after));
    r.before = point.before();
    r.after = point.after();
    r.contextSize = s.models.contextSize;
    r.enough = [&point](std::string_view text) { return point.enough(text); };
    std::string text;
    withModel(s, ModelTier::Fast, [&](const std::string& name) { r.model = name; text = s.backend->complete(r, st); });
    return point.finish(text);
}
ReviewResult AiEngine::review(const ReviewRequest& r, std::stop_token st) const {
    const auto s = state();
    ChatRequest req;
    req.messages = protocol::reviewPrompt(r);
    req.jsonSchema = protocol::reviewSchema(r.categories);
    ReviewResult out;
    const auto answer = ask(s, ModelRouter::choose(r.task, r.workload), std::move(req), {}, st, out.model);
    log::get()->debug("[AI] {}: {} token letti, {} generati{}", out.model, answer.promptTokens, answer.outputTokens, answer.truncated ? ", troncata" : "");
    log::get()->trace("[AI] risposta: {}", answer.text);
    out.suggestions = protocol::parseReview(answer.text, r, &out.discarded);
    return out;
}
std::string AiEngine::explain(const ExplainRequest& r, const std::function<void(const std::string&)>& onChunk, std::stop_token st) const {
    const auto s = state();
    ChatRequest req;
    req.messages = protocol::explainPrompt(r);
    std::string used;
    const int lines = static_cast<int>(std::count(r.code.begin(), r.code.end(), '\n'));
    ask(s, ModelRouter::choose(AiTask::Explain, {1, lines, 0}), std::move(req), onChunk, st, used);
    return used;
}
ChatResult AiEngine::answer(const QuestionRequest& r, const std::function<void(const std::string&)>& onChunk, std::stop_token st) const {
    const auto s = state();
    ChatRequest req;
    req.messages = protocol::questionPrompt(r);
    std::string used;
    return ask(s, ModelRouter::choose(AiTask::Explain, {1, std::max(0, r.lastLine - r.firstLine + 1), 0}), std::move(req), onChunk, st, used);
}
std::vector<std::vector<float>> AiEngine::embed(const std::vector<std::string>& texts, std::stop_token st) const {
    const auto s = state();
    const auto model = s.models.model(ModelTier::Embedding);
    if (!s.enabled || !s.backend || model.empty() || texts.empty()) return {};
    return s.backend->embed(model, texts, st);
}
} // namespace hc::ai
