#pragma once
/// @file engine.h
/// Motore AI: sceglie il modello, costruisce le richieste e interpreta le risposte.
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

#include "ai/backend.h"
#include "ai/gpu.h"
#include "core/app_interfaces.h"
#include "core/settings.h"
#include "core/types.h"

namespace hc::ai {

enum class AiTask { QuickReview, BugReview, DeepReview, Refactor, Explain };

/// Misure usate per scegliere il modello.
struct Workload { int complexity = 1; int lines = 0; std::size_t contextTokens = 0; };

/// Selezione automatica del modello in base al tipo e alla complessità della richiesta.
class ModelRouter {
public:
    [[nodiscard]] static ModelTier choose(AiTask task, const Workload& w) noexcept;
    /// Modelli da provare in ordine: quello scelto, poi i più leggeri, poi i più pesanti. Senza ripetizioni né vuoti.
    [[nodiscard]] static std::vector<std::string> candidates(const ModelSettings& m, ModelTier tier);
};

struct ReviewRequest {
    AiTask task = AiTask::BugReview;
    SnapshotPtr snapshot;
    int firstLine = 1, lastLine = 1;   ///< parte del file da esaminare
    int changedFirst = 0, changedLast = 0;
    std::string functionName;
    std::string context;               ///< porzioni pertinenti del progetto
    std::string preferences;           ///< abitudini apprese
    std::vector<std::string> knownIssues;  ///< problemi già trovati dalle regole, da non ripetere
    std::vector<Category> categories;  ///< categorie ammesse
    std::string language = "it";
    int verbosity = 1;
    Workload workload;
};
struct ReviewResult { std::vector<Suggestion> suggestions; std::string model; int discarded = 0; };

struct ExplainRequest {
    Suggestion suggestion;
    std::string code, context, diff, question, language = "it";
};

/// Domanda libera sul codice.
struct QuestionRequest {
    std::string file;                   ///< vuoto se nessun file è aperto
    std::string code;                   ///< testo del file
    int firstLine = 1, lastLine = 0;    ///< parte del file da mostrare
    std::string context;                ///< porzioni pertinenti del progetto
    std::vector<ChatTurn> history;
    std::string question, language = "it";
};

/// Costruzione dei prompt e lettura delle risposte: funzioni pure, verificabili senza modello.
namespace protocol {
    std::string reviewSchema(const std::vector<Category>& categories);
    std::vector<Message> reviewPrompt(const ReviewRequest& r);
    std::vector<Message> explainPrompt(const ExplainRequest& r);
    std::vector<Message> questionPrompt(const QuestionRequest& r);
    /// Completamento per i modelli di conversazione, che non conoscono i segnaposto del completamento.
    std::vector<Message> completionPrompt(const CompletionRequest& r);
    /// Toglie dalla risposta il blocco Markdown e la parte di riga già scritta prima del cursore.
    std::string cleanCompletion(std::string_view before, std::string_view answer);
    /// Trasforma la risposta in suggerimenti ancorati al codice reale. discarded conta quelli inutilizzabili.
    /// Lancia AiError::BadResponse se non contiene alcun JSON leggibile.
    std::vector<Suggestion> parseReview(const std::string& response, const ReviewRequest& r, int* discarded = nullptr);
}

struct EngineHealth { bool reachable = false; std::vector<std::string> models; std::string error; DeviceInfo device{}; };

/// Thread-safe. Le chiamate bloccano fino alla risposta.
class AiEngine {
public:
    explicit AiEngine(BackendFactory factory = {});
    /// Con enabled=false nessun collegamento viene aperto. Il backend resta lo stesso se le sue impostazioni non cambiano,
    /// così un modello già caricato non viene ricaricato.
    /// Un'API esterna si usa solo se m.externalApproved coincide con il suo indirizzo.
    void configure(const ModelSettings& m, bool enabled);
    [[nodiscard]] bool enabled() const;
    [[nodiscard]] EngineHealth health(std::stop_token st = {}) const;
    [[nodiscard]] bool needsLoading() const;
    [[nodiscard]] DeviceInfo device() const;
    /// Schede grafiche per il modello integrato. Vuoto se una prova precedente ha chiuso il programma.
    [[nodiscard]] std::vector<Gpu> gpus() const;
    /// Permette di usare di nuovo la scheda grafica dopo che una prova ha chiuso il programma. Se il modello caricato
    /// l'aveva evitata per questo, alla prossima richiesta si ricarica.
    void allowGpu();
    ReviewResult review(const ReviewRequest& r, std::stop_token st) const;
    /// Restituisce il modello usato.
    std::string explain(const ExplainRequest& r, const std::function<void(const std::string&)>& onChunk, std::stop_token st) const;
    ChatResult answer(const QuestionRequest& r, const std::function<void(const std::string&)>& onChunk, std::stop_token st) const;
    /// Testo da inserire al cursore; vuoto se il modello non propone nulla di utile. Usa il modello leggero.
    std::string complete(CompletionRequest r, std::stop_token st) const;
    /// Vettori semantici; vuoto se non è configurato un modello apposito.
    std::vector<std::vector<float>> embed(const std::vector<std::string>& texts, std::stop_token st) const;
    [[nodiscard]] std::string embeddingModel() const;
    [[nodiscard]] ModelSettings models() const;
private:
    struct State { ModelSettings models; std::shared_ptr<IAiBackend> backend; BackendFactory::Endpoint endpoint; std::string error; bool enabled = false; };
    [[nodiscard]] State state() const;
    /// Chiama f con i modelli candidati finché uno risulta installato.
    static void withModel(const State& s, ModelTier tier, const std::function<void(const std::string&)>& f);
    ChatResult ask(const State& s, ModelTier tier, ChatRequest req, const std::function<void(const std::string&)>& onChunk, std::stop_token st, std::string& used) const;
    BackendFactory factory_;
    mutable std::mutex mutex_;
    State state_;
};
} // namespace hc::ai
