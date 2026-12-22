// Avvio di llama-server e scaricamento dei modelli, con un server simulato e senza Internet.
#include <gtest/gtest.h>

#include <httplib.h>

#include "ai/engine.h"
#include "ai/llama_server.h"
#include "ai/local_http.h"
#include "ai/model_download.h"
#include "test_support.h"
#include "utils/hash.h"
using namespace hc;
using namespace hc::ai;

namespace {
struct LlamaTest : testing::Test {
    test::TempDir d;
    LlamaServer::Options options(const std::string& behaviour) { return {FAKE_LLAMA, d.write("modelli con spazi/prova.gguf", "GGUF" + behaviour), 4096, d.path() / "logs" / "llama.log"}; }
    static AiError::Kind failure(const std::function<void()>& f, std::string* text = nullptr) {
        try { f(); } catch (const AiError& e) { if (text) *text = e.what(); return e.kind; }
        ADD_FAILURE() << "nessun errore";
        return AiError::Kind::Cancelled;
    }
    static bool answers(const std::string& url) { try { LocalHttp(url, 2).get("/health", {}); return true; } catch (const AiError&) { return false; } }
};
} // namespace

TEST_F(LlamaTest, StartsWaitsForTheModelAndStops) {
    std::string url;
    {
        LlamaServer s(options("lento"));
        EXPECT_FALSE(s.ready());
        EXPECT_EQ(s.modelName(), "prova");
        url = s.ensureReady({}, false);
        EXPECT_TRUE(s.ready());
        EXPECT_TRUE(answers(url));
        EXPECT_EQ(s.ensureReady({}, false), url);
    }
    EXPECT_TRUE(test::waitFor([&] { return !answers(url); }));
    EXPECT_NE(util::readFile(d.path() / "logs" / "llama.log")->find("contesto 4096"), std::string::npos);
}
TEST_F(LlamaTest, ExplainsWhyItDidNotStart) {
    std::string text;
    auto o = options("guasto");
    LlamaServer bad(o);
    EXPECT_EQ(failure([&] { bad.ensureReady({}, false); }, &text), AiError::Kind::NotStarted);
    EXPECT_NE(text.find("memoria insufficiente"), std::string::npos) << text;
    // Il caricamento si ritenta solo su richiesta: il file ora è valido, ma serve retry.
    d.write("modelli con spazi/prova.gguf", "GGUF");
    EXPECT_EQ(failure([&] { bad.ensureReady({}, false); }), AiError::Kind::NotStarted);
    EXPECT_NO_THROW(bad.ensureReady({}, true));

    o.model = d.write("altro.gguf", "PK..");
    EXPECT_NE((failure([&] { LlamaServer(o).ensureReady({}, true); }, &text), text).find("non è un modello GGUF"), std::string::npos);
    o.model.clear();
    EXPECT_NE((failure([&] { LlamaServer(o).ensureReady({}, true); }, &text), text).find("Scegli il file"), std::string::npos);
    o = options("");
    o.server = d.path().string();
    EXPECT_NE((failure([&] { LlamaServer(o).ensureReady({}, true); }, &text), text).find("non trovato"), std::string::npos);
}
TEST_F(LlamaTest, CancellingTheWaitKeepsLoading) {
    LlamaServer s(options("lento"));
    std::stop_source stop;
    std::jthread t([&] { std::this_thread::sleep_for(std::chrono::milliseconds(200)); stop.request_stop(); });
    EXPECT_EQ(failure([&] { s.ensureReady(stop.get_token(), true); }), AiError::Kind::Cancelled);
    EXPECT_NO_THROW(s.ensureReady({}, false));
}
TEST_F(LlamaTest, EngineKeepsTheLoadedModel) {
    const auto o = options("");
    ModelSettings m;
    m.backend = kManagedLlama; m.llamaServer = o.server; m.llamaModel = o.model;
    AiEngine e;
    e.configure(m, true);
    EXPECT_TRUE(e.needsLoading());
    const auto h = e.health();
    ASSERT_TRUE(h.reachable) << h.error;
    EXPECT_EQ(h.models, std::vector<std::string>{"prova"});
    m.temperature = 0.7;
    e.configure(m, true);
    EXPECT_FALSE(e.needsLoading()) << "la temperatura non richiede di ricaricare il modello";
    ReviewRequest r;
    r.snapshot = makeSnapshot("/p/a.cpp", "int a;\n");
    EXPECT_EQ(e.review(r, {}).model, "prova");
    m.contextSize = 4096;
    e.configure(m, true);
    EXPECT_TRUE(e.needsLoading());
    e.configure(m, false);
    EXPECT_FALSE(e.health().reachable);
}
TEST_F(LlamaTest, DoesNotRestartInALoop) {
    const auto o = options("crolla");
    ModelSettings m;
    m.backend = kManagedLlama; m.llamaServer = o.server; m.llamaModel = o.model;
    AiEngine e;
    e.configure(m, true);
    ASSERT_TRUE(e.health().reachable);
    ReviewRequest r;
    r.snapshot = makeSnapshot("/p/a.cpp", "int a;\n");
    failure([&] { e.review(r, {}); });
    ASSERT_TRUE(test::waitFor([&] { return e.needsLoading(); }));
    EXPECT_EQ(failure([&] { e.review(r, {}); }), AiError::Kind::NotStarted);
    EXPECT_EQ(failure([&] { e.review(r, {}); }), AiError::Kind::NotStarted);
    EXPECT_TRUE(e.health().reachable) << "l'utente può riavviarlo";
}

namespace {
struct DownloadTest : LlamaTest {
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
