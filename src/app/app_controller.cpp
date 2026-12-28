#include "app/app_controller.h"

#include <algorithm>
#include <filesystem>

#include "utils/file_util.h"
#include "utils/logging.h"
#include "utils/string_util.h"

namespace hc::app {
using learning::FeedbackKind;
namespace { 
constexpr std::int64_t kSnoozeSeconds = 3600;
ai::BackendFactory withStateDir(ai::BackendFactory f, const std::filesystem::path& dir) { f.setStateDir(dir); return f; }
}

AppController::AppController(AppPaths paths, IAppEvents& events, ai::BackendFactory factory)
    : core_(std::move(paths), events),
      board_(core_.store, [this](FeedbackKind k, const Suggestion& s, const std::string& f) { recordFeedback(k, s, f); }),
      analysis_(core_, withStateDir(std::move(factory), core_.paths.data), [this](const ProjectPtr&, SuggestionBoard::Update u) { const auto path = u.snapshot->path; board_.update(std::move(u)); publish(path); }),
      completion_(core_, analysis_, [this](const integration::CompletionQuery& q, const std::string& text) { editors_.completed(q, text); }),
      editors_({[this](const std::string& p, std::string t, std::int64_t v, int c) { monitor_.updateBuffer(p, std::move(t), v, c); },
                [this](const std::string& p) { monitor_.closeBuffer(p); },
                [this](const std::string& p, int line) { monitor_.setCursor(p, line); },
                [this](const std::string& p) { onEditorAnalyze(p); },
                [this](int n) { core_.status([n](AppStatus& s) { s.editors = n; }); },
                [this] { const auto p = core_.project(); return p ? p->root : std::string{}; },
                [this](std::int64_t id, integration::InlineAction a) {
                    if (a == integration::InlineAction::Dismiss) reject(id);
                    else if (a == integration::InlineAction::Review) requestPatch(id);
                    else withSuggestion(id, [this](const Suggestion& s) { patches_.applyAccepted(s); });
                },
                [this](integration::CompletionQuery q) { completion_.request(std::move(q)); }}),
      monitor_({[this](ChangeEvent e) { onChanged(std::move(e)); },
                [this](const std::string& p) {
                    analysis_.onRemoved(p);
                    core_.database.submit(Priority::Critical, {}, [this, p](std::stop_token) {
                        if (const auto project = core_.project()) core_.store.removeFile(project->id, p);
                        board_.removeFile(p);
                        core_.events.onSuggestions(p, {});
                        core_.refreshOverview();
                    });
                },
                [this](const std::string& p, int line) { { std::lock_guard l(fileMutex_); currentFile_ = p; currentLine_ = line; } core_.status([&](AppStatus& s) { s.currentFile = p; }); }}),
      patches_(core_, monitor_, editors_, [this](const Suggestion& s, const std::string& text) {
          recordFeedback(FeedbackKind::Applied, s, s.alternativeCode);
          board_.remove(s.id);
          board_.watchApplied(s, text);
          publish(s.filePath);
      }),
      downloads_(core_) {}

AppController::~AppController() {
    // Prima le fonti di eventi, poi chi li elabora; il database per ultimo.
    downloads_.shutdown();
    editors_.stop();
    monitor_.close();
    patches_.shutdown();
    completion_.shutdown();
    analysis_.shutdown();
    core_.database.shutdown();
}
void AppController::drain() { monitor_.sync(); patches_.drain(); analysis_.drain(); completion_.drain(); patches_.drain(); core_.database.drain(); }

void AppController::start(const std::string& project) {
    const auto s = core_.settings();
    analysis_.configure(s);
    core_.database.submit(Priority::Critical, {}, [this, s](std::stop_token) { preferences_ = core_.learned.preferences(); core_.store.saveModels(s.models); });
    configureEditors(s);
    const auto& root = project.empty() ? s.lastProject : project;
    if (!root.empty()) openProject(root);
}
void AppController::openProject(const std::string& root) {
    std::error_code ec;
    const auto dir = util::toPath(util::normalizePath(util::toPath(root)));
    if (root.empty() || !std::filesystem::is_directory(dir, ec)) { core_.events.onNotice(Severity::Error, "Cartella non trovata: " + root); return; }
    auto s = core_.settings();
    auto p = std::make_shared<Project>();
    p->root = util::fromPath(dir);
    p->name = util::fromPath(dir.filename());
    if (p->name.empty()) p->name = p->root;
    p->filter = ProjectFilter(dir, s.excludedDirs, s.excludedFiles);
    core_.setProject(nullptr);
    analysis_.open(nullptr);
    patches_.reset();
    { std::lock_guard l(fileMutex_); currentFile_.clear(); currentLine_ = 0; }
    if (s.lastProject != p->root) { s.lastProject = p->root; core_.setSettings(s); }
    core_.database.submit(Priority::ImmediateSyntax, "open", [this, p, s](std::stop_token) {
        p->id = core_.store.openProject(p->root, p->name);
        board_.open(p->id);
        core_.setProject(p);
        core_.events.onProjectOpened(p->root);
        core_.status([&](AppStatus& a) { a.projectName = p->name; a.projectRoot = p->root; a.currentFile.clear(); a.currentFunction.clear(); });
        monitor_.open(p->filter, s);
        analysis_.open(p);
        core_.refreshOverview();
        log::get()->info("progetto aperto: {}", p->root);
    });
}
void AppController::onChanged(ChangeEvent e) {
    {
        std::lock_guard l(fileMutex_);
        if (currentFile_ != e.snapshot->path) currentLine_ = 0;
        currentFile_ = e.snapshot->path;
        if (const int line = e.cursorLine > 0 ? e.cursorLine : e.firstLine; line > 0) currentLine_ = line;
    }
    analysis_.onChange(std::move(e));
}
void AppController::onEditorAnalyze(const std::string& path) {
    if (!monitor_.current(path)) { core_.events.onNotice(Severity::Warning, "Il file non appartiene al progetto aperto: " + path); return; }
    monitor_.request(path);
}
void AppController::analyzeNow(const std::string& file) {
    const auto p = core_.project();
    if (!p) { core_.events.onNotice(Severity::Info, "Apri prima un progetto."); return; }
    auto target = file;
    if (target.empty()) { std::lock_guard l(fileMutex_); target = currentFile_; }
    if (!target.empty()) { analysis_.checkEngine(); monitor_.request(util::normalizePath(util::toPath(target))); return; }
    // Nessun file corrente: il sorgente modificato più di recente. La ricerca può essere lunga, quindi fuori dal Main Thread.
    core_.database.submit(Priority::Local, "latest", [this, p](std::stop_token) {
        std::filesystem::path best;
        std::filesystem::file_time_type when{};
        p->filter.walk([&](const std::filesystem::directory_entry& d) {
            std::error_code ec;
            const auto t = d.last_write_time(ec);
            if (!ec && util::isCppFile(d.path()) && (best.empty() || t > when)) { best = d.path(); when = t; }
            return true;
        });
        if (best.empty()) core_.events.onNotice(Severity::Info, "Il progetto non contiene file C++.");
        else monitor_.request(util::normalizePath(best));
    });
}

void AppController::publish(const std::string& path) {
    const auto s = core_.settings();
    const auto v = board_.visible(path, s, core_.learningActive() && s.rememberPreferences ? &preferences_ : nullptr);
    core_.events.onSuggestions(path, v);
    editors_.publish(path, v, s.inlineSuggestions ? integration::inlineTexts(v, s.language) : std::vector<integration::InlineText>{});
}
void AppController::publishAll() { for (const auto& f : board_.files()) publish(f); }
void AppController::recordFeedback(FeedbackKind k, const Suggestion& s, const std::string& finalCode) {
    const auto p = core_.project();
    if (!p || !core_.learningActive()) return;
    std::string context = s.functionName;
    if (s.snapshot) context += (context.empty() ? "" : "\n") + std::string(util::linesOf(s.snapshot->text, std::max(1, s.line - 6), s.endLine + 6));
    core_.learned.record({p->id, k, s, finalCode, context});
    preferences_ = core_.learned.preferences();
    log::get()->debug("riscontro {}: {}", learning::toString(k), s.ruleId);
}
void AppController::withSuggestion(std::int64_t id, std::function<void(const Suggestion&)> f) {
    core_.database.submit(Priority::Critical, {}, [this, id, f = std::move(f)](std::stop_token) {
        if (const auto s = board_.find(id)) f(*s);
        else core_.events.onNotice(Severity::Info, "Il suggerimento non è più attuale: il codice è cambiato.");
    });
}
void AppController::accept(std::int64_t id) {
    withSuggestion(id, [this](const Suggestion& s) {
        if (s.status == SuggestionStatus::Accepted) return;
        core_.store.setStatus(s.id, SuggestionStatus::Accepted);
        board_.markAccepted(s.id);
        recordFeedback(FeedbackKind::Accepted, s, {});
        publish(s.filePath);
        core_.refreshOverview();
    });
}
void AppController::reject(std::int64_t id) {
    patches_.discard(id);
    withSuggestion(id, [this](const Suggestion& s) {
        core_.store.setStatus(s.id, SuggestionStatus::Rejected);
        board_.remove(s.id);
        recordFeedback(FeedbackKind::Rejected, s, {});
        publishAll();  // la preferenza può riguardare anche altri file
        core_.refreshOverview();
    });
}
void AppController::snooze(std::int64_t id) {
    withSuggestion(id, [this](const Suggestion& s) {
        core_.store.setStatus(s.id, SuggestionStatus::Snoozed, nowSeconds() + kSnoozeSeconds);
        board_.remove(s.id);
        publish(s.filePath);
    });
}
void AppController::explain(std::int64_t id, const std::string& q) { withSuggestion(id, [this, q](const Suggestion& s) { analysis_.explain(s, q); }); }
// Passano entrambe dal Database Worker, così un'interruzione non può precedere la domanda che deve fermare.
void AppController::ask(std::int64_t request, const std::string& question, const std::vector<ChatTurn>& history) {
    core_.database.submit(Priority::Critical, {}, [this, request, question, history](std::stop_token) {
        std::string path;
        int line = 0;
        { std::lock_guard l(fileMutex_); path = currentFile_; line = currentLine_; }
        analysis_.ask(request, question, history, path.empty() ? SnapshotPtr{} : monitor_.current(path), line);
    });
}
void AppController::stopAnswer() { core_.database.submit(Priority::Critical, {}, [this](std::stop_token) { analysis_.stopAnswer(); }); }
void AppController::requestPatch(std::int64_t id) { withSuggestion(id, [this](const Suggestion& s) { patches_.preview(s); }); }

void AppController::configureEditors(const Settings& s) {
    const bool on = s.networkEnabled && s.editorServerEnabled;
    const auto key = on ? std::to_string(s.editorPort) : std::string{};
    if (key == editorKey_ && editors_.running() == on) return;
    editors_.stop();
    editorKey_ = key;
    if (!on) return;
    const auto file = util::fromPath(core_.paths.data / "editor.json");
    try {
        const auto token = integration::prepareConnectionFile(file, s.editorPort);
        editors_.start(s.editorPort, token);
        if (editors_.port() != s.editorPort) integration::prepareConnectionFile(file, editors_.port());
    } catch (const std::exception& e) { core_.events.onNotice(Severity::Warning, std::string("Collegamento con gli editor non attivo: ") + e.what()); }
}
void AppController::updateSettings(const Settings& s) {
    const auto old = core_.settings();
    core_.setSettings(s);
    const auto now = core_.settings();
    log::setLevel(now.logLevel);
    monitor_.configure(now);
    configureEditors(now);
    if (!now.realtimeCode) completion_.cancel();
    if (now.models != old.models || now.aiEnabled != old.aiEnabled || now.networkEnabled != old.networkEnabled || now.clangTidyEnabled != old.clangTidyEnabled ||
        now.clangTidyPath != old.clangTidyPath) {
        analysis_.configure(now);
        core_.database.submit(Priority::Deep, {}, [this, m = now.models](std::stop_token) { core_.store.saveModels(m); });
    }
    if (now.excludedDirs != old.excludedDirs || now.excludedFiles != old.excludedFiles || now.pollIntervalMs != old.pollIntervalMs) {
        if (const auto p = core_.project()) openProject(p->root);
    } else if (now.depth != old.depth || now.predictive != old.predictive || now.language != old.language) {
        std::string f;
        { std::lock_guard l(fileMutex_); f = currentFile_; }
        if (!f.empty()) monitor_.request(f, Trigger::FileOpened);
    }
    core_.database.submit(Priority::Local, "publish", [this](std::stop_token) { publishAll(); });
}

void AppController::sendLearning() {
    auto v = core_.learned.view();
    const auto s = core_.settings();
    const auto p = core_.project();
    v.enabled = s.learningEnabled;
    v.projectExcluded = p && std::find(s.learningExcludedProjects.begin(), s.learningExcludedProjects.end(), p->root) != s.learningExcludedProjects.end();
    core_.events.onLearning(v);
}
void AppController::refreshLearning() { core_.database.submit(Priority::Local, "learning", [this](std::stop_token) { sendLearning(); }); }
void AppController::clearLearning() {
    core_.database.submit(Priority::Critical, {}, [this](std::stop_token) {
        core_.learned.clear(); preferences_ = {}; publishAll(); sendLearning();
        core_.events.onNotice(Severity::Info, "Memoria di apprendimento eliminata.");
    });
}
void AppController::resetPreferences() {
    core_.database.submit(Priority::Critical, {}, [this](std::stop_token) {
        core_.learned.resetPreferences(); preferences_ = core_.learned.preferences(); publishAll(); sendLearning();
        core_.events.onNotice(Severity::Info, "Preferenze azzerate. I riscontri raccolti restano disponibili per l'esportazione.");
    });
}
void AppController::setProjectLearningExcluded(bool excluded) {
    const auto p = core_.project();
    if (!p) return;
    auto s = core_.settings();
    std::erase(s.learningExcludedProjects, p->root);
    if (excluded) s.learningExcludedProjects.push_back(p->root);
    core_.setSettings(s);
    core_.database.submit(Priority::Local, {}, [this](std::stop_token) { publishAll(); sendLearning(); });
}
void AppController::exportDataset(const std::string& dir) {
    core_.database.submit(Priority::Deep, "export", [this, dir](std::stop_token) {
        try {
            const auto r = core_.learned.exportDataset(util::toPath(dir));
            core_.events.onNotice(Severity::Info, "Dataset esportato in " + dir + ": " + std::to_string(r.training) + " esempi di addestramento, " + std::to_string(r.validation) + " di convalida, " + std::to_string(r.preference) + " preferenze.");
        } catch (const std::exception& e) { core_.events.onNotice(Severity::Error, std::string("Esportazione non riuscita: ") + e.what()); }
    });
}
} // namespace hc::app
