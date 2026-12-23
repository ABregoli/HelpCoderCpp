#include "ai/llama_model.h"

#include <gguf.h>
#include <ggml-cpu.h>
#include <llama.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <limits>
#include <mutex>
#include <semaphore>
#include <thread>

#include "ai/schema_grammar.h"
#include "utils/file_util.h"
#include "utils/logging.h"
#include "utils/string_util.h"

namespace fs = std::filesystem;
namespace hc::ai {
namespace {
using namespace std::chrono_literals;
using Kind = AiError::Kind;
constexpr std::uint32_t kBatch = 512;
/// Token riservati ai completamenti, oltre al contesto scelto dall'utente.
constexpr int kCompletionContext = 2560;
constexpr std::size_t kCompletionAfter = 320, kCompletionExtra = 640;

template <auto F> struct Deleter { template <class T> void operator()(T* p) const { F(p); } };
using ModelPtr = std::unique_ptr<llama_model, Deleter<llama_model_free>>;
using ContextPtr = std::unique_ptr<llama_context, Deleter<llama_free>>;
using SamplerPtr = std::unique_ptr<llama_sampler, Deleter<llama_sampler_free>>;
using BatchPtr = std::unique_ptr<llama_batch_ext, Deleter<llama_batch_ext_free>>;
using PoolPtr = std::unique_ptr<ggml_threadpool, Deleter<ggml_threadpool_free>>;
using GgufPtr = std::unique_ptr<gguf_context, Deleter<gguf_free>>;

/// Messaggi di llama.cpp, unici per tutto il processo: vanno nel log; il primo errore spiega un caricamento fallito.
class Messages {
public:
    static Messages& instance() { static Messages m; return m; }
    void clear() { std::lock_guard l(mutex_); error_.clear(); }
    std::string error() const { std::lock_guard l(mutex_); return error_; }
private:
    Messages() {
        llama_log_set([](ggml_log_level level, const char* text, void* self) { static_cast<Messages*>(self)->add(level, text); }, this);
        // Vulkan lo avvia findGpus() quando serve.
#ifdef _WIN32
        _putenv_s("GGML_DISABLE_VULKAN", "1");
#else
        setenv("GGML_DISABLE_VULKAN", "1", 1);
#endif
        llama_backend_init();
    }
    void add(ggml_log_level level, const char* text) {
        const auto line = util::sanitizeUtf8(util::trim(text));
        if (line.empty() || line == ".") return;
        if (level != GGML_LOG_LEVEL_ERROR) { log::get()->trace("[llama] {}", line); return; }
        // Anche un annullamento produce errori qui; quelli veri arrivano nel log con l'operazione non riuscita.
        log::get()->debug("[llama] {}", line);
        std::lock_guard l(mutex_);
        if (error_.empty()) error_ = line.substr(0, 200);
    }
    mutable std::mutex mutex_;
    std::string error_;
};

/// Il permesso di tenere un modello in memoria.
class MemorySlot {
public:
    bool acquire(const std::stop_token& st) {
        while (!owned_ && !st.stop_requested()) owned_ = semaphore().try_acquire_for(50ms);
        return owned_;
    }
    MemorySlot() = default;
    ~MemorySlot() { if (owned_) semaphore().release(); }
    MemorySlot(const MemorySlot&) = delete;
    MemorySlot& operator=(const MemorySlot&) = delete;
private:
    static std::binary_semaphore& semaphore() { static std::binary_semaphore s{1}; return s; }
    bool owned_ = false;
};

/// Dati del file che servono prima di caricarlo.
struct ModelFacts { std::uint64_t bytes = 0, embedding = 0, heads = 0, cacheHeads = 0; int layers = 0, trainedContext = 0; };
ModelFacts readFacts(const std::string& file) {
    if (file.empty()) throw AiError(Kind::NotStarted, "Scegli il file del modello (.gguf) nelle impostazioni, scheda Modello AI");
    const auto path = util::toPath(file);
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) throw AiError(Kind::NotStarted, "File del modello non trovato: " + file);
    std::array<char, 4> magic{};
    std::ifstream(path, std::ios::binary).read(magic.data(), magic.size());
    if (std::string_view(magic.data(), magic.size()) != "GGUF") throw AiError(Kind::NotStarted, "Il file scelto non è un modello GGUF: " + file);
    const GgufPtr g(gguf_init_from_file(file.c_str(), {true, nullptr}));
    if (!g) throw AiError(Kind::NotStarted, "Il file del modello è danneggiato o incompleto: " + file);
    const auto arch = gguf_find_key(g.get(), "general.architecture");
    const std::string prefix = arch >= 0 && gguf_get_kv_type(g.get(), arch) == GGUF_TYPE_STRING ? gguf_get_val_str(g.get(), arch) : "";
    const auto number = [&](const char* key) -> std::uint32_t {
        const auto id = gguf_find_key(g.get(), (prefix + key).c_str());
        return id >= 0 && gguf_get_kv_type(g.get(), id) == GGUF_TYPE_UINT32 ? gguf_get_val_u32(g.get(), id) : 0;
    };
    ModelFacts f;
    f.bytes = fs::file_size(path, ec);
    f.layers = static_cast<int>(number(".block_count"));
    f.trainedContext = static_cast<int>(number(".context_length"));
    f.embedding = number(".embedding_length");
    f.heads = number(".attention.head_count");
    f.cacheHeads = number(".attention.head_count_kv");
    if (!f.cacheHeads) f.cacheHeads = f.heads;
    return f;
}

} // namespace

std::size_t completeUtf8(std::string_view s) noexcept {
    // Si cerca l'inizio dell'ultimo carattere: è al massimo quattro byte prima della fine.
    for (std::size_t back = 1; back <= std::min<std::size_t>(4, s.size()); ++back) {
        const auto c = static_cast<unsigned char>(s[s.size() - back]);
        if ((c & 0xC0) == 0x80) continue;
        const std::size_t length = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 1;
        return length > back ? s.size() - back : s.size();
    }
    return s.size();
}

struct LlamaModel::Impl {
    enum class State { Idle, Loading, Ready, Failed };

    explicit Impl(Options o) : options(std::move(o)) {}

    void load(std::stop_token st);
    /// Lascia context vuoto se non riesce.
    void open(const std::stop_token& st, const ModelFacts& facts, const std::vector<Gpu>& gpus, const GpuPlan& plan);
    /// Una prima elaborazione vera: compila gli shader e mostra subito se la scheda funziona.
    bool warmUp();
    [[nodiscard]] DeviceInfo describe(const std::vector<Gpu>& gpus, const GpuPlan& plan, int layers) const;
    void set(State s, std::string why, DeviceInfo where = {}) {
        { std::lock_guard l(mutex); state = s; error = std::move(why); device = std::move(where); }
        changed.notify_all();
    }
    /// Attende il turno per usare il modello.
    std::unique_lock<std::timed_mutex> use(const std::stop_token& st) {
        std::unique_lock lock(running, std::defer_lock);
        while (!lock.try_lock_for(50ms)) if (st.stop_requested()) break;
        return lock;
    }
    using Turn = std::unique_lock<std::timed_mutex>;
    /// Una conversazione indipendente dentro lo stesso contesto.
    struct Lane {
        llama_seq_id id = 0;
        std::vector<llama_token> cached;  ///< token già letti e ancora nel contesto
    };
    std::vector<llama_token> tokenize(const std::vector<Message>& messages) const;
    std::vector<llama_token> tokenize(const std::string& text, bool special) const;
    std::vector<llama_token> tokenize(const CompletionRequest& r) const;
    /// Porta la richiesta nel contesto. Restituisce quanti token c'erano già. Con turn cede il passo ai completamenti.
    std::size_t read(Lane& lane, const std::vector<llama_token>& prompt, Turn* turn);
    void process(llama_batch_ext* batch);
    llama_token sample(llama_sampler* chain, llama_sampler* grammar);
    /// Genera al massimo limit token; onPart riceve il testo nuovo e restituisce false per fermarsi.
    ChatResult generate(Lane& lane, const std::vector<llama_token>& prompt, int limit, llama_sampler* chain, llama_sampler* grammar,
                        const std::function<bool(const std::string&)>& onPart, Turn* turn);
    ChatResult chat(const ChatRequest& r, const std::function<void(const std::string&)>& onChunk, Turn& turn);
    /// Lascia lavorare i completamenti in attesa. Da chiamare quando i risultati dell'ultima elaborazione non servono più.
    void giveWay(Turn& turn);
    /// Esegue f; un errore imprevisto rende il modello inutilizzabile finché l'utente non lo ricarica.
    template <class F> auto guarded(F f) -> decltype(f());

    const Options options;
    mutable std::mutex mutex;              ///< stato, errore e dispositivo
    std::condition_variable_any changed;
    State state = State::Idle;
    std::string error;
    DeviceInfo device;

    std::atomic<int> urgent{0};            ///< completamenti in attesa o in corso
    std::timed_mutex running;              ///< i campi seguenti
    MemorySlot slot;                       ///< si rilascia dopo aver liberato il modello
    ModelPtr model;
    PoolPtr pool;
    ContextPtr context;
    int chatContext = 0;                   ///< token disponibili per chat()
    Lane talk{0, {}}, code{1, {}};
    std::vector<llama_token_data> candidates;
    std::stop_token stop;                  ///< richiesta in corso

    std::jthread loader;                   ///< ultimo: si ferma prima di distruggere il resto
};

void LlamaModel::Impl::open(const std::stop_token& st, const ModelFacts& facts, const std::vector<Gpu>& gpus, const GpuPlan& plan) {
    context.reset();
    pool.reset();
    model.reset();
    talk.cached.clear();
    code.cached.clear();
    auto mp = llama_model_default_params();
    std::vector<ggml_backend_dev_t> devices;
    std::vector<float> split(llama_max_devices(), 0.0f);
    for (const auto& share : plan.shares) {
        if (devices.size() == split.size()) break;
        split[devices.size()] = static_cast<float>(share.layers);
        devices.push_back(gpus[share.gpu].device);
    }
    const int layers = plan.layers();
    devices.push_back(nullptr);
    mp.devices = devices.data();
    mp.tensor_split = split.data();
    mp.n_gpu_layers = layers > facts.layers ? -1 : layers;
    mp.progress_callback = [](float, void* p) { return !static_cast<const std::stop_token*>(p)->stop_requested(); };
    mp.progress_callback_user_data = const_cast<std::stop_token*>(&st);
    model.reset(llama_model_load_from_file(options.file.c_str(), mp));
    if (!model || st.stop_requested()) { model.reset(); return; }

    // Metà dei thread logici: i core fisici bastano al modello e l'editor resta fluido.
    const int threads = static_cast<int>(std::max(1u, std::thread::hardware_concurrency() / 2));
    auto cp = llama_context_default_params();
    const int trained = llama_model_n_ctx_train(model.get());
    chatContext = trained > 0 ? std::min(options.contextSize, trained) : options.contextSize;
    cp.n_ctx = static_cast<std::uint32_t>(chatContext + kCompletionContext);
    cp.n_seq_max = 2;
    cp.kv_unified = true;  // le due conversazioni si dividono lo spazio secondo il bisogno
    cp.n_batch = cp.n_ubatch = kBatch;
    cp.n_threads = cp.n_threads_batch = threads;
    cp.abort_callback = [](void* p) { return static_cast<Impl*>(p)->stop.stop_requested(); };
    cp.abort_callback_data = this;
    context.reset(llama_init_from_model(model.get(), cp));
    if (!context) { model.reset(); return; }
    // Priorità normale: con quella bassa Windows 11 può relegare i thread su pochi core e rallentare molto le risposte.
    auto tp = ggml_threadpool_params_default(threads);
    pool.reset(ggml_threadpool_new(&tp));
    if (pool) llama_attach_threadpool(context.get(), pool.get(), nullptr);
    if (layers > 0 && !warmUp()) { context.reset(); pool.reset(); model.reset(); return; }
    log::get()->info("[AI] {} caricato: contesto {}, thread {}, livelli sulla scheda grafica {} di {}", options.file, chatContext, threads, std::min(layers, facts.layers), facts.layers);
}
bool LlamaModel::Impl::warmUp() {
    try {
        read(talk, std::vector<llama_token>(kBatch / 4, 0), nullptr);
        const float* logits = llama_get_logits_ith(context.get(), -1);
        const bool sound = logits && std::isfinite(logits[0]);
        if (!sound) log::get()->warn("[AI] la scheda grafica non produce risultati validi");
        llama_memory_clear(llama_get_memory(context.get()), true);
        talk.cached.clear();
        return sound;
    } catch (const std::exception& e) { log::get()->warn("[AI] prova sulla scheda grafica non riuscita: {}", e.what()); return false; }
}
DeviceInfo LlamaModel::Impl::describe(const std::vector<Gpu>& gpus, const GpuPlan& plan, int layers) const {
    if (plan.shares.empty()) return {"Eseguito sul processore" + (plan.note.empty() ? "" : ": " + plan.note), "CPU", plan.failed};
    std::string names;
    for (const auto& s : plan.shares) names += (names.empty() ? "" : " e ") + gpus[s.gpu].name;
    const auto n = plan.layers();
    if (n >= layers) return {"Eseguito sulla scheda grafica " + names, "GPU"};
    return {"Eseguito sulla scheda grafica " + names + " per " + std::to_string(n) + " livelli su " + std::to_string(layers) + ", il resto sul processore", "GPU+CPU"};
}

void LlamaModel::Impl::load(std::stop_token st) {
    try {
        const auto facts = readFacts(options.file);
        auto& messages = Messages::instance();
        const auto lock = use(st);
        if (!lock || !slot.acquire(st)) return;
        messages.clear();
        const auto started = std::chrono::steady_clock::now();
        const auto tokens = static_cast<std::uint64_t>(facts.trainedContext > 0 ? std::min(options.contextSize, facts.trainedContext) : options.contextSize) + kCompletionContext;
        const auto cache = facts.heads ? 4 * tokens * (facts.embedding / facts.heads) * facts.cacheHeads : 0;  // chiavi e valori a 16 bit
        std::vector<Gpu> gpus;
        GpuPlan plan;
        std::unique_ptr<GpuTrial> trial;
        if (options.device != kGpuNone && gpuSupported() && GpuTrial::failedBefore(options.gpuMarker)) {
            plan.note = "l'ultima volta la scheda grafica ha chiuso il programma. Aggiorna il driver e riprova con Salva e carica, nelle impostazioni";
            plan.failed = true;
            log::get()->warn("[AI] {}", plan.note);
        } else {
            if (options.device != kGpuNone && gpuSupported()) { trial = std::make_unique<GpuTrial>(options.gpuMarker); gpus = findGpus(); }
            for (const auto& g : gpus) log::get()->info("[AI] scheda grafica {}: {} MB liberi di {}", g.name, g.free >> 20, g.total >> 20);
            plan = planGpu(gpus, options.device, {facts.bytes, cache, facts.layers});
        }
        open(st, facts, gpus, plan);
        if (!context && plan.layers() > 0 && !st.stop_requested()) {
            log::get()->warn("[AI] caricamento sulla scheda grafica non riuscito, uso il processore: {}", messages.error());
            messages.clear();
            plan = {{}, "la scheda grafica non è riuscita a caricare il modello", true};
            open(st, facts, gpus, plan);
        }
        trial.reset();
        if (st.stop_requested()) return;
        if (!context) {
            const auto cause = messages.error();
            throw AiError(Kind::NotStarted, "Il modello non è stato caricato" + (cause.empty() ? "" : ": " + cause) + ". Prova un modello più piccolo o un contesto ridotto");
        }
        log::get()->info("[AI] modello pronto in {} ms", std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count());
        set(State::Ready, {}, describe(gpus, plan, facts.layers));
    } catch (const std::exception& e) {
        log::get()->error("[AI] {}", e.what());
        set(State::Failed, util::sanitizeUtf8(e.what()));
    }
}

std::vector<llama_token> LlamaModel::Impl::tokenize(const std::vector<Message>& messages) const {
    std::vector<Message> clean;
    std::size_t size = 0;
    for (const auto& m : messages) { clean.push_back({m.role, util::sanitizeUtf8(m.content)}); size += m.role.size() + clean.back().content.size() + 64; }
    std::vector<llama_chat_message> view;
    for (const auto& m : clean) view.push_back({m.role.c_str(), m.content.c_str()});
    std::string text(size, '\0');
    const auto apply = [&](const char* tmpl) { return llama_chat_apply_template(tmpl, view.data(), view.size(), true, text.data(), static_cast<std::int32_t>(text.size())); };
    const char* own = llama_model_chat_template(model.get(), nullptr);
    // llama.cpp riconosce i formati più diffusi; gli altri modelli capiscono quasi sempre ChatML.
    const char* tmpl = own && apply(own) >= 0 ? own : "chatml";
    auto n = apply(tmpl);
    if (n > static_cast<std::int32_t>(text.size())) { text.resize(static_cast<std::size_t>(n)); n = apply(tmpl); }
    if (n < 0) throw AiError(Kind::BadResponse, "Il modello non accetta conversazioni");
    text.resize(static_cast<std::size_t>(n));

    auto tokens = tokenize(text, true);
    if (tokens.empty()) throw AiError(Kind::BadResponse, "Il modello non riesce a leggere la richiesta");
    return tokens;
}
std::vector<llama_token> LlamaModel::Impl::tokenize(const std::string& text, bool special) const {
    const auto* vocab = llama_model_get_vocab(model.get());
    std::vector<llama_token> tokens(text.size() + 8);
    const auto split = [&] { return llama_tokenize(vocab, text.data(), static_cast<std::int32_t>(text.size()), tokens.data(), static_cast<std::int32_t>(tokens.size()), special, special); };
    auto count = split();
    if (count < 0 && count != std::numeric_limits<std::int32_t>::min()) { tokens.resize(static_cast<std::size_t>(-count)); count = split(); }
    tokens.resize(static_cast<std::size_t>(std::max(0, count)));
    return tokens;
}
std::vector<llama_token> LlamaModel::Impl::tokenize(const CompletionRequest& r) const {
    const auto* vocab = llama_model_get_vocab(model.get());
    const auto pre = llama_vocab_fim_pre(vocab), suf = llama_vocab_fim_suf(vocab), mid = llama_vocab_fim_mid(vocab);
    if (pre == LLAMA_TOKEN_NULL || suf == LLAMA_TOKEN_NULL || mid == LLAMA_TOKEN_NULL)
        throw AiError(Kind::BadResponse, "Il modello " + util::fromPath(util::toPath(options.file).stem()) + " non sa completare il codice: scegline uno come Qwen2.5-Coder");
    const auto text = [&](const std::string& s) { return tokenize(util::sanitizeUtf8(s), false); };
    std::vector<llama_token> out;
    const auto append = [&](const std::vector<llama_token>& t) { out.insert(out.end(), t.begin(), t.end()); };
    if (llama_vocab_get_add_bos(vocab)) out.push_back(llama_vocab_bos(vocab));
    const auto repository = llama_vocab_fim_rep(vocab), separator = llama_vocab_fim_sep(vocab);
    if (!r.context.empty() && repository != LLAMA_TOKEN_NULL && separator != LLAMA_TOKEN_NULL) {
        auto extra = text(r.context);
        if (extra.size() > kCompletionExtra) extra.resize(kCompletionExtra);
        out.push_back(repository); append(text("progetto\n"));
        out.push_back(separator); append(text("contesto.h\n")); append(extra); append(text("\n"));
        out.push_back(separator); append(text(r.file + "\n"));
    }
    auto before = text(r.before), after = text(r.after);
    if (after.size() > kCompletionAfter) after.resize(kCompletionAfter);
    const auto room = std::min<std::size_t>(kCompletionContext, static_cast<std::size_t>(chatContext));
    const auto fixed = out.size() + after.size() + static_cast<std::size_t>(r.maxTokens) + 4;
    // Si taglia dall'inizio a blocchi: così il testo già letto resta valido per molti caratteri.
    if (before.size() + fixed > room) before.erase(before.begin(), before.begin() + static_cast<std::ptrdiff_t>(std::min(before.size(), (before.size() + fixed - room + 255) / 256 * 256)));
    out.push_back(pre); append(before);
    out.push_back(suf); append(after);
    out.push_back(mid);
    if (out.size() + static_cast<std::size_t>(r.maxTokens) > room) throw AiError(Kind::BadResponse, "Il contesto del modello è troppo piccolo per completare il codice");
    return out;
}
void LlamaModel::Impl::giveWay(Turn& turn) {
    if (urgent.load() == 0) return;
    const auto mine = stop;
    turn.unlock();
    for (int n = urgent.load(); n > 0; n = urgent.load()) urgent.wait(n);
    turn.lock();
    stop = mine;
    std::lock_guard l(mutex);
    if (state != State::Ready) throw AiError(Kind::NotStarted, error);
}

void LlamaModel::Impl::process(llama_batch_ext* batch) {
    const auto result = llama_process(context.get(), LLAMA_PROCESS_TYPE_DECODE, batch);
    if (result == 0) return;
    if (result == 2 || stop.stop_requested()) throw AiError(Kind::Cancelled, "Richiesta annullata");
    throw std::runtime_error("llama.cpp non riesce a elaborare la richiesta (codice " + std::to_string(result) + ") " + Messages::instance().error());
}

std::size_t LlamaModel::Impl::read(Lane& lane, const std::vector<llama_token>& prompt, Turn* turn) {
    auto& cached = lane.cached;
    auto* memory = llama_get_memory(context.get());
    // Le istruzioni iniziali sono uguali a ogni analisi: si rilegge solo da dove il testo cambia.
    auto keep = static_cast<std::size_t>(std::mismatch(cached.begin(), cached.end(), prompt.begin(), prompt.end()).first - cached.begin());
    keep = std::min(keep, prompt.size() - 1);
    if (!llama_memory_seq_rm(memory, lane.id, static_cast<llama_pos>(keep), -1)) { llama_memory_seq_rm(memory, lane.id, -1, -1); keep = 0; }
    cached.assign(prompt.begin(), prompt.begin() + static_cast<std::ptrdiff_t>(keep));
    const BatchPtr batch(llama_batch_ext_init(context.get()));
    while (cached.size() < prompt.size()) {
        if (turn) giveWay(*turn);
        if (stop.stop_requested()) throw AiError(Kind::Cancelled, "Richiesta annullata");
        llama_batch_ext_clear(batch.get());
        const auto end = std::min(prompt.size(), cached.size() + kBatch);
        for (auto i = cached.size(); i < end; ++i) {
            const auto at = llama_batch_ext_add_token(batch.get(), lane.id, prompt[i]);
            const auto pos = static_cast<llama_pos>(i);
            if (at < 0 || !llama_batch_ext_set_pos(batch.get(), at, &pos)) throw std::runtime_error("richiesta non valida per il modello");
            llama_batch_ext_set_output_logits(batch.get(), at, i + 1 == prompt.size());
        }
        process(batch.get());
        cached.insert(cached.end(), prompt.begin() + static_cast<std::ptrdiff_t>(cached.size()), prompt.begin() + static_cast<std::ptrdiff_t>(end));
    }
    return keep;
}

llama_token LlamaModel::Impl::sample(llama_sampler* chain, llama_sampler* grammar) {
    const auto fill = [&] {
        const float* logits = llama_get_logits_ith(context.get(), -1);
        if (!logits) throw std::runtime_error("il modello non ha prodotto una risposta");
        candidates.resize(static_cast<std::size_t>(llama_vocab_n_tokens(llama_model_get_vocab(model.get()))));
        for (std::size_t i = 0; i < candidates.size(); ++i) candidates[i] = {static_cast<llama_token>(i), logits[i], 0.0f};
        return llama_token_data_array{candidates.data(), candidates.size(), -1, false};
    };
    auto all = fill();
    llama_sampler_apply(chain, &all);
    auto token = all.data[all.selected].id;
    if (grammar) {
        // Verificare un solo token costa molto meno che filtrare tutto il vocabolario: si filtra solo se non va bene.
        llama_token_data one{token, 1.0f, 0.0f};
        llama_token_data_array single{&one, 1, -1, false};
        llama_sampler_apply(grammar, &single);
        if (std::isinf(one.logit)) {
            all = fill();
            llama_sampler_apply(grammar, &all);
            llama_sampler_apply(chain, &all);
            token = all.data[all.selected].id;
        }
        llama_sampler_accept(grammar, token);
    }
    llama_sampler_accept(chain, token);
    return token;
}

template <class F> auto LlamaModel::Impl::guarded(F f) -> decltype(f()) {
    try { return f(); }
    catch (const AiError&) { throw; }
    catch (const std::exception& e) {
        // Il contesto non è più affidabile: si riparte solo su richiesta dell'utente.
        const auto why = "Il modello si è interrotto: " + util::sanitizeUtf8(e.what());
        log::get()->error("[AI] {}", why);
        set(State::Failed, why);
        throw AiError(Kind::NotStarted, why);
    }
}

ChatResult LlamaModel::Impl::chat(const ChatRequest& r, const std::function<void(const std::string&)>& onChunk, Turn& turn) {
    const auto* vocab = llama_model_get_vocab(model.get());
    SamplerPtr grammar;
    if (!r.jsonSchema.empty()) {
        grammar.reset(llama_sampler_init_grammar(vocab, grammarFromSchema(r.jsonSchema).c_str(), "root"));
        if (!grammar) throw AiError(Kind::BadResponse, "Formato della risposta non accettato da llama.cpp");
    }
    const SamplerPtr chain(llama_sampler_chain_init(llama_sampler_chain_default_params()));
    if (r.temperature <= 0) llama_sampler_chain_add(chain.get(), llama_sampler_init_greedy());
    else {
        llama_sampler_chain_add(chain.get(), llama_sampler_init_top_k(40));
        llama_sampler_chain_add(chain.get(), llama_sampler_init_top_p(0.95f, 1));
        llama_sampler_chain_add(chain.get(), llama_sampler_init_min_p(0.05f, 1));
        llama_sampler_chain_add(chain.get(), llama_sampler_init_temp(static_cast<float>(r.temperature)));
        llama_sampler_chain_add(chain.get(), llama_sampler_init_dist(LLAMA_DEFAULT_SEED));
    }

    const auto prompt = tokenize(r.messages);
    const auto capacity = static_cast<std::size_t>(chatContext);
    if (prompt.size() + 1 >= capacity)
        throw AiError(Kind::BadResponse, "Il codice da analizzare (" + std::to_string(prompt.size()) + " token) supera il contesto del modello (" + std::to_string(capacity) + "): aumentalo nelle impostazioni");
    return generate(talk, prompt, std::min(r.maxTokens, static_cast<int>(capacity - prompt.size())), chain.get(), grammar.get(),
                    [&](const std::string& part) { if (onChunk) onChunk(part); return true; }, &turn);
}
ChatResult LlamaModel::Impl::generate(Lane& lane, const std::vector<llama_token>& prompt, int limit, llama_sampler* chain, llama_sampler* grammar,
                                      const std::function<bool(const std::string&)>& onPart, Turn* turn) {
    const auto* vocab = llama_model_get_vocab(model.get());
    using Clock = std::chrono::steady_clock;
    const auto milliseconds = [](Clock::duration d) { return std::chrono::duration_cast<std::chrono::milliseconds>(d).count(); };
    const auto started = Clock::now();
    const auto known = read(lane, prompt, turn);
    const auto readDone = Clock::now();

    ChatResult out;
    out.promptTokens = static_cast<int>(prompt.size());
    const BatchPtr batch(llama_batch_ext_init(context.get()));
    std::string pending;
    const auto flush = [&](std::size_t n) {
        if (n == 0) return true;
        const auto part = util::sanitizeUtf8(std::string_view(pending).substr(0, n));
        pending.erase(0, n);
        out.text += part;
        return onPart(part);
    };
    for (;;) {
        if (stop.stop_requested()) throw AiError(Kind::Cancelled, "Richiesta annullata");
        const auto token = sample(chain, grammar);
        if (llama_vocab_is_eog(vocab, token)) break;
        std::array<char, 256> piece{};
        const auto n = llama_token_to_piece(vocab, token, piece.data(), static_cast<std::int32_t>(piece.size()), 0, false);
        if (n > 0) pending.append(piece.data(), static_cast<std::size_t>(n));
        ++out.outputTokens;
        if (!flush(completeUtf8(pending))) { pending.clear(); break; }
        if (out.outputTokens >= limit) { out.truncated = true; break; }
        if (turn) giveWay(*turn);
        llama_batch_ext_clear(batch.get());
        const auto at = llama_batch_ext_add_token(batch.get(), lane.id, token);
        const auto pos = static_cast<llama_pos>(lane.cached.size());
        if (at < 0 || !llama_batch_ext_set_pos(batch.get(), at, &pos)) throw std::runtime_error("risposta non valida del modello");
        llama_batch_ext_set_output_logits(batch.get(), at, true);
        process(batch.get());
        lane.cached.push_back(token);
    }
    flush(pending.size());
    log::get()->debug("[AI] lettura {} token ({} già noti) in {} ms, risposta {} token in {} ms", prompt.size(), known, milliseconds(readDone - started), out.outputTokens, milliseconds(Clock::now() - readDone));
    return out;
}

LlamaModel::LlamaModel(Options o) : impl_(std::make_unique<Impl>(std::move(o))) {}
LlamaModel::~LlamaModel() = default;
std::string LlamaModel::name() const { return util::fromPath(util::toPath(impl_->options.file).stem()); }
bool LlamaModel::ready() const { std::lock_guard l(impl_->mutex); return impl_->state == Impl::State::Ready; }
DeviceInfo LlamaModel::device() const { std::lock_guard l(impl_->mutex); return impl_->device; }

void LlamaModel::ensureLoaded(std::stop_token st, bool retry) {
    auto& m = *impl_;
    std::unique_lock lock(m.mutex);
    if (m.state == Impl::State::Idle || (m.state == Impl::State::Failed && retry)) {
        m.state = Impl::State::Loading;
        m.loader = std::jthread([&m](std::stop_token s) { m.load(s); });
    }
    if (!m.changed.wait(lock, st, [&] { return m.state != Impl::State::Loading; })) throw AiError(Kind::Cancelled, "Richiesta annullata");
    if (m.state == Impl::State::Failed) throw AiError(Kind::NotStarted, m.error);
}

ChatResult LlamaModel::chat(const ChatRequest& r, const std::function<void(const std::string&)>& onChunk, std::stop_token st) {
    ensureLoaded(st, false);
    auto& m = *impl_;
    auto turn = m.use(st);
    if (!turn) throw AiError(Kind::Cancelled, "Richiesta annullata");
    if (!ready()) ensureLoaded(st, false);  // nel frattempo può essersi guastato
    m.stop = st;
    Messages::instance().clear();
    return m.guarded([&] { return m.chat(r, onChunk, turn); });
}
std::string LlamaModel::complete(const CompletionRequest& r, std::stop_token st) {
    auto& m = *impl_;
    if (!ready()) throw AiError(Kind::NotStarted, "Il modello non è ancora caricato");
    // L'ordine conta: chi è in corso si fa da parte solo se sa che qualcuno aspetta.
    struct Urgent {
        explicit Urgent(std::atomic<int>& c) : count(c) { ++count; }
        ~Urgent() { --count; count.notify_all(); }
        Urgent(const Urgent&) = delete;
        Urgent& operator=(const Urgent&) = delete;
        std::atomic<int>& count;
    } const waiting(m.urgent);
    const auto turn = m.use(st);
    if (!turn) throw AiError(Kind::Cancelled, "Richiesta annullata");
    if (!ready()) throw AiError(Kind::NotStarted, "Il modello non è caricato");
    m.stop = st;
    Messages::instance().clear();
    return m.guarded([&] {
        const SamplerPtr greedy(llama_sampler_chain_init(llama_sampler_chain_default_params()));
        llama_sampler_chain_add(greedy.get(), llama_sampler_init_greedy());
        std::string text;
        m.generate(m.code, m.tokenize(r), r.maxTokens, greedy.get(), nullptr, [&](const std::string& part) { text += part; return !r.enough || !r.enough(text); }, nullptr);
        return text;
    });
}
} // namespace hc::ai
