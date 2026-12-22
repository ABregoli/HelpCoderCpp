#pragma once
/// @file patch_engine.h
/// Applicazione controllata delle modifiche, con verifica, copia di sicurezza e ripristino.
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "core/types.h"
#include "patch/diff.h"

namespace hc::patch {

/// Inserisce il codice alternativo di un suggerimento nel testo indicato.
/// Se il file è cambiato, il codice interessato deve comparire identico una volta sola (o nella posizione originale).
/// nullopt se non è più applicabile.
std::optional<std::string> propose(const std::string& text, const Suggestion& s);

/// Modifica approvata: i blocchi scelti sono già applicati in result.
struct ApprovedPatch {
    std::int64_t suggestionId = 0;
    std::string path;
    std::string base;     ///< testo su cui è stata approvata
    std::string result;   ///< testo atteso
};
/// Porta la modifica sul testo attuale. Se questo coincide con base restituisce result, altrimenti
/// ogni blocco deve ritrovare le proprie righe e il contesto in un solo punto. nullopt in caso di conflitto.
std::optional<std::string> rebase(const ApprovedPatch& p, const std::string& current);

struct ApplyResult {
    bool ok = false;
    std::string message;
    std::string beforeHash, afterHash, backupPath;
};
/// Scrive sui file del progetto. Nessun metodo modifica file fuori dalla radice.
class PatchEngine {
public:
    PatchEngine(std::filesystem::path projectRoot, std::filesystem::path backupDir);
    /// Rilegge il file, verifica, salva la copia, scrive e controlla il risultato.
    [[nodiscard]] ApplyResult apply(const ApprovedPatch& p) const;
    /// Ripristina la copia solo se il file è ancora quello prodotto dalla modifica.
    [[nodiscard]] ApplyResult rollback(const std::string& path, const std::string& backupPath, const std::string& afterHash) const;
private:
    std::filesystem::path root_, backups_;
};
} // namespace hc::patch
