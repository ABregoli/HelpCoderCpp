#pragma once
/// @file patch_service.h
/// Percorso di una modifica: anteprima, approvazione, applicazione, ripristino.
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "app/app_core.h"
#include "integration/editor_server.h"
#include "monitoring/code_monitor.h"
#include "patch/patch_engine.h"

namespace hc::app {
class PatchService {
public:
    /// Chiamata dopo una scrittura riuscita, sul Database Worker, con il testo completo del file.
    using Applied = std::function<void(const Suggestion&, const std::string& textAfter)>;
    PatchService(AppCore& core, CodeMonitor& monitor, integration::EditorServer& editors, Applied applied)
        : core_(core), monitor_(monitor), editors_(editors), applied_(std::move(applied)) {}

    /// Prepara il confronto fra il testo attuale e quello proposto.
    void preview(const Suggestion& s);
    void approve(std::int64_t id, const std::vector<std::size_t>& hunks);
    /// Applica una modifica che l'utente ha visto per intero e accettato nell'editor.
    void applyAccepted(const Suggestion& s);
    void discard(std::int64_t id);
    void applyApproved();
    void rollback(std::int64_t change);
    void reset();
    void shutdown() { queue_.shutdown(); }
    void drain() { queue_.drain(); }
private:
    struct Item { Suggestion suggestion; std::string original, proposed; };
    struct Approved { Suggestion suggestion; patch::ApprovedPatch patch; };
    [[nodiscard]] int count() const { std::lock_guard l(mutex_); return static_cast<int>(approved_.size()); }
    [[nodiscard]] patch::PatchEngine engine(const Project& p) const;
    /// Sostituisce il testo del buffer aperto nell'editor. Attende la risposta.
    std::pair<bool, std::string> editInEditor(const std::string& path, const std::string& from, const std::string& to);
    bool applyOne(const ProjectPtr& p, const Approved& a, std::string& message);

    AppCore& core_;
    CodeMonitor& monitor_;
    integration::EditorServer& editors_;
    Applied applied_;
    mutable std::mutex mutex_;
    std::map<std::int64_t, Item> previews_;
    std::map<std::int64_t, Approved> approved_;
    WorkerQueue queue_{"patch"};   ///< le scritture avvengono una alla volta
};
} // namespace hc::app
