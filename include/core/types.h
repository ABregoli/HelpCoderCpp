#pragma once
/// @file types.h
/// Tipi di dominio condivisi da tutti i moduli. Nessuna dipendenza esterna.
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hc {

enum class Severity { Info, Improvement, Warning, Error, Critical };
enum class Category {
    Syntax, Bug, Memory, Concurrency, Architecture, Redundancy,
    Optimization, Convention, Performance, Security, Consistency
};
inline constexpr int kCategoryCount = 11;
/// Chi ha prodotto il suggerimento.
enum class Origin { StaticRule, Predictive, Clang, Ai };
enum class SuggestionStatus { New, Accepted, Rejected, Applied, Snoozed, Obsolete };
/// Evento che ha provocato l'analisi.
enum class Trigger { Typing, Pause, StatementCompleted, FunctionClosed, DeclarationClosed, FileOpened, Manual };
enum class AnalysisDepth { Immediate, Standard, Deep };

/// Contenuto immutabile di un file in un istante preciso (da disco o dal buffer dell'editor).
struct CodeSnapshot {
    std::string path;          ///< percorso assoluto UTF-8 con separatori '/'
    std::string text;
    std::string hash;          ///< SHA-256 di text
    bool fromEditor = false;   ///< true se il testo arriva da un buffer, anche non salvato
    std::int64_t version = 0;  ///< versione del documento comunicata dall'editor
};
using SnapshotPtr = std::shared_ptr<const CodeSnapshot>;

/// Crea uno snapshot calcolandone l'hash.
SnapshotPtr makeSnapshot(std::string path, std::string text, bool fromEditor = false, std::int64_t version = 0);

/// Un suggerimento completo di tutti i campi richiesti dalle specifiche.
struct Suggestion {
    std::int64_t id = 0;
    std::string ruleId;
    std::string title;
    Category category = Category::Bug;
    Severity severity = Severity::Info;
    Origin origin = Origin::StaticRule;
    std::string description;
    std::string reason;
    std::string affectedCode;     ///< testo identico a quello presente nello snapshot
    std::string solution;
    std::string alternativeCode;  ///< vuoto se non esiste una patch meccanica
    std::string sideEffects;
    std::string filePath;
    std::string functionName;
    int line = 1;                 ///< prima riga interessata, base 1
    int endLine = 1;
    std::int64_t detectedAt = 0;  ///< secondi Unix
    SuggestionStatus status = SuggestionStatus::New;
    double confidence = 1.0;
    SnapshotPtr snapshot;         ///< versione analizzata; non viene salvata nel database

    [[nodiscard]] bool hasPatch() const { return !affectedCode.empty() && !alternativeCode.empty(); }
    /// Identità stabile fra analisi successive: regola, file, funzione e codice (non la riga).
    [[nodiscard]] std::string fingerprint() const;
};

/// Modifica rilevata dal Code Monitor.
struct ChangeEvent {
    SnapshotPtr snapshot;
    SnapshotPtr previous;   ///< può essere nullo
    Trigger trigger = Trigger::Pause;
    int firstLine = 1;
    int lastLine = 1;
    int cursorLine = 0;     ///< 0 se sconosciuta
};

std::string_view toString(Severity) noexcept;
std::string_view toString(Category) noexcept;
std::string_view toString(Origin) noexcept;
std::string_view toString(SuggestionStatus) noexcept;
std::string_view toString(Trigger) noexcept;
std::string_view toString(AnalysisDepth) noexcept;
std::optional<Severity> severityFromString(std::string_view) noexcept;
std::optional<Category> categoryFromString(std::string_view) noexcept;
std::optional<SuggestionStatus> statusFromString(std::string_view) noexcept;
std::optional<Origin> originFromString(std::string_view) noexcept;
std::optional<AnalysisDepth> depthFromString(std::string_view) noexcept;
/// Etichetta italiana mostrata nella UI.
std::string_view label(Severity) noexcept;
std::string_view label(Category) noexcept;
std::string_view label(SuggestionStatus) noexcept;

std::int64_t nowSeconds() noexcept;

} // namespace hc
