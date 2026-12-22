#include "patch/patch_engine.h"

#include <algorithm>

#include "utils/file_util.h"
#include "utils/hash.h"
#include "utils/string_util.h"

namespace hc::patch {
namespace {
/// Posizioni in cui block compare in text a partire dall'inizio di una riga.
std::vector<std::size_t> lineMatches(std::string_view text, std::string_view block) {
    std::vector<std::size_t> out;
    if (block.empty()) return out;
    for (auto p = text.find(block); p != std::string_view::npos; p = text.find(block, p + 1)) {
        const auto end = p + block.size();
        const bool starts = p == 0 || text[p - 1] == '\n';
        const bool ends = end == text.size() || block.back() == '\n' || text[end] == '\n' || text[end] == '\r';
        if (starts && ends) out.push_back(p);
    }
    return out;
}
} // namespace

std::optional<std::string> propose(const std::string& text, const Suggestion& s) {
    if (!s.hasPatch()) return std::nullopt;
    const auto matches = lineMatches(text, s.affectedCode);
    if (matches.empty()) return std::nullopt;
    auto at = matches.front();
    if (matches.size() > 1) {
        const auto original = util::offsetOfLine(text, s.line);
        // Più copie uguali: è sicura solo quella nella posizione analizzata e su testo invariato.
        if (!s.snapshot || s.snapshot->text != text || std::find(matches.begin(), matches.end(), original) == matches.end()) return std::nullopt;
        at = original;
    }
    auto out = text;
    out.replace(at, s.affectedCode.size(), s.alternativeCode);
    return out;
}

std::optional<std::string> rebase(const ApprovedPatch& p, const std::string& current) {
    if (current == p.base) return p.result;
    const auto d = diffLines(p.base, p.result);
    constexpr std::size_t kContext = 2;
    auto text = current;
    for (int h = 0; h < d.hunkCount; ++h) {
        std::size_t b = 0;
        while (d.lines[b].hunk != h) ++b;
        auto e = b;
        while (e < d.lines.size() && d.lines[e].hunk == h) ++e;
        std::string before, after, removed, added;
        for (std::size_t i = b > kContext ? b - kContext : 0; i < b; ++i) if (d.lines[i].op == LineOp::Equal) before += d.lines[i].text; else before.clear();
        for (std::size_t i = e; i < std::min(d.lines.size(), e + kContext) && d.lines[i].op == LineOp::Equal; ++i) after += d.lines[i].text;
        for (auto i = b; i < e; ++i) (d.lines[i].op == LineOp::Removed ? removed : added) += d.lines[i].text;
        const auto m = lineMatches(text, before + removed + after);
        if (m.size() != 1) return std::nullopt;
        text.replace(m[0] + before.size(), removed.size(), added);
    }
    return text;
}

PatchEngine::PatchEngine(std::filesystem::path root, std::filesystem::path backups) : root_(std::move(root)), backups_(std::move(backups)) {}

ApplyResult PatchEngine::apply(const ApprovedPatch& p) const {
    ApplyResult r;
    const auto file = util::toPath(p.path);
    if (!util::isInside(root_, file)) { r.message = "Il file non appartiene al progetto: modifica non applicata."; return r; }
    const auto current = util::readFile(file);
    if (!current) { r.message = "File non leggibile: " + p.path; return r; }
    const auto next = rebase(p, *current);
    if (!next) { r.message = "Conflitto in " + util::fromPath(file.filename()) + ": il codice è cambiato dopo l'approvazione. Nessuna modifica scritta."; return r; }
    if (*next == *current) { r.message = "La modifica è già presente nel file."; return r; }
    try {
        r.beforeHash = util::sha256(*current);
        r.afterHash = util::sha256(*next);
        const auto backup = backups_ / (std::to_string(nowSeconds()) + "-" + r.beforeHash.substr(0, 12)) / file.filename();
        util::writeFileAtomic(backup, *current);
        if (util::readFile(backup) != current) { r.message = "Copia di sicurezza non verificata: modifica non applicata."; return r; }
        r.backupPath = util::fromPath(backup);
        // L'editor potrebbe aver salvato mentre si preparava la copia.
        if (util::readFile(file) != current) { r.message = "Il file è cambiato in questo momento: riprova."; return r; }
        util::writeFileAtomic(file, *next);
        if (util::readFile(file) != next) { r.message = "Il contenuto scritto non corrisponde. La versione originale è in " + r.backupPath; return r; }
    } catch (const std::exception& e) { r.message = std::string("Modifica non applicata: ") + e.what(); return r; }
    r.ok = true;
    r.message = "Modifica applicata a " + util::fromPath(file.filename()) + ".";
    return r;
}
ApplyResult PatchEngine::rollback(const std::string& path, const std::string& backup, const std::string& afterHash) const {
    ApplyResult r;
    const auto file = util::toPath(path);
    if (!util::isInside(root_, file) || !util::isInside(backups_, util::toPath(backup))) { r.message = "Percorso non ammesso."; return r; }
    const auto current = util::readFile(file), saved = util::readFile(util::toPath(backup));
    if (!saved) { r.message = "La copia di sicurezza non esiste più."; return r; }
    if (!current || util::sha256(*current) != afterHash) { r.message = "Il file è stato modificato dopo la patch: ripristino annullato per non perdere il tuo lavoro. Copia originale in " + backup; return r; }
    try { util::writeFileAtomic(file, *saved); }
    catch (const std::exception& e) { r.message = std::string("Ripristino non riuscito: ") + e.what(); return r; }
    r.ok = true;
    r.beforeHash = afterHash;
    r.afterHash = util::sha256(*saved);
    r.message = "Ripristinata la versione precedente di " + util::fromPath(file.filename()) + ".";
    return r;
}
} // namespace hc::patch
