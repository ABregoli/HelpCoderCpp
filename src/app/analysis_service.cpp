#include "app/analysis_service.h"

#include <algorithm>

#include "ai/api_http.h"
#include "analyzer/clang_tidy.h"
#include "patch/patch_engine.h"
#include "utils/file_util.h"
#include "utils/hash.h"
#include "utils/logging.h"
#include "utils/string_util.h"

namespace hc::app {
using Clock = std::chrono::steady_clock;
namespace {
std::int64_t elapsed(Clock::time_point t) { return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t).count(); }
std::string fileName(const std::string& p) { return p.substr(p.rfind('/') + 1); }
std::vector<db::MetricSample> metricsOf(const analyzer::ParsedFile& f) {
    std::vector<db::MetricSample> m;
    for (const auto& fn : f.functions) { m.push_back({fn.qualified, "complexity", fn.complexity}); m.push_back({fn.qualified, "lines", fn.endLine - fn.line + 1}); }
    for (const auto& c : f.classes) m.push_back({c.qualified, "methods", c.methods});
    return m;
}
/// Spazio per il codice in una richiesta: il resto serve a contesto, istruzioni e risposta.
std::size_t codeBudget(const ModelSettings& m) { return static_cast<std::size_t>(std::max(600, (m.contextSize - m.maxOutputTokens) / 2)); }
} // namespace

AnalysisService::AnalysisService(AppCore& core, ai::BackendFactory factory, Deliver deliver) : core_(core), factory_(factory), deliver_(std::move(deliver)), engine_(std::move(factory)) {}

void AnalysisService::shutdown() {
    { std::lock_guard l(mutex_); for (auto& [k, u] : urgent_) u.stop.request_stop(); }
    // Prima le richieste più lunghe, poi chi le alimenta.
    ai_.shutdown();
    clangQueue_.shutdown();
    contextQueue_.shutdown();
    parsing_.shutdown();
}
void AnalysisService::drain() { for (int i = 0; i < 3; ++i) { parsing_.drain(); core_.database.drain(); contextQueue_.drain(); clangQueue_.drain(); ai_.drain(); core_.database.drain(); } }

void AnalysisService::open(const ProjectPtr& p) {
    // Restano in coda le richieste che non riguardano il progetto, come lo stato del server.
    ai_.cancel("review:");
    ai_.cancel("ask");
    contextQueue_.cancel("index");
    clangQueue_.cancel("");
    parsing_.cancel("");
    {
        std::lock_guard l(mutex_);
        for (auto& [k, u] : urgent_) u.stop.request_stop();
        urgent_.clear(); duplicates_.clear(); reviewed_.clear(); reviews_.clear(); nearby_.clear(); conventions_.reset(); habits_.clear(); habitsAt_ = 0;
    }
    busy({});
    if (p) contextQueue_.submit(Priority::Architectural, "index", [this, p](std::stop_token st) { indexProject(p, st); });
}
void AnalysisService::configure(const Settings& s) {
    // Il modello caricato nel programma non apre collegamenti: funziona anche a rete disattivata.
    engine_.configure(s.models, s.aiEnabled && (s.networkEnabled || s.models.inProcess()));
    { std::lock_guard l(mutex_); clangMissing_ = false; clangNote_.clear(); engineError_.clear(); reviewed_.clear(); }
    if (!engine_.enabled()) { ai_.cancel("review:"); std::lock_guard l(mutex_); reviews_.clear(); }
    if (!s.clangTidyEnabled) clangQueue_.cancel("");
    contextQueue_.submit(Priority::Critical, "embedder", [this](std::stop_token) {
        if (!context_) return;
        const auto model = engine_.embeddingModel();
        if (model.empty() || !engine_.enabled()) context_->setEmbedder(std::make_shared<context::LexicalEmbedder>());
        else context_->setEmbedder(std::make_shared<context::ModelEmbedder>(model, [this](const auto& t, std::stop_token st) { return engine_.embed(t, st); }));
    });
    checkEngine();
}
void AnalysisService::busy(const std::string& text) { core_.status([&](AppStatus& s) { s.analysis = text; s.analyzing = !text.empty(); }); }

void AnalysisService::checkEngine() {
    const auto m = engine_.models();
    if (!engine_.enabled()) {
        const auto s = core_.settings();
        core_.status([&](AppStatus& st) {
            st.engine = EngineState::Disabled; st.backend = m.backend; st.model.clear(); st.engineDevice.clear();
            st.engineDetail = !s.aiEnabled ? "AI disattivata nelle impostazioni" : "Rete disattivata nelle impostazioni";
        });
        return;
    }
    ai_.submit(Priority::Critical, "health", [this](std::stop_token st) {
        const auto now = engine_.models();
        if (engine_.needsLoading()) core_.status([&](AppStatus& s) {
            s.backend = now.backend; s.model = now.model(ModelTier::Medium);
            s.engineDevice.clear(); s.engine = EngineState::Loading; s.engineDetail = "Caricamento del modello: può richiedere qualche minuto";
        });
        const auto h = engine_.health(st);
        if (st.stop_requested()) return;
        core_.status([&](AppStatus& s) {
            s.backend = now.backend; s.model = now.model(ModelTier::Medium);
            s.engine = h.reachable && !h.models.empty() ? EngineState::Ready : EngineState::Offline;
            s.engineDevice = h.device.label;
            s.engineDetail = !h.reachable ? h.error : h.models.empty() ? "Il server risponde ma non ha modelli installati" : !h.device.text.empty() ? h.device.text : std::to_string(h.models.size()) + " modelli disponibili";
        });
        if (h.reachable && h.device.failed) core_.events.onNotice(Severity::Warning, h.device.text);
        if (h.reachable || !(now.inProcess() || now.external())) return;
        // Ollama e llama-server possono essere spenti di proposito; negli altri casi c'è qualcosa da correggere.
        { std::lock_guard l(mutex_); engineError_ = h.error; }
        core_.events.onNotice(Severity::Warning, h.error);
    });
}
void AnalysisService::queryModels(const ModelSettings& m, const std::string& apiKey) {
    if (m.inProcess()) { core_.events.onModels({m.model(ModelTier::Medium)}, {}); return; }
    if (!core_.settings().networkEnabled) { core_.events.onModels({}, "Rete disattivata nelle impostazioni"); return; }
    ai_.submit(Priority::Critical, "models", [this, m, apiKey](std::stop_token st) {
        std::vector<std::string> names;
        std::string error;
        // Direttamente dal backend: leggere l'elenco non invia codice e non richiede il consenso per un'API esterna.
        try { names = factory_.create(m.backend, {.url = m.url(), .timeoutSeconds = std::min(m.timeoutSeconds, 30), .apiKey = apiKey})->listModels(st); }
        catch (const std::exception& e) { error = e.what(); }
        if (!st.stop_requested()) core_.events.onModels(names, error);
    });
}
ExternalApiInfo AnalysisService::externalApi(const std::string& url) const {
    try {
        const auto a = ai::parseApiUrl(url);
        return {{}, a.host, a.local, a.lan, !ai::ApiKeys(factory_.keys()).get(a.origin()).empty()};
    } catch (const ai::AiError& e) { return {e.what(), {}, false, false, false}; }
}
std::string AnalysisService::saveApiKey(const std::string& url, const std::string& key) {
    if (!key.empty() && !ai::ApiKeys::valid(key)) return "La chiave API contiene spazi o caratteri non ammessi";
    try { ai::ApiKeys(factory_.keys()).set(ai::parseApiUrl(url).origin(), key); }
    catch (const std::exception& e) { return std::string("Chiave API non salvata: ") + e.what(); }
    if (const auto m = engine_.models(); m.external() && m.url() == url) checkEngine();
    return {};
}

void AnalysisService::queryGpus() {
    ai_.submit(Priority::Critical, "gpus", [this](std::stop_token) {
        std::vector<std::string> names;
        for (const auto& g : engine_.gpus()) names.push_back(g.name);
        core_.events.onGpus(names);
    });
}

// --- Parsing Thread -------------------------------------------------------------------------------------------------
void AnalysisService::onChange(ChangeEvent e) {
    const auto p = core_.project();
    if (!p || !util::isCppFile(util::toPath(e.snapshot->path))) return;
    const auto path = e.snapshot->path;
    parsing_.submit(e.trigger == Trigger::Typing ? Priority::ImmediateSyntax : Priority::Critical, "parse:" + path,
                    [this, p, e = std::move(e)](std::stop_token st) { parse(p, e, st); });
}
void AnalysisService::onRemoved(const std::string& path) {
    for (auto* q : {&parsing_, &clangQueue_, &ai_}) for (const char* k : {"parse:", "clang:", "review:"}) q->cancel(k + path);
    { std::lock_guard l(mutex_); duplicates_.erase(path); reviewed_.erase(path); reviews_.erase(path); nearby_.erase(path); }
    onContext(path, [this, path](std::stop_token) { if (context_) context_->removeFile(path); });
}
std::vector<Suggestion> AnalysisService::duplicateFindings(const analyzer::ParsedFile& f, const std::string& lang) const {
    Duplicates known;
    { std::lock_guard l(mutex_); if (const auto it = duplicates_.find(f.snapshot->path); it != duplicates_.end()) known = it->second; }
    std::vector<Suggestion> out;
    const bool it = lang != "en";
    for (const auto& fn : f.functions) {
        const auto d = known.find(fn.qualified);
        if (d == known.end() || d->second.first != fn.bodyHash) continue;
        const auto& twin = d->second.second;
        const auto where = fileName(twin.file) + ":" + std::to_string(twin.line);
        Suggestion s;
        s.ruleId = "duplicate-across-files";
        s.category = Category::Redundancy; s.severity = Severity::Improvement; s.origin = Origin::StaticRule;
        s.title = it ? "Funzione già presente in " + fileName(twin.file) : "Function already present in " + fileName(twin.file);
        s.description = (it ? "Il corpo di " + fn.name + " è identico a quello di " + twin.qualified + " (" : "The body of " + fn.name + " is identical to " + twin.qualified + " (") + where + ").";
        s.reason = it ? "Ogni correzione andrebbe ripetuta in entrambi i punti; prima o poi le copie divergono." : "Every fix must be repeated in both places, and sooner or later the copies diverge.";
        s.solution = it ? "Tieni una sola funzione in un'unità condivisa e richiamala da entrambi i file." : "Keep a single function in a shared unit and call it from both files.";
        s.sideEffects = it ? "Aggiunge una dipendenza fra i due file." : "Adds a dependency between the two files.";
        s.filePath = f.snapshot->path; s.functionName = fn.qualified; s.line = fn.line; s.endLine = fn.endLine;
        s.affectedCode = std::string(util::linesOf(f.snapshot->text, fn.line, fn.endLine));
        s.snapshot = f.snapshot; s.detectedAt = nowSeconds();
        out.push_back(std::move(s));
    }
    return out;
}
std::vector<Suggestion> AnalysisService::localFindings(const ProjectPtr& p, const analyzer::ParsedFile& parsed, const Settings& settings) const {
    std::shared_ptr<const analyzer::ConventionProfile> conv;
    { std::lock_guard l(mutex_); conv = conventions_; }
    analyzer::RuleOptions o{settings.depth, settings.predictive, settings.language, conv.get(), {}};
    if (settings.predictive) o.history = [&](const std::string& entity, const std::string& metric) {
        return core_.database.call([&] { return core_.store.metricHistory(p->id, parsed.snapshot->path, entity, metric, 8); });
    };
    auto found = analyzer::runRules(parsed, o);
    if (settings.depth != AnalysisDepth::Immediate) for (auto& d : duplicateFindings(parsed, settings.language)) found.push_back(std::move(d));
    return found;
}
void AnalysisService::parse(const ProjectPtr& p, const ChangeEvent& e, std::stop_token st) {
    const auto start = Clock::now();
    const auto path = e.snapshot->path;
    const auto settings = core_.settings();
    const auto parsed = parser_.parse(e.snapshot);
    const auto* fn = parsed->functionAt(e.cursorLine > 0 ? e.cursorLine : e.firstLine);
    core_.status([&](AppStatus& s) { s.currentFile = path; s.currentFunction = fn && e.trigger != Trigger::FileOpened && e.trigger != Trigger::Manual ? fn->qualified : std::string{}; });

    auto found = localFindings(p, *parsed, settings);
    if (st.stop_requested()) return;

    std::vector<std::string> known;
    for (const auto& s : found) known.push_back("line " + std::to_string(s.line) + ": " + s.title);
    if (known.size() > 12) known.resize(12);
    const auto duration = elapsed(start);
    core_.database.submit(Priority::Critical, {}, [this, p, e, path, parsed, duration, found = std::move(found)](std::stop_token) mutable {
        if (!core_.isCurrent(p)) return;
        const int count = static_cast<int>(found.size());
        deliver_(p, {Source::Rules, e.snapshot, std::move(found), e.trigger, {e.firstLine, e.lastLine}});
        if (e.trigger == Trigger::Typing) return;
        core_.store.recordChange(p->id, e);
        core_.store.recordMetrics(p->id, path, metricsOf(*parsed));
        core_.store.recordAnalysis(p->id, {path, "static", std::string(toString(e.trigger)), {}, nowSeconds(), duration, count, "ok"});
        core_.refreshOverview();
    });
    if (e.trigger == Trigger::Typing) return;

    bool clangOk;
    { std::lock_guard l(mutex_); clangOk = !clangMissing_; }
    if (settings.clangTidyEnabled && clangOk && settings.depth != AnalysisDepth::Immediate && !util::isHeaderFile(util::toPath(path)))
        clangQueue_.submit(Priority::Local, "clang:" + path, [this, p, e](std::stop_token t) { clang(p, e, t); });

    auto plan = engine_.enabled() ? planReview(*parsed, e, settings.depth, codeBudget(settings.models)) : ReviewPlan{};
    onContext(path, [this, p, e, parsed, plan = std::move(plan), known = std::move(known)](std::stop_token t) { contextJob(p, e, parsed, plan, known, t); });
}

// --- Clang Worker ---------------------------------------------------------------------------------------------------
void AnalysisService::clang(const ProjectPtr& p, const ChangeEvent& e, std::stop_token st) {
    const auto s = core_.settings();
    const auto start = Clock::now();
    analyzer::ClangTidyOptions o{s.clangTidyPath, s.clangTidyChecks, s.language, util::toPath(p->root), core_.paths.data / "scratch"};
    auto r = analyzer::runClangTidy(e.snapshot, o, st);
    if (r.cancelled || st.stop_requested()) return;
    bool tell = false;
    {
        std::lock_guard l(mutex_);
        if (!r.available) clangMissing_ = true;
        if (!r.note.empty() && r.note != clangNote_) { clangNote_ = r.note; tell = true; }
    }
    if (tell) core_.events.onNotice(Severity::Info, r.note);
    if (!r.available) return;
    const auto duration = elapsed(start);
    core_.database.submit(Priority::Critical, {}, [this, p, e, duration, found = std::move(r.suggestions)](std::stop_token) mutable {
        if (!core_.isCurrent(p)) return;
        const int n = static_cast<int>(found.size());
        deliver_(p, {Source::Clang, e.snapshot, std::move(found), e.trigger, {}});
        core_.store.recordAnalysis(p->id, {e.snapshot->path, "clang", std::string(toString(e.trigger)), "clang-tidy", nowSeconds(), duration, n, "ok"});
        core_.refreshOverview();
    });
}

// --- Context Thread -------------------------------------------------------------------------------------------------
void AnalysisService::onContext(const std::string& key, std::function<void(std::stop_token)> f) {
    {
        std::lock_guard l(mutex_);
        auto& u = urgent_[key];
        u.stop.request_stop();
        u = {std::move(f), std::stop_source{}};
    }
    // Se l'indicizzazione completa è in corso, il lavoro urgente viene svolto fra un file e l'altro.
    contextQueue_.submit(Priority::Local, {}, [this](std::stop_token) { runUrgent(); });
}
void AnalysisService::runUrgent() {
    for (;;) {
        Urgent u;
        {
            std::lock_guard l(mutex_);
            if (urgent_.empty()) return;
            u = std::move(urgent_.begin()->second);
            urgent_.erase(urgent_.begin());
        }
        try { u.run(u.stop.get_token()); }
        catch (const std::exception& e) { log::get()->error("contesto: {}", e.what()); }
    }
}
void AnalysisService::refreshHabits(const ProjectPtr& p) {
    auto conv = std::make_shared<analyzer::ConventionProfile>(context_->conventions());
    std::string habits;
    if (core_.learningActive()) habits = core_.database.call([&] { core_.learned.learnHabits(p->id); return core_.learned.promptSummary(p->id); });
    std::lock_guard l(mutex_);
    conventions_ = std::move(conv);
    habits_ = std::move(habits);
    habitsAt_ = nowSeconds();
}
void AnalysisService::indexProject(const ProjectPtr& p, std::stop_token st) {
    if (!context_) {
        context_ = std::make_unique<context::ContextManager>(core_.database, core_.connection);
        if (const auto model = engine_.embeddingModel(); !model.empty() && engine_.enabled())
            context_->setEmbedder(std::make_shared<context::ModelEmbedder>(model, [this](const auto& t, std::stop_token s) { return engine_.embed(t, s); }));
    }
    context_->open(p->id, p->filter);
    busy("Indicizzazione del progetto");
    auto shown = Clock::now();
    const auto progress = [&](int done) {
        runUrgent();
        if (elapsed(shown) > 500) { shown = Clock::now(); busy("Indicizzazione del progetto: " + std::to_string(done) + " file"); }
    };
    int n = 0;
    try { n = context_->indexProject(st, progress); }
    catch (const ai::AiError& e) {
        if (st.stop_requested()) return;
        core_.events.onNotice(Severity::Warning, std::string("Modello per la ricerca semantica non utilizzabile, uso quella lessicale: ") + e.what());
        context_->setEmbedder(std::make_shared<context::LexicalEmbedder>());
        n = context_->indexProject(st, progress);
    }
    if (st.stop_requested() || !core_.isCurrent(p)) return;
    refreshHabits(p);
    log::get()->info("indice aggiornato: {} file", n);
    busy({});
    core_.refreshOverview();
}
std::string AnalysisService::buildContext(const analyzer::ParsedPtr& parsed, LineRange r, std::size_t maxTokens, std::stop_token st) {
    return context_ ? context_->build({parsed, r.first, r.last, maxTokens}, st) : std::string{};
}
void AnalysisService::contextJob(const ProjectPtr& p, const ChangeEvent& e, const analyzer::ParsedPtr& parsed, const ReviewPlan& plan, const std::vector<std::string>& known, std::stop_token st) {
    if (!context_ || !core_.isCurrent(p) || st.stop_requested()) return;
    const auto path = e.snapshot->path;
    context_->indexFile(e.snapshot, st);
    Duplicates twins;
    for (auto& [name, twin] : context_->duplicates(*parsed))
        for (const auto& f : parsed->functions) if (f.qualified == name) twins[name] = {f.bodyHash, twin};
    bool changed = false, stale = false;
    {
        std::lock_guard l(mutex_);
        auto& old = duplicates_[path];
        changed = old.size() != twins.size() || !std::equal(old.begin(), old.end(), twins.begin(), [](const auto& a, const auto& b) { return a.first == b.first && a.second.first == b.second.first; });
        old = std::move(twins);
        stale = nowSeconds() - habitsAt_ > 60;
    }
    if (stale) refreshHabits(p);
    // Le copie trovate ora entrano fra i risultati delle regole con una nuova passata, senza ripetere il resto.
    if (changed) parsing_.submit(Priority::Critical, "again:" + path, [this, p, e, parsed](std::stop_token) {
        auto found = localFindings(p, *parsed, core_.settings());
        core_.database.submit(Priority::Critical, {}, [this, p, e, found = std::move(found)](std::stop_token) mutable {
            if (core_.isCurrent(p)) deliver_(p, {Source::Rules, e.snapshot, std::move(found), Trigger::Pause, {e.firstLine, e.lastLine}});
        });
    });
    if (core_.settings().realtimeCode && engine_.enabled()) refreshCompletionContext(e, parsed, st);
    if (plan.ranges.empty()) return;
    submitReview({p, parsed, e.trigger, plan, known});
}

void AnalysisService::refreshCompletionContext(const ChangeEvent& e, const analyzer::ParsedPtr& parsed, std::stop_token st) {
    constexpr int kAround = 20;
    constexpr std::size_t kTokens = 500;
    const int line = std::max(1, e.cursorLine > 0 ? e.cursorLine : e.firstLine);
    const auto* fn = parsed->functionAt(line);
    const auto name = fn ? fn->qualified : std::string{};
    {
        // Cambiarlo costa una rilettura al modello: resta lo stesso finché si lavora nella stessa funzione.
        std::lock_guard l(mutex_);
        const auto it = nearby_.find(e.snapshot->path);
        if (it != nearby_.end() && !it->second.text.empty() && it->second.function == name && nowSeconds() - it->second.at < 300) return;
    }
    auto text = buildContext(parsed, fn ? LineRange{fn->line, fn->endLine} : LineRange{std::max(1, line - kAround), line + kAround}, kTokens, st);
    if (st.stop_requested()) return;
    std::lock_guard l(mutex_);
    nearby_[e.snapshot->path] = {name, std::move(text), nowSeconds()};
}
std::string AnalysisService::completionContext(const std::string& path) const {
    std::lock_guard l(mutex_);
    const auto it = nearby_.find(path);
    return it == nearby_.end() ? std::string{} : it->second.text;
}

// --- AI Worker ------------------------------------------------------------------------------------------------------
void AnalysisService::submitReview(const ReviewJob& job) {
    const auto path = job.parsed->snapshot->path;
    { std::lock_guard l(mutex_); reviews_[path] = job; }
    ai_.submit(job.plan.priority, "review:" + path, [this, job](std::stop_token st) { review(job, st); });
}
void AnalysisService::review(const ReviewJob& job, std::stop_token st) {
    const auto& snap = job.parsed->snapshot;
    const auto settings = core_.settings();
    if (!core_.isCurrent(job.project) || !engine_.enabled()) return;
    ai::ReviewRequest r;
    r.task = job.plan.task;
    r.snapshot = snap;
    r.knownIssues = job.known;
    r.language = settings.language;
    r.verbosity = settings.verbosity;
    for (int c = 0; c < kCategoryCount; ++c) if (const auto cat = static_cast<Category>(c); settings.categoryEnabled(cat) && cat != Category::Syntax) r.categories.push_back(cat);
    if (r.categories.empty()) return;
    if (core_.learningActive() && settings.rememberPreferences) { std::lock_guard l(mutex_); r.preferences = habits_; }

    std::string signature;
    for (const auto& g : job.plan.ranges) signature += util::linesOf(snap->text, g.first, g.last);
    signature = util::sha256(signature + std::to_string(static_cast<int>(r.task)));
    const auto done = [&] { std::lock_guard l(mutex_); if (const auto it = reviews_.find(snap->path); it != reviews_.end() && it->second.parsed == job.parsed) reviews_.erase(it); };
    if (job.trigger != Trigger::Manual) { bool same; { std::lock_guard l(mutex_); same = reviewed_[snap->path] == signature; } if (same) { done(); return; } }

    int part = 0;
    const auto parts = job.plan.ranges.size();
    for (const auto& g : job.plan.ranges) {
        ++part;
        const auto start = Clock::now();
        core_.status([&](AppStatus& s) { s.engine = EngineState::Busy; s.analyzing = true; s.analysis = "Analisi AI di " + fileName(snap->path) + (parts > 1 ? " (" + std::to_string(part) + "/" + std::to_string(parts) + ")" : ""); });
        std::string outcome = "ok", model;
        std::vector<Suggestion> found;
        bool stop = false;
        try {
            r.firstLine = g.first; r.lastLine = g.last;
            const auto* fn = job.parsed->functionAt(g.first);
            r.functionName = fn && fn->endLine >= g.last ? fn->qualified : std::string{};
            const auto budget = static_cast<std::size_t>(std::max(300, settings.models.contextSize - settings.models.maxOutputTokens - static_cast<int>(codeBudget(settings.models)) - 900));
            const auto parsed = job.parsed;
            r.context.clear();
            {
                // Il contesto si prepara sul Context Thread, un pezzo alla volta; se il progetto è cambiato la richiesta decade.
                auto promise = std::make_shared<std::promise<std::string>>();
                auto future = promise->get_future();
                onContext("ctx:" + snap->path, [this, parsed, g, budget, promise, st](std::stop_token) {
                    try { promise->set_value(st.stop_requested() ? std::string{} : buildContext(parsed, g, budget, st)); } catch (...) { promise->set_exception(std::current_exception()); }
                });
                promise.reset();
                try { r.context = future.get(); }
                catch (const std::future_error&) { stop = true; }
                catch (const std::exception& e) { log::get()->warn("contesto non disponibile: {}", e.what()); }
            }
            if (st.stop_requested() || stop) break;
            r.workload = {fn ? fn->complexity : static_cast<int>(job.parsed->functions.size()), g.last - g.first + 1, util::estimateTokens(r.context)};
            auto res = engine_.review(r, st);
            model = res.model;
            found = std::move(res.suggestions);
            // Una patch che rompe la sintassi non va proposta: resta il suggerimento.
            const analyzer::CppParser checker;
            for (auto& s : found) if (s.hasPatch()) {
                const auto after = patch::propose(snap->text, s);
                if (!after || checker.parse(makeSnapshot(snap->path, *after))->syntaxProblems.size() > job.parsed->syntaxProblems.size()) s.alternativeCode.clear();
            }
            { std::lock_guard l(mutex_); engineError_.clear(); }
        } catch (const ai::AiError& e) {
            if (e.kind == ai::AiError::Kind::Cancelled || st.stop_requested()) break;
            outcome = e.what();
            engineFailed(e);
            stop = e.kind != ai::AiError::Kind::BadResponse;
        }
        const auto duration = elapsed(start);
        const auto count = static_cast<int>(found.size());
        core_.database.submit(Priority::Critical, {}, [this, job, g, snap, outcome, model, duration, count, found = std::move(found)](std::stop_token) mutable {
            if (!core_.isCurrent(job.project)) return;
            if (outcome == "ok") deliver_(job.project, {Source::Ai, snap, std::move(found), job.trigger, g});
            core_.store.recordAnalysis(job.project->id, {snap->path, "ai", std::string(toString(job.trigger)), model, nowSeconds(), duration, count, outcome});
            core_.refreshOverview();
        });
        if (outcome == "ok") core_.status([&](AppStatus& s) { s.model = model; s.engine = EngineState::Ready; const auto d = engine_.device(); s.engineDetail = d.text; s.engineDevice = d.label; });
        if (stop) break;
        if (part == static_cast<int>(parts) && outcome == "ok") { std::lock_guard l(mutex_); reviewed_[snap->path] = signature; }
    }
    if (!st.stop_requested()) done();
    core_.status([](AppStatus& s) { s.analyzing = false; s.analysis.clear(); if (s.engine == EngineState::Busy) s.engine = EngineState::Ready; });
}
void AnalysisService::engineFailed(const ai::AiError& e) {
    const std::string what = e.what();
    bool tell;
    { std::lock_guard l(mutex_); tell = engineError_ != what; engineError_ = what; }
    log::get()->warn("AI: {}", what);
    if (tell) core_.events.onNotice(Severity::Warning, what);
    core_.status([&](AppStatus& s) {
        const bool offline = e.kind == ai::AiError::Kind::Unreachable || e.kind == ai::AiError::Kind::ModelMissing || e.kind == ai::AiError::Kind::Blocked || e.kind == ai::AiError::Kind::NotStarted;
        s.engine = offline ? EngineState::Offline : EngineState::Ready;
        s.engineDetail = what;
    });
}
void AnalysisService::explain(const Suggestion& s, const std::string& question) {
    if (!engine_.enabled()) { core_.events.onExplanation(s.id, "L'approfondimento richiede il motore AI, che è disattivato nelle impostazioni.", true); return; }
    // L'utente sta aspettando: le analisi in corso lasciano il posto e ripartono dopo.
    ai_.cancel("review:");
    ai_.submit(Priority::ImmediateSyntax, "explain", [this, s, question](std::stop_token st) {
        try {
            const auto settings = core_.settings();
            ai::ExplainRequest r;
            r.suggestion = s; r.question = question; r.language = settings.language;
            const auto& text = s.snapshot ? s.snapshot->text : s.affectedCode;
            r.code = s.snapshot ? std::string(util::linesOf(text, std::max(1, s.line - 25), s.endLine + 25)) : s.affectedCode;
            if (s.hasPatch()) if (const auto after = patch::propose(text, s)) r.diff = patch::unifiedDiff(patch::diffLines(text, *after), fileName(s.filePath));
            core_.status([](AppStatus& a) { a.engine = EngineState::Busy; a.analyzing = true; a.analysis = "Approfondimento in corso"; });
            engine_.explain(r, [&](const std::string& c) { core_.events.onExplanation(s.id, c, false); }, st);
            core_.events.onExplanation(s.id, {}, true);
            core_.status([](AppStatus& a) { a.engine = EngineState::Ready; a.analyzing = false; a.analysis.clear(); });
        } catch (const ai::AiError& e) {
            core_.events.onExplanation(s.id, e.kind == ai::AiError::Kind::Cancelled ? "" : std::string("\n") + e.what(), true);
            core_.status([](AppStatus& a) { a.analyzing = false; a.analysis.clear(); });
            if (e.kind != ai::AiError::Kind::Cancelled) engineFailed(e);
        }
    });
    resumeReviews();
}
void AnalysisService::resumeReviews() {
    std::vector<ReviewJob> waiting;
    { std::lock_guard l(mutex_); for (const auto& [p, j] : reviews_) waiting.push_back(j); }
    for (const auto& j : waiting) submitReview(j);
}
void AnalysisService::ask(std::int64_t request, const std::string& question, std::vector<ChatTurn> history, const SnapshotPtr& file, int cursorLine) {
    if (!engine_.enabled()) { core_.events.onAnswer(request, "Per fare domande serve il motore AI, che è disattivato nelle impostazioni.", true, true); return; }
    ai_.cancel("review:");
    ai_.submit(Priority::ImmediateSyntax, "ask", [this, request, question, history = std::move(history), file, cursorLine](std::stop_token st) mutable {
        const auto idle = [this] { core_.status([](AppStatus& a) { a.analyzing = false; a.analysis.clear(); if (a.engine == EngineState::Busy) a.engine = EngineState::Ready; }); };
        try {
            const auto settings = core_.settings();
            // Token disponibili per la richiesta, tolti la risposta e le istruzioni.
            const auto room = static_cast<std::size_t>(std::max(900, settings.models.contextSize - settings.models.maxOutputTokens - 500));
            ai::QuestionRequest r;
            r.question = question; r.language = settings.language;
            // Della conversazione restano gli scambi più recenti, fino a un quarto dello spazio.
            std::size_t past = 0, first = history.size();
            for (; first > 0; --first) {
                past += util::estimateTokens(history[first - 1].question) + util::estimateTokens(history[first - 1].answer);
                if (past > room / 4) break;
            }
            r.history.assign(history.begin() + static_cast<std::ptrdiff_t>(first), history.end());
            if (file) {
                // Il file intero se ci sta, altrimenti le righe attorno al cursore.
                const auto lines = util::splitLines(file->text);
                const int total = static_cast<int>(lines.size());
                const auto cost = [&](int n) { return util::estimateTokens(lines[static_cast<std::size_t>(n - 1)]) + 2; };
                if (total > 0) {
                    int a = std::clamp(cursorLine, 1, total), b = a;
                    std::size_t used = cost(a);
                    for (bool grown = true; grown;) {
                        grown = false;
                        if (a > 1 && used + cost(a - 1) <= room / 2) { used += cost(--a); grown = true; }
                        if (b < total && used + cost(b + 1) <= room / 2) { used += cost(++b); grown = true; }
                    }
                    r.file = fileName(file->path); r.code = file->text; r.firstLine = a; r.lastLine = b;
                }
            }
            core_.status([](AppStatus& a) { a.engine = EngineState::Busy; a.analyzing = true; a.analysis = "Risposta in corso"; });
            {
                // Il progetto si consulta sul Context Thread.
                auto promise = std::make_shared<std::promise<std::string>>();
                auto future = promise->get_future();
                const int a = r.firstLine, b = r.lastLine;
                onContext("ask", [this, file, question, a, b, budget = room / 4, promise, st](std::stop_token) {
                    try {
                        std::string out;
                        if (context_ && !st.stop_requested()) {
                            std::size_t left = budget;
                            // Prima ciò che riguarda la domanda, poi ciò che serve a capire il file.
                            for (const auto& h : context_->search(question, 4, file ? file->path : std::string{}, st)) {
                                const auto text = "// " + fileName(h.file) + ": " + h.title + "\n" + h.text + "\n";
                                if (util::estimateTokens(text) > left) continue;
                                left -= util::estimateTokens(text);
                                out += text;
                            }
                            if (file && b >= a) out += buildContext(analyzer::CppParser().parse(file), {a, b}, left, st);
                        }
                        promise->set_value(std::move(out));
                    } catch (...) { promise->set_exception(std::current_exception()); }
                });
                promise.reset();
                try { r.context = future.get(); }
                catch (const std::exception& e) { log::get()->warn("contesto non disponibile: {}", e.what()); }
            }
            if (st.stop_requested()) { idle(); return; }
            const auto res = engine_.answer(r, [&](const std::string& c) { core_.events.onAnswer(request, c, false, false); }, st);
            core_.events.onAnswer(request, res.truncated ? "\n[Risposta interrotta: raggiunto il limite di token impostato]" : "", true, false);
        } catch (const ai::AiError& e) {
            if (e.kind != ai::AiError::Kind::Cancelled) {
                core_.events.onAnswer(request, e.what(), true, true);
                engineFailed(e);
            }
        }
        idle();
    });
    resumeReviews();
}
} // namespace hc::app
