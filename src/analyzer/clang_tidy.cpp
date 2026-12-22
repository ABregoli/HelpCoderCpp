#include "analyzer/clang_tidy.h"

#include <algorithm>
#include <regex>
#include <set>

#include <nlohmann/json.hpp>

#include "utils/file_util.h"
#include "utils/hash.h"
#include "utils/process.h"
#include "utils/string_util.h"

namespace hc::analyzer {
namespace fs = std::filesystem;
namespace {
Category categoryOf(const std::string& check, bool error) {
    const auto has = [&](std::string_view s) { return check.find(s) != std::string::npos; };
    if (error) return Category::Syntax;
    if (has("unused")) return Category::Redundancy;
    if (has("concurrency") || has("thread") || has("spuriously-wake")) return Category::Concurrency;
    if (has("security") || check.starts_with("cert-")) return Category::Security;
    if (has("NewDelete") || has("Malloc") || has("use-after-move") || has("StackAddress") || has("dangling") || has("owning-memory")) return Category::Memory;
    if (check.starts_with("performance-")) return Category::Performance;
    if (check.starts_with("modernize-") || check.starts_with("readability-") || check.starts_with("google-") || check.starts_with("llvm-")) return Category::Convention;
    return Category::Bug;
}
/// Cartelle da cui il progetto include di solito i propri header, senza database di compilazione.
std::vector<std::string> fallbackFlags(const fs::path& root, const std::string& file) {
    std::vector<std::string> f{"--", "-xc++", "-std=c++20", "-I" + util::fromPath(root)};
    for (const char* d : {"include", "src"}) { std::error_code ec; if (fs::is_directory(root / d, ec)) f.push_back("-I" + util::fromPath(root / d)); }
    f.push_back("-I" + util::fromPath(util::toPath(file).parent_path()));
    return f;
}
/// Rimuove la sovrapposizione temporanea all'uscita.
struct Scratch {
    fs::path dir;
    explicit Scratch(fs::path d) : dir(std::move(d)) { fs::create_directories(dir); }
    ~Scratch() { std::error_code ec; fs::remove_all(dir, ec); }
    Scratch(const Scratch&) = delete;
    Scratch& operator=(const Scratch&) = delete;
};
} // namespace

fs::path findCompileDatabase(const fs::path& root) {
    std::error_code ec;
    std::vector<fs::path> dirs{root};
    const auto collect = [&](const fs::path& p) { for (fs::directory_iterator it(p, ec), end; !ec && it != end; it.increment(ec)) if (it->is_directory(ec)) dirs.push_back(it->path()); };
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        const auto name = util::toLower(util::fromPath(it->path().filename()));
        if (name.starts_with("build") || name.starts_with("cmake-build") || name == "out") { dirs.push_back(it->path()); if (name == "out") collect(it->path() / "build"); else collect(it->path()); }
    }
    fs::path best;
    fs::file_time_type newest{};
    for (const auto& d : dirs) {
        const auto f = d / "compile_commands.json";
        std::error_code e;
        const auto t = fs::last_write_time(f, e);
        if (!e && (best.empty() || t > newest)) { best = d; newest = t; }
    }
    return best;
}

std::vector<Suggestion> parseClangTidy(const std::string& output, const SnapshotPtr& snap, const std::string& language, std::string* note) {
    static const std::regex head(R"(^(.*?):(\d+):(\d+): (warning|error|fatal error): (.*?)(?: \[([^\]]+)\])?$)");
    std::vector<Suggestion> out;
    std::set<std::string> seen;
    bool missingHeader = false;
    const bool it = language != "en";
    for (const auto& line : util::splitLines(output)) {
        if (line.size() > 4000) continue;
        std::smatch m;
        if (!std::regex_match(line, m, head)) continue;
        const std::string message = m[5];
        if (message.find("file not found") != std::string::npos) {
            missingHeader = true;
            if (note) *note = (it ? "clang-tidy non trova un header: " : "clang-tidy cannot find a header: ") + message + (it ? ". Genera compile_commands.json (CMAKE_EXPORT_COMPILE_COMMANDS=ON) per l'analisi completa." : ". Generate compile_commands.json for full analysis.");
            continue;
        }
        if (util::normalizePath(util::toPath(m[1].str())) != snap->path) continue;
        const bool error = m[4] != "warning";
        const std::string check = util::split(m[6].str(), ',').empty() ? "clang-diagnostic-error" : util::split(m[6].str(), ',').front();
        const int row = std::stoi(m[2]);
        if (!seen.insert(check + ":" + std::to_string(row)).second) continue;
        Suggestion s;
        s.ruleId = check;
        s.origin = Origin::Clang;
        s.category = categoryOf(check, error);
        s.severity = error ? Severity::Error : s.category == Category::Convention || s.category == Category::Redundancy ? Severity::Info : s.category == Category::Performance ? Severity::Improvement : Severity::Warning;
        s.title = message;
        s.description = message;
        s.reason = it ? (error ? "Errore del compilatore Clang: il codice così non compila." : "Segnalato da clang-tidy con il controllo " + check + ", basato sui tipi e sul flusso del programma.")
                      : (error ? "Clang compiler error: the code does not compile." : "Reported by clang-tidy check " + check + ", based on types and program flow.");
        s.solution = it ? "Correggere il punto indicato. \"Approfondisci\" chiede al modello locale una spiegazione e una possibile correzione." : "Fix the reported spot. \"Approfondisci\" asks the local model for an explanation.";
        s.filePath = snap->path;
        s.snapshot = snap;
        s.line = s.endLine = row;
        s.affectedCode = std::string(util::linesOf(snap->text, row, row));
        s.detectedAt = nowSeconds();
        out.push_back(std::move(s));
    }
    // Senza un header molti errori sono conseguenze: restano solo gli avvisi.
    if (missingHeader) std::erase_if(out, [](const Suggestion& s) { return s.severity == Severity::Error; });
    return out;
}

namespace {
/// Visual Studio non aggiunge clang-tidy al PATH: se è indicato solo il nome si cerca nelle cartelle abituali.
std::string locate(const std::string& executable) {
#ifdef _WIN32
    if (executable == "clang-tidy" || executable == "clang-tidy.exe") {
        std::error_code ec;
        for (const char* vs : {"Community", "Professional", "Enterprise", "BuildTools"})
            for (const char* root : {"C:/Program Files", "C:/Program Files (x86)"})
                if (const auto p = fs::path(root) / "Microsoft Visual Studio/2022" / vs / "VC/Tools/Llvm/x64/bin/clang-tidy.exe"; fs::exists(p, ec)) return util::fromPath(p);
        if (const fs::path p = "C:/Program Files/LLVM/bin/clang-tidy.exe"; fs::exists(p, ec)) return util::fromPath(p);
    }
#endif
    return executable;
}
} // namespace

ClangTidyResult runClangTidy(const SnapshotPtr& snap, const ClangTidyOptions& o, std::stop_token st) {
    ClangTidyResult r;
    Scratch scratch(o.scratchDir / ("tidy-" + util::sha256(snap->path + snap->hash).substr(0, 16)));
    // Il contenuto analizzato si sovrappone al file reale in un filesystem virtuale di Clang.
    const auto copy = scratch.dir / "contenuto.cpp";
    util::writeFileAtomic(copy, snap->text);
    const auto path = util::toPath(snap->path);
    const nlohmann::json overlay{{"version", 0}, {"case-sensitive", "false"}, {"use-external-names", "false"},
                                 {"roots", {{{"name", util::fromPath(path.parent_path())}, {"type", "directory"},
                                             {"contents", {{{"name", util::fromPath(path.filename())}, {"type", "file"}, {"external-contents", util::fromPath(copy)}}}}}}}};
    const auto overlayFile = scratch.dir / "overlay.yaml";
    util::writeFileAtomic(overlayFile, overlay.dump());  // JSON è un sottoinsieme di YAML
    std::vector<std::string> args{locate(o.executable), "--quiet", "--vfsoverlay=" + util::fromPath(overlayFile)};
    bool config = false;
    std::error_code ec;
    for (auto d = path.parent_path(); util::isInside(o.projectRoot, d); d = d.parent_path()) { if (fs::exists(d / ".clang-tidy", ec)) { config = true; break; } if (d == d.parent_path()) break; }
    if (!config && !o.checks.empty()) args.push_back("--checks=" + o.checks);
    const auto db = findCompileDatabase(o.projectRoot);
    if (!db.empty()) args.push_back("-p=" + util::fromPath(db));
    args.push_back(snap->path);
    if (db.empty()) for (auto& f : fallbackFlags(o.projectRoot, snap->path)) args.push_back(std::move(f));
    util::ProcessResult p;
    try { p = util::runProcess(args, o.projectRoot, std::chrono::seconds(o.timeoutSeconds), st); }
    catch (const std::exception&) {
        r.available = false;
        r.note = o.language != "en" ? "clang-tidy non trovato: le sue verifiche sono sospese. Installa \"Strumenti Clang C++ per Windows\" di Visual Studio o indica il percorso nelle impostazioni."
                                    : "clang-tidy not found: its checks are suspended. Install the Visual Studio Clang tools or set its path in the settings.";
        return r;
    }
    r.cancelled = p.cancelled;
    if (p.timedOut) r.note = o.language != "en" ? "clang-tidy ha superato il tempo massimo" : "clang-tidy timed out";
    if (!p.cancelled && !p.timedOut) r.suggestions = parseClangTidy(p.output, snap, o.language, &r.note);
    return r;
}
} // namespace hc::analyzer
