#pragma once
/// @file app_core.h
/// Servizi condivisi dai componenti dell'applicazione: configurazione, progetto aperto, database e stato.
#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

#include "core/app_interfaces.h"
#include "core/worker_queue.h"
#include "database/store.h"
#include "learning/learning.h"
#include "monitoring/project_filter.h"

namespace hc::app {
/// Cartelle usate dal programma, tutte fuori dal progetto analizzato.
struct AppPaths { std::filesystem::path data, defaults; };

struct Project {
    std::int64_t id = 0;
    std::string root, name;
    ProjectFilter filter;
};
using ProjectPtr = std::shared_ptr<const Project>;

class AppCore {
public:
    AppCore(AppPaths paths, IAppEvents& events);
    AppCore(const AppCore&) = delete;
    AppCore& operator=(const AppCore&) = delete;

    [[nodiscard]] Settings settings() const { std::lock_guard l(mutex_); return settings_; }
    void setSettings(const Settings& s);           ///< salva anche su disco
    [[nodiscard]] ProjectPtr project() const { std::lock_guard l(mutex_); return project_; }
    void setProject(ProjectPtr p) { std::lock_guard l(mutex_); project_ = std::move(p); }
    [[nodiscard]] bool isCurrent(const ProjectPtr& p) const { return p && project() == p; }
    /// false se l'apprendimento è spento o il progetto è escluso.
    [[nodiscard]] bool learningActive() const;

    /// Modifica lo stato mostrato e lo comunica alla UI.
    void status(const std::function<void(AppStatus&)>& change);
    /// Accoda il ricalcolo di statistiche e cronologia.
    void refreshOverview();

    const AppPaths paths;
    IAppEvents& events;
    WorkerQueue database{"database"};   ///< unico thread che usa i campi seguenti
    db::Connection connection;
    db::ProjectStore store{connection};
    learning::LearningStore learned{connection};
private:
    mutable std::mutex mutex_;
    std::mutex statusMutex_;
    SettingsStore files_;
    Settings settings_;
    ProjectPtr project_;
    AppStatus status_;
};
} // namespace hc::app
