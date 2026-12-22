#include "app/patch_service.h"

#include <future>

#include "utils/file_util.h"
#include "utils/hash.h"
#include "utils/logging.h"

namespace hc::app {
patch::PatchEngine PatchService::engine(const Project& p) const { return {util::toPath(p.root), core_.paths.data / "backup" / std::to_string(p.id)}; }

void PatchService::reset() { std::lock_guard l(mutex_); previews_.clear(); approved_.clear(); }
void PatchService::discard(std::int64_t id) { std::lock_guard l(mutex_); previews_.erase(id); approved_.erase(id); }

void PatchService::preview(const Suggestion& s) {
    queue_.submit(Priority::Critical, "preview", [this, s](std::stop_token) {
        const auto now = monitor_.current(s.filePath);
        if (!now) { core_.events.onNotice(Severity::Error, "File non leggibile: " + s.filePath); return; }
        const auto next = patch::propose(now->text, s);
        if (!next) {
            core_.events.onNotice(Severity::Warning, s.hasPatch() ? "Il codice è cambiato dopo l'analisi: la modifica non è più applicabile. Analizza di nuovo il file."
                                                                  : "Per questo suggerimento non c'è una modifica pronta: usa \"Chiedi approfondimento\".");
            return;
        }
        { std::lock_guard l(mutex_); previews_[s.id] = {s, now->text, *next}; }
        core_.events.onPatchReady({s.id, s.title, s.filePath, s.sideEffects, now->text, *next, count()});
    });
}
void PatchService::approve(std::int64_t id, const std::vector<std::size_t>& hunks) {
    PatchOutcome o;
    {
        std::lock_guard l(mutex_);
        const auto it = previews_.find(id);
        if (it != previews_.end() && !hunks.empty()) {
            auto result = patch::diffLines(it->second.original, it->second.proposed).apply(hunks);
            if (result != it->second.original) {
                approved_[id] = {it->second.suggestion, {id, it->second.suggestion.filePath, it->second.original, std::move(result)}};
                previews_.erase(it);
                o.ok = true;
            }
        }
        o.approvedCount = static_cast<int>(approved_.size());
    }
    o.message = o.ok ? "Modifica approvata. Verrà scritta solo con \"Applica tutte le modifiche approvate\"." : "Nessuna riga selezionata: modifica non approvata.";
    core_.events.onPatchOutcome(o);
}
std::pair<bool, std::string> PatchService::editInEditor(const std::string& path, const std::string& from, const std::string& to) {
    // La risposta arriva sempre: conferma, rifiuto, scollegamento o tempo scaduto.
    auto p = std::make_shared<std::promise<std::pair<bool, std::string>>>();
    auto f = p->get_future();
    editors_.applyEdit(path, from, to, [p](bool ok, const std::string& e) { p->set_value({ok, e}); });
    return f.get();
}
bool PatchService::applyOne(const ProjectPtr& project, const Approved& a, std::string& message) {
    const auto& path = a.patch.path;
    patch::ApplyResult r;
    std::string after, target = "disk";
    if (editors_.owns(path)) {
        // Il testo che conta è quello nell'editor, anche se non salvato: lo modifica l'editor, con il suo Annulla.
        target = "editor";
        const auto now = monitor_.current(path);
        const auto next = now ? patch::rebase(a.patch, now->text) : std::nullopt;
        if (!next) { message = "Conflitto: il codice nell'editor è cambiato dopo l'approvazione."; return false; }
        r.beforeHash = now->hash;
        r.afterHash = util::sha256(*next);
        try {
            const auto backup = core_.paths.data / "backup" / std::to_string(project->id) / (std::to_string(nowSeconds()) + "-" + now->hash.substr(0, 12)) / util::toPath(path).filename();
            util::writeFileAtomic(backup, now->text);
            r.backupPath = util::fromPath(backup);
        } catch (const std::exception& e) { message = std::string("Copia di sicurezza non riuscita: ") + e.what(); return false; }
        const auto [ok, error] = editInEditor(path, now->text, *next);
        if (!ok) { message = "L'editor ha rifiutato la modifica: " + error; return false; }
        after = *next;
    } else {
        r = engine(*project).apply(a.patch);
        if (!r.ok) { message = r.message; return false; }
        after = util::readFile(util::toPath(path)).value_or(std::string{});
    }
    core_.database.submit(Priority::Critical, {}, [this, project, a, r, after, target, path](std::stop_token) {
        core_.store.setStatus(a.suggestion.id, SuggestionStatus::Applied);
        core_.store.recordAccepted(project->id, {0, a.suggestion.id, path, r.beforeHash, r.afterHash, r.backupPath, target, nowSeconds(), false});
        applied_(a.suggestion, after);
        core_.refreshOverview();
    });
    log::get()->info("modifica applicata ({}): {}", target, path);
    if (target == "disk") monitor_.request(path, Trigger::Pause);
    return true;
}
void PatchService::applyApproved() {
    queue_.submit(Priority::Critical, {}, [this](std::stop_token) {
        const auto project = core_.project();
        std::map<std::int64_t, Approved> todo;
        { std::lock_guard l(mutex_); todo.swap(approved_); }
        if (!project || todo.empty()) { core_.events.onPatchOutcome({false, "Non ci sono modifiche approvate.", 0}); return; }
        int done = 0;
        std::string problems;
        for (const auto& [id, a] : todo) {
            std::string message;
            if (applyOne(project, a, message)) ++done;
            else problems += "\n" + a.suggestion.title + ": " + message;
        }
        const auto text = done == 1 ? std::string("1 modifica applicata.") : std::to_string(done) + " modifiche applicate.";
        core_.events.onPatchOutcome({problems.empty(), text + problems, count()});
    });
}
void PatchService::applyAccepted(const Suggestion& s) {
    queue_.submit(Priority::Critical, {}, [this, s](std::stop_token) {
        const auto project = core_.project();
        const auto now = monitor_.current(s.filePath);
        const auto next = now ? patch::propose(now->text, s) : std::nullopt;
        std::string message = "Il codice è cambiato dopo l'analisi: la modifica non è più applicabile.";
        const bool ok = project && next && applyOne(project, {s, {s.id, s.filePath, now->text, *next}}, message);
        if (ok) discard(s.id);
        core_.events.onPatchOutcome({ok, ok ? "Modifica accettata dall'editor: " + s.title : s.title + ": " + message, count()});
    });
}
void PatchService::rollback(std::int64_t change) {
    queue_.submit(Priority::Critical, {}, [this, change](std::stop_token) {
        const auto project = core_.project();
        if (!project) return;
        const auto found = core_.database.call([&]() -> std::optional<db::AcceptedChange> {
            for (auto& c : core_.store.acceptedChanges(project->id, 1000)) if (c.id == change && !c.rolledBack) return c;
            return std::nullopt;
        });
        if (!found) { core_.events.onPatchOutcome({false, "Modifica non trovata o già annullata.", count()}); return; }
        patch::ApplyResult r;
        if (editors_.owns(found->file)) {
            const auto now = monitor_.current(found->file);
            const auto saved = util::readFile(util::toPath(found->backupPath));
            if (!now || now->hash != found->afterHash) r.message = "Il file è stato modificato dopo la patch: ripristino annullato per non perdere il tuo lavoro. Copia originale in " + found->backupPath;
            else if (!saved) r.message = "La copia di sicurezza non esiste più.";
            else { const auto [ok, error] = editInEditor(found->file, now->text, *saved); r.ok = ok; r.message = ok ? "Modifica annullata nell'editor." : "L'editor ha rifiutato il ripristino: " + error; }
        } else {
            r = engine(*project).rollback(found->file, found->backupPath, found->afterHash);
            if (r.ok) monitor_.request(found->file, Trigger::Pause);
        }
        if (r.ok) core_.database.submit(Priority::Critical, {}, [this, project, c = *found](std::stop_token) {
            core_.store.markRolledBack(c.id);
            if (const auto s = core_.store.suggestion(c.suggestionId)) {
                core_.store.setStatus(s->id, SuggestionStatus::Rejected);
                if (core_.learningActive()) core_.learned.record({project->id, learning::FeedbackKind::RolledBack, *s, {}, s->functionName});
            }
            core_.refreshOverview();
        });
        core_.events.onPatchOutcome({r.ok, r.message, count()});
    });
}
} // namespace hc::app
