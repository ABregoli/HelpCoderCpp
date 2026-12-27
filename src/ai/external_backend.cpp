#include "external_backend.h"

#include <algorithm>
#include <map>
#include <mutex>

#include "ai/api_http.h"
#include "ai/engine.h"
#include "openai_stream.h"
#include "utils/logging.h"

namespace hc::ai {
using nlohmann::json;
using ordered = nlohmann::ordered_json;
namespace {
using Kind = AiError::Kind;
/// I modelli che ragionano consumano token prima di rispondere: si aggiungono al limite scelto dall'utente.
constexpr int kThinkingTokens = 4096;

/// Parti della richiesta che non tutti i servizi, o non tutti i modelli dello stesso servizio, accettano.
struct Dialect { bool newLimitName = true, temperature = true, schema = true, usage = true, lengths = true; };

/// Toglie dalla richiesta la parte rifiutata dal server; false se il motivo è un altro.
bool adapt(Dialect& d, const std::string& error) {
    const auto low = util::toLower(error);
    const auto names = [&](std::initializer_list<const char*> words) { return std::ranges::any_of(words, [&](const char* w) { return low.find(w) != std::string::npos; }); };
    for (const auto& [flag, found] : {std::pair{&d.temperature, names({"temperature"})}, {&d.lengths, names({"maxlength", "maxitems", "schema"})}, {&d.schema, names({"response_format", "json_schema", "schema", "structured output"})},
                                      {&d.usage, names({"stream_options", "include_usage"})}, {&d.newLimitName, names({"max_completion_tokens"})}})
        if (found && *flag) { *flag = false; return true; }
    return false;
}
/// I limiti di lunghezza fermano i modelli piccoli che si ripetono; diversi servizi su Internet rifiutano gli schemi che li contengono.
void removeLimits(ordered& schema) {
    if (schema.is_object()) { schema.erase("maxLength"); schema.erase("maxItems"); }
    if (schema.is_structured()) for (auto& child : schema) removeLimits(child);
}
std::string serverMessage(const std::string& body) {
    auto j = json::parse(body, nullptr, false);
    if (j.is_array() && !j.empty()) j = json(j[0]);
    if (j.is_object()) {
        const auto e = j.find("error");
        const auto& from = e != j.end() && e->is_object() ? *e : j;
        if (const auto m = from.find("message"); m != from.end() && m->is_string()) return util::ellipsize(m->get<std::string>(), 300);
        if (e != j.end() && e->is_string()) return util::ellipsize(e->get<std::string>(), 300);
    }
    return util::ellipsize(util::sanitizeUtf8(body), 200);
}

class ExternalBackend final : public IAiBackend {
public:
    explicit ExternalBackend(const BackendFactory::Endpoint& e) : http_(parseApiUrl(e.url), e.timeoutSeconds), keys_(e.keys), typedKey_(e.apiKey) {}
    std::string name() const override { return std::string(kExternalApi); }
    DeviceInfo device() const override {
        const auto& a = http_.address();
        if (a.local) return {"API su questo computer", "API"};
        if (a.lan) return {"Il codice da analizzare viene inviato a " + a.host + ", nella rete locale", "API in rete"};
        return {"Il codice da analizzare viene inviato a " + a.host, "API esterna"};
    }
    std::vector<std::string> listModels(std::stop_token st) override {
        auto headers = authorization();
        // Anthropic accetta la chiave di OpenAI solo per le richieste; per l'elenco vuole le proprie intestazioni.
        if (http_.address().host == "api.anthropic.com" && !headers.empty()) headers = {{"x-api-key", key()}, {"anthropic-version", "2023-06-01"}};
        const auto r = http_.send("/models", headers, {}, {}, st);
        if (r.status == 404 || r.status == 405) throw AiError(Kind::BadResponse, "Questo servizio non elenca i modelli: scrivi il nome a mano e controlla l'indirizzo");
        if (r.status != 200) fail(r);
        auto ids = modelIds(r.body);
        std::ranges::sort(ids);
        return ids;
    }
    ChatResult chat(const ChatRequest& r, const std::function<void(const std::string&)>& onChunk, std::stop_token st) override { return ask(r, onChunk, {}, st); }
    std::string complete(const CompletionRequest& r, std::stop_token st) override {
        ChatRequest q;
        q.model = r.model;
        q.contextSize = r.contextSize;
        q.messages = protocol::completionPrompt(nearby() ? shortened(r) : r);
        q.temperature = 0;
        q.maxTokens = r.maxTokens;
        std::string soFar;
        const auto text = ask(q, [&](const std::string& c) { soFar += c; }, [&] {
            // Dentro un blocco Markdown il testo va prima ripulito: si aspetta la fine.
            return r.enough && !util::trim(soFar).starts_with('`') && r.enough(protocol::cleanCompletion(r.before, soFar));
        }, st).text;
        return protocol::cleanCompletion(r.before, text);
    }
    std::vector<std::vector<float>> embed(const std::string&, const std::vector<std::string>&, std::stop_token) override {
        throw AiError(Kind::ModelMissing, "Con un'API esterna la ricerca semantica resta su questo computer");
    }
private:
    std::string key() const { return typedKey_.empty() ? keys_.get(http_.address().origin()) : typedKey_; }
    ApiHttp::Headers authorization() const {
        const auto k = key();
        if (k.empty()) {
            if (http_.address().local || http_.address().lan) return {};  // qui la chiave è facoltativa
            throw AiError(Kind::Blocked, "Manca la chiave API per " + http_.address().host + ": inseriscila nelle impostazioni");
        }
        if (!ApiKeys::valid(k)) throw AiError(Kind::Blocked, "La chiave API contiene spazi o caratteri non ammessi");
        return {{"Authorization", "Bearer " + k}};
    }
    [[noreturn]] void fail(const ApiHttp::Reply& r, const std::string& model = {}) const {
        const auto& host = http_.address().host;
        const auto why = serverMessage(r.body);
        // Il testo del server non si mostra: può contenere parte della chiave.
        if (r.status == 401) throw AiError(Kind::Blocked, host + " non accetta la chiave API: controllala nelle impostazioni");
        if (r.status == 402) throw AiError(Kind::Blocked, "Credito esaurito su " + host);
        if (r.status == 403) throw AiError(Kind::Blocked, host + " nega l'accesso con questa chiave API: " + why);
        if (r.status == 404 && !model.empty() && util::toLower(r.body).find("model") != std::string::npos) throw AiError(Kind::ModelMissing, "Modello non disponibile su " + host + ": " + model);
        if (r.status == 429) throw AiError(Kind::Unreachable, host + " ha rifiutato la richiesta: limite di utilizzo raggiunto o credito esaurito");
        if (const auto low = util::toLower(why); r.status >= 400 && low.find("context") != std::string::npos && (low.find("exceed") != std::string::npos || low.find("length") != std::string::npos || low.find("size") != std::string::npos))
            throw AiError(Kind::BadResponse, "Il codice da analizzare supera il contesto di " + host + ": imposta la Dimensione del contesto uguale a quella del server, oppure aumentala nel server");
        if (r.status >= 300 && r.status < 400) throw AiError(Kind::Blocked, host + " rimanda a un altro indirizzo: controlla quello nelle impostazioni");
        throw AiError(Kind::BadResponse, host + " ha risposto " + std::to_string(r.status) + (why.empty() ? "" : ": " + why));
    }
    /// Toglie prima il codice di contorno, poi le righe più lontane sopra il cursore, finché resta spazio per la risposta.
    static CompletionRequest shortened(CompletionRequest r) {
        constexpr int kInstructions = 250;
        const auto room = static_cast<std::size_t>(std::max(256, r.contextSize - r.maxTokens - kInstructions));
        const auto used = [&] { return util::estimateTokens(r.before) + util::estimateTokens(r.after) + util::estimateTokens(r.context); };
        if (used() > room) r.context.clear();
        if (used() > room && r.after.size() > room) r.after.resize(room);  // un terzo dello spazio
        while (used() > room) {
            const auto nl = r.before.find('\n');
            if (nl == std::string::npos) break;
            r.before.erase(0, nl + 1);
        }
        return r;
    }
    [[nodiscard]] bool nearby() const { return http_.address().local || http_.address().lan; }
    /// Un server proprio esegue di solito modelli piccoli e conosce il nome storico del limite; per i servizi su Internet vale il contrario.
    [[nodiscard]] Dialect firstTry() const { Dialect d; d.newLimitName = !nearby(); d.lengths = nearby(); return d; }
    /// Token che la risposta può usare. In un server proprio domanda e risposta devono stare nel contesto configurato.
    [[nodiscard]] int answerTokens(const ChatRequest& r) const {
        const int wanted = r.maxTokens + kThinkingTokens;
        if (!nearby()) return wanted;
        std::size_t prompt = 0;
        for (const auto& m : r.messages) prompt += util::estimateTokens(m.content);
        return std::clamp(r.contextSize - static_cast<int>(prompt), std::min(r.maxTokens, r.contextSize / 2), wanted);
    }
    ordered body(const ChatRequest& r, const Dialect& d) const {
        ordered b{{"model", r.model}, {"messages", messagesJson(r)}, {"stream", true}};
        b[d.newLimitName ? "max_completion_tokens" : "max_tokens"] = answerTokens(r);
        if (d.temperature) b["temperature"] = r.temperature;
        if (d.usage) b["stream_options"] = {{"include_usage", true}};
        if (r.jsonSchema.empty()) return b;
        auto schema = ordered::parse(r.jsonSchema);
        if (!d.lengths) removeLimits(schema);
        if (d.schema) b["response_format"] = {{"type", "json_schema"}, {"json_schema", {{"name", "risposta"}, {"strict", true}, {"schema", schema}}}};
        else b["messages"].push_back({{"role", "user"}, {"content", "Answer only with a JSON object that follows this JSON Schema, without any other text:\n" + schema.dump()}});
        return b;
    }
    ChatResult ask(const ChatRequest& r, const std::function<void(const std::string&)>& onChunk, const std::function<bool()>& enough, std::stop_token st) {
        const auto headers = authorization();
        for (;;) {
            Dialect d;
            { std::lock_guard l(mutex_); d = dialects_.try_emplace(r.model, firstTry()).first->second; }
            OpenAiStream stream(onChunk);
            bool stopped = false;
            const auto reply = http_.send("/chat/completions", headers, body(r, d).dump(), [&](std::string_view data) {
                stream.feed(data);
                stopped = enough && enough();
                return !stopped;
            }, st);
            if (reply.status == 200) {
                if (stopped) return stream.result;
                stream.end();
                if (!stream.done) throw AiError(Kind::BadResponse, "Risposta di " + http_.address().host + " interrotta");
                if (stream.result.truncated && util::trim(stream.result.text).empty())
                    throw AiError(Kind::BadResponse, r.model + " ha esaurito i token prima di rispondere: aumenta la lunghezza massima della risposta o scegli un modello più leggero");
                return stream.result;
            }
            if ((reply.status != 400 && reply.status != 422) || !adapt(d, reply.body)) fail(reply, r.model);
            log::get()->debug("[AI] {} non accetta un parametro, riprovo senza", r.model);
            std::lock_guard l(mutex_);
            dialects_[r.model] = d;
        }
    }
    ApiHttp http_;
    ApiKeys keys_;
    std::string typedKey_;
    std::mutex mutex_;                          ///< analisi e completamento arrivano da thread diversi
    std::map<std::string, Dialect> dialects_;   ///< ciò che ogni modello ha accettato finora
};
} // namespace
std::unique_ptr<IAiBackend> makeExternalBackend(const BackendFactory::Endpoint& e) { return std::make_unique<ExternalBackend>(e); }
} // namespace hc::ai
