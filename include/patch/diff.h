#pragma once
/// @file diff.h
/// Differenze riga per riga (algoritmo di Myers) e applicazione selettiva dei blocchi.
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>
namespace hc::patch {

enum class LineOp { Equal, Removed, Added };
struct DiffLine {
    LineOp op = LineOp::Equal;
    int oldLine = 0;   ///< base 1; 0 se la riga non esiste nel vecchio testo
    int newLine = 0;
    std::string text;  ///< terminatore originale compreso
    int hunk = -1;     ///< blocco di appartenenza, -1 per le righe uguali
};
/// Riga della vista affiancata: indici in Diff::lines, -1 se il lato è vuoto.
struct SideRow { int left = -1, right = -1; bool modified = false; };

struct Diff {
    std::vector<DiffLine> lines;
    int hunkCount = 0;
    /// Affianca le righe rimosse e aggiunte dello stesso blocco: quelle appaiate sono "modificate".
    [[nodiscard]] std::vector<SideRow> sideBySide() const;
    /// Testo ottenuto applicando solo i blocchi scelti.
    [[nodiscard]] std::string apply(const std::vector<std::size_t>& hunks) const;
};
Diff diffLines(std::string_view before, std::string_view after);
/// Diff in formato unified con tre righe di contesto.
std::string unifiedDiff(const Diff& d, const std::string& path);
} // namespace hc::patch
