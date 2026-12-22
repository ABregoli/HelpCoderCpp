#include "utils/string_util.h"

#include <algorithm>
#include <cctype>
#include <map>

namespace hc::util {
namespace {
bool space(char c) noexcept { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f'; }
bool idStart(char c) noexcept { return std::isalpha(static_cast<unsigned char>(c)) || c == '_'; }
bool idChar(char c) noexcept { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }
} // namespace

std::string_view trim(std::string_view s) noexcept {
    while (!s.empty() && space(s.front())) s.remove_prefix(1);
    while (!s.empty() && space(s.back())) s.remove_suffix(1);
    return s;
}

std::string toLower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string collapseWhitespace(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (const char c : trim(s)) {
        if (!space(c)) out += c;
        else if (!out.empty() && out.back() != ' ') out += ' ';
    }
    return out;
}

std::vector<std::string> splitLines(std::string_view text) {
    std::vector<std::string> out;
    std::size_t pos = 0;
    while (pos < text.size()) {
        auto nl = text.find('\n', pos);
        const auto next = nl == std::string_view::npos ? text.size() : nl + 1;
        if (nl == std::string_view::npos) nl = text.size();
        auto line = text.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        out.emplace_back(line);
        pos = next;
    }
    return out;
}

std::vector<std::string> split(std::string_view s, char sep) {
    std::vector<std::string> out;
    while (!s.empty()) {
        const auto p = s.find(sep);
        const auto part = trim(s.substr(0, p));
        if (!part.empty()) out.emplace_back(part);
        if (p == std::string_view::npos) break;
        s.remove_prefix(p + 1);
    }
    return out;
}

std::string join(const std::vector<std::string>& parts, std::string_view sep) {
    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i) out += sep;
        out += parts[i];
    }
    return out;
}

std::string replaceAll(std::string s, std::string_view from, std::string_view to) {
    if (from.empty()) return s;
    for (std::size_t p = 0; (p = s.find(from, p)) != std::string::npos; p += to.size()) s.replace(p, from.size(), to);
    return s;
}

bool globMatch(std::string_view pat, std::string_view path) {
    if (pat.empty()) return path.empty();
    if (pat.starts_with("**")) {
        auto rest = pat.substr(2);
        if (rest.starts_with("/")) {
            if (globMatch(rest.substr(1), path)) return true;  // "**/" può valere zero directory
        }
        for (std::size_t i = 0; i <= path.size(); ++i)
            if (globMatch(rest, path.substr(i))) return true;
        return false;
    }
    if (pat[0] == '*') {
        for (std::size_t i = 0;; ++i) {
            if (globMatch(pat.substr(1), path.substr(i))) return true;
            if (i >= path.size() || path[i] == '/') return false;
        }
    }
    if (path.empty()) return false;
    if (pat[0] == '?' ? path[0] != '/' : pat[0] == path[0]) return globMatch(pat.substr(1), path.substr(1));
    return false;
}

std::vector<std::string> identifierWords(std::string_view id) {
    std::vector<std::string> out;
    std::string cur;
    const auto flush = [&] { if (!cur.empty()) { out.push_back(toLower(cur)); cur.clear(); } };
    for (std::size_t i = 0; i < id.size(); ++i) {
        const auto c = static_cast<unsigned char>(id[i]);
        if (!std::isalnum(c)) { flush(); continue; }
        if (std::isupper(c) && !cur.empty()) {
            const bool prevLower = !std::isupper(static_cast<unsigned char>(id[i - 1]));
            const bool nextLower = i + 1 < id.size() && std::islower(static_cast<unsigned char>(id[i + 1]));
            if (prevLower || nextLower) flush();
        }
        cur += static_cast<char>(c);
    }
    flush();
    return out;
}

std::vector<std::string_view> identifiers(std::string_view code) {
    std::vector<std::string_view> out;
    for (std::size_t i = 0; i < code.size();) {
        if (idStart(code[i])) {
            std::size_t j = i + 1;
            while (j < code.size() && idChar(code[j])) ++j;
            out.push_back(code.substr(i, j - i));
            i = j;
        } else if (std::isdigit(static_cast<unsigned char>(code[i]))) {
            while (i < code.size() && idChar(code[i])) ++i;
        } else ++i;
    }
    return out;
}

double similarity(std::string_view a, std::string_view b) {
    const auto tokens = [](std::string_view s) {
        std::vector<std::string> t{"^"};
        for (std::size_t i = 0; i < s.size();) {
            if (space(s[i])) { ++i; continue; }
            std::size_t j = i + 1;
            if (idChar(s[i])) while (j < s.size() && idChar(s[j])) ++j;
            t.emplace_back(s.substr(i, j - i));
            i = j;
        }
        t.emplace_back("$");
        return t;
    };
    const auto ta = tokens(a), tb = tokens(b);
    if (ta == tb) return 1.0;
    std::map<std::string, int> grams;
    for (std::size_t i = 0; i + 1 < ta.size(); ++i) ++grams[ta[i] + '\x1f' + ta[i + 1]];
    int common = 0;
    for (std::size_t i = 0; i + 1 < tb.size(); ++i)
        if (auto it = grams.find(tb[i] + '\x1f' + tb[i + 1]); it != grams.end() && it->second > 0) { --it->second; ++common; }
    return 2.0 * common / static_cast<double>(ta.size() + tb.size() - 2);
}

std::string ellipsize(std::string_view s, std::size_t maxBytes) {
    if (s.size() <= maxBytes) return std::string(s);
    std::size_t n = maxBytes;
    while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;
    return std::string(s.substr(0, n)) + "…";
}

std::string sanitizeUtf8(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size();) {
        const auto c = static_cast<unsigned char>(s[i]);
        std::size_t n = c < 0x80 ? 1 : (c >= 0xC2 && c < 0xE0) ? 2 : (c >= 0xE0 && c < 0xF0) ? 3 : (c >= 0xF0 && c < 0xF5) ? 4 : 0;
        bool ok = n && i + n <= s.size();
        for (std::size_t k = 1; ok && k < n; ++k) ok = (static_cast<unsigned char>(s[i + k]) & 0xC0) == 0x80;
        if (ok && n >= 3) {
            const auto d = static_cast<unsigned char>(s[i + 1]);
            if ((c == 0xE0 && d < 0xA0) || (c == 0xED && d > 0x9F) || (c == 0xF0 && d < 0x90) || (c == 0xF4 && d > 0x8F)) ok = false;
        }
        if (ok) { out.append(s.substr(i, n)); i += n; }
        else { out += "\xEF\xBF\xBD"; ++i; }
    }
    return out;
}

int lineOfOffset(std::string_view text, std::size_t offset) noexcept {
    return 1 + static_cast<int>(std::count(text.begin(), text.begin() + static_cast<std::ptrdiff_t>(std::min(offset, text.size())), '\n'));
}

std::size_t offsetOfLine(std::string_view text, int line) noexcept {
    std::size_t pos = 0;
    for (int l = 1; l < line; ++l) {
        const auto nl = text.find('\n', pos);
        if (nl == std::string_view::npos) return text.size();
        pos = nl + 1;
    }
    return pos;
}

std::string_view linesOf(std::string_view text, int first, int last) noexcept {
    if (last < first) return {};
    const auto b = offsetOfLine(text, std::max(1, first));
    const auto e = offsetOfLine(text, last + 1);
    return text.substr(b, e - b);
}
} // namespace hc::util
