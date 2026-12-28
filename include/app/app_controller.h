#pragma once
/// @file app_controller.h
/// Punto d'incontro fra interfaccia e servizi: traduce le azioni dell'utente e collega i componenti.
#include <memory>
#include <optional>
#include <string>

#include "app/analysis_service.h"
#include "app/app_core.h"
#include "app/completion_service.h"
#include "app/download_service.h"
#include "app/patch_service.h"
#include "app/suggestion_board.h"
#include "integration/editor_server.h"
#include "monitoring/code_monitor.h"

namespace hc::app {
class AppController final : public IAppActions {
public:
    AppController(AppPaths paths, IAppEvents& events, ai::BackendFactory factory = {});
    ~AppController() override;
    /// Avvia i servizi e riapre l'ultimo progetto, o quello indicato.
    void start(const std::string& project = {});

    void openProject(const std::string& root) override;
    void analyzeNow(const std::string& file = {}) override;
    void accept(std::int64_t id) override;
    void reject(std::int64_t id) override;
    void snooze(std::int64_t id) override;
    void explain(std::int64_t id, const std::string& question) override;
    void ask(std::int64_t request, const std::string& question, const std::vector<ChatTurn>& history) override;
    void stopAnswer() override;
    void requestPatch(std::int64_t id) override;
    void approvePatch(std::int64_t id, const std::vector<std::size_t>& hunks) override { patches_.approve(id, hunks); }
    void applyApproved() override { patches_.applyApproved(); }
    void rollback(std::int64_t change) override { patches_.rollback(change); }
    [[nodiscard]] Settings settings() const override { return core_.settings(); }
    void updateSettings(const Settings& s) override;
    void queryModels(const ModelSettings& m, const std::string& apiKey = {}) override { analysis_.queryModels(m, apiKey); }
    [[nodiscard]] ExternalApiInfo externalApi(const std::string& url) const override { return analysis_.externalApi(url); }
    std::string saveApiKey(const std::string& url, const std::string& key) override { return analysis_.saveApiKey(url, key); }
    void startEngine() override { analysis_.checkEngine(); }
    void queryGpus() override { analysis_.queryGpus(); }
    void allowGpu() override { analysis_.allowGpu(); }
    [[nodiscard]] std::vector<ModelOffer> modelOffers() const override { return downloads_.offers(); }
    void downloadModel(const std::string& id) override { downloads_.start(id); }
    void cancelDownload() override { downloads_.cancel(); }
    void refreshLearning() override;
    void clearLearning() override;
    void resetPreferences() override;
    void setProjectLearningExcluded(bool excluded) override;
    void exportDataset(const std::string& directory) override;

    [[nodiscard]] int editorPort() const { return editors_.port(); }
    [[nodiscard]] CodeMonitor& monitor() { return monitor_; }
    /// Attende la fine del lavoro in corso (per i test).
    void drain();
private:
    void onChanged(ChangeEvent e);
    void onEditorAnalyze(const std::string& path);
    void configureEditors(const Settings& s);
    // I metodi seguenti girano sul Database Worker.
    void publish(const std::string& path);
    void publishAll();
    void recordFeedback(learning::FeedbackKind k, const Suggestion& s, const std::string& finalCode);
    void sendLearning();
    /// Esegue f sul Database Worker con il suggerimento indicato, se è ancora attivo.
    void withSuggestion(std::int64_t id, std::function<void(const Suggestion&)> f);

    AppCore core_;
    SuggestionBoard board_;                       ///< solo Database Worker
    learning::PreferenceModel preferences_;       ///< solo Database Worker
    std::mutex fileMutex_;
    std::string currentFile_, editorKey_;
    int currentLine_ = 0;                         ///< riga del cursore nel file corrente; protetta da fileMutex_
    AnalysisService analysis_;
    CompletionService completion_;
    integration::EditorServer editors_;
    CodeMonitor monitor_;
    PatchService patches_;
    DownloadService downloads_;
};
} // namespace hc::app
