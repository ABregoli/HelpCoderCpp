#pragma once
/// @file analysis_service.h
/// Catena di analisi: parsing e regole, clang-tidy, contesto e modello AI, ciascuno sul proprio thread.
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <string>

#include "ai/engine.h"
#include "analyzer/parsed_file.h"
#include "analyzer/rules.h"
#include "app/app_core.h"
#include "app/review_plan.h"
#include "app/suggestion_board.h"
#include "context/context_manager.h"

namespace hc::app {
class AnalysisService {
public:
    /// deliver viene chiamata sul Database Worker e consegna il risultato alla bacheca dei suggerimenti.
    using Deliver = std::function<void(const ProjectPtr&, SuggestionBoard::Update)>;
    AnalysisService(AppCore& core, ai::BackendFactory factory, Deliver deliver);
    ~AnalysisService() { shutdown(); }
    AnalysisService(const AnalysisService&) = delete;
    AnalysisService& operator=(const AnalysisService&) = delete;

    /// Annulla il lavoro del progetto precedente e indicizza quello nuovo.
    void open(const ProjectPtr& p);
    void configure(const Settings& s);
    void onChange(ChangeEvent e);
    void onRemoved(const std::string& path);
    /// Risponde a una domanda sul suggerimento; il testo arriva tramite IAppEvents::onExplanation.
    void explain(const Suggestion& s, const std::string& question);
    /// Risponde a una domanda libera; file è quello corrente (nullo se non ce n'è) e il testo arriva con IAppEvents::onAnswer.
    void ask(std::int64_t request, const std::string& question, std::vector<ChatTurn> history, const SnapshotPtr& file, int cursorLine);
    void stopAnswer() { ai_.cancel("ask"); }
    void queryModels(const ModelSettings& m, const std::string& apiKey);
    [[nodiscard]] ExternalApiInfo externalApi(const std::string& url) const;
    std::string saveApiKey(const std::string& url, const std::string& key);
    void checkEngine();
    void queryGpus();
    void allowGpu() { engine_.allowGpu(); }
    [[nodiscard]] const ai::AiEngine& engine() const { return engine_; }
    /// Parti del progetto utili a completare il codice del file; vuoto finché non sono pronte.
    [[nodiscard]] std::string completionContext(const std::string& path) const;
    void shutdown();
    /// Attende la fine di tutto il lavoro in corso (per i test).
    void drain();

private:
    struct ReviewJob { ProjectPtr project; analyzer::ParsedPtr parsed; Trigger trigger; ReviewPlan plan; std::vector<std::string> known; };
    using Duplicates = std::map<std::string, std::pair<std::string, context::Twin>>;  ///< funzione -> hash del corpo, copia trovata

    void parse(const ProjectPtr& p, const ChangeEvent& e, std::stop_token st);
    void clang(const ProjectPtr& p, const ChangeEvent& e, std::stop_token st);
    void contextJob(const ProjectPtr& p, const ChangeEvent& e, const analyzer::ParsedPtr& parsed, const ReviewPlan& plan, const std::vector<std::string>& known, std::stop_token st);
    void submitReview(const ReviewJob& job);
    void review(const ReviewJob& job, std::stop_token st);
    void indexProject(const ProjectPtr& p, std::stop_token st);
    void refreshHabits(const ProjectPtr& p);
    std::string buildContext(const analyzer::ParsedPtr& parsed, LineRange r, std::size_t maxTokens, std::stop_token st);
    void refreshCompletionContext(const ChangeEvent& e, const analyzer::ParsedPtr& parsed, std::stop_token st);
    /// Esegue f sul Context Thread, anche durante l'indicizzazione completa.
    void onContext(const std::string& key, std::function<void(std::stop_token)> f);
    void runUrgent();
    /// Regole statiche e predittive più le funzioni duplicate in altri file. Solo Parsing Thread.
    [[nodiscard]] std::vector<Suggestion> localFindings(const ProjectPtr& p, const analyzer::ParsedFile& parsed, const Settings& s) const;
    [[nodiscard]] std::vector<Suggestion> duplicateFindings(const analyzer::ParsedFile& f, const std::string& language) const;
    /// Una richiesta dell'utente passa davanti alle analisi, che ripartono dopo.
    void resumeReviews();
    void engineFailed(const ai::AiError& e);
    void busy(const std::string& text);

    AppCore& core_;
    ai::BackendFactory factory_;
    Deliver deliver_;
    ai::AiEngine engine_;
    std::unique_ptr<context::ContextManager> context_;   ///< solo Context Thread
    analyzer::CppParser parser_;                          ///< solo Parsing Thread

    mutable std::mutex mutex_;
    std::shared_ptr<const analyzer::ConventionProfile> conventions_;
    std::map<std::string, Duplicates> duplicates_;
    std::map<std::string, std::string> reviewed_;         ///< file -> hash dell'ultima richiesta completata
    std::map<std::string, ReviewJob> reviews_;            ///< richieste non ancora concluse
    struct Nearby { std::string function, text; std::int64_t at = 0; };
    std::map<std::string, Nearby> nearby_;                ///< file -> contesto per i completamenti
    struct Urgent { std::function<void(std::stop_token)> run; std::stop_source stop; };
    std::map<std::string, Urgent> urgent_;
    std::string habits_;                                  ///< riassunto per il modello
    bool clangMissing_ = false;
    std::string clangNote_, engineError_;
    std::int64_t habitsAt_ = 0;

    WorkerQueue parsing_{"parsing"}, clangQueue_{"clang"}, contextQueue_{"context"}, ai_{"ai"};
};
} // namespace hc::app
