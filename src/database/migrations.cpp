#include <array>

#include "database/sqlite.h"

namespace hc::db {
namespace {
// Le migrazioni pubblicate non si modificano: si aggiungono in coda.
constexpr std::array<const char*, 3> kMigrations{
    // 1: progetti, analisi, suggerimenti, configurazione dei modelli
    R"sql(
CREATE TABLE projects(
  id INTEGER PRIMARY KEY, root TEXT NOT NULL UNIQUE, name TEXT NOT NULL, opened_at INTEGER NOT NULL);
CREATE TABLE files(
  id INTEGER PRIMARY KEY, project_id INTEGER NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
  path TEXT NOT NULL, hash TEXT NOT NULL DEFAULT '', indexed_hash TEXT NOT NULL DEFAULT '',
  last_analyzed INTEGER NOT NULL DEFAULT 0, UNIQUE(project_id, path));
CREATE TABLE analyses(
  id INTEGER PRIMARY KEY, file_id INTEGER NOT NULL REFERENCES files(id) ON DELETE CASCADE,
  kind TEXT NOT NULL, trigger TEXT NOT NULL, model TEXT NOT NULL DEFAULT '', started_at INTEGER NOT NULL,
  duration_ms INTEGER NOT NULL, findings INTEGER NOT NULL, outcome TEXT NOT NULL DEFAULT 'ok');
CREATE INDEX analyses_file ON analyses(file_id, started_at);
CREATE TABLE suggestions(
  id INTEGER PRIMARY KEY, file_id INTEGER NOT NULL REFERENCES files(id) ON DELETE CASCADE,
  fingerprint TEXT NOT NULL, rule_id TEXT NOT NULL, title TEXT NOT NULL, category TEXT NOT NULL,
  severity TEXT NOT NULL, origin TEXT NOT NULL, description TEXT NOT NULL, reason TEXT NOT NULL,
  affected_code TEXT NOT NULL, solution TEXT NOT NULL, alternative_code TEXT NOT NULL, side_effects TEXT NOT NULL,
  function_name TEXT NOT NULL, line INTEGER NOT NULL, end_line INTEGER NOT NULL, content_hash TEXT NOT NULL,
  confidence REAL NOT NULL, status TEXT NOT NULL, snooze_until INTEGER NOT NULL DEFAULT 0,
  detected_at INTEGER NOT NULL, updated_at INTEGER NOT NULL, UNIQUE(file_id, fingerprint));
CREATE TABLE model_configs(
  tier TEXT NOT NULL, backend TEXT NOT NULL, model TEXT NOT NULL, parameters TEXT NOT NULL,
  updated_at INTEGER NOT NULL, PRIMARY KEY(tier, backend));
)sql",
    // 2: cronologia modifiche, metriche, indice del progetto
    R"sql(
CREATE TABLE file_changes(
  id INTEGER PRIMARY KEY, file_id INTEGER NOT NULL REFERENCES files(id) ON DELETE CASCADE,
  hash TEXT NOT NULL, trigger TEXT NOT NULL, first_line INTEGER NOT NULL, last_line INTEGER NOT NULL, changed_at INTEGER NOT NULL);
CREATE INDEX file_changes_file ON file_changes(file_id, changed_at);
CREATE TABLE metrics(
  id INTEGER PRIMARY KEY, file_id INTEGER NOT NULL REFERENCES files(id) ON DELETE CASCADE,
  entity TEXT NOT NULL, kind TEXT NOT NULL, value INTEGER NOT NULL, measured_at INTEGER NOT NULL);
CREATE INDEX metrics_entity ON metrics(file_id, entity, kind, id);
CREATE TABLE symbols(
  id INTEGER PRIMARY KEY, file_id INTEGER NOT NULL REFERENCES files(id) ON DELETE CASCADE,
  name TEXT NOT NULL, qualified TEXT NOT NULL, kind TEXT NOT NULL, signature TEXT NOT NULL,
  first_line INTEGER NOT NULL, last_line INTEGER NOT NULL, body_hash TEXT NOT NULL DEFAULT '');
CREATE INDEX symbols_name ON symbols(name);
CREATE INDEX symbols_body ON symbols(body_hash);
CREATE INDEX symbols_file ON symbols(file_id);
CREATE TABLE includes(
  file_id INTEGER NOT NULL REFERENCES files(id) ON DELETE CASCADE, target TEXT NOT NULL, system INTEGER NOT NULL);
CREATE INDEX includes_file ON includes(file_id);
CREATE TABLE calls(
  file_id INTEGER NOT NULL REFERENCES files(id) ON DELETE CASCADE, caller TEXT NOT NULL, callee TEXT NOT NULL);
CREATE INDEX calls_callee ON calls(callee);
CREATE INDEX calls_file ON calls(file_id);
CREATE TABLE chunks(
  id INTEGER PRIMARY KEY, file_id INTEGER NOT NULL REFERENCES files(id) ON DELETE CASCADE,
  title TEXT NOT NULL, text TEXT NOT NULL, first_line INTEGER NOT NULL, last_line INTEGER NOT NULL,
  embedder TEXT NOT NULL, vector BLOB NOT NULL);
CREATE INDEX chunks_file ON chunks(file_id);
)sql",
    // 3: apprendimento e modifiche accettate
    R"sql(
CREATE TABLE feedback(
  id INTEGER PRIMARY KEY, project_id INTEGER REFERENCES projects(id) ON DELETE CASCADE,
  suggestion_id INTEGER REFERENCES suggestions(id) ON DELETE SET NULL,
  kind TEXT NOT NULL, rule_id TEXT NOT NULL, category TEXT NOT NULL, origin TEXT NOT NULL,
  file TEXT NOT NULL, function_name TEXT NOT NULL, original_code TEXT NOT NULL, proposed_code TEXT NOT NULL,
  final_code TEXT NOT NULL, context TEXT NOT NULL, created_at INTEGER NOT NULL);
CREATE INDEX feedback_rule ON feedback(rule_id);
CREATE TABLE preferences(
  scope TEXT NOT NULL, key TEXT NOT NULL, value TEXT NOT NULL, weight REAL NOT NULL, updated_at INTEGER NOT NULL,
  PRIMARY KEY(scope, key, value));
CREATE TABLE patterns(
  project_id INTEGER NOT NULL REFERENCES projects(id) ON DELETE CASCADE, file TEXT NOT NULL,
  kind TEXT NOT NULL, value TEXT NOT NULL, occurrences INTEGER NOT NULL, PRIMARY KEY(project_id, file, kind, value));
CREATE TABLE accepted_changes(
  id INTEGER PRIMARY KEY, suggestion_id INTEGER REFERENCES suggestions(id) ON DELETE SET NULL,
  project_id INTEGER NOT NULL REFERENCES projects(id) ON DELETE CASCADE, file TEXT NOT NULL,
  before_hash TEXT NOT NULL, after_hash TEXT NOT NULL, backup_path TEXT NOT NULL,
  target TEXT NOT NULL, rolled_back INTEGER NOT NULL DEFAULT 0, applied_at INTEGER NOT NULL);
CREATE TABLE training_samples(
  id INTEGER PRIMARY KEY, feedback_id INTEGER NOT NULL UNIQUE REFERENCES feedback(id) ON DELETE CASCADE,
  prompt TEXT NOT NULL, chosen TEXT NOT NULL, rejected TEXT NOT NULL, created_at INTEGER NOT NULL);
)sql"};
} // namespace

int latestSchemaVersion() noexcept { return static_cast<int>(kMigrations.size()); }

void migrate(Connection& c) {
    int version = 0;
    {
        auto st = c.prepare("PRAGMA user_version");
        if (st.step()) version = static_cast<int>(st.integer(0));
    }
    if (version > latestSchemaVersion())
        throw Error("il database è stato creato da una versione più recente di HelpCoderCpp (schema " + std::to_string(version) + ")");
    for (int v = version; v < latestSchemaVersion(); ++v) {
        Transaction t(c);
        c.exec(kMigrations[static_cast<std::size_t>(v)]);
        c.exec("PRAGMA user_version=" + std::to_string(v + 1));
        t.commit();
    }
}
} // namespace hc::db
