#pragma once
/// @file inline_text.h
/// Suggerimenti mostrati nell'editor come testo semitrasparente a fine riga.
#include <cstdint>
#include <string>
#include <vector>

#include "core/types.h"

namespace hc::integration {
struct InlineText {
    std::int64_t id = 0;
    int line = 1;             ///< base 1
    std::string text;
    Severity severity = Severity::Info;
    /// true se text mostra per intero la modifica, che riguarda una sola riga: solo in questo caso si può accettare
    /// dall'editor. Le altre passano dal confronto nella dashboard.
    bool complete = false;
};
/// Al più un testo per riga: vince il suggerimento più grave, poi quello con una modifica completa.
std::vector<InlineText> inlineTexts(const std::vector<Suggestion>& v, const std::string& language);
} // namespace hc::integration
