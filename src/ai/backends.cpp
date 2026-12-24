#include <nlohmann/json.hpp>

#include "ai/backend.h"
#include "ai/llama_model.h"
#include "ai/local_http.h"
#include "core/settings.h"
#include "external_backend.h"
#include "openai_stream.h"
#include "utils/string_util.h"

namespace hc::ai {
using nlohmann::json;
using ordered = nlohmann::ordered_json;  ///< conserva l'ordine dei campi dello schema
namespace {
std::vector<std::string> sanitized(const std::vector<std::string>& v) {
    std::vector<std::string> out;
    for (const auto& s : v) out.push_back(util::sanitizeUtf8(s));
    return out;
}

/// API nativa di Ollama: /api/tags, /api/chat, /api/embed.
class OllamaBackend final : public IAiBackend {
public:
    explicit OllamaBackend(const BackendFactory::Endpoint& e) : http_(e.url, e.timeoutSeconds) {}
    std::string name() const override { return "ollama"; }
    std::vector<std::string> listModels(std::stop_token st) override {
        std::vector<std::string> out;
        const auto j = parseObject(http_.get("/api/tags", st));
        for (const auto& m : j.value("models", json::array())) out.push_back(m.value("name", ""));
        return out;
    }
    ChatResult chat(const ChatRequest& r, const std::function<void(const std::string&)>& onChunk, std::stop_token st) override {
        ordered body{{"model", r.model}, {"messages", messagesJson(r)}, {"stream", true},
                  {"options", {{"temperature", r.temperature}, {"num_ctx", r.contextSize}, {"num_predict", r.maxTokens}}}};
        if (!r.jsonSchema.empty()) body["format"] = ordered::parse(r.jsonSchema);
        ChatResult out;
        bool done = false;
        http_.postLines("/api/chat", body.dump(), [&](std::string_view line) {
            const auto j = parseObject(line);
            const auto part = j.value("message", json::object()).value("content", std::string{});
            if (!part.empty()) { out.text += part; if (onChunk) onChunk(part); }
            if (j.value("done", false)) {
                done = true;
                out.promptTokens = j.value("prompt_eval_count", 0);
                out.outputTokens = j.value("eval_count", 0);
                out.truncated = j.value("done_reason", "") == "length";
            }
        }, st);
        if (!done) throw AiError(AiError::Kind::BadResponse, "Risposta di Ollama interrotta");
        return out;
    }
    std::string complete(const CompletionRequest& r, std::stop_token st) override {
        const auto j = parseObject(http_.post("/api/generate", json{{"model", r.model}, {"prompt", util::sanitizeUtf8(r.before)}, {"suffix", util::sanitizeUtf8(r.after)}, {"stream", false},
                                                                    {"options", {{"temperature", 0}, {"num_predict", r.maxTokens}}}}.dump(), st));
        return j.value("response", std::string{});
    }
    std::vector<std::vector<float>> embed(const std::string& model, const std::vector<std::string>& texts, std::stop_token st) override {
        const auto j = parseObject(http_.post("/api/embed", json{{"model", model}, {"input", sanitized(texts)}}.dump(), st));
        auto v = j.at("embeddings").get<std::vector<std::vector<float>>>();
        if (v.size() != texts.size()) throw AiError(AiError::Kind::BadResponse, "Numero di vettori inatteso");
        return v;
    }
private:
    LocalHttp http_;
};

/// llama-server di llama.cpp tramite l'API compatibile con OpenAI, in streaming SSE.
class LlamaCppBackend final : public IAiBackend {
public:
    explicit LlamaCppBackend(const BackendFactory::Endpoint& e) : http_(e.url, e.timeoutSeconds) {}
    std::string name() const override { return "llamacpp"; }
    std::vector<std::string> listModels(std::stop_token st) override {
        return modelIds(http_.get("/v1/models", st));
    }
    ChatResult chat(const ChatRequest& r, const std::function<void(const std::string&)>& onChunk, std::stop_token st) override {
        // La dimensione del contesto si decide all'avvio di llama-server (-c), non nella richiesta.
        ordered body{{"model", r.model}, {"messages", messagesJson(r)}, {"stream", true}, {"temperature", r.temperature},
                  {"max_tokens", r.maxTokens}, {"stream_options", {{"include_usage", true}}}};
        if (!r.jsonSchema.empty())
            body["response_format"] = {{"type", "json_schema"}, {"json_schema", {{"name", "risposta"}, {"strict", true}, {"schema", ordered::parse(r.jsonSchema)}}}};
        OpenAiStream stream(onChunk);
        http_.postLines("/v1/chat/completions", body.dump(), [&](std::string_view line) { stream.line(line); }, st);
        if (!stream.done) throw AiError(AiError::Kind::BadResponse, "Risposta di llama.cpp interrotta");
        return stream.result;
    }
    std::string complete(const CompletionRequest& r, std::stop_token st) override {
        json body{{"model", r.model}, {"input_prefix", util::sanitizeUtf8(r.before)}, {"input_suffix", util::sanitizeUtf8(r.after)}, {"stream", false}, {"temperature", 0}, {"n_predict", r.maxTokens}};
        if (!r.context.empty()) body["input_extra"] = json::array({{{"filename", "progetto.h"}, {"text", util::sanitizeUtf8(r.context)}}});
        return parseObject(http_.post("/infill", body.dump(), st)).value("content", std::string{});
    }
    std::vector<std::vector<float>> embed(const std::string& model, const std::vector<std::string>& texts, std::stop_token st) override {
        const auto j = parseObject(http_.post("/v1/embeddings", json{{"model", model}, {"input", sanitized(texts)}, {"encoding_format", "float"}}.dump(), st));
        std::vector<std::vector<float>> v(texts.size());
        for (const auto& d : j.at("data")) v.at(d.at("index").get<std::size_t>()) = d.at("embedding").get<std::vector<float>>();
        for (const auto& x : v) if (x.empty()) throw AiError(AiError::Kind::BadResponse, "Numero di vettori inatteso");
        return v;
    }
private:
    LocalHttp http_;
};

/// llama.cpp come libreria: il file GGUF scelto dall'utente si carica in questo processo, senza rete.
class LocalLlamaBackend final : public IAiBackend {
public:
    explicit LocalLlamaBackend(const BackendFactory::Endpoint& e) : model_({e.model, e.contextSize, e.device, e.gpuMarker}) {}
    std::string name() const override { return std::string(kLocalLlama); }
    std::vector<std::string> listModels(std::stop_token st) override {
        model_.ensureLoaded(st, true);
        return {model_.name()};
    }
    bool needsLoading() const override { return !model_.ready(); }
    DeviceInfo device() const override { return model_.device(); }
    ChatResult chat(const ChatRequest& r, const std::function<void(const std::string&)>& onChunk, std::stop_token st) override {
        return model_.chat(r, onChunk, st);
    }
    std::string complete(const CompletionRequest& r, std::stop_token st) override { return model_.complete(r, st); }
    std::vector<std::vector<float>> embed(const std::string&, const std::vector<std::string>&, std::stop_token) override {
        throw AiError(AiError::Kind::ModelMissing, "Il modello caricato non serve per la ricerca semantica");
    }
private:
    LlamaModel model_;
};
} // namespace

BackendFactory::BackendFactory() {
    add("ollama", [](const Endpoint& e) { return std::make_unique<OllamaBackend>(e); });
    add("llamacpp", [](const Endpoint& e) { return std::make_unique<LlamaCppBackend>(e); });
    add(std::string(kLocalLlama), [](const Endpoint& e) { return std::make_unique<LocalLlamaBackend>(e); });
    add(std::string(kExternalApi), makeExternalBackend);
}
std::unique_ptr<IAiBackend> BackendFactory::create(const std::string& name, const Endpoint& e) const {
    const auto it = creators_.find(name);
    if (it == creators_.end()) throw AiError(AiError::Kind::Blocked, "Backend AI sconosciuto: " + name);
    auto endpoint = e;
    endpoint.gpuMarker = gpuMarker_;
    endpoint.keys = keys_;
    return it->second(endpoint);
}
} // namespace hc::ai
