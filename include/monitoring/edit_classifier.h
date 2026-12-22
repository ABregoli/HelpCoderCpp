#pragma once
#include <string_view>
#include "core/types.h"
namespace hc {
/// Che cosa è cambiato fra due versioni di un file.
struct EditInfo {
    int firstLine = 1, lastLine = 1;   ///< righe della nuova versione
    Trigger trigger = Trigger::Typing; ///< Typing, StatementCompleted, FunctionClosed o DeclarationClosed
    bool changed = false;
};
/// Confronta i testi e riconosce la chiusura di istruzioni, funzioni e dichiarazioni
/// ignorando commenti, stringhe e caratteri letterali.
EditInfo classifyEdit(std::string_view before, std::string_view after);
} // namespace hc
