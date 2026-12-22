#include "ai/llama_server.h"

#include <array>
#include <fstream>
#include <thread>

#include "ai/backend.h"
#include "ai/local_http.h"
#include "utils/file_util.h"
#include "utils/logging.h"
#include "utils/string_util.h"

namespace fs = std::filesystem;
namespace hc::ai {
namespace {
using namespace std::chrono_literals;
using Kind = AiError::Kind;
constexpr auto kLoadLimit = 15min;
constexpr auto kRestartPause = 60s;   ///< se si interrompe prima, non si riavvia da solo
#ifdef _WIN32
constexpr const char* kProgram = "llama-server.exe";
constexpr char kPathSeparator = ';';
#else
constexpr const char* kProgram = "llama-server";
constexpr char kPathSeparator = ':';
#endif

bool isFile(const fs::path& p) { std::error_code ec; return fs::is_regular_file(p, ec); }
} // namespace

std::string locateLlamaServer(const std::string& configured) {
    const auto given = util::toPath(configured);
    std::error_code ec;
    if (given.has_parent_path()) {
        if (fs::is_directory(given, ec)) {
            for (const auto& p : {given / kProgram, given / "bin" / kProgram}) if (isFile(p)) return util::fromPath(p);
            return {};
        }
        return isFile(given) ? util::fromPath(given) : std::string{};
    }
    for (const auto& dir : util::split(util::fromPath(util::environmentPath("PATH").value_or("")), kPathSeparator)) {
        // Le voci relative dipenderebbero dalla cartella corrente.
        const auto d = util::toPath(dir);
        if (d.is_absolute() && isFile(d / kProgram)) return util::fromPath(d / kProgram);
    }
    for (const auto& p : {util::executableDir() / kProgram, util::executableDir() / "llama.cpp" / kProgram}) if (isFile(p)) return util::fromPath(p);
#ifdef _WIN32
    // winget aggiorna il PATH, ma i programmi già aperti non lo vedono.
    if (const auto local = util::environmentPath("LOCALAPPDATA"))
        for (fs::directory_iterator it(*local / "Microsoft" / "WinGet" / "Packages", ec), end; !ec && it != end; it.increment(ec)) {
            if (!util::toLower(util::fromPath(it->path().filename())).starts_with("ggml.llamacpp")) continue;
            std::error_code inner;
            for (fs::recursive_directory_iterator f(it->path(), inner), last; !inner && f != last; f.increment(inner))
                if (util::toLower(util::fromPath(f->path().filename())) == kProgram) return util::fromPath(f->path());
        }
#endif
    return {};
}

std::string LlamaServer::modelName() const { return util::fromPath(util::toPath(options_.model).stem()); }
bool LlamaServer::ready() const { std::lock_guard l(mutex_); return ready_ && process_ && process_->running(); }

void LlamaServer::checkModel() const {
    if (options_.model.empty()) throw AiError(Kind::NotStarted, "Scegli il file del modello (.gguf) nelle impostazioni, scheda Modello AI");
    const auto p = util::toPath(options_.model);
    if (!isFile(p)) throw AiError(Kind::NotStarted, "File del modello non trovato: " + options_.model);
    std::array<char, 4> magic{};
    std::ifstream(p, std::ios::binary).read(magic.data(), magic.size());
    if (std::string_view(magic.data(), magic.size()) != "GGUF") throw AiError(Kind::NotStarted, "Il file scelto non è un modello GGUF: " + options_.model);
}
void LlamaServer::launch() {
    process_.reset();
    ready_ = false;
    checkModel();
    const auto program = locateLlamaServer(options_.server);
    if (program.empty()) throw AiError(Kind::NotStarted, "llama-server non trovato. Installa llama.cpp con «winget install llama.cpp» oppure indica il programma nelle impostazioni");
    const auto port = std::to_string(freeLocalPort());
    url_ = "http://127.0.0.1:" + port;
    std::error_code ec;
    fs::create_directories(options_.logFile.parent_path(), ec);
    log::get()->info("[AI] avvio {} con {} sulla porta {}", program, options_.model, port);
    // Una sola richiesta alla volta: il contesto resta tutto a disposizione.
    try {
        process_ = std::make_unique<util::ChildProcess>(std::vector<std::string>{program, "-m", options_.model, "--host", "127.0.0.1", "--port", port,
                                                                                 "-c", std::to_string(options_.contextSize), "-np", "1"}, options_.logFile);
    } catch (const std::exception& e) { throw AiError(Kind::NotStarted, std::string("llama-server non parte: ") + e.what()); }
    started_ = std::chrono::steady_clock::now();
}
std::string LlamaServer::failure(const std::string& what) const {
    std::string cause;
    if (const auto text = util::readFile(options_.logFile))
        for (const auto& line : util::split(*text, '\n')) {
            const auto low = util::toLower(line);
            // Il primo errore è la causa, i successivi le conseguenze.
            if (low.find("error") != std::string::npos || low.find("failed") != std::string::npos) { cause = std::string(util::trim(line)).substr(0, 200); break; }
        }
    return what + (cause.empty() ? "" : ": " + util::sanitizeUtf8(cause)) + ". Dettagli in " + util::fromPath(options_.logFile);
}
std::string LlamaServer::ensureReady(std::stop_token st, bool retry) {
    std::lock_guard serial(starting_);
    std::unique_lock lock(mutex_);
    const auto fail = [&](const std::string& what) -> AiError { process_.reset(); ready_ = false; error_ = what; log::get()->error("[AI] {}", what); return {Kind::NotStarted, what}; };
    if (ready_ && process_->running()) return url_;
    if (ready_ && !retry && std::chrono::steady_clock::now() - started_ < kRestartPause) throw fail(failure("llama-server si è interrotto"));
    if (!error_.empty() && !retry) throw AiError(Kind::NotStarted, error_);
    if (ready_ || !process_) {
        error_.clear();
        try { launch(); } catch (const AiError& e) { error_ = e.what(); throw; }
    }
    const LocalHttp http(url_, 5);
    for (;;) {
        if (st.stop_requested()) throw AiError(Kind::Cancelled, "Richiesta annullata");
        if (!process_->running()) throw fail(failure("llama-server non ha caricato il modello"));
        if (std::chrono::steady_clock::now() - started_ > kLoadLimit) throw fail(failure("Il caricamento del modello è durato troppo"));
        lock.unlock();
        bool up = false;
        try { http.get("/health", st); up = true; }
        catch (const AiError& e) { if (e.kind == Kind::Cancelled) throw; }  // durante il caricamento risponde 503
        if (!up) std::this_thread::sleep_for(200ms);
        lock.lock();
        if (up && process_->running()) break;
    }
    ready_ = true;
    log::get()->info("[AI] {} caricato in {} s", modelName(), std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - started_).count());
    return url_;
}
} // namespace hc::ai
