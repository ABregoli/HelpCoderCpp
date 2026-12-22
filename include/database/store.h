#pragma once
/// @file store.h
/// Accesso ai dati applicativi. Tutti i metodi vanno chiamati dal Database Worker.
#include <optional>
#include <string>
#include <vector>

#include "core/settings.h"
#include "core/types.h"
#include "database/sqlite.h"

namespace hc::db {

struct AnalysisRecord {
    std::string file;
    std::string kind;      ///< static, clang, ai
    std::string trigger;
    std::string model;
    std::int64_t startedAt = 0;
    std::int64_t durationMs = 0;
    int findings = 0;
    std::string outcome = "ok";
};

struct ProjectStats {
    int files = 0, symbols = 0, analyses = 0, open = 0, accepted = 0, rejected = 0, applied = 0;
    double averageAiMs = 0;
};

struct MetricSample { std::string entity; std::string kind; int value = 0; };

struct AcceptedChange {
    std::int64_t id = 0, suggestionId = 0;
    std::string file, beforeHash, afterHash, backupPath, target;
    std::int64_t appliedAt = 0;
    bool rolledBack = false;
};

/// Progetti, file, analisi, suggerimenti, metriche e modifiche accettate.
class ProjectStore {
public:
    explicit ProjectStore(Connection& c) : c_(c) {}

    std::int64_t openProject(const std::string& root, const std::string& name);
    /// Crea la riga se manca.
    std::int64_t fileId(std::int64_t project, const std::string& path);
    void removeFile(std::int64_t project, const std::string& path);

    void recordAnalysis(std::int64_t project, const AnalysisRecord& r);
    [[nodiscard]] std::vector<AnalysisRecord> recentAnalyses(std::int64_t project, int limit);

    /// Inserisce o aggiorna i suggerimenti di un'origine per un file e segna come superati
    /// quelli della stessa origine non più presenti. Imposta id e status negli elementi.
    /// Restituisce solo quelli da mostrare (non rifiutati, non rimandati, non già applicati).
    std::vector<Suggestion> syncSuggestions(std::int64_t project, const std::string& file,
                                            const std::vector<Origin>& origins, std::vector<Suggestion> found);
    void setStatus(std::int64_t suggestion, SuggestionStatus s, std::int64_t snoozeUntil = 0);
    [[nodiscard]] std::optional<Suggestion> suggestion(std::int64_t id);

    void recordChange(std::int64_t project, const ChangeEvent& e);
    /// Salva le metriche solo quando il valore cambia rispetto all'ultima misura.
    void recordMetrics(std::int64_t project, const std::string& file, const std::vector<MetricSample>& m);
    /// Ultimi valori di una metrica, dal più vecchio al più recente.
    [[nodiscard]] std::vector<int> metricHistory(std::int64_t project, const std::string& file,
                                                 const std::string& entity, const std::string& kind, int limit);

    std::int64_t recordAccepted(std::int64_t project, const AcceptedChange& a);
    [[nodiscard]] std::vector<AcceptedChange> acceptedChanges(std::int64_t project, int limit);
    void markRolledBack(std::int64_t id);

    [[nodiscard]] ProjectStats stats(std::int64_t project);
    void saveModels(const ModelSettings& m);

private:
    Connection& c_;
};

} // namespace hc::db
