#include "monitoring/edit_classifier.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

#include "utils/string_util.h"

namespace hc {
namespace {
/// Sostituisce con spazi commenti, stringhe e caratteri, conservando le posizioni.
std::string maskNonCode(std::string_view s) {
    std::string out(s);
    const auto blank = [&](std::size_t a, std::size_t b) { for (; a < b && a < out.size(); ++a) if (out[a] != '\n') out[a] = ' '; };
    for (std::size_t i = 0; i < s.size();) {
        if (s.substr(i, 2) == "//") { const auto e = std::min(s.find('\n', i), s.size()); blank(i, e); i = e; }
        else if (s.substr(i, 2) == "/*") { auto e = s.find("*/", i + 2); e = e == std::string_view::npos ? s.size() : e + 2; blank(i, e); i = e; }
        else if (s.substr(i, 2) == "R\"" && (i == 0 || !(std::isalnum(static_cast<unsigned char>(s[i - 1])) || s[i - 1] == '_'))) {
            const auto p = s.find('(', i);
            if (p == std::string_view::npos) { ++i; continue; }
            const std::string close = ")" + std::string(s.substr(i + 2, p - i - 2)) + "\"";
            auto e = s.find(close, p);
            e = e == std::string_view::npos ? s.size() : e + close.size();
            blank(i, e); i = e;
        } else if (s[i] == '"' || (s[i] == '\'' && !(i > 0 && std::isalnum(static_cast<unsigned char>(s[i - 1]))))) {  // 1'000 non è un letterale
            std::size_t e = i + 1;
            while (e < s.size() && s[e] != s[i] && s[e] != '\n') e += s[e] == '\\' ? 2 : 1;
            e = std::min(e + 1, s.size());
            blank(i, e); i = e;
        } else ++i;
    }
    return out;
}
/// Tipo di blocco chiuso dalla graffa in posizione pos.
Trigger closedBlock(const std::string& code, std::size_t pos) {
    int depth = 0;
    std::size_t open = std::string::npos;
    for (std::size_t i = pos + 1; i-- > 0;) {
        if (code[i] == '}') ++depth;
        else if (code[i] == '{' && --depth == 0) { open = i; break; }
    }
    if (open == std::string::npos) return Trigger::Typing;
    // Intestazione: dal precedente ';', '{' o '}' fino alla graffa aperta, fuori dalle parentesi.
    int paren = 0;
    std::size_t b = open;
    while (b > 0) {
        const char c = code[b - 1];
        if (c == ')') ++paren;
        else if (c == '(') --paren;
        else if (paren == 0 && (c == ';' || c == '{' || c == '}')) break;
        --b;
    }
    const auto head = util::trim(std::string_view(code).substr(b, open - b));
    const auto words = util::identifiers(head);
    const auto has = [&](std::string_view w) { return std::find(words.begin(), words.end(), w) != words.end(); };
    if (has("class") || has("struct") || has("enum") || has("union") || has("namespace")) return head.find('(') == std::string_view::npos ? Trigger::DeclarationClosed : Trigger::FunctionClosed;
    if (words.empty() || head.find('(') == std::string_view::npos) return Trigger::StatementCompleted;
    for (const auto* k : {"if", "for", "while", "switch", "catch", "else", "do", "try"}) if (words.front() == k) return Trigger::StatementCompleted;
    return Trigger::FunctionClosed;
}
} // namespace

EditInfo classifyEdit(std::string_view a, std::string_view b) {
    EditInfo r;
    if (a == b) return r;
    r.changed = true;
    const auto shared = std::min(a.size(), b.size());
    std::size_t pre = 0, suf = 0;
    while (pre < shared && a[pre] == b[pre]) ++pre;
    while (suf < shared - pre && a[a.size() - 1 - suf] == b[b.size() - 1 - suf]) ++suf;
    const auto end = b.size() - suf;
    r.firstLine = util::lineOfOffset(b, pre);
    r.lastLine = std::max(r.firstLine, util::lineOfOffset(b, end > pre ? end - 1 : end));
    if (end == pre) return r;  // solo cancellazione
    const auto code = maskNonCode(b);
    auto last = end;
    while (last > pre && std::isspace(static_cast<unsigned char>(code[last - 1]))) --last;
    if (last == pre) return r;
    // Gli editor inseriscono "}" insieme a "{": un blocco vuoto non è una funzione conclusa.
    std::size_t p = last - 1;
    if (code[p] == ';') {
        auto q = p;
        while (q > 0 && std::isspace(static_cast<unsigned char>(code[q - 1]))) --q;
        if (q == 0 || code[q - 1] != '}') { r.trigger = Trigger::StatementCompleted; return r; }
        const auto t = closedBlock(code, q - 1);
        r.trigger = t == Trigger::Typing ? Trigger::StatementCompleted : t;
        return r;
    }
    if (code[p] == '}') {
        auto q = p;
        while (q > 0 && std::isspace(static_cast<unsigned char>(code[q - 1]))) --q;
        r.trigger = q > 0 && code[q - 1] == '{' ? Trigger::Typing : closedBlock(code, p);
    }
    return r;
}
} // namespace hc
