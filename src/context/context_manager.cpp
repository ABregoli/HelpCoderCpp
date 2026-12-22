#include "context/context_manager.h"

#include <algorithm>
#include <cstring>
#include <set>

#include "utils/file_util.h"
#include "utils/logging.h"
#include "utils/string_util.h"

namespace hc::context {
using analyzer::ParsedFile;
namespace {
constexpr std::size_t kChunkBytes = 3000;

struct Chunk { std::string title, text; int first = 0, last = 0; };

std::string clip(std::string_view s, std::size_t n) { return s.size() <= n ? std::string(s) : util::ellipsize(s, n); }

/// Classe senza i corpi dei metodi: è ciò che serve per capire come usarla.
std::string outline(const ParsedFile& f, const analyzer::ClassInfo& c) {
    std::string out(c.node.text());
    const auto base = c.node.begin();
    std::vector<std::pair<std::size_t, std::size_t>> bodies;
    for (const auto& m : f.functions) if (c.node.contains(m.node)) bodies.emplace_back(m.body.begin() - base, m.body.end() - base);
    std::sort(bodies.rbegin(), bodies.rend());
    std::size_t limit = out.size() + 1;
    for (const auto& [b, e] : bodies) if (e <= limit) { out.replace(b, e - b, ";"); limit = b; }
    return out;
}
std::vector<Chunk> chunksOf(const ParsedFile& f) {
    std::vector<Chunk> out;
    for (const auto& c : f.classes) out.push_back({c.qualified, clip(outline(f, c), kChunkBytes), c.line, c.endLine});
    for (const auto& x : f.functions) out.push_back({x.qualified, clip(x.node.text(), kChunkBytes), x.line, x.endLine});
    return out;
}
std::vector<Chunk> textChunks(const std::string& text) {
    std::vector<Chunk> out;
    const int total = util::lineOfOffset(text, text.size());
    constexpr int kLines = 60;
    for (int l = 1; l <= total; l += kLines) out.push_back({"CMake", clip(util::linesOf(text, l, l + kLines - 1), kChunkBytes), l, std::min(total, l + kLines - 1)});
    return out;
}
std::span<const std::byte> bytes(const std::vector<float>& v) { return std::as_bytes(std::span(v)); }
double dot(std::span<const std::byte> blob, const std::vector<float>& q) {
    if (blob.size() != q.size() * sizeof(float)) return -1;
    double s = 0;
    for (std::size_t i = 0; i < q.size(); ++i) { float x; std::memcpy(&x, blob.data() + i * sizeof(float), sizeof x); s += static_cast<double>(x) * q[i]; }
    return s;
}
/// Abitudini di scrittura contate per file: alimentano le regole e l'apprendimento.
std::map<std::pair<std::string, std::string>, int> patternsOf(const ParsedFile& f) {
    std::map<std::pair<std::string, std::string>, int> out;
    const auto p = analyzer::measureConventions(f);
    for (const auto& [kind, styles] : p.naming) for (const auto& [s, n] : styles) out[{"naming." + kind, s}] = n;
    if (p.smartPointers) out[{"ownership", "smart_pointer"}] = p.smartPointers;
    if (p.rawNew) out[{"ownership", "raw_new"}] = p.rawNew;
    for (const auto& i : f.includes) if (i.system) ++out[{"library", i.target}];
    int tabs = 0, two = 0, four = 0, same = 0, next = 0;
    int previous = 0;
    for (const auto& l : util::splitLines(f.snapshot->text)) {
        const auto t = util::trim(l);
        if (t == "{") ++next;
        else if (t.ends_with('{') && t.size() > 1) ++same;
        if (t.empty()) continue;
        const auto n = l.find_first_not_of(' ');
        if (l[0] == '\t') ++tabs;
        else { const int now = static_cast<int>(n); if (now - previous == 2) ++two; else if (now - previous == 4) ++four; previous = now; }
    }
    if (tabs > two + four && tabs) out[{"indentation", "tab"}] = tabs;
    else if (two + four) out[{"indentation", two > four ? "2 spazi" : "4 spazi"}] = two + four;
    if (same) out[{"braces", "stessa riga"}] = same;
    if (next) out[{"braces", "riga successiva"}] = next;
    static const std::map<std::string_view, std::pair<const char*, const char*>> markers{
        {"scoped_lock", {"pattern", "std::scoped_lock"}}, {"lock_guard", {"pattern", "std::lock_guard"}}, {"jthread", {"pattern", "std::jthread"}}, {"optional", {"pattern", "std::optional"}},
        {"variant", {"pattern", "std::variant"}}, {"string_view", {"pattern", "std::string_view"}}, {"noexcept", {"pattern", "noexcept"}}, {"constexpr", {"pattern", "constexpr"}},
        {"concept", {"pattern", "concepts"}}, {"co_await", {"pattern", "coroutine"}}, {"unique_ptr", {"pattern", "std::unique_ptr"}}, {"shared_ptr", {"pattern", "std::shared_ptr"}}, {"printf", {"pattern", "printf"}}, {"cout", {"pattern", "iostream"}}};
    for (const auto id : util::identifiers(f.snapshot->text)) if (const auto it = markers.find(id); it != markers.end()) ++out[{it->second.first, it->second.second}];
    // Scelte architetturali riconoscibili dalla struttura.
    for (const auto& c : f.classes) {
        if (c.pureVirtual > 0 && c.fields.empty()) ++out[{"architecture", "interfacce astratte"}];
        if (!c.bases.empty()) ++out[{"architecture", "ereditarietà"}];
        if (c.name.ends_with("Factory")) ++out[{"architecture", "factory"}];
    }
    if (!f.namespaces.empty()) ++out[{"architecture", "namespace"}];
    return out;
}
} // namespace

ContextManager::ContextManager(WorkerQueue& database, db::Connection& connection) : db_(database), c_(connection), embedder_(std::make_shared<LexicalEmbedder>()) {}
void ContextManager::open(std::int64_t project, ProjectFilter filter) { project_ = project; filter_ = std::move(filter); }
void ContextManager::setEmbedder(std::shared_ptr<IEmbedder> e) { embedder_ = std::move(e); }
std::string ContextManager::relative(const std::string& p) const {
    const auto root = util::fromPath(filter_.root()) + "/";
    return p.starts_with(root) ? p.substr(root.size()) : p;
}

bool ContextManager::indexFile(const SnapshotPtr& s, std::stop_token st) {
    const auto key = s->hash + "|" + embedder_->id();
    const auto known = db_.call([&] {
        auto q = c_.prepare("SELECT indexed_hash FROM files WHERE project_id=? AND path=?");
        q.bindAll(project_, s->path);
        return q.step() ? q.text(0) : std::string{};
    });
    if (known == key) return false;
    const bool cpp = util::isCppFile(util::toPath(s->path));
    const auto parsed = cpp ? parser_.parse(s) : nullptr;
    const auto chunks = cpp ? chunksOf(*parsed) : textChunks(s->text);
    std::vector<std::string> texts;
    for (const auto& c : chunks) texts.push_back(c.title + "\n" + c.text);
    const auto vectors = texts.empty() ? std::vector<std::vector<float>>{} : embedder_->embed(texts, st);
    if (st.stop_requested()) return false;
    const auto patterns = cpp ? patternsOf(*parsed) : std::map<std::pair<std::string, std::string>, int>{};
    db_.call([&] {
        db::Transaction t(c_);
        auto up = c_.prepare("INSERT INTO files(project_id,path,hash,indexed_hash) VALUES(?1,?2,?3,?4) ON CONFLICT(project_id,path) DO UPDATE SET hash=?3,indexed_hash=?4 RETURNING id");
        up.bindAll(project_, s->path, s->hash, key);
        up.step();
        const auto id = up.integer(0);
        up.run();
        for (const char* table : {"symbols", "includes", "calls", "chunks"}) { auto d = c_.prepare("DELETE FROM " + std::string(table) + " WHERE file_id=?"); d.bind(1, id); d.run(); }
        auto dp = c_.prepare("DELETE FROM patterns WHERE project_id=? AND file=?");
        dp.bindAll(project_, s->path);
        dp.run();
        if (parsed) {
            auto sym = c_.prepare("INSERT INTO symbols(file_id,name,qualified,kind,signature,first_line,last_line,body_hash) VALUES(?,?,?,?,?,?,?,?)");
            for (const auto& c : parsed->classes) { sym.bindAll(id, c.name, c.qualified, c.kind, c.kind + " " + c.name, c.line, c.endLine, std::string{}); sym.run(); }
            for (const auto& f : parsed->functions) { sym.bindAll(id, f.name, f.qualified, "function", f.signature, f.line, f.endLine, f.bodyHash); sym.run(); }
            auto inc = c_.prepare("INSERT INTO includes(file_id,target,system) VALUES(?,?,?)");
            for (const auto& i : parsed->includes) { inc.bindAll(id, i.target, i.system); inc.run(); }
            auto call = c_.prepare("INSERT INTO calls(file_id,caller,callee) VALUES(?,?,?)");
            for (const auto& f : parsed->functions) for (const auto& c : f.calls) { call.bindAll(id, f.qualified, c); call.run(); }
        }
        auto ch = c_.prepare("INSERT INTO chunks(file_id,title,text,first_line,last_line,embedder,vector) VALUES(?,?,?,?,?,?,?)");
        for (std::size_t i = 0; i < chunks.size(); ++i) {
            ch.bindAll(id, chunks[i].title, chunks[i].text, chunks[i].first, chunks[i].last, embedder_->id());
            ch.bindBlob(7, bytes(vectors[i]));
            ch.run();
        }
        auto pt = c_.prepare("INSERT INTO patterns(project_id,file,kind,value,occurrences) VALUES(?,?,?,?,?)");
        for (const auto& [k, n] : patterns) { pt.bindAll(project_, s->path, k.first, k.second, n); pt.run(); }
        t.commit();
    });
    return true;
}
int ContextManager::indexProject(std::stop_token st, const std::function<void(int)>& progress) {
    std::set<std::string> present;
    int updated = 0, seen = 0;
    filter_.walk([&](const std::filesystem::directory_entry& e) {
        const auto path = util::normalizePath(e.path());
        present.insert(path);
        if (auto text = util::readFile(e.path(), 4u * 1024 * 1024)) {
            try { updated += indexFile(makeSnapshot(path, std::move(*text)), st); }
            catch (const std::future_error&) { throw; }
            catch (const std::exception& x) {
                log::get()->warn("[contesto] {}: {}", path, x.what());
                // Il modello per i vettori non risponde: si prosegue con quelli lessicali invece di restare senza indice.
                if (embedder_->id() != LexicalEmbedder().id()) { embedder_ = std::make_shared<LexicalEmbedder>(); if (auto again = util::readFile(e.path(), 4u * 1024 * 1024)) updated += indexFile(makeSnapshot(path, std::move(*again)), st); }
            }
        }
        if (progress && ++seen % 25 == 0) progress(seen);
        return !st.stop_requested();
    });
    if (st.stop_requested()) return updated;
    db_.call([&] {
        std::vector<std::int64_t> gone;
        auto q = c_.prepare("SELECT id,path FROM files WHERE project_id=?");
        q.bind(1, project_);
        while (q.step()) if (!present.contains(q.text(1))) gone.push_back(q.integer(0));
        db::Transaction t(c_);
        auto d = c_.prepare("DELETE FROM files WHERE id=?");
        for (const auto id : gone) { d.bind(1, id); d.run(); }
        c_.prepare("DELETE FROM patterns WHERE file NOT IN (SELECT path FROM files WHERE files.project_id=patterns.project_id)").run();
        t.commit();
    });
    if (progress) progress(seen);
    return updated;
}
void ContextManager::removeFile(const std::string& path) {
    db_.call([&] {
        for (const char* sql : {"DELETE FROM files WHERE project_id=? AND path=?", "DELETE FROM patterns WHERE project_id=? AND file=?"}) { auto d = c_.prepare(sql); d.bindAll(project_, path); d.run(); }
    });
}

std::vector<SearchHit> ContextManager::search(const std::string& text, std::size_t limit, const std::string& exclude, std::stop_token st) {
    const auto v = embedder_->embed({text}, st);
    if (v.empty()) return {};
    return db_.call([&] {
        std::vector<std::pair<double, std::int64_t>> best;
        auto q = c_.prepare("SELECT c.id,c.vector FROM chunks c JOIN files f ON f.id=c.file_id WHERE f.project_id=? AND c.embedder=? AND f.path<>?");
        q.bindAll(project_, embedder_->id(), exclude);
        while (q.step()) {
            const double s = dot(q.blob(1), v[0]);
            if (s < 0.12) continue;
            best.emplace_back(s, q.integer(0));
            if (best.size() >= limit * 8 + 64) { std::partial_sort(best.begin(), best.begin() + static_cast<std::ptrdiff_t>(limit), best.end(), std::greater<>()); best.resize(limit); }
        }
        std::sort(best.begin(), best.end(), std::greater<>());
        if (best.size() > limit) best.resize(limit);
        std::vector<SearchHit> out;
        for (const auto& [s, id] : best) {
            auto g = c_.prepare("SELECT f.path,c.title,c.text,c.first_line,c.last_line FROM chunks c JOIN files f ON f.id=c.file_id WHERE c.id=?");
            g.bind(1, id);
            if (g.step()) out.push_back({g.text(0), g.text(1), g.text(2), static_cast<int>(g.integer(3)), static_cast<int>(g.integer(4)), s});
        }
        return out;
    });
}

std::string ContextManager::build(const ContextQuery& q, std::stop_token st) {
    const auto& f = *q.file;
    const auto& path = f.snapshot->path;
    std::string out;
    std::size_t left = q.maxTokens;
    std::set<std::string> used;  // file:riga già inseriti
    const auto add = [&](const std::string& title, const std::string& body, const std::string& key = {}) {
        if (body.empty() || (!key.empty() && !used.insert(key).second)) return;
        const auto text = "// " + title + "\n" + body + (body.ends_with('\n') ? "" : "\n") + "\n";
        const auto cost = util::estimateTokens(text);
        if (cost > left) return;
        left -= cost;
        out += text;
    };
    const auto* fn = f.functionAt(q.firstLine);
    if (!fn || fn->endLine < q.lastLine) fn = nullptr;

    // 1. Classe a cui appartiene la funzione, se la sua dichiarazione non è già visibile.
    if (const auto* c = f.classAt(q.firstLine)) {
        if (c->line < q.firstLine || c->endLine > q.lastLine) add("classe corrente, " + relative(path) + ":" + std::to_string(c->line), clip(outline(f, *c), kChunkBytes), path + ":" + std::to_string(c->line));
    }
    struct Row { std::string file, title, text; int line; };
    const auto rows = [&](const char* sql, const std::string& a) {
        return db_.call([&] {
            auto s = c_.prepare(sql);
            s.bindAll(project_, a);
            std::vector<Row> v;
            while (s.step()) v.push_back({s.text(0), s.text(1), s.text(2), static_cast<int>(s.integer(3))});
            return v;
        });
    };
    if (fn && !fn->className.empty() && !f.classAt(q.firstLine))
        for (const auto& r : rows("SELECT f.path,c.title,c.text,c.first_line FROM symbols s JOIN files f ON f.id=s.file_id JOIN chunks c ON c.file_id=f.id AND c.first_line=s.first_line AND c.title=s.qualified "
                                  "WHERE f.project_id=? AND s.name=? AND s.kind IN('class','struct') LIMIT 1", fn->className))
            add("classe corrente, " + relative(r.file) + ":" + std::to_string(r.line), r.text, r.file + ":" + std::to_string(r.line));

    // 2. Definizioni delle funzioni chiamate e nomi di chi chiama questa.
    const bool part = fn != nullptr;
    if (part) {
        int n = 0;
        for (const auto& name : fn->calls) {
            if (n >= 6 || st.stop_requested()) break;
            for (const auto& r : rows("SELECT f.path,s.qualified,s.signature,s.first_line FROM symbols s JOIN files f ON f.id=s.file_id WHERE f.project_id=? AND s.name=? AND s.kind='function' LIMIT 3", name)) {
                if (r.file == path && r.line >= q.firstLine && r.line <= q.lastLine) continue;
                const auto full = db_.call([&] {
                    auto s = c_.prepare("SELECT c.text FROM chunks c JOIN files f ON f.id=c.file_id WHERE f.project_id=? AND f.path=? AND c.first_line=? LIMIT 1");
                    s.bindAll(project_, r.file, r.line);
                    return s.step() ? s.text(0) : std::string{};
                });
                add("chiamata, " + relative(r.file) + ":" + std::to_string(r.line), full.size() <= 900 && !full.empty() ? full : r.text + ";", r.file + ":" + std::to_string(r.line));
                ++n;
            }
        }
        std::vector<std::string> callers;
        for (const auto& r : rows("SELECT f.path,c.caller,'',0 FROM calls c JOIN files f ON f.id=c.file_id WHERE f.project_id=? AND c.callee=? LIMIT 8", fn->name)) callers.push_back(r.title + " (" + relative(r.file) + ")");
        if (!callers.empty()) add(fn->name + " è chiamata da", "// " + util::join(callers, ", ") + "\n");
    }
    // 3. Header del progetto inclusi: firme di classi e funzioni.
    for (const auto& i : f.includes) {
        if (i.system || st.stop_requested()) continue;
        const auto name = i.target.substr(i.target.rfind('/') == std::string::npos ? 0 : i.target.rfind('/') + 1);
        for (const auto& r : rows("SELECT f.path,c.title,c.text,c.first_line FROM chunks c JOIN files f ON f.id=c.file_id JOIN symbols s ON s.file_id=f.id AND s.first_line=c.first_line AND s.kind IN('class','struct') "
                                  "WHERE f.project_id=? AND f.path LIKE '%/' || ? ORDER BY c.first_line LIMIT 4", name))
            add("header incluso, " + relative(r.file) + ":" + std::to_string(r.line), clip(r.text, 1600), r.file + ":" + std::to_string(r.line));
    }
    // 4. Codice simile nel resto del progetto.
    if (!st.stop_requested())
        for (const auto& h : search(std::string(util::linesOf(f.snapshot->text, q.firstLine, std::min(q.lastLine, q.firstLine + 150))), 5, path, st))
            add("codice affine, " + relative(h.file) + ":" + std::to_string(h.firstLine), clip(h.text, 1800), h.file + ":" + std::to_string(h.firstLine));
    // 5. Configurazione di compilazione, struttura e convenzioni.
    for (const auto& r : rows("SELECT f.path,c.title,c.text,c.first_line FROM chunks c JOIN files f ON f.id=c.file_id WHERE f.project_id=? AND f.path LIKE '%/CMakeLists.txt' AND c.first_line=1 AND ?<>'' ORDER BY length(f.path) LIMIT 1", "x"))
        add(relative(r.file), clip(r.text, 900));
    const auto dirs = db_.call([&] {
        std::set<std::string> d;
        auto s = c_.prepare("SELECT path FROM files WHERE project_id=?");
        s.bind(1, project_);
        while (s.step()) { const auto r = relative(s.text(0)); if (const auto p = r.rfind('/'); p != std::string::npos) d.insert(r.substr(0, p)); }
        std::vector<std::string> v(d.begin(), d.end());
        if (v.size() > 40) v.resize(40);
        return v;
    });
    if (!dirs.empty()) add("directory del progetto", "// " + util::join(dirs, ", ") + "\n");
    const auto conv = conventions();
    std::vector<std::string> c;
    for (const auto& [kind, styles] : conv.naming) if (const auto d = conv.dominant(kind); !d.empty()) c.push_back(kind + ": " + d);
    if (conv.smartPointers > 4 * conv.rawNew && conv.smartPointers >= 10) c.push_back("smart pointer invece di new");
    if (!c.empty()) add("convenzioni del progetto", "// " + util::join(c, ", ") + "\n");
    return out;
}
std::map<std::string, Twin> ContextManager::duplicates(const ParsedFile& f) {
    return db_.call([&] {
        std::map<std::string, Twin> out;
        auto s = c_.prepare("SELECT s.qualified,f.path,s.first_line FROM symbols s JOIN files f ON f.id=s.file_id WHERE f.project_id=? AND s.body_hash=? AND f.path<>? LIMIT 1");
        for (const auto& x : f.functions) {
            if (x.bodyHash.empty()) continue;
            s.bindAll(project_, x.bodyHash, f.snapshot->path);
            if (s.step()) out[x.qualified] = {s.text(0), s.text(1), static_cast<int>(s.integer(2))};
            s.reset();
        }
        return out;
    });
}
analyzer::ConventionProfile ContextManager::conventions() {
    return db_.call([&] {
        analyzer::ConventionProfile p;
        auto s = c_.prepare("SELECT kind,value,SUM(occurrences) FROM patterns WHERE project_id=? GROUP BY kind,value");
        s.bind(1, project_);
        while (s.step()) {
            const auto kind = s.text(0), value = s.text(1);
            const auto n = static_cast<int>(s.integer(2));
            if (kind.starts_with("naming.")) p.naming[kind.substr(7)][value] = n;
            else if (kind == "ownership") (value == "raw_new" ? p.rawNew : p.smartPointers) = n;
        }
        return p;
    });
}
} // namespace hc::context
