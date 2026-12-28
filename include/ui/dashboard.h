#pragma once
/// @file dashboard.h
/// Finestra principale nelle tre modalità completa, compatta e minimizzata.
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <FL/Fl_Double_Window.H>

#include "core/app_interfaces.h"
#include "ui/dispatcher.h"
#include "utils/system_metrics.h"

class Fl_Input;
class Fl_Menu_Button;
class Fl_Multiline_Input;
class Fl_Text_Buffer;
class Fl_Text_Display;

namespace hc::ui {
class BottomPanel;
class CodeView;
class DiffWindow;
class FlatButton;
class HeaderPanel;
class LearningWindow;
class MiniWindow;
class Panel;
class SettingsWindow;
class SuggestionList;
class Tray;

/// Riceve gli eventi dell'applicazione da qualunque thread e aggiorna le finestre sul Main Thread.
class Dashboard final : public IAppEvents {
public:
    explicit Dashboard(std::filesystem::path resources);
    ~Dashboard() override;

    /// Crea le finestre. Le azioni devono restare valide fino alla distruzione della Dashboard.
    void attach(IAppActions& actions);
    void show();
    /// Ciclo degli eventi: termina quando l'utente chiude il programma.
    void run();
    void quit();
    void setMode(DashboardMode m);
    void dockTo(DockSide side);
    [[nodiscard]] DashboardMode mode() const { return window_.mode; }
    [[nodiscard]] Fl_Window& mainWindow();
    /// Suggerimenti mostrati, di tutti i file.
    [[nodiscard]] std::vector<Suggestion> visibleSuggestions() const;
    void showCode(const Suggestion& s);
    void openSettings();
    void openLearning();
    /// Invia una domanda dalla scheda Domande; ignorata se vuota o se è in arrivo una risposta.
    void sendQuestion(const std::string& question);
    void stopQuestion();
    void newConversation();
    /// Testo della conversazione mostrata.
    [[nodiscard]] std::string conversation() const;
    [[nodiscard]] Dispatcher& dispatcher() { return dispatcher_; }

    void onStatus(const AppStatus&) override;
    void onSuggestions(const std::string& file, const std::vector<Suggestion>&) override;
    void onOverview(const ProjectOverview&) override;
    void onPatchReady(const PatchPreview&) override;
    void onPatchOutcome(const PatchOutcome&) override;
    void onExplanation(std::int64_t id, const std::string& chunk, bool done) override;
    void onAnswer(std::int64_t request, const std::string& chunk, bool done, bool failed) override;
    void onLearning(const LearningView&) override;
    void onModels(const std::vector<std::string>&, const std::string& error) override;
    void onGpus(const std::vector<std::string>& names) override;
    void onDownload(const DownloadStatus&) override;
    void onNotice(Severity, const std::string&) override;
    void onProjectOpened(const std::string& root) override;

private:
    class MainWindow;
    enum class Center { Code, Explanation, Chat };
    void build();
    void layout();
    void applyWindowSettings(const WindowSettings& w);
    void saveWindow();
    void settingsSaved(const Settings& s);
    void refreshSuggestions();
    void chooseProject();
    void toggleRealtime();
    void startExplanation(const Suggestion& s, const std::string& question);
    void showCenter(Center view);
    void appendChat(const std::string& text);
    void finishTurn(bool keep);
    void notice(Severity s, const std::string& text);
    static void tick(void* self);

    std::filesystem::path resources_;
    Dispatcher dispatcher_;
    IAppActions* actions_ = nullptr;
    WindowSettings window_;
    AppStatus status_;
    util::SystemMetrics metrics_;
    std::map<std::string, std::vector<Suggestion>> suggestions_;
    Suggestion selected_;
    std::int64_t explaining_ = 0;
    std::string notice_;
    Severity noticeLevel_ = Severity::Info;
    int noticeTicks_ = 0;
    bool quit_ = false;

    std::unique_ptr<Fl_Text_Buffer> explanation_;
    std::unique_ptr<MainWindow> main_;
    std::unique_ptr<MiniWindow> mini_;
    std::unique_ptr<DiffWindow> diff_;
    std::unique_ptr<SettingsWindow> settings_;
    std::unique_ptr<LearningWindow> learning_;
    std::unique_ptr<Tray> tray_;
    // Widget di proprietà di main_.
    HeaderPanel* header_ = nullptr;
    Panel *toolbar_ = nullptr, *center_ = nullptr, *side_ = nullptr, *noticeBar_ = nullptr;
    SuggestionList* list_ = nullptr;
    BottomPanel* bottom_ = nullptr;
    CodeView* code_ = nullptr;
    Fl_Text_Display* answer_ = nullptr;
    Fl_Input* question_ = nullptr;
    FlatButton *ask_ = nullptr, *tabCode_ = nullptr, *tabAnswer_ = nullptr;
    std::vector<FlatButton*> tools_;
    FlatButton *full_ = nullptr, *compact_ = nullptr, *miniButton_ = nullptr, *top_ = nullptr, *realtime_ = nullptr;
    Center view_ = Center::Code;
    std::unique_ptr<Fl_Text_Buffer> chatText_;
    Fl_Text_Display* chat_ = nullptr;
    Fl_Multiline_Input* prompt_ = nullptr;
    FlatButton *send_ = nullptr, *reset_ = nullptr, *tabChat_ = nullptr;
    std::vector<ChatTurn> turns_;                       ///< conversazione conclusa
    ChatTurn pending_;                                  ///< scambio in corso
    std::int64_t asking_ = 0, requests_ = 0;            ///< asking_ 0: nessuna risposta attesa
};
} // namespace hc::ui
