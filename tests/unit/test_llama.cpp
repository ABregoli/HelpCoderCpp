// llama.cpp come libreria, con un modello minuscolo vero, e scaricamento dei modelli da un server locale.
#include <gtest/gtest.h>

#include <httplib.h>
#include <nlohmann/json.hpp>

#include <array>
#include <cstdlib>

#include "ai/engine.h"
#include "ai/llama_model.h"
#include "ai/model_download.h"
#include "ai/schema_grammar.h"
#include "test_support.h"
#include "tiny_model.h"
#include "utils/hash.h"
using namespace hc;
using namespace hc::ai;

namespace {
AiError::Kind failure(const std::function<void()>& f, std::string* text = nullptr) {
    try { f(); } catch (const AiError& e) { if (text) *text = e.what(); return e.kind; }
    ADD_FAILURE() << "nessun errore";
    return AiError::Kind::Cancelled;
}
struct LlamaTest : testing::Test {
    test::TempDir d;
    std::string file = util::fromPath(d.path()) + "/modelli con è/prova.gguf";
    void SetUp() override {
        std::filesystem::create_directories(util::toPath(file).parent_path());
        test::writeTinyModel(file);
    }
    static ChatRequest ask(const std::string& text, int maxTokens = 40) {
        ChatRequest r;
        r.messages = {{"system", "Sei un revisore."}, {"user", text}};
        r.temperature = 0;
        r.maxTokens = maxTokens;
        return r;
    }
};
} // namespace

TEST_F(LlamaTest, LoadsAndAnswersInProcess) {
    LlamaModel m({file, 2048});
    EXPECT_FALSE(m.ready());
    EXPECT_EQ(m.name(), "prova");
    std::string streamed;
    // Più lunga di un blocco di lettura.
    const auto a = m.chat(ask("int x; // perché " + std::string(900, 'a')), [&](const std::string& c) { streamed += c; }, {});
    EXPECT_TRUE(m.ready());
    EXPECT_FALSE(m.device().text.empty());
    EXPECT_FALSE(m.device().failed);
    EXPECT_EQ(streamed, a.text);
    EXPECT_GT(a.promptTokens, 900);
    EXPECT_GT(a.outputTokens, 0);
    EXPECT_EQ(a.truncated, a.outputTokens == 40);
}
TEST_F(LlamaTest, ReusingTheContextDoesNotChangeTheAnswer) {
    LlamaModel m({file, 2048});
    const auto first = m.chat(ask("int a = 1;"), {}, {}).text;
    const auto other = m.chat(ask("int b = 2; return b;"), {}, {}).text;
    EXPECT_EQ(m.chat(ask("int a = 1;"), {}, {}).text, first);
    EXPECT_NE(first, other);
}
TEST_F(LlamaTest, AnswersFollowTheSchema) {
    LlamaModel m({file, 2048});
    auto r = ask("elenca", 1500);
    r.jsonSchema = R"({"type":"object","properties":{"voci":{"type":"array","minItems":1,"maxItems":3,"items":{"type":"object","properties":{
        "testo \"x\"":{"type":"string","maxLength":12},"riga":{"type":"integer"},"tipo":{"type":"string","enum":["bug","a\\b"]},"peso":{"type":"number"},"ok":{"type":"boolean"}}}}}})";
    for (const double t : {0.0, 1.5}) {
        r.temperature = t;
        const auto a = m.chat(r, {}, {});
        ASSERT_FALSE(a.truncated) << a.text;
        const auto j = nlohmann::json::parse(a.text, nullptr, false);
        ASSERT_TRUE(j.is_object()) << a.text;
        ASSERT_GE(j.at("voci").size(), 1u);
        for (const auto& v : j.at("voci")) {
            EXPECT_TRUE(v.at("testo \"x\"").is_string());
            EXPECT_TRUE(v.at("riga").is_number_integer());
            EXPECT_TRUE(v.at("tipo") == "bug" || v.at("tipo") == "a\\b");
            EXPECT_TRUE(v.at("peso").is_number());
            EXPECT_TRUE(v.at("ok").is_boolean());
        }
    }
    r.jsonSchema = R"({"type":"null"})";
    EXPECT_EQ(failure([&] { m.chat(r, {}, {}); }), AiError::Kind::BadResponse);
    EXPECT_TRUE(m.ready()) << "una richiesta sbagliata non ferma il modello";
}
TEST_F(LlamaTest, ExplainsWhyItDidNotLoad) {
    std::string text;
    const auto why = [&](const std::string& f) { EXPECT_EQ(failure([&] { LlamaModel({f, 2048}).ensureLoaded({}, true); }, &text), AiError::Kind::NotStarted); return text; };
    EXPECT_NE(why("").find("Scegli il file"), std::string::npos) << text;
    EXPECT_NE(why(file + "x").find("non trovato"), std::string::npos) << text;
    EXPECT_NE(why(d.write("altro.gguf", "PK..")).find("non è un modello GGUF"), std::string::npos) << text;
    // Il caricamento si ritenta solo su richiesta.
    const auto broken = d.write("guasto.gguf", "GGUF rovinato");
    LlamaModel m({broken, 2048});
    EXPECT_EQ(failure([&] { m.ensureLoaded({}, false); }, &text), AiError::Kind::NotStarted);
    EXPECT_NE(text.find("danneggiato"), std::string::npos) << text;
    test::writeTinyModel(broken);
    EXPECT_EQ(failure([&] { m.ensureLoaded({}, false); }), AiError::Kind::NotStarted);
    EXPECT_NO_THROW(m.ensureLoaded({}, true));
}
TEST_F(LlamaTest, CancellationLeavesTheModelUsable) {
    std::stop_source stop;
    stop.request_stop();
    LlamaModel m({file, 2048});
    EXPECT_EQ(failure([&] { m.ensureLoaded(stop.get_token(), true); }), AiError::Kind::Cancelled);
    EXPECT_NO_THROW(m.ensureLoaded({}, false)) << "il caricamento prosegue";
    const auto expected = m.chat(ask("int a;"), {}, {}).text;
    stop = {};
    EXPECT_EQ(failure([&] { m.chat(ask("int b;", 1000), [&](const std::string&) { stop.request_stop(); }, stop.get_token()); }), AiError::Kind::Cancelled);
    EXPECT_EQ(m.chat(ask("int a;"), {}, {}).text, expected);
}
TEST_F(LlamaTest, OnlyOneModelStaysInMemory) {
    auto first = std::make_unique<LlamaModel>(LlamaModel::Options{file, 2048});
    first->ensureLoaded({}, true);
    LlamaModel second({file, 1024});
    std::stop_source stop;
    std::jthread t([&] { std::this_thread::sleep_for(std::chrono::milliseconds(300)); stop.request_stop(); });
    EXPECT_EQ(failure([&] { second.ensureLoaded(stop.get_token(), true); }), AiError::Kind::Cancelled);
    first.reset();
    EXPECT_NO_THROW(second.ensureLoaded({}, true));
    // Chi aspetta il proprio turno si può chiudere subito.
    LlamaModel third({file, 1024});
    EXPECT_EQ(failure([&] { third.ensureLoaded(stop.get_token(), true); }), AiError::Kind::Cancelled);
}
TEST_F(LlamaTest, RespectsTheContextLimits) {
    test::writeTinyModel(file, 256);
    LlamaModel m({file, 8192});
    std::string text;
    EXPECT_EQ(failure([&] { m.chat(ask(std::string(400, 'x')), {}, {}); }, &text), AiError::Kind::BadResponse);
    EXPECT_NE(text.find("256"), std::string::npos) << text;
    const auto a = m.chat(ask("int a;", 5000), {}, {});
    EXPECT_LE(a.promptTokens + a.outputTokens, 256);
}
TEST_F(LlamaTest, CompletesWithoutDisturbingAnAnswer) {
    LlamaModel m({file, 2048});
    CompletionRequest c;
    c.before = "int somma(int a, int b) {\n    return "; c.after = ";\n}\n"; c.maxTokens = 20;
    EXPECT_EQ(failure([&] { m.complete(c, {}); }), AiError::Kind::NotStarted) << "non avvia il caricamento";
    const auto request = ask("int x; " + std::string(1200, 'a'), 60);
    const auto expected = m.chat(request, {}, {}).text;
    const auto proposal = m.complete(c, {});
    EXPECT_FALSE(proposal.empty());
    // Un completamento chiesto a metà di una risposta arriva prima che questa finisca e non la cambia.
    std::string during;
    std::atomic<bool> done{false}, answered{false};
    bool early = false;
    std::jthread other;
    const auto mixed = m.chat(request, [&](const std::string&) {
        if (!other.joinable()) other = std::jthread([&] { during = m.complete(c, {}); early = !answered; done = true; });
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }, {});
    answered = true;
    other.join();
    EXPECT_TRUE(done);
    EXPECT_TRUE(early);
    EXPECT_EQ(during, proposal);
    EXPECT_EQ(mixed.text, expected);
    // Si ferma appena basta.
    int asked = 0;
    c.enough = [&](std::string_view) { return ++asked == 3; };
    EXPECT_LT(m.complete(c, {}).size(), proposal.size());
    EXPECT_EQ(asked, 3);
}
TEST_F(LlamaTest, CompletesLongFiles) {
    LlamaModel m({file, 4096});
    m.ensureLoaded({}, true);
    CompletionRequest c;
    c.before = std::string(9000, 'b'); c.after = std::string(3000, 'c'); c.maxTokens = 8;
    EXPECT_NO_THROW(m.complete(c, {}));
    std::stop_source stop;
    stop.request_stop();
    EXPECT_EQ(failure([&] { m.complete(c, stop.get_token()); }), AiError::Kind::Cancelled);
}
TEST_F(LlamaTest, ExplainsWhenTheModelCannotComplete) {
    test::writeTinyModel(file, 4096, false);
    LlamaModel m({file, 2048});
    m.ensureLoaded({}, true);
    std::string text;
    EXPECT_EQ(failure([&] { m.complete({{}, "int a", ";", {}, {}, 8, {}}, {}); }, &text), AiError::Kind::BadResponse);
    EXPECT_NE(text.find("non sa completare"), std::string::npos) << text;
    EXPECT_TRUE(m.ready());
}
TEST_F(LlamaTest, EngineKeepsTheLoadedModel) {
    ModelSettings m;
    m.backend = kLocalLlama; m.llamaModel = file;
    AiEngine e;
    e.configure(m, true);
    EXPECT_TRUE(e.needsLoading());
    const auto h = e.health();
    ASSERT_TRUE(h.reachable) << h.error;
    EXPECT_EQ(h.models, std::vector<std::string>{"prova"});
    EXPECT_FALSE(h.device.text.empty());
    m.temperature = 0.7;
    e.configure(m, true);
    EXPECT_FALSE(e.needsLoading()) << "la temperatura non richiede di ricaricare il modello";
    m.contextSize = 4096;
    e.configure(m, true);
    EXPECT_TRUE(e.needsLoading());
    EXPECT_TRUE(e.health().reachable);
    e.configure(m, false);
    EXPECT_FALSE(e.health().reachable);
}
TEST_F(LlamaTest, ProcessorChoiceLeavesTheGpuAlone) {
    const auto marker = d.path() / "prova";
    LlamaModel m({file, 2048, std::string(kGpuNone), marker});
    m.ensureLoaded({}, true);
    EXPECT_EQ(m.device().label, "CPU");
    EXPECT_EQ(m.device().text, "Eseguito sul processore");
}
TEST_F(LlamaTest, AvoidsTheGpuAfterItClosedTheProgram) {
    if (!gpuSupported()) GTEST_SKIP() << "compilato senza supporto alla scheda grafica";
    ModelSettings m;
    m.backend = kLocalLlama; m.llamaModel = file;
    BackendFactory factory;
    factory.setStateDir(d.path());
    util::writeFileAtomic(factory.gpuMarker(), "");
    AiEngine e(factory);
    e.configure(m, true);
    auto h = e.health();
    ASSERT_TRUE(h.reachable) << h.error;
    EXPECT_TRUE(h.device.failed);
    EXPECT_EQ(h.device.label, "CPU");
    EXPECT_TRUE(e.gpus().empty());
    EXPECT_TRUE(std::filesystem::exists(factory.gpuMarker())) << "vale finché l'utente non decide di riprovare";
    e.allowGpu();
    EXPECT_TRUE(e.needsLoading());
    h = e.health();
    ASSERT_TRUE(h.reachable) << h.error;
    EXPECT_FALSE(h.device.failed) << h.device.text;
    EXPECT_FALSE(std::filesystem::exists(factory.gpuMarker()));
    e.allowGpu();
    EXPECT_FALSE(e.needsLoading()) << "se non c'era nulla da riprovare il modello resta caricato";
}
/// Serve una scheda vera, o un driver software con GGML_VK_VISIBLE_DEVICES=0. HC_REQUIRE_GPU=1 vieta di saltarla.
TEST_F(LlamaTest, GpuGivesTheSameAnswer) {
    const auto gpus = findGpus();
    if (gpus.empty()) {
        if (std::getenv("HC_REQUIRE_GPU")) FAIL() << "nessuna scheda grafica";
        GTEST_SKIP() << "nessuna scheda grafica";
    }
    std::array<std::string, 2> answers;
    {
        LlamaModel m({file, 2048, gpus.front().name, d.path() / "prova"});
        answers[0] = m.chat(ask("int a = 1; " + std::string(700, 'b')), {}, {}).text;
        EXPECT_EQ(m.device().label, "GPU") << m.device().text;
        EXPECT_FALSE(std::filesystem::exists(d.path() / "prova"));
    }
    LlamaModel m({file, 2048, std::string(kGpuNone)});
    answers[1] = m.chat(ask("int a = 1; " + std::string(700, 'b')), {}, {}).text;
    EXPECT_EQ(answers[0], answers[1]);
}
namespace {
constexpr std::uint64_t kMb = 1ull << 20, kGb = 1ull << 30;
/// Qwen2.5-Coder con 8192 token di contesto.
const ModelSize kSmall{1066 * kMb, 8 * kMb, 28}, kMedium{4466 * kMb, 16 * kMb, 28};
const Gpu kRtx2060{"NVIDIA GeForce RTX 2060", 5500 * kMb, 6 * kGb}, kMx450{"NVIDIA GeForce MX450", 1850 * kMb, 2 * kGb}, kIntegrated{"Intel UHD", 8 * kGb, 8 * kGb, true};
std::vector<int> layersOf(const GpuPlan& p) { std::vector<int> v; for (const auto& s : p.shares) v.push_back(s.layers); return v; }
} // namespace
TEST(GpuPlan, LayersLeaveRoomForTheRest) {
    EXPECT_EQ(gpuLayers(0, {5 * kGb, 0, 28}), 0);
    EXPECT_EQ(gpuLayers(24 * kGb, {5 * kGb, 20 * kMb, 28}), 29) << "ci sta tutto";
    const int some = gpuLayers(4 * kGb, {9 * kGb, 40 * kMb, 48});
    EXPECT_GT(some, 5);
    EXPECT_LT(some, 20);
    EXPECT_EQ(gpuLayers(8 * kGb, {5 * kGb, 0, 0}), 0) << "modello senza dati sui livelli";
}
TEST(GpuPlan, UsesOneGpuWhenTheModelFits) {
    if (!gpuSupported()) GTEST_SKIP();
    const auto p = planGpu({kMx450, kIntegrated, kRtx2060}, std::string(kGpuAuto), kSmall);
    ASSERT_EQ(layersOf(p), std::vector<int>{29});
    EXPECT_EQ(p.shares[0].gpu, 2u);
}
TEST(GpuPlan, SplitsWhatDoesNotFit) {
    if (!gpuSupported()) GTEST_SKIP();
    const auto alone = planGpu({kRtx2060}, std::string(kGpuAuto), kMedium);
    ASSERT_EQ(alone.shares.size(), 1u);
    EXPECT_GT(alone.layers(), 20);
    EXPECT_LT(alone.layers(), 29);
    const auto both = planGpu({kMx450, kRtx2060}, std::string(kGpuAuto), kMedium);
    ASSERT_EQ(both.shares.size(), 2u);
    EXPECT_EQ(both.shares[0].gpu, 1u) << "la parte più grande va alla scheda con più memoria";
    EXPECT_EQ(both.shares[0].layers, alone.layers());
    EXPECT_EQ(both.layers(), 29);
    const auto laptop = planGpu({kIntegrated, kMx450}, std::string(kGpuAuto), kMedium);
    ASSERT_EQ(laptop.shares.size(), 1u) << "con una scheda dedicata quella integrata non si usa";
    EXPECT_EQ(laptop.shares[0].gpu, 1u);
    EXPECT_GT(laptop.layers(), 0);
}
TEST(GpuPlan, FollowsTheChoiceAndExplains) {
    if (!gpuSupported()) GTEST_SKIP();
    const std::vector<Gpu> all{kRtx2060, kMx450, kIntegrated};
    EXPECT_EQ(planGpu(all, kMx450.name, kMedium).shares.at(0).gpu, 1u);
    EXPECT_EQ(planGpu(all, kIntegrated.name, kSmall).shares.at(0).gpu, 2u);
    EXPECT_EQ(planGpu({kIntegrated}, std::string(kGpuAuto), kSmall).layers(), 29);
    EXPECT_EQ(planGpu(all, std::string(kGpuNone), kSmall).layers(), 0);
    EXPECT_NE(planGpu(all, "Altra", kSmall).note.find("Altra"), std::string::npos);
    EXPECT_NE(planGpu({}, std::string(kGpuAuto), kSmall).note.find("driver"), std::string::npos);
    auto full = kMx450;
    full.free = 500 * kMb;
    EXPECT_NE(planGpu({full}, std::string(kGpuAuto), kSmall).note.find("memoria"), std::string::npos);
}
TEST(LlamaParts, WaitsForWholeCharacters) {
    EXPECT_EQ(completeUtf8(""), 0u);
    EXPECT_EQ(completeUtf8("ab"), 2u);
    EXPECT_EQ(completeUtf8("a\xC3"), 1u);
    EXPECT_EQ(completeUtf8("a\xC3\xA8"), 3u);
    EXPECT_EQ(completeUtf8("\xF0\x9F\x98"), 0u);
    EXPECT_EQ(completeUtf8("\xF0\x9F\x98\x80"), 4u);
    EXPECT_EQ(completeUtf8("\x80\x80\x80\x80\x80"), 5u) << "byte non validi: non si aspetta all'infinito";
}

namespace {
struct DownloadTest : testing::Test {
    test::TempDir d;
    httplib::Server web;
    std::thread thread;
    std::string body = "GGUF" + std::string(300000, 'x');
    std::atomic<bool> slow{false};
    std::vector<std::string> ranges;
    int port = 0;
    void SetUp() override {
        web.Get("/m.gguf", [this](const httplib::Request& q, httplib::Response& r) {
            ranges.push_back(q.get_header_value("Range"));
            if (slow) r.set_content_provider(body.size(), "application/octet-stream", [this](std::size_t at, std::size_t, httplib::DataSink& sink) {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
                return sink.write(body.data() + at, std::min<std::size_t>(1000, body.size() - at));
            });
            else r.set_content(body, "application/octet-stream");
        });
        port = web.bind_to_any_port("127.0.0.1");
        thread = std::thread([this] { web.listen_after_bind(); });
        web.wait_until_ready();
    }
    void TearDown() override { web.stop(); thread.join(); }
    RemoteModel model() const { return {"m", "M", "", "", "http://127.0.0.1:" + std::to_string(port) + "/m.gguf", "m.gguf", util::sha256(body), body.size()}; }
    DownloadOptions to() const { return {d.path() / "modelli scaricati", d.path() / "logs" / "download.log", "=http"}; }
};
} // namespace

TEST_F(DownloadTest, DownloadsVerifiesAndReuses) {
    bool verified = false;
    const auto p = downloadModel(model(), to(), [&](const DownloadProgress& x) { verified = verified || x.verifying; }, {});
    EXPECT_TRUE(verified);
    EXPECT_EQ(*util::readFile(p), body);
    EXPECT_FALSE(std::filesystem::exists(p.string() + ".part"));
    downloadModel(model(), to(), [](const auto&) {}, {});
    EXPECT_EQ(ranges.size(), 1u) << "un file già verificato non si scarica di nuovo";
}
TEST_F(DownloadTest, ResumesAfterCancellation) {
    slow = true;
    std::stop_source stop;
    EXPECT_EQ(failure([&] { downloadModel(model(), to(), [&](const DownloadProgress& x) { if (x.done > 2000) stop.request_stop(); }, stop.get_token()); }), AiError::Kind::Cancelled);
    slow = false;
    EXPECT_EQ(*util::readFile(downloadModel(model(), to(), [](const auto&) {}, {})), body);
    ASSERT_EQ(ranges.size(), 2u);
    EXPECT_TRUE(ranges[1].starts_with("bytes=")) << ranges[1];
}
TEST_F(DownloadTest, RejectsWrongFilesAndPlainHttp) {
    auto m = model();
    m.sha256 = util::sha256("altro");
    EXPECT_EQ(failure([&] { downloadModel(m, to(), [](const auto&) {}, {}); }), AiError::Kind::BadResponse);
    EXPECT_TRUE(std::filesystem::is_empty(to().folder));
    auto o = to();
    o.protocols = "=https";
    EXPECT_EQ(failure([&] { downloadModel(model(), o, [](const auto&) {}, {}); }), AiError::Kind::Unreachable);
    m = model();
    m.url += "x";
    std::string text;
    failure([&] { downloadModel(m, to(), [](const auto&) {}, {}); }, &text);
    EXPECT_NE(text.find("404"), std::string::npos) << text;
}
TEST(ModelCatalog, UsesPinnedHttpsFiles) {
    for (const auto& m : modelCatalog()) {
        EXPECT_TRUE(m.url.starts_with("https://huggingface.co/Qwen/")) << m.url;
        EXPECT_EQ(m.url.find("/main/"), std::string::npos);
        EXPECT_EQ(m.sha256.size(), 64u);
        EXPECT_GT(m.bytes, 1000000000u);
    }
}
