#include <nlohmann/json.hpp>

#include "ai/backend.h"
#include "ai/llama_server.h"
#include "ai/local_http.h"
#include "core/settings.h"
#include "utils/file_util.h"
#include "utils/string_util.h"

namespace hc::ai {
using nlohmann::json;
using ordered = nlohmann::ordered_json;  ///< conserva l'ordine dei campi dello schema
namespace {
json parseObject(std::string_view text) {
    auto j = json::parse(text, nullptr, false);
    if (!j.is_object()) throw AiError(AiError::Kind::BadResponse, "Risposta del server AI non comprensibile");
    if (const auto it = j.find("error"); it != j.end() && !it->is_null()) {
        const auto msg = it->is_string() ? it->get<std::string>() : it->is_object() ? it->value("message", it->dump()) : it->dump();
        throw AiError(AiError::Kind::BadResponse, "Errore del server AI: " + msg);
    }
    return j;
}
ordered messages(const ChatRequest& r) {
    auto a = ordered::array();
    for (const auto& m : r.messages) a.push_back({{"role", m.role}, {"content", util::sanitizeUtf8(m.content)}});
    return a;
}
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
        ordered body{{"model", r.model}, {"messages", messages(r)}, {"stream", true},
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
        std::vector<std::string> out;
        const auto j = parseObject(http_.get("/v1/models", st));
        for (const auto& m : j.value("data", json::array())) out.push_back(m.value("id", ""));
        return out;
    }
    ChatResult chat(const ChatRequest& r, const std::function<void(const std::string&)>& onChunk, std::stop_token st) override {
        // La dimensione del contesto si decide all'avvio di llama-server (-c), non nella richiesta.
        ordered body{{"model", r.model}, {"messages", messages(r)}, {"stream", true}, {"temperature", r.temperature},
                  {"max_tokens", r.maxTokens}, {"stream_options", {{"include_usage", true}}}};
        if (!r.jsonSchema.empty())
            body["response_format"] = {{"type", "json_schema"}, {"json_schema", {{"name", "risposta"}, {"strict", true}, {"schema", ordered::parse(r.jsonSchema)}}}};
        ChatResult out;
        bool done = false;
        http_.postLines("/v1/chat/completions", body.dump(), [&](std::string_view line) {
            if (!line.starts_with("data:")) { if (line.starts_with("{")) parseObject(line); return; }
            line = util::trim(line.substr(5));
            if (line == "[DONE]") { done = true; return; }
            const auto j = parseObject(line);
            if (const auto u = j.find("usage"); u != j.end() && u->is_object()) {
                out.promptTokens = u->value("prompt_tokens", 0);
                out.outputTokens = u->value("completion_tokens", 0);
            }
            const auto choices = j.value("choices", json::array());
            if (choices.empty()) return;
            const auto& c = choices[0];
            if (const auto d = c.find("delta"); d != c.end() && d->is_object())
                if (const auto t = d->find("content"); t != d->end() && t->is_string()) {
                    const auto part = t->get<std::string>();
                    out.text += part;
                    if (onChunk && !part.empty()) onChunk(part);
                }
            if (const auto f = c.find("finish_reason"); f != c.end() && f->is_string()) { done = true; out.truncated = *f == "length"; }
        }, st);
        if (!done) throw AiError(AiError::Kind::BadResponse, "Risposta di llama.cpp interrotta");
        return out;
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

/// llama-server avviato e chiuso da HelpCoderCpp con il file GGUF scelto dall'utente.
class ManagedLlamaBackend final : public IAiBackend {
public:
    explicit ManagedLlamaBackend(const BackendFactory::Endpoint& e)
        : server_({e.server, e.model, e.contextSize, util::userDataDir() / "logs" / "llama-server.log"}), timeout_(e.timeoutSeconds) {}
    std::string name() const override { return std::string(kManagedLlama); }
    std::vector<std::string> listModels(std::stop_token st) override {
        server_.ensureReady(st, true);
        return {server_.modelName()};
    }
    bool needsLoading() const override { return !server_.ready(); }
    ChatResult chat(const ChatRequest& r, const std::function<void(const std::string&)>& onChunk, std::stop_token st) override {
        return LlamaCppBackend({server_.ensureReady(st, false), timeout_, {}, {}, 0}).chat(r, onChunk, st);
    }
    std::vector<std::vector<float>> embed(const std::string&, const std::vector<std::string>&, std::stop_token) override {
        throw AiError(AiError::Kind::ModelMissing, "Il modello caricato non serve per la ricerca semantica");
    }
private:
    LlamaServer server_;
    int timeout_;
};
} // namespace

BackendFactory::BackendFactory() {
    add("ollama", [](const Endpoint& e) { return std::make_unique<OllamaBackend>(e); });
    add("llamacpp", [](const Endpoint& e) { return std::make_unique<LlamaCppBackend>(e); });
    add(std::string(kManagedLlama), [](const Endpoint& e) { return std::make_unique<ManagedLlamaBackend>(e); });
}
std::unique_ptr<IAiBackend> BackendFactory::create(const std::string& name, const Endpoint& e) const {
    const auto it = creators_.find(name);
    if (it == creators_.end()) throw AiError(AiError::Kind::Blocked, "Backend AI sconosciuto: " + name);
    return it->second(e);
}
} // namespace hc::ai
