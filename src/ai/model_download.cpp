#include "ai/model_download.h"

#include <thread>

#include "ai/backend.h"
#include "utils/file_util.h"
#include "utils/hash.h"
#include "utils/logging.h"
#include "utils/process.h"
#ifdef _WIN32
#include <array>
#include <windows.h>
#endif

namespace fs = std::filesystem;
namespace hc::ai {
namespace {
using namespace std::chrono_literals;
using Kind = AiError::Kind;
constexpr std::uintmax_t kSpareBytes = 512u * 1024 * 1024;

std::string curlProgram() {
#ifdef _WIN32
    // Quello di Windows, non uno trovato nel PATH.
    std::array<wchar_t, MAX_PATH> dir{};
    GetSystemDirectoryW(dir.data(), static_cast<UINT>(dir.size()));
    const auto p = fs::path(dir.data()) / "curl.exe";
    std::error_code ec;
    if (!fs::exists(p, ec)) throw AiError(Kind::NotStarted, "Questa versione di Windows non comprende curl. Scarica il modello dal browser e selezionalo con Sfoglia.");
    return util::fromPath(p);
#else
    return "curl";
#endif
}
std::uintmax_t sizeOf(const fs::path& p) { std::error_code ec; const auto n = fs::file_size(p, ec); return ec ? 0 : n; }
RemoteModel qwen(const char* id, const char* size, const char* note, const char* revision, const char* file, const char* sha, std::uintmax_t bytes) {
    const auto page = "https://huggingface.co/Qwen/Qwen2.5-Coder-" + std::string(size) + "-Instruct-GGUF";
    return {id, "Qwen2.5-Coder " + std::string(size), note, page, page + "/resolve/" + revision + "/" + file, file, sha, bytes};
}
} // namespace

const std::vector<RemoteModel>& modelCatalog() {
    static const std::vector<RemoteModel> models{
        qwen("qwen2.5-coder-1.5b", "1.5B", "circa 2 GB liberi; veloce, ma sbaglia spesso", "f86cb2c1fa58255f8052cc32aeede1b7482d4361", "qwen2.5-coder-1.5b-instruct-q4_k_m.gguf",
             "cc324af070c2ecbfd324a30884d2f951a7ff756aba85cb811a6ec436933bb046", 1117320768u),
        qwen("qwen2.5-coder-7b", "7B", "circa 6 GB liberi; consigliato", "13fb94bfda8c8cf22497dc57b78f391a9acb426a", "qwen2.5-coder-7b-instruct-q4_k_m.gguf",
             "509287f78cb4d4cf6b3843734733b914b2c158e43e22a7f4bf5e963800894d3c", 4683073536u),
        qwen("qwen2.5-coder-14b", "14B", "circa 11 GB liberi; più preciso, lento senza scheda grafica", "d0a692ef765eefbf2fabb130b3cb2e8917e3d225", "qwen2.5-coder-14b-instruct-q4_k_m.gguf",
             "c1e659736d89ac1065fb495330fb824d94001974a4bfa78e7270e43476a8d940", 8988110272u)};
    return models;
}

fs::path downloadModel(const RemoteModel& m, const DownloadOptions& o, const std::function<void(const DownloadProgress&)>& progress, std::stop_token st) {
    const auto target = o.folder / util::toPath(m.file);
    auto part = target;
    part += ".part";
    std::error_code ec;
    fs::create_directories(o.folder, ec);
    fs::create_directories(o.logFile.parent_path(), ec);
    if (!fs::is_directory(o.folder, ec)) throw AiError(Kind::NotStarted, "Impossibile creare la cartella " + util::fromPath(o.folder));
    const auto verify = [&](const fs::path& p) {
        progress({m.bytes, true});
        const auto sum = util::sha256File(p, st);
        if (st.stop_requested()) throw AiError(Kind::Cancelled, "Operazione annullata");
        return sum == m.sha256;
    };
    if (sizeOf(target) == m.bytes && verify(target)) return target;

    if (sizeOf(part) > m.bytes) fs::remove(part, ec);
    if (const auto have = sizeOf(part); have < m.bytes) {
        const auto space = fs::space(o.folder, ec);
        if (!ec && space.available < m.bytes - have + kSpareBytes) throw AiError(Kind::NotStarted, "Spazio insufficiente su disco per il modello in " + util::fromPath(o.folder));
        log::get()->info("[AI] scarico {}", m.url);
        // -q: nessuna configurazione personale di curl. Il collegamento fermo per 60 secondi viene chiuso.
        std::unique_ptr<util::ChildProcess> curl;
        try {
            curl = std::make_unique<util::ChildProcess>(std::vector<std::string>{curlProgram(), "-q", "--fail", "--location", "--silent", "--show-error", "--proto", o.protocols, "--proto-redir", o.protocols,
                "--connect-timeout", "20", "--speed-limit", "1", "--speed-time", "60", "--continue-at", "-", "--output", util::fromPath(part), m.url}, o.logFile);
        } catch (const std::runtime_error& e) { throw AiError(Kind::NotStarted, std::string("Scaricamento non avviato: ") + e.what()); }
        while (curl->running()) {
            if (st.stop_requested()) throw AiError(Kind::Cancelled, "Scaricamento interrotto. Riprenderà da dove è arrivato.");
            progress({sizeOf(part), false});
            std::this_thread::sleep_for(300ms);
        }
        if (curl->exitCode() != 0) {
            auto why = util::readFile(o.logFile).value_or("");
            why = why.substr(0, why.find_first_of("\r\n"));
            throw AiError(Kind::Unreachable, "Scaricamento non riuscito" + (why.empty() ? "" : ": " + why) + ". Riprova: riprenderà da dove è arrivato.");
        }
    }
    if (sizeOf(part) != m.bytes || !verify(part)) {
        fs::remove(part, ec);
        throw AiError(Kind::BadResponse, "Il file scaricato non corrisponde al modello pubblicato ed è stato eliminato. Riprova.");
    }
    fs::rename(part, target, ec);
    if (ec) throw AiError(Kind::NotStarted, "Impossibile salvare " + util::fromPath(target) + ": il file è in uso");
    return target;
}
} // namespace hc::ai
