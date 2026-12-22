#include <algorithm>
#include <array>
#include <cmath>

#include "learning/learning.h"
#include "patch/diff.h"
#include "utils/string_util.h"

namespace hc::learning {
std::string_view toString(FeedbackKind k) noexcept {
    static constexpr std::array<std::string_view, 9> names{"accepted", "rejected", "applied", "adopted", "corrected", "patch_edited", "intentional", "completion", "rolled_back"};
    return names[static_cast<std::size_t>(k)];
}
double weightOf(FeedbackKind k) noexcept {
    switch (k) {
        case FeedbackKind::Applied: return 1.5;
        case FeedbackKind::Accepted:
        case FeedbackKind::Adopted: return 1;
        case FeedbackKind::Corrected:
        case FeedbackKind::PatchEdited: return 0.5;
        case FeedbackKind::Rejected:
        case FeedbackKind::RolledBack: return -1;
        case FeedbackKind::Intentional:
        case FeedbackKind::Completion: break;
    }
    return 0;
}

std::string regionAfter(const std::string& oldText, const std::string& newText, int first, int last) {
    const auto d = patch::diffLines(oldText, newText);
    std::string out;
    int old = 1;
    for (const auto& l : d.lines) {
        if (l.op == patch::LineOp::Added) { if (old > first && old <= last + 1) out += l.text; else if (old == first && l.hunk >= 0) {
            // Aggiunta prima della prima riga: conta solo se fa parte di una sostituzione.
            const bool replaces = std::any_of(d.lines.begin(), d.lines.end(), [&](const auto& x) { return x.hunk == l.hunk && x.op == patch::LineOp::Removed; });
            if (replaces) out += l.text;
        } continue; }
        if (l.op == patch::LineOp::Equal && old >= first && old <= last) out += l.text;
        ++old;
    }
    return out;
}

std::optional<FeedbackKind> classifyManualEdit(const std::string& before, const std::string& after, const std::string& proposed, bool gone) {
    const auto b = util::collapseWhitespace(before), a = util::collapseWhitespace(after), p = util::collapseWhitespace(proposed);
    if (a == b) return gone ? std::optional(FeedbackKind::Completion) : std::nullopt;  // risolto scrivendo altrove
    if (!p.empty() && !a.empty() && util::similarity(a, p) >= 0.9 && util::similarity(a, p) > util::similarity(b, p)) return FeedbackKind::Adopted;
    if (a.empty()) return FeedbackKind::Intentional;  // codice eliminato
    // Solo aggiunte: tutte le parole di prima compaiono ancora, nello stesso ordine.
    const auto wb = util::split(b, ' '), wa = util::split(a, ' ');
    std::size_t i = 0;
    for (const auto& w : wa) if (i < wb.size() && (w == wb[i] || (i + 1 == wb.size() && w.starts_with(wb[i])))) ++i;
    if (i == wb.size()) return gone && a.size() < b.size() * 3 / 2 && !b.ends_with(';') ? FeedbackKind::Completion : gone && b.ends_with(';') ? FeedbackKind::Corrected : FeedbackKind::Completion;
    return gone ? FeedbackKind::Corrected : FeedbackKind::Intentional;
}

void PreferenceModel::add(const std::string& rule, Category c, double w, double age) {
    const double decayed = std::abs(w) * std::pow(0.5, std::max(0.0, age) / 90.0);  // dimezza ogni 90 giorni
    for (auto* t : {&rules_[rule], &categories_[std::string(hc::toString(c))]}) (w >= 0 ? t->positive : t->negative) += decayed;
}
double PreferenceModel::score(const std::string& rule, Category c) const {
    const auto of = [](const std::map<std::string, Tally>& m, const std::string& k, double prior, double strength) {
        const auto it = m.find(k);
        const auto t = it == m.end() ? Tally{} : it->second;
        return (t.positive + prior * strength) / (t.positive + t.negative + strength);
    };
    // La categoria fa da ipotesi iniziale, la regola specifica pesa di più.
    return of(rules_, rule, of(categories_, std::string(hc::toString(c)), 0.5, 6), 2);
}
bool PreferenceModel::suppresses(const Suggestion& s) const {
    if (s.severity >= Severity::Error) return false;
    // Le regole AI raccolgono problemi diversi: un rifiuto non basta a escluderle tutte.
    if (s.origin == Origin::Ai) return false;
    const auto it = rules_.find(s.ruleId);
    return it != rules_.end() && it->second.negative >= 2.5 && score(s.ruleId, s.category) < 0.25;
}
void PreferenceModel::apply(std::vector<Suggestion>& v) const {
    std::erase_if(v, [this](const Suggestion& s) { return suppresses(s); });
    for (auto& s : v) s.confidence = std::clamp(s.confidence * (0.6 + 0.8 * score(s.ruleId, s.category)), 0.0, 1.0);
}
} // namespace hc::learning
