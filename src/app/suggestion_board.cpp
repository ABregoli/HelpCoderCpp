#include "app/suggestion_board.h"

#include <algorithm>
#include <cstdlib>

#include "utils/string_util.h"

namespace hc::app {
using learning::FeedbackKind;
namespace {
constexpr std::int64_t kSeenSeconds = 4, kPatchWatchSeconds = 1800;
std::vector<Origin> originsOf(Source s) {
    switch (s) {
        case Source::Rules: return {Origin::StaticRule, Origin::Predictive};
        case Source::Clang: return {Origin::Clang};
        case Source::Ai: break;
    }
    return {Origin::Ai};
}
bool contains(const std::vector<Suggestion>& v, std::int64_t id) { return std::any_of(v.begin(), v.end(), [id](const auto& s) { return s.id == id; }); }
bool sameText(const std::string& a, const std::string& b) { return util::collapseWhitespace(a) == util::collapseWhitespace(b); }
bool defect(Category c) { return c == Category::Bug || c == Category::Memory || c == Category::Security || c == Category::Concurrency || c == Category::Syntax; }
bool duplicates(const Suggestion& a, const Suggestion& b) {
    // Fonti diverse danno categorie diverse allo stesso difetto (delete errato: "memoria" o "bug").
    if (a.line == b.line && defect(a.category) && defect(b.category)) return true;
    // I modelli piccoli ripetono i problemi già noti, a volte una riga più in là.
    if (b.origin == Origin::Ai && std::abs(a.line - b.line) <= 2 && util::similarity(a.title, b.description) > 0.6) return true;
    return a.line <= b.endLine && b.line <= a.endLine && (a.category == b.category || util::similarity(a.title, b.title) > 0.6);
}
} // namespace

bool SuggestionBoard::relocate(Suggestion& s, const SnapshotPtr& to) {
    if (s.snapshot && s.snapshot->hash == to->hash) { s.snapshot = to; return true; }
    if (s.affectedCode.empty()) return false;
    // La copia più vicina alla posizione prevista; l'inizio deve coincidere con l'inizio di una riga.
    int best = 0;
    for (auto p = to->text.find(s.affectedCode); p != std::string::npos; p = to->text.find(s.affectedCode, p + 1)) {
        if (p != 0 && to->text[p - 1] != '\n') continue;
        const int line = util::lineOfOffset(to->text, p);
        if (best == 0 || std::abs(line - s.line) < std::abs(best - s.line)) best = line;
    }
    if (best == 0) return false;
    s.endLine += best - s.line;
    s.line = best;
    s.snapshot = to;
    return true;
}
void SuggestionBoard::update(Update u) {
    const auto path = u.snapshot->path;
    auto& f = files_[path];
    if (u.source == Source::Rules && u.trigger == Trigger::Typing) applyTyping(f, u);
    else if (u.source == Source::Rules) applyRules(f, u);
    else applySlow(f, u);
}
void SuggestionBoard::applyTyping(File& f, Update& u) {
    auto& shown = f.by[Source::Rules];
    // La riga che si sta scrivendo è incompleta: nuovi problemi si segnalano quando l'utente si ferma.
    std::erase_if(u.found, [&](const Suggestion& s) {
        return u.range.overlaps(s.line, s.endLine) && std::none_of(shown.begin(), shown.end(), [&](const auto& o) { return o.fingerprint() == s.fingerprint(); });
    });
    shown = store_.syncSuggestions(project_, u.snapshot->path, originsOf(Source::Rules), std::move(u.found));
    for (const auto source : {Source::Clang, Source::Ai}) {
        f.by[source] = f.base[source];
        std::erase_if(f.by[source], [&](Suggestion& s) { return !relocate(s, u.snapshot); });
    }
    f.snapshot = u.snapshot;
}
void SuggestionBoard::applyRules(File& f, Update& u) {
    const auto& old = f.base[Source::Rules];
    auto found = store_.syncSuggestions(project_, u.snapshot->path, originsOf(Source::Rules), std::move(u.found));
    const auto before = f.settled;
    const bool changed = before && before->hash != u.snapshot->hash;
    if (changed) {
        for (const auto& o : old) {
            if (o.origin != Origin::StaticRule || contains(found, o.id) || o.affectedCode.empty()) continue;
            const auto after = learning::regionAfter(before->text, u.snapshot->text, o.line, o.endLine);
            if (sameText(after, o.affectedCode)) continue;
            auto kind = learning::classifyManualEdit(o.affectedCode, after, o.alternativeCode, true);
            // Un problema sparito subito era solo codice in via di scrittura.
            if (kind && *kind != FeedbackKind::Adopted && nowSeconds() - o.detectedAt < kSeenSeconds) kind = FeedbackKind::Completion;
            if (kind) feedback_(*kind, o, after);
        }
        observeApplied(f, u.snapshot);
    }
    if (changed) {
        for (const auto source : {Source::Clang, Source::Ai}) {
            std::vector<Suggestion> kept;
            for (auto& s : f.base[source]) {
                auto moved = s;
                if (relocate(moved, u.snapshot)) { kept.push_back(std::move(moved)); continue; }
                store_.setStatus(s.id, SuggestionStatus::Obsolete);
                if (source != Source::Ai || s.affectedCode.empty()) continue;
                const auto after = learning::regionAfter(before->text, u.snapshot->text, s.line, s.endLine);
                if (learning::classifyManualEdit(s.affectedCode, after, s.alternativeCode, false) == FeedbackKind::Adopted) feedback_(FeedbackKind::Adopted, s, after);
                else f.touched.push_back({s, after});
            }
            f.base[source] = std::move(kept);
        }
        if (f.touched.size() > 50) f.touched.erase(f.touched.begin(), f.touched.end() - 50);
    }
    f.base[Source::Rules] = std::move(found);
    f.settled = f.snapshot = u.snapshot;
    f.by = f.base;
}
void SuggestionBoard::applySlow(File& f, Update& u) {
    if (!f.snapshot) f.settled = f.snapshot = u.snapshot;
    if (!f.settled) f.settled = f.snapshot;
    std::erase_if(u.found, [&](Suggestion& s) { return !relocate(s, f.snapshot); });
    auto& current = f.by[u.source];
    if (u.source == Source::Ai) {
        std::vector<Touched> waiting;
        for (auto& t : f.touched) {
            if (!u.range.overlaps(t.suggestion.line, t.suggestion.endLine)) { waiting.push_back(std::move(t)); continue; }
            const bool still = std::any_of(u.found.begin(), u.found.end(), [&](const auto& s) { return s.category == t.suggestion.category && s.functionName == t.suggestion.functionName; });
            // Il modello non è deterministico: senza conferma del problema la modifica conta solo se tocca davvero quel codice.
            if (const auto k = learning::classifyManualEdit(t.suggestion.affectedCode, t.after, t.suggestion.alternativeCode, !still); k && !still) feedback_(*k, t.suggestion, t.after);
        }
        f.touched = std::move(waiting);
        for (const auto& s : current) if (!u.range.overlaps(s.line, s.endLine)) u.found.push_back(s);
    }
    current = store_.syncSuggestions(project_, u.snapshot->path, originsOf(u.source), std::move(u.found));
    f.base[u.source] = current;
    std::erase_if(f.base[u.source], [&](Suggestion& s) { return !relocate(s, f.settled); });
}
void SuggestionBoard::observeApplied(File& f, const SnapshotPtr& now) {
    std::erase_if(f.applied, [&](const Applied& a) {
        if (nowSeconds() - a.when > kPatchWatchSeconds) return true;
        if (now->text == a.text) return false;
        const int lines = std::max<int>(1, static_cast<int>(util::splitLines(a.suggestion.alternativeCode).size()));
        const auto after = learning::regionAfter(a.text, now->text, a.suggestion.line, a.suggestion.line + lines - 1);
        if (sameText(after, a.suggestion.alternativeCode)) return false;
        feedback_(util::similarity(after, a.suggestion.alternativeCode) > 0.3 ? FeedbackKind::PatchEdited : FeedbackKind::Intentional, a.suggestion, after);
        return true;
    });
}
void SuggestionBoard::watchApplied(const Suggestion& s, const std::string& text) { files_[s.filePath].applied.push_back({s, text, nowSeconds()}); }

std::optional<Suggestion> SuggestionBoard::find(std::int64_t id) const {
    for (const auto& [p, f] : files_) for (const auto& [src, v] : f.by) for (const auto& s : v) if (s.id == id) return s;
    return std::nullopt;
}
std::string SuggestionBoard::remove(std::int64_t id) {
    std::string path;
    for (auto& [p, f] : files_) for (auto* lists : {&f.by, &f.base}) for (auto& [src, v] : *lists) if (std::erase_if(v, [id](const auto& s) { return s.id == id; }) > 0) path = p;
    return path;
}
void SuggestionBoard::markAccepted(std::int64_t id) {
    for (auto& [p, f] : files_) for (auto* lists : {&f.by, &f.base}) for (auto& [src, v] : *lists) for (auto& s : v) if (s.id == id) s.status = SuggestionStatus::Accepted;
}
std::vector<Suggestion> SuggestionBoard::visible(const std::string& path, const Settings& set, const learning::PreferenceModel* prefs) const {
    std::vector<Suggestion> out;
    const auto it = files_.find(path);
    if (it == files_.end()) return out;
    for (const auto source : {Source::Rules, Source::Clang, Source::Ai}) {
        const auto v = it->second.by.find(source);
        if (v == it->second.by.end()) continue;
        // clang-tidy segnala spesso lo stesso errore con due controlli: per lui il confronto comprende i suoi stessi risultati.
        const auto better = out.size();
        for (const auto& s : v->second) {
            if (!set.categoryEnabled(s.category) || (set.verbosity == 0 && s.severity == Severity::Info)) continue;
            if (std::any_of(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(source == Source::Clang ? out.size() : better), [&](const auto& o) { return duplicates(o, s); })) continue;
            out.push_back(s);
        }
    }
    if (prefs) prefs->apply(out);
    std::stable_sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.severity != b.severity ? a.severity > b.severity : a.confidence > b.confidence; });
    return out;
}
std::vector<std::string> SuggestionBoard::files() const { std::vector<std::string> v; for (const auto& [p, f] : files_) v.push_back(p); return v; }
} // namespace hc::app
