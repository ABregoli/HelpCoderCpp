#pragma once
/// @file completion.h
/// Completamento del codice nel punto del cursore: funzioni pure che decidono dove fermare e come ripulire il testo del modello.
#include <string>
#include <string_view>

namespace hc::ai {
/// Codice intorno al cursore, con le righe separate da '\n'.
class CompletionPoint {
public:
    CompletionPoint(std::string before, std::string after);
    /// Testo da dare al modello. Senza il rientro della riga corrente quando è vuota: quello lo riscrive il modello.
    [[nodiscard]] const std::string& before() const noexcept { return before_; }
    [[nodiscard]] const std::string& after() const noexcept { return after_; }
    /// true quando altro testo del modello verrebbe comunque scartato.
    [[nodiscard]] bool enough(std::string_view generated) const;
    /// Testo da inserire al cursore, senza ciò che è già scritto dopo; vuoto se non resta nulla di utile.
    [[nodiscard]] std::string finish(std::string_view generated) const;
private:
    struct Open { int round = 0, square = 0, curly = 0; };
    /// Lunghezza della parte utilizzabile di generated.
    [[nodiscard]] std::size_t usable(std::string_view generated) const;
    std::string before_, after_;
    bool blankLine_ = false;   ///< prima del cursore la riga è vuota
    std::string rest_;         ///< testo già scritto sulla riga dopo il cursore, senza spazi intorno
    Open open_;                ///< parentesi che il completamento può chiudere
};
} // namespace hc::ai
