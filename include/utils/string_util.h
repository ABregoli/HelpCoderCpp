#pragma once
#include <string>
#include <string_view>
#include <vector>
namespace hc::util {
std::string_view trim(std::string_view s) noexcept;
std::string toLower(std::string_view s);
/// Riduce ogni sequenza di spazi a uno solo ed elimina quelli ai bordi.
std::string collapseWhitespace(std::string_view s);
/// Righe senza terminatore ('\n' o "\r\n"). Un '\n' finale non genera una riga vuota in più.
std::vector<std::string> splitLines(std::string_view text);
std::vector<std::string> split(std::string_view s, char sep);
std::string join(const std::vector<std::string>& parts, std::string_view sep);
std::string replaceAll(std::string s, std::string_view from, std::string_view to);
/// Glob su percorsi con '/': '*' non attraversa le directory, '**' sì, '?' un carattere.
bool globMatch(std::string_view pattern, std::string_view path);
/// Divide un identificatore in parole minuscole (camelCase, snake_case).
std::vector<std::string> identifierWords(std::string_view id);
/// Identificatori C++ presenti in un testo, in ordine e con ripetizioni.
std::vector<std::string_view> identifiers(std::string_view code);
/// Similarità 0..1 (coefficiente di Dice sulle coppie di token).
double similarity(std::string_view a, std::string_view b);
/// Tronca senza spezzare un carattere UTF-8, aggiungendo "…".
std::string ellipsize(std::string_view s, std::size_t maxBytes);
/// Sostituisce le sequenze UTF-8 non valide con U+FFFD.
std::string sanitizeUtf8(std::string_view s);
/// Numero di riga (base 1) del byte indicato.
int lineOfOffset(std::string_view text, std::size_t offset) noexcept;
/// Offset del primo byte della riga (base 1); text.size() se oltre la fine.
std::size_t offsetOfLine(std::string_view text, int line) noexcept;
/// Righe [first,last] (base 1, estremi inclusi) con i terminatori originali.
std::string_view linesOf(std::string_view text, int first, int last) noexcept;
/// Stima prudente dei token di un testo di codice.
inline std::size_t estimateTokens(std::string_view s) noexcept { return s.size() / 3 + 1; }
} // namespace hc::util
