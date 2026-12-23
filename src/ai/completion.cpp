#include "ai/completion.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <functional>
#include <vector>

#include "utils/string_util.h"

namespace hc::ai {
namespace {
constexpr int kMostLines = 12;

/// Chiama f(posizione, carattere) per ogni parentesi fuori da stringhe, caratteri e commenti; f restituisce false per fermarsi.
void eachBracket(std::string_view s, const std::function<bool(std::size_t, char)>& f) {
    for (std::size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        if (c == '/' && i + 1 < s.size() && s[i + 1] == '/') { i = s.find('\n', i); if (i == s.npos) return; }
        else if (c == '/' && i + 1 < s.size() && s[i + 1] == '*') { i = s.find("*/", i + 2); if (i == s.npos) return; ++i; }
        else if (c == '"' || (c == '\'' && (i == 0 || !std::isalnum(static_cast<unsigned char>(s[i - 1]))))) {  // non i separatori di 1'000
            for (++i; i < s.size() && s[i] != c && s[i] != '\n'; ++i) if (s[i] == '\\') ++i;
        } else if (std::string_view("()[]{}").find(c) != std::string_view::npos && !f(i, c)) return;
    }
}
/// Parentesi senza corrispondenza: tonde, quadre e graffe.
struct Unmatched { std::array<int, 3> open{}, closed{}; };
Unmatched unmatched(std::string_view s) {
    Unmatched u;
    eachBracket(s, [&](std::size_t, char c) {
        const auto i = std::string_view("([{)]}").find(c);
        const auto kind = i % 3;
        if (i < 3) ++u.open[kind];
        else if (u.open[kind] > 0) --u.open[kind];
        else ++u.closed[kind];
        return true;
    });
    return u;
}
std::string normalized(std::string s) { std::erase(s, '\r'); return s; }
std::string_view trimRight(std::string_view s) { while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1); return s; }
bool blank(std::string_view s) { return util::trim(s).empty(); }
std::vector<std::string_view> split(std::string_view s) {
    std::vector<std::string_view> v;
    for (;;) { const auto n = s.find('\n'); v.push_back(s.substr(0, n)); if (n == s.npos) return v; s.remove_prefix(n + 1); }
}
} // namespace

CompletionPoint::CompletionPoint(std::string before, std::string after) : before_(normalized(std::move(before))), after_(normalized(std::move(after))) {
    // Si può chiudere solo ciò che è aperto prima del cursore e non è già chiuso dopo.
    const auto opened = unmatched(before_).open, closed = unmatched(after_).closed;
    const auto left = [&](std::size_t i) { return std::max(0, opened[i] - closed[i]); };
    open_ = {left(0), left(1), left(2)};

    rest_ = util::trim(std::string_view(after_).substr(0, after_.find('\n')));
    const auto line = before_.rfind('\n') + 1;  // npos + 1 = 0
    blankLine_ = blank(std::string_view(before_).substr(line));
    if (blankLine_) before_.resize(line);
}

std::size_t CompletionPoint::usable(std::string_view s) const {
    std::size_t end = s.size();
    const auto begin = std::min(s.find_first_not_of(" \t\n"), s.size());
    // Altro testo dopo il cursore: si completa solo questa riga.
    if (!rest_.empty()) end = std::min(end, s.find('\n'));
    int lines = 0;
    for (auto n = s.find('\n', begin); n < end; n = s.find('\n', n + 1)) {
        const auto next = s.find_first_not_of(" \t", n + 1);
        if (++lines == kMostLines || (next != s.npos && s[next] == '\n')) end = n;
    }
    auto open = open_;
    eachBracket(s.substr(0, end), [&](std::size_t i, char c) {
        int& n = c == '(' || c == ')' ? open.round : c == '[' || c == ']' ? open.square : open.curly;
        if (c == '(' || c == '[' || c == '{') ++n;
        else if (--n < 0) { end = i; return false; }
        return true;
    });
    return end;
}
bool CompletionPoint::enough(std::string_view s) const { return usable(s) < s.size(); }

std::string CompletionPoint::finish(std::string_view generated) const {
    const auto clean = normalized(std::string(generated));
    std::string_view s = clean;
    s = trimRight(s.substr(0, usable(s)));
    if (blankLine_) s.remove_prefix(std::min(s.find_first_not_of(" \t\n"), s.size()));
    if (!rest_.empty()) {
        if (s.ends_with(rest_)) s = trimRight(s.substr(0, s.size() - rest_.size()));
        return blank(s) ? std::string{} : std::string(s);
    }
    // Il modello a volte riscrive le righe che seguono.
    std::string_view following = after_;
    while (!following.empty() && blank(following.substr(0, following.find('\n')))) { const auto n = following.find('\n'); following = n == following.npos ? "" : following.substr(n + 1); }
    const auto lines = split(s), next = split(trimRight(following));
    for (auto n = std::min(lines.size(), next.size()); n > 0; --n) {
        bool same = true;
        for (std::size_t i = 0; i < n && same; ++i) same = util::trim(lines[lines.size() - n + i]) == util::trim(next[i]);
        if (!same) continue;
        s = trimRight(s.substr(0, static_cast<std::size_t>(lines[lines.size() - n].data() - s.data())));
        break;
    }
    return blank(s) ? std::string{} : std::string(s);
}
} // namespace hc::ai
