#include "app/review_plan.h"

#include <algorithm>

#include "utils/string_util.h"

namespace hc::app {
namespace {
int lineCount(const std::string& t) { return std::max(1, static_cast<int>(std::count(t.begin(), t.end(), '\n')) + (t.empty() || t.back() == '\n' ? 0 : 1)); }
std::size_t tokens(const std::string& t, int a, int b) { return util::estimateTokens(util::linesOf(t, a, b)); }
} // namespace

std::vector<LineRange> splitFile(const analyzer::ParsedFile& f, std::size_t maxTokens) {
    const auto& text = f.snapshot->text;
    const int total = lineCount(text);
    std::vector<bool> inside(static_cast<std::size_t>(total) + 2, false);  // la riga successiva appartiene allo stesso blocco
    const auto mark = [&](int a, int b) { for (int l = std::max(1, a); l < b && l <= total; ++l) inside[static_cast<std::size_t>(l)] = true; };
    for (const auto& fn : f.functions) mark(fn.line, fn.endLine);
    for (const auto& c : f.classes) if (tokens(text, c.line, c.endLine) <= maxTokens) mark(c.line, c.endLine);
    std::vector<std::size_t> cost(static_cast<std::size_t>(total) + 2, 0);
    { int l = 1; for (const auto& line : util::splitLines(text)) cost[static_cast<std::size_t>(l++)] = line.size() / 3 + 1; }
    std::vector<LineRange> out;
    int first = 1, lastCut = 0;
    std::size_t used = 0;
    for (int l = 1; l <= total; ++l) {
        used += cost[static_cast<std::size_t>(l)];
        if (used > maxTokens && l > first) {
            const int cut = lastCut >= first ? lastCut : l - 1;
            out.push_back({first, cut});
            first = cut + 1;
            used = 0;
            for (int k = first; k <= l; ++k) used += cost[static_cast<std::size_t>(k)];
        }
        if (!inside[static_cast<std::size_t>(l)]) lastCut = l;
    }
    if (first <= total) out.push_back({first, total});
    std::erase_if(out, [&](const LineRange& r) { return util::trim(util::linesOf(text, r.first, r.last)).empty(); });
    return out;
}

ReviewPlan planReview(const analyzer::ParsedFile& f, const ChangeEvent& e, AnalysisDepth depth, std::size_t maxTokens) {
    using ai::AiTask;
    ReviewPlan p;
    const auto& text = f.snapshot->text;
    if (util::trim(text).empty()) return p;
    switch (e.trigger) {
        case Trigger::Typing:
        case Trigger::FileOpened: return p;  // bastano le regole locali
        case Trigger::Manual:
            p.task = depth == AnalysisDepth::Immediate ? AiTask::BugReview : AiTask::DeepReview;
            p.priority = Priority::Critical;
            p.ranges = splitFile(f, maxTokens);
            return p;
        case Trigger::StatementCompleted: p.task = AiTask::QuickReview; break;
        case Trigger::Pause: p.task = depth == AnalysisDepth::Immediate ? AiTask::QuickReview : AiTask::BugReview; break;
        case Trigger::FunctionClosed: p.task = AiTask::BugReview; break;
        case Trigger::DeclarationClosed:
            p.task = depth == AnalysisDepth::Deep ? AiTask::DeepReview : AiTask::BugReview;
            if (depth == AnalysisDepth::Deep) p.priority = Priority::Architectural;
            break;
    }
    if (depth == AnalysisDepth::Deep && p.task == AiTask::BugReview) { p.task = AiTask::DeepReview; p.priority = Priority::Deep; }
    const int total = lineCount(text);
    int first = std::clamp(e.firstLine, 1, total), last = std::clamp(e.lastLine, first, total);
    // Una modifica molto estesa si riduce alla zona del cursore.
    if (tokens(text, first, last) > maxTokens) { first = std::clamp(e.cursorLine > 0 ? e.cursorLine : first, 1, total); last = first; }
    LineRange r{first, last};
    const auto grow = [&](int a, int b) { const LineRange n{std::min(r.first, a), std::max(r.last, b)}; if (tokens(text, n.first, n.last) <= maxTokens) r = n; };
    const auto* a = f.functionAt(first);
    const auto* b = f.functionAt(last);
    if (a) grow(a->line, a->endLine);
    if (b && b != a) grow(b->line, b->endLine);
    if (!a && !b) if (const auto* c = f.classAt(first)) grow(c->line, c->endLine);
    // Funzione troppo lunga o codice sciolto: finestra attorno alla modifica.
    for (int step = 30; step > 0 && r.first == first && r.last == last; step /= 2) grow(std::max(1, first - step), std::min(total, last + step));
    if (util::trim(util::linesOf(text, r.first, r.last)).size() < 12) return p;
    p.ranges.push_back(r);
    return p;
}
} // namespace hc::app
