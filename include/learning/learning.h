#pragma once
/// @file learning.h
/// Apprendimento locale: riscontri, preferenze dedotte ed esportazione per il fine-tuning.
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/app_interfaces.h"
#include "core/types.h"
#include "database/sqlite.h"

namespace hc::learning {

enum class FeedbackKind {
    Accepted, Rejected, Applied,
    Adopted,      ///< l'utente ha scritto a mano la soluzione proposta
    Corrected,    ///< ha risolto il problema a modo suo
    PatchEdited,  ///< ha ritoccato una patch appena applicata
    Intentional,  ///< modifica voluta, non legata al problema
    Completion,   ///< stava solo finendo di scrivere
    RolledBack
};
std::string_view toString(FeedbackKind) noexcept;

/// Distingue completamento, correzione e modifica intenzionale.
/// problemGone: la nuova analisi non segnala più il problema. nullopt se il codice interessato non è cambiato
/// e il problema resta. Completion e Intentional non sono mai riscontri positivi.
std::optional<FeedbackKind> classifyManualEdit(const std::string& before, const std::string& after, const std::string& proposed, bool problemGone);
/// Righe del nuovo testo che occupano il posto di [first,last] del vecchio.
std::string regionAfter(const std::string& oldText, const std::string& newText, int first, int last);

struct Feedback {
    std::int64_t project = 0;
    FeedbackKind kind = FeedbackKind::Accepted;
    Suggestion suggestion;
    std::string finalCode;  ///< codice scelto dall'utente, se noto
    std::string context;    ///< firma e codice della funzione in cui è avvenuto
};

/// Preferenze ricavate dai riscontri, usate per ordinare e filtrare i suggerimenti.
class PreferenceModel {
public:
    /// weight è l'effetto del riscontro (positivo o negativo), ageDays la sua età.
    void add(const std::string& rule, Category c, double weight, double ageDays);
    /// 0..1, 0,5 = nessuna indicazione.
    [[nodiscard]] double score(const std::string& rule, Category c) const;
    /// Rifiutata con costanza. Errori e problemi critici non vengono mai nascosti.
    [[nodiscard]] bool suppresses(const Suggestion& s) const;
    /// Elimina i suggerimenti sgraditi e adegua la confidenza degli altri.
    void apply(std::vector<Suggestion>& v) const;
    struct Tally { double positive = 0, negative = 0; };
    [[nodiscard]] const std::map<std::string, Tally>& rules() const { return rules_; }
private:
    std::map<std::string, Tally> rules_, categories_;
};
double weightOf(FeedbackKind) noexcept;

struct ExportResult { int training = 0, validation = 0, preference = 0; };

/// Memoria di apprendimento in SQLite. Tutti i metodi vanno chiamati dal Database Worker.
class LearningStore {
public:
    explicit LearningStore(db::Connection& c) : c_(c) {}
    void record(const Feedback& f);
    [[nodiscard]] PreferenceModel preferences();
    /// Aggiorna le abitudini del progetto (stile, librerie, architettura) ricavate dall'indice del codice.
    void learnHabits(std::int64_t project);
    /// Riassunto delle abitudini da inserire nelle richieste al modello.
    [[nodiscard]] std::string promptSummary(std::int64_t project);
    [[nodiscard]] LearningView view();
    /// Elimina riscontri, esempi e preferenze di tutti i progetti.
    void clear();
    /// Ignora i riscontri precedenti a questo momento e dimentica le abitudini.
    void resetPreferences();
    /// Scrive train.jsonl, valid.jsonl, preference.jsonl, manifest.json e le istruzioni.
    ExportResult exportDataset(const std::filesystem::path& dir);
private:
    db::Connection& c_;
};
} // namespace hc::learning
