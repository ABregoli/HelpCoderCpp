#include "integration/inline_text.h"

#include <map>
#include <tuple>

#include "integration/editor_server.h"
#include "patch/patch_engine.h"
#include "utils/string_util.h"

namespace hc::integration {
namespace {
constexpr std::size_t kLongest = 160;

InlineText inlineText(const Suggestion& s, bool english) {
    InlineText t{s.id, s.line, s.title, s.severity, false};
    if (!s.snapshot || !s.hasPatch()) return t;
    const auto next = patch::propose(s.snapshot->text, s);
    if (!next) return t;
    const auto e = minimalEdit(s.snapshot->text, *next);
    if (e.endLine - e.startLine != 1) return t;
    const auto code = std::string(util::trim(e.text));
    // Il testo mostrato è ciò che l'utente approva: deve contenere tutta la modifica.
    if (code.find('\n') != std::string::npos || code.size() > kLongest || (code.empty() && !e.text.empty())) return t;
    t.line = e.startLine + 1;
    t.text = "→ " + (!code.empty() ? code : english ? "delete this line" : "elimina questa riga");
    t.complete = true;
    return t;
}
} // namespace

std::vector<InlineText> inlineTexts(const std::vector<Suggestion>& v, const std::string& language) {
    std::map<int, InlineText> best;
    for (const auto& s : v) {
        auto t = inlineText(s, language == "en");
        const auto [it, added] = best.try_emplace(t.line, t);
        if (!added && std::tuple(t.severity, t.complete) > std::tuple(it->second.severity, it->second.complete)) it->second = std::move(t);
    }
    std::vector<InlineText> out;
    for (auto& [line, t] : best) out.push_back(std::move(t));
    return out;
}
} // namespace hc::integration
