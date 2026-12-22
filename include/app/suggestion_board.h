#pragma once
/// @file suggestion_board.h
/// Suggerimenti attivi di ogni file: unisce le fonti, li segue mentre il codice cambia e riconosce i riscontri.
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "app/review_plan.h"
#include "database/store.h"
#include "learning/learning.h"

namespace hc::app {
enum class Source { Rules, Clang, Ai };

/// Va usata solo dal Database Worker.
class SuggestionBoard {
public:
    struct Update {
        Source source = Source::Rules;
        SnapshotPtr snapshot;
        std::vector<Suggestion> found;
        Trigger trigger = Trigger::Pause;
        LineRange range{1, 1 << 30};  ///< parte esaminata (AI) o modificata (Rules durante la digitazione)
    };
    using FeedbackSink = std::function<void(learning::FeedbackKind, const Suggestion&, const std::string& finalCode)>;

    SuggestionBoard(db::ProjectStore& store, FeedbackSink feedback) : store_(store), feedback_(std::move(feedback)) {}
    void open(std::int64_t project) { project_ = project; files_.clear(); }
    /// Registra un risultato. Le fonti lente possono riferirsi a una versione precedente: vengono riportate su quella attuale.
    void update(Update u);
    void removeFile(const std::string& path) { files_.erase(path); }
    [[nodiscard]] std::optional<Suggestion> find(std::int64_t id) const;
    /// Toglie il suggerimento dall'elenco; restituisce il suo file.
    std::string remove(std::int64_t id);
    void markAccepted(std::int64_t id);
    /// Una patch è stata applicata: le modifiche successive alla stessa zona diventano riscontri.
    void watchApplied(const Suggestion& s, const std::string& textAfter);
    /// Da mostrare, senza doppioni fra le fonti e secondo impostazioni e preferenze.
    [[nodiscard]] std::vector<Suggestion> visible(const std::string& path, const Settings& settings, const learning::PreferenceModel* preferences) const;
    [[nodiscard]] std::vector<std::string> files() const;
private:
    struct Touched { Suggestion suggestion; std::string after; };
    struct Applied { Suggestion suggestion; std::string text; std::int64_t when = 0; };
    using Lists = std::map<Source, std::vector<Suggestion>>;
    struct File {
        SnapshotPtr snapshot;           ///< testo a cui si riferisce by
        Lists by;                       ///< suggerimenti mostrati
        SnapshotPtr settled;            ///< testo dell'ultima analisi completa: la digitazione non lo cambia
        Lists base;                     ///< suggerimenti di quel momento, da cui si ricavano i riscontri
        std::vector<Touched> touched;   ///< suggerimenti AI il cui codice è cambiato, in attesa di nuova verifica
        std::vector<Applied> applied;
    };
    void applyRules(File& f, Update& u);
    void applyTyping(File& f, Update& u);
    void applySlow(File& f, Update& u);
    void observeApplied(File& f, const SnapshotPtr& now);
    static bool relocate(Suggestion& s, const SnapshotPtr& to);

    db::ProjectStore& store_;
    FeedbackSink feedback_;
    std::int64_t project_ = 0;
    std::map<std::string, File> files_;
};
} // namespace hc::app
