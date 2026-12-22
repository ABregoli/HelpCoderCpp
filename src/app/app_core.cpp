#include "app/app_core.h"

#include <algorithm>

#include "utils/file_util.h"
#include "utils/logging.h"

namespace hc::app {
namespace {
std::filesystem::path databaseFile(const AppPaths& p) { std::filesystem::create_directories(p.data); return p.data / "helpcoder.db"; }
}
AppCore::AppCore(AppPaths p, IAppEvents& e) : paths(std::move(p)), events(e), connection(databaseFile(paths)), files_(paths.data) {
    db::migrate(connection);
    // Al primo avvio valgono i file di configurazione distribuiti con il programma.
    const bool first = !std::filesystem::exists(paths.data / "settings.json") && std::filesystem::exists(paths.defaults / "settings.json");
    settings_ = first ? SettingsStore(paths.defaults).load() : files_.load();
    for (const auto& w : files_.warnings()) { log::get()->warn("{}", w); events.onNotice(Severity::Warning, w); }
    if (first) files_.save(settings_);
    status_.engine = EngineState::Disabled;
}
void AppCore::setSettings(const Settings& s) {
    { std::lock_guard l(mutex_); settings_ = s; settings_.clamp(); }
    try { files_.save(settings()); }
    catch (const std::exception& e) { events.onNotice(Severity::Error, std::string("Impostazioni non salvate: ") + e.what()); }
}
bool AppCore::learningActive() const {
    std::lock_guard l(mutex_);
    return settings_.learningEnabled && project_ && std::find(settings_.learningExcludedProjects.begin(), settings_.learningExcludedProjects.end(), project_->root) == settings_.learningExcludedProjects.end();
}
void AppCore::status(const std::function<void(AppStatus&)>& change) {
    std::lock_guard l(statusMutex_);
    change(status_);
    events.onStatus(status_);
}
void AppCore::refreshOverview() {
    database.submit(Priority::Deep, "overview", [this](std::stop_token) {
        const auto p = project();
        if (!p) return;
        const auto s = store.stats(p->id);
        ProjectOverview o{s.files, s.symbols, s.analyses, s.open, s.accepted, s.rejected, s.applied, s.averageAiMs, {}, {}};
        for (const auto& a : store.recentAnalyses(p->id, 100)) o.history.push_back({a.startedAt, a.file, a.kind, a.trigger, a.model, a.outcome, a.durationMs, a.findings});
        for (const auto& c : store.acceptedChanges(p->id, 30)) o.changes.push_back({c.id, c.appliedAt, c.file, c.target, c.rolledBack, !c.rolledBack && !c.backupPath.empty()});
        events.onOverview(o);
        status([&](AppStatus& st) { st.averageAiMs = s.averageAiMs; });
    });
}
} // namespace hc::app
