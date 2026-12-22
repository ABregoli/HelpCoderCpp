#include "database/store.h"

#include <algorithm>
#include <set>

#include <nlohmann/json.hpp>

namespace hc::db {
namespace {
constexpr std::string_view kSuggestionColumns =
    "s.id,s.rule_id,s.title,s.category,s.severity,s.origin,s.description,s.reason,s.affected_code,s.solution,"
    "s.alternative_code,s.side_effects,f.path,s.function_name,s.line,s.end_line,s.detected_at,s.status,s.confidence";

Suggestion readSuggestion(const Statement& st) {
    Suggestion s;
    s.id = st.integer(0);
    s.ruleId = st.text(1);
    s.title = st.text(2);
    s.category = categoryFromString(st.text(3)).value_or(Category::Bug);
    s.severity = severityFromString(st.text(4)).value_or(Severity::Info);
    s.origin = originFromString(st.text(5)).value_or(Origin::StaticRule);
    s.description = st.text(6);
    s.reason = st.text(7);
    s.affectedCode = st.text(8);
    s.solution = st.text(9);
    s.alternativeCode = st.text(10);
    s.sideEffects = st.text(11);
    s.filePath = st.text(12);
    s.functionName = st.text(13);
    s.line = static_cast<int>(st.integer(14));
    s.endLine = static_cast<int>(st.integer(15));
    s.detectedAt = st.integer(16);
    s.status = statusFromString(st.text(17)).value_or(SuggestionStatus::New);
    s.confidence = st.real(18);
    return s;
}
} // namespace

std::int64_t ProjectStore::openProject(const std::string& root, const std::string& name) {
    auto st = c_.prepare("INSERT INTO projects(root,name,opened_at) VALUES(?,?,?) "
                         "ON CONFLICT(root) DO UPDATE SET name=excluded.name, opened_at=excluded.opened_at RETURNING id");
    st.bindAll(root, name, nowSeconds());
    if (!st.step()) throw Error("progetto non registrato");
    const auto id = st.integer(0);
    st.run();
    return id;
}

std::int64_t ProjectStore::fileId(std::int64_t project, const std::string& path) {
    auto q = c_.prepare("SELECT id FROM files WHERE project_id=? AND path=?");
    q.bindAll(project, path);
    if (q.step()) return q.integer(0);
    auto st = c_.prepare("INSERT INTO files(project_id,path) VALUES(?,?)");
    st.bindAll(project, path);
    st.run();
    return c_.lastInsertId();
}

void ProjectStore::removeFile(std::int64_t project, const std::string& path) {
    auto st = c_.prepare("DELETE FROM files WHERE project_id=? AND path=?");
    st.bindAll(project, path);
    st.run();
}

void ProjectStore::recordAnalysis(std::int64_t project, const AnalysisRecord& r) {
    const auto file = fileId(project, r.file);
    auto st = c_.prepare("INSERT INTO analyses(file_id,kind,trigger,model,started_at,duration_ms,findings,outcome) VALUES(?,?,?,?,?,?,?,?)");
    st.bindAll(file, r.kind, r.trigger, r.model, r.startedAt, r.durationMs, r.findings, r.outcome);
    st.run();
    auto up = c_.prepare("UPDATE files SET last_analyzed=? WHERE id=?");
    up.bindAll(r.startedAt, file);
    up.run();
}

std::vector<AnalysisRecord> ProjectStore::recentAnalyses(std::int64_t project, int limit) {
    auto st = c_.prepare("SELECT f.path,a.kind,a.trigger,a.model,a.started_at,a.duration_ms,a.findings,a.outcome FROM analyses a "
                         "JOIN files f ON f.id=a.file_id WHERE f.project_id=? ORDER BY a.id DESC LIMIT ?");
    st.bindAll(project, limit);
    std::vector<AnalysisRecord> out;
    while (st.step())
        out.push_back({st.text(0), st.text(1), st.text(2), st.text(3), st.integer(4), st.integer(5), static_cast<int>(st.integer(6)), st.text(7)});
    return out;
}

std::vector<Suggestion> ProjectStore::syncSuggestions(std::int64_t project, const std::string& file,
                                                      const std::vector<Origin>& origins, std::vector<Suggestion> found) {
    Transaction t(c_);
    const auto fid = fileId(project, file);
    const auto now = nowSeconds();
    std::set<std::int64_t> live;
    std::vector<Suggestion> visible;
    for (auto& s : found) {
        // Un problema superato che ricompare torna nuovo; le decisioni dell'utente restano.
        auto st = c_.prepare(
            "INSERT INTO suggestions(file_id,fingerprint,rule_id,title,category,severity,origin,description,reason,affected_code,solution,"
            "alternative_code,side_effects,function_name,line,end_line,content_hash,confidence,status,detected_at,updated_at) "
            "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,'new',?,?) ON CONFLICT(file_id,fingerprint) DO UPDATE SET "
            "title=excluded.title,severity=excluded.severity,description=excluded.description,reason=excluded.reason,solution=excluded.solution,"
            "alternative_code=excluded.alternative_code,side_effects=excluded.side_effects,line=excluded.line,end_line=excluded.end_line,"
            "content_hash=excluded.content_hash,confidence=excluded.confidence,updated_at=excluded.updated_at,"
            "status=CASE WHEN status IN('obsolete','applied') OR (status='snoozed' AND snooze_until<=excluded.updated_at) THEN 'new' ELSE status END "
            "RETURNING id,status,detected_at");
        st.bindAll(fid, s.fingerprint(), s.ruleId, s.title, toString(s.category), toString(s.severity), toString(s.origin), s.description, s.reason,
                   s.affectedCode, s.solution, s.alternativeCode, s.sideEffects, s.functionName, s.line, s.endLine,
                   s.snapshot ? s.snapshot->hash : std::string{}, s.confidence, s.detectedAt ? s.detectedAt : now, now);
        if (!st.step()) continue;
        s.id = st.integer(0);
        s.status = statusFromString(st.text(1)).value_or(SuggestionStatus::New);
        s.detectedAt = st.integer(2);
        s.filePath = file;
        st.run();
        const bool first = live.insert(s.id).second;
        if (first && (s.status == SuggestionStatus::New || s.status == SuggestionStatus::Accepted)) visible.push_back(std::move(s));
    }
    std::vector<std::int64_t> gone;
    for (const auto o : origins) {
        auto q = c_.prepare("SELECT id FROM suggestions WHERE file_id=? AND origin=? AND status IN('new','accepted')");
        q.bindAll(fid, toString(o));
        while (q.step())
            if (!live.contains(q.integer(0))) gone.push_back(q.integer(0));
    }
    auto up = c_.prepare("UPDATE suggestions SET status='obsolete',updated_at=? WHERE id=?");
    for (const auto id : gone) { up.bindAll(now, id); up.run(); }
    t.commit();
    return visible;
}

void ProjectStore::setStatus(std::int64_t id, SuggestionStatus s, std::int64_t until) {
    auto st = c_.prepare("UPDATE suggestions SET status=?,snooze_until=?,updated_at=? WHERE id=?");
    st.bindAll(toString(s), until, nowSeconds(), id);
    st.run();
}

std::optional<Suggestion> ProjectStore::suggestion(std::int64_t id) {
    auto st = c_.prepare("SELECT " + std::string(kSuggestionColumns) + " FROM suggestions s JOIN files f ON f.id=s.file_id WHERE s.id=?");
    st.bind(1, id);
    if (!st.step()) return std::nullopt;
    return readSuggestion(st);
}

void ProjectStore::recordChange(std::int64_t project, const ChangeEvent& e) {
    Transaction t(c_);
    const auto fid = fileId(project, e.snapshot->path);
    auto st = c_.prepare("INSERT INTO file_changes(file_id,hash,trigger,first_line,last_line,changed_at) VALUES(?,?,?,?,?,?)");
    st.bindAll(fid, e.snapshot->hash, toString(e.trigger), e.firstLine, e.lastLine, nowSeconds());
    st.run();
    auto up = c_.prepare("UPDATE files SET hash=? WHERE id=?");
    up.bindAll(e.snapshot->hash, fid);
    up.run();
    auto del = c_.prepare("DELETE FROM file_changes WHERE file_id=?1 AND id NOT IN (SELECT id FROM file_changes WHERE file_id=?1 ORDER BY id DESC LIMIT 500)");
    del.bind(1, fid);
    del.run();
    t.commit();
}

void ProjectStore::recordMetrics(std::int64_t project, const std::string& file, const std::vector<MetricSample>& samples) {
    Transaction t(c_);
    const auto fid = fileId(project, file);
    for (const auto& m : samples) {
        auto q = c_.prepare("SELECT value FROM metrics WHERE file_id=? AND entity=? AND kind=? ORDER BY id DESC LIMIT 1");
        q.bindAll(fid, m.entity, m.kind);
        if (q.step() && q.integer(0) == m.value) continue;
        auto st = c_.prepare("INSERT INTO metrics(file_id,entity,kind,value,measured_at) VALUES(?,?,?,?,?)");
        st.bindAll(fid, m.entity, m.kind, m.value, nowSeconds());
        st.run();
    }
    t.commit();
}

std::vector<int> ProjectStore::metricHistory(std::int64_t project, const std::string& file, const std::string& entity,
                                             const std::string& kind, int limit) {
    auto st = c_.prepare("SELECT m.value FROM metrics m JOIN files f ON f.id=m.file_id WHERE f.project_id=? AND f.path=? AND m.entity=? AND m.kind=? "
                         "ORDER BY m.id DESC LIMIT ?");
    st.bindAll(project, file, entity, kind, limit);
    std::vector<int> v;
    while (st.step()) v.push_back(static_cast<int>(st.integer(0)));
    std::reverse(v.begin(), v.end());
    return v;
}

std::int64_t ProjectStore::recordAccepted(std::int64_t project, const AcceptedChange& a) {
    auto st = c_.prepare("INSERT INTO accepted_changes(suggestion_id,project_id,file,before_hash,after_hash,backup_path,target,applied_at) "
                         "VALUES((SELECT id FROM suggestions WHERE id=?),?,?,?,?,?,?,?)");
    st.bindAll(a.suggestionId, project, a.file, a.beforeHash, a.afterHash, a.backupPath, a.target, a.appliedAt);
    st.run();
    return c_.lastInsertId();
}

std::vector<AcceptedChange> ProjectStore::acceptedChanges(std::int64_t project, int limit) {
    auto st = c_.prepare("SELECT id,COALESCE(suggestion_id,0),file,before_hash,after_hash,backup_path,target,applied_at,rolled_back "
                         "FROM accepted_changes WHERE project_id=? ORDER BY id DESC LIMIT ?");
    st.bindAll(project, limit);
    std::vector<AcceptedChange> out;
    while (st.step())
        out.push_back({st.integer(0), st.integer(1), st.text(2), st.text(3), st.text(4), st.text(5), st.text(6), st.integer(7), st.integer(8) != 0});
    return out;
}

void ProjectStore::markRolledBack(std::int64_t id) {
    auto st = c_.prepare("UPDATE accepted_changes SET rolled_back=1 WHERE id=?");
    st.bind(1, id);
    st.run();
}

ProjectStats ProjectStore::stats(std::int64_t project) {
    ProjectStats s;
    const auto one = [&](const char* sql) {
        auto st = c_.prepare(sql);
        st.bind(1, project);
        return st.step() ? st.real(0) : 0.0;
    };
    s.files = static_cast<int>(one("SELECT COUNT(*) FROM files WHERE project_id=?"));
    s.symbols = static_cast<int>(one("SELECT COUNT(*) FROM symbols y JOIN files f ON f.id=y.file_id WHERE f.project_id=?"));
    s.analyses = static_cast<int>(one("SELECT COUNT(*) FROM analyses a JOIN files f ON f.id=a.file_id WHERE f.project_id=?"));
    s.averageAiMs = one("SELECT AVG(duration_ms) FROM (SELECT a.duration_ms FROM analyses a JOIN files f ON f.id=a.file_id "
                        "WHERE f.project_id=? AND a.kind='ai' AND a.outcome='ok' ORDER BY a.id DESC LIMIT 20)");
    auto st = c_.prepare("SELECT s.status,COUNT(*) FROM suggestions s JOIN files f ON f.id=s.file_id WHERE f.project_id=? GROUP BY s.status");
    st.bind(1, project);
    while (st.step()) {
        const auto n = static_cast<int>(st.integer(1));
        switch (statusFromString(st.text(0)).value_or(SuggestionStatus::Obsolete)) {
            case SuggestionStatus::New: s.open = n; break;
            case SuggestionStatus::Accepted: s.accepted = n; break;
            case SuggestionStatus::Rejected: s.rejected = n; break;
            case SuggestionStatus::Applied: s.applied = n; break;
            default: break;
        }
    }
    return s;
}

void ProjectStore::saveModels(const ModelSettings& m) {
    const auto params = nlohmann::json{{"url", m.url()}, {"temperature", m.temperature}, {"contextSize", m.contextSize},
                                       {"maxOutputTokens", m.maxOutputTokens}}.dump();
    Transaction t(c_);
    for (const auto tier : {ModelTier::Fast, ModelTier::Medium, ModelTier::Advanced, ModelTier::Embedding}) {
        auto st = c_.prepare("INSERT INTO model_configs VALUES(?,?,?,?,?) ON CONFLICT(tier,backend) DO UPDATE SET "
                             "model=excluded.model,parameters=excluded.parameters,updated_at=excluded.updated_at");
        st.bindAll(toString(tier), m.backend, m.model(tier), params, nowSeconds());
        st.run();
    }
    t.commit();
}
} // namespace hc::db
