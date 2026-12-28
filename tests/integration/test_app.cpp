// Prove dell'applicazione completa: file reali, database reale, editor simulato via socket e backend AI controllato.
#include <gtest/gtest.h>

#include <algorithm>
#include <condition_variable>
#include <nlohmann/json.hpp>

#include "app/app_controller.h"
#include "test_support.h"
#include "utils/file_util.h"
#include "utils/string_util.h"
using namespace hc;
using nlohmann::json;

namespace {
struct Recorder final : IAppEvents {
    std::mutex m;
    AppStatus status; ProjectOverview overview; LearningView learning;
    std::map<std::string, std::vector<Suggestion>> suggestions;
    std::vector<PatchPreview> previews; std::vector<PatchOutcome> outcomes; std::vector<DownloadStatus> downloads; std::vector<std::string> notices, models;
    std::string explanation; bool explained = false; int opened = 0;
    std::vector<std::string> gpus; bool gpusKnown = false;
    template <class F> void set(F f) { std::lock_guard l(m); f(); }
    void onStatus(const AppStatus& s) override { set([&] { status = s; }); }
    void onSuggestions(const std::string& f, const std::vector<Suggestion>& v) override { set([&] { suggestions[f] = v; }); }
    void onOverview(const ProjectOverview& o) override { set([&] { overview = o; }); }
    void onPatchReady(const PatchPreview& p) override { set([&] { previews.push_back(p); }); }
    void onPatchOutcome(const PatchOutcome& o) override { set([&] { outcomes.push_back(o); }); }
    void onExplanation(std::int64_t, const std::string& c, bool d) override { set([&] { explanation += c; explained = explained || d; }); }
    std::string answer; int answered = 0;
    void onAnswer(std::int64_t, const std::string& c, bool d, bool) override { set([&] { answer += c; answered += d ? 1 : 0; }); }
    void onLearning(const LearningView& v) override { set([&] { learning = v; }); }
    void onModels(const std::vector<std::string>& v, const std::string&) override { set([&] { models = v; }); }
    void onGpus(const std::vector<std::string>& n) override { set([&] { gpus = n; gpusKnown = true; }); }
    void onDownload(const DownloadStatus& s) override { set([&] { downloads.push_back(s); }); }
    void onNotice(Severity, const std::string& t) override { set([&] { notices.push_back(t); }); }
    void onProjectOpened(const std::string&) override { set([&] { ++opened; suggestions.clear(); }); }
    template <class F> bool eventually(F f, int ms = 8000) { return test::waitFor([&] { std::lock_guard l(m); return f(); }, ms); }
    std::optional<Suggestion> find(const std::string& file, const std::string& rule) {
        std::lock_guard l(m);
        for (const auto& s : suggestions[file]) if (s.ruleId == rule || s.title == rule) return s;
        return std::nullopt;
    }
};
struct Script { std::mutex m; std::function<std::string(const ai::ChatRequest&, std::stop_token)> reply; std::function<std::string(const ai::CompletionRequest&, std::stop_token)> complete; std::atomic<int> calls{0}; std::vector<std::string> prompts; };
struct FakeBackend final : ai::IAiBackend {
    std::shared_ptr<Script> s;
    explicit FakeBackend(std::shared_ptr<Script> x) : s(std::move(x)) {}
    std::string name() const override { return "ollama"; }
    std::vector<std::string> listModels(std::stop_token) override { return {"qwen2.5-coder:1.5b", "qwen2.5-coder:7b", "qwen2.5-coder:14b"}; }
    ai::ChatResult chat(const ai::ChatRequest& r, const std::function<void(const std::string&)>& chunk, std::stop_token st) override {
        ++s->calls;
        std::function<std::string(const ai::ChatRequest&, std::stop_token)> f;
        { std::lock_guard l(s->m); f = s->reply; s->prompts.push_back(r.messages.back().content); }
        ai::ChatResult out;
        out.text = f ? f(r, st) : R"({"suggestions":[]})";
        if (chunk) chunk(out.text);
        return out;
    }
    std::string complete(const ai::CompletionRequest& r, std::stop_token st) override {
        std::function<std::string(const ai::CompletionRequest&, std::stop_token)> f;
        { std::lock_guard l(s->m); f = s->complete; }
        return f ? f(r, st) : std::string{};
    }
    std::vector<std::vector<float>> embed(const std::string&, const std::vector<std::string>& t, std::stop_token) override { return std::vector<std::vector<float>>(t.size(), {1.f}); }
};
const char* kCode = "#include <vector>\n\nint sum(const std::vector<int>& v) {\n    int total = 0;\n    for (int i = 0; i <= 10; ++i) {\n        total += v[i];\n    }\n    return total;\n}\n\nvoid cleanup() {\n    int* p = new int[4];\n    delete p;\n}\n";
std::string aiReply(const std::string& line, const std::string& replacement, const std::string& title = "Limite errato del ciclo") {
    return json{{"suggestions", {{{"first_line_text", line}, {"first_line", 5}, {"last_line", 5}, {"category", "bug"}, {"severity", "error"}, {"title", title}, {"description", "Legge oltre la fine"}, {"reason", "Indice fisso"}, {"solution", "Usa size()"}, {"replacement", replacement}, {"side_effects", ""}}}}}.dump();
}
} // namespace

struct AppTest : testing::Test {
    test::TempDir d;
    Recorder ui;
    std::shared_ptr<Script> script = std::make_shared<Script>();
    std::unique_ptr<app::AppController> app;
    std::string root, file;
    void SetUp() override {
        std::filesystem::create_directories(d.path() / "progetto");
        root = util::normalizePath(d.path() / "progetto");
        file = root + "/a.cpp";
        Settings s;
        s.clangTidyEnabled = false; s.debounceMs = 100; s.typingIntervalMs = 100; s.pollIntervalMs = 100; s.editorPort = 0;
        s.models.backend = "ollama";
        SettingsStore(d.path() / "dati").save(s);
    }
    void start() {
        ai::BackendFactory f;
        f.add("ollama", [s = script](const ai::BackendFactory::Endpoint&) { return std::make_unique<FakeBackend>(s); });
        f.add(std::string(kLocalLlama), [s = script](const ai::BackendFactory::Endpoint&) { return std::make_unique<FakeBackend>(s); });
        app = std::make_unique<app::AppController>(app::AppPaths{d.path() / "dati", d.path() / "nessuna"}, ui, f);
        app->start(root);
        ASSERT_TRUE(ui.eventually([&] { return ui.opened > 0; }));
        app->drain();
    }
    void write(const std::string& text) { util::writeFileAtomic(util::toPath(file), text); }
    std::string read() { return *util::readFile(util::toPath(file)); }
    /// In caso di errore mostra che cosa è comparso.
    void TearDown() override {
        if (!HasFailure()) return;
        std::lock_guard l(ui.m);
        for (const auto& [f, v] : ui.suggestions) for (const auto& x : v) std::cerr << f << ':' << x.line << '-' << x.endLine << ' ' << x.ruleId << " [" << toString(x.category) << "] " << x.title << '\n';
        for (const auto& h : ui.overview.history) std::cerr << h.kind << ' ' << h.trigger << ' ' << h.findings << ' ' << h.outcome << '\n';
        for (const auto& n : ui.notices) std::cerr << "avviso: " << n << '\n';
    }
    bool waitFor(const std::string& rule) { return test::waitFor([&] { return ui.find(file, rule).has_value(); }, 10000); }
};

TEST_F(AppTest, ChangeProducesSuggestionsWithoutTouchingFiles) {
    script->reply = [](const auto&, auto) { return aiReply("    for (int i = 0; i <= 10; ++i) {", "    for (std::size_t i = 0; i < v.size(); ++i) {"); };
    start();
    write(kCode);
    ASSERT_TRUE(waitFor("delete-mismatch"));
    ASSERT_TRUE(waitFor("Limite errato del ciclo"));
    const auto s = *ui.find(file, "Limite errato del ciclo");
    EXPECT_EQ(s.origin, Origin::Ai);
    EXPECT_EQ(s.line, 5);
    EXPECT_TRUE(s.hasPatch());
    app->drain();
    EXPECT_EQ(read(), kCode) << "nessuna modifica automatica";
    EXPECT_TRUE(ui.eventually([&] { return ui.overview.analyses >= 2 && ui.overview.history.size() >= 2 && ui.status.engine == EngineState::Ready; }));
}
TEST_F(AppTest, PatchNeedsApprovalAndCanBeUndone) {
    start();
    write(kCode);
    ASSERT_TRUE(waitFor("delete-mismatch"));
    const auto id = ui.find(file, "delete-mismatch")->id;
    app->requestPatch(id);
    ASSERT_TRUE(ui.eventually([&] { return !ui.previews.empty(); }));
    EXPECT_NE(ui.previews[0].proposedText.find("delete[] p;"), std::string::npos);
    app->applyApproved();
    ASSERT_TRUE(ui.eventually([&] { return !ui.outcomes.empty(); }));
    EXPECT_FALSE(ui.outcomes[0].ok);
    EXPECT_EQ(read(), kCode);
    app->approvePatch(id, {0});
    app->drain();
    EXPECT_EQ(read(), kCode) << "approvare non scrive";
    // L'utente continua a scrivere altrove prima di applicare.
    write(std::string("// nota\n") + kCode);
    app->applyApproved();
    ASSERT_TRUE(ui.eventually([&] { return ui.outcomes.size() == 3; }));
    EXPECT_TRUE(ui.outcomes[2].ok) << ui.outcomes[2].message;
    EXPECT_EQ(read(), util::replaceAll(std::string("// nota\n") + kCode, "delete p;", "delete[] p;"));
    ASSERT_TRUE(ui.eventually([&] { return ui.overview.changes.size() == 1; }));
    EXPECT_TRUE(test::waitFor([&] { return !ui.find(file, "delete-mismatch"); }));
    app->rollback(ui.overview.changes[0].id);
    ASSERT_TRUE(ui.eventually([&] { return ui.outcomes.size() == 4; }));
    EXPECT_TRUE(ui.outcomes[3].ok) << ui.outcomes[3].message;
    EXPECT_EQ(read(), std::string("// nota\n") + kCode);
}
TEST_F(AppTest, ConflictKeepsUserWork) {
    start();
    write(kCode);
    ASSERT_TRUE(waitFor("delete-mismatch"));
    const auto id = ui.find(file, "delete-mismatch")->id;
    app->requestPatch(id);
    ASSERT_TRUE(ui.eventually([&] { return !ui.previews.empty(); }));
    app->approvePatch(id, {0});
    const auto mine = util::replaceAll(kCode, "delete p;", "delete p; // mia riga");
    write(mine);
    app->applyApproved();
    ASSERT_TRUE(ui.eventually([&] { return ui.outcomes.size() == 2; }));
    EXPECT_FALSE(ui.outcomes[1].ok);
    EXPECT_EQ(read(), mine);
}
TEST_F(AppTest, RejectionIsRememberedAcrossRestarts) {
    start();
    write(kCode);
    ASSERT_TRUE(waitFor("delete-mismatch"));
    app->reject(ui.find(file, "delete-mismatch")->id);
    ASSERT_TRUE(test::waitFor([&] { return !ui.find(file, "delete-mismatch"); }));
    app->refreshLearning();
    ASSERT_TRUE(ui.eventually([&] { return ui.learning.feedback == 1 && ui.learning.recent.at(0).kind == "rejected"; }));
    app.reset();
    ui.suggestions.clear(); ui.opened = 0;
    start();
    app->analyzeNow(file);
    ASSERT_TRUE(ui.eventually([&] { return ui.suggestions.contains(file); }));
    app->drain();
    EXPECT_FALSE(ui.find(file, "delete-mismatch"));
}
TEST_F(AppTest, LearnsFromManualFixOnlyWhenEnabled) {
    start();
    write(kCode);
    ASSERT_TRUE(waitFor("delete-mismatch"));
    write(util::replaceAll(kCode, "delete p;", "delete[] p;"));
    ASSERT_TRUE(test::waitFor([&] { return !ui.find(file, "delete-mismatch"); }));
    app->refreshLearning();
    ASSERT_TRUE(ui.eventually([&] { return ui.learning.feedback == 1; }));
    EXPECT_EQ(ui.learning.recent[0].kind, "adopted");
    app->setProjectLearningExcluded(true);
    write(kCode);
    ASSERT_TRUE(waitFor("delete-mismatch"));
    app->reject(ui.find(file, "delete-mismatch")->id);
    app->refreshLearning();
    ASSERT_TRUE(ui.eventually([&] { return ui.learning.projectExcluded; }));
    app->drain();
    EXPECT_EQ(ui.learning.feedback, 1);
    app->clearLearning();
    EXPECT_TRUE(ui.eventually([&] { return ui.learning.feedback == 0; }));
}
TEST_F(AppTest, NetworkOffKeepsTheModelInsideTheProgram) {
    auto s = SettingsStore(d.path() / "dati").load();
    s.networkEnabled = false;
    s.models.backend = kLocalLlama;
    s.models.llamaModel = "/modelli/prova.gguf";
    s.models.llamaDevice = "Scheda / prova & C.";
    SettingsStore(d.path() / "dati").save(s);
    script->reply = [](const auto&, auto) { return aiReply("    for (int i = 0; i <= 10; ++i) {", "    for (std::size_t i = 0; i < v.size(); ++i) {"); };
    start();
    write(kCode);
    EXPECT_TRUE(waitFor("Limite errato del ciclo"));
    EXPECT_EQ(app->editorPort(), 0);
    EXPECT_EQ(app->settings().models.llamaDevice, "Scheda / prova & C.");
    app->queryGpus();
    EXPECT_TRUE(ui.eventually([&] { return ui.gpusKnown; }));
}
TEST_F(AppTest, NetworkOffMeansNoRequestsAndNoPort) {
    auto s = SettingsStore(d.path() / "dati").load();
    s.networkEnabled = false;
    SettingsStore(d.path() / "dati").save(s);
    start();
    write(kCode);
    ASSERT_TRUE(waitFor("delete-mismatch"));
    app->explain(ui.find(file, "delete-mismatch")->id, "");
    ASSERT_TRUE(ui.eventually([&] { return ui.explained; }));
    ModelSettings remote;
    remote.backend = "ollama";
    app->queryModels(remote);
    app->drain();
    EXPECT_EQ(script->calls, 0);
    EXPECT_TRUE(ui.models.empty());
    EXPECT_EQ(app->editorPort(), 0);
    EXPECT_EQ(ui.status.engine, EngineState::Disabled);
}
TEST_F(AppTest, ExplanationPreemptsAndReviewResumes) {
    std::atomic<int> reviews{0};
    script->reply = [&](const ai::ChatRequest& r, std::stop_token st) -> std::string {
        if (r.jsonSchema.empty()) return "Perché l'array va liberato con delete[].";
        if (++reviews == 1) { while (!st.stop_requested()) std::this_thread::sleep_for(std::chrono::milliseconds(5)); throw ai::AiError(ai::AiError::Kind::Cancelled, "x"); }
        return aiReply("    for (int i = 0; i <= 10; ++i) {", "    for (std::size_t i = 0; i < v.size(); ++i) {");
    };
    start();
    write(kCode);
    ASSERT_TRUE(waitFor("delete-mismatch"));
    ASSERT_TRUE(test::waitFor([&] { return reviews == 1; }, 8000));
    app->explain(ui.find(file, "delete-mismatch")->id, "perché?");
    ASSERT_TRUE(ui.eventually([&] { return ui.explained; }));
    EXPECT_NE(ui.explanation.find("delete[]"), std::string::npos);
    EXPECT_TRUE(waitFor("Limite errato del ciclo")) << "l'analisi interrotta riparte";
}
TEST_F(AppTest, AnswersQuestionsAboutTheCurrentFile) {
    script->reply = [](const ai::ChatRequest& r, auto) { return r.jsonSchema.empty() ? std::string("Somma gli elementi.") : std::string(R"({"suggestions":[]})"); };
    start();
    write(kCode);
    ASSERT_TRUE(waitFor("delete-mismatch"));
    app->ask(1, "Che cosa fa sum?", {});
    ASSERT_TRUE(ui.eventually([&] { return ui.answered == 1; }));
    EXPECT_EQ(ui.answer, "Somma gli elementi.");
    app->drain();
    std::lock_guard l(script->m);
    EXPECT_TRUE(std::any_of(script->prompts.begin(), script->prompts.end(), [](const std::string& p) {
        return p.find("Question: Che cosa fa sum?") != std::string::npos && p.find("int sum(") != std::string::npos;
    }));
}
TEST_F(AppTest, BrokenAiPatchIsNotOffered) {
    script->reply = [](const auto&, auto) { return aiReply("    for (int i = 0; i <= 10; ++i) {", "    for (int i = 0; i < v.size(; ++i) {{"); };
    start();
    write(kCode);
    ASSERT_TRUE(waitFor("Limite errato del ciclo"));
    EXPECT_FALSE(ui.find(file, "Limite errato del ciclo")->hasPatch());
}
TEST_F(AppTest, SuppressesRuleRejectedManyTimes) {
    start();
    const auto fn = [](int i) { return "void f" + std::to_string(i) + "(int a) {\n    int* p = new int(a);\n    if (*p > 0) {\n        *p = 0;\n    }\n    delete p;\n}\n"; };
    write(fn(0) + fn(1) + fn(2) + fn(3) + fn(4));
    app->analyzeNow(file);
    ASSERT_TRUE(waitFor("raw-new"));
    for (int i = 0; i < 4; ++i) {
        app->drain();
        const auto s = ui.find(file, "raw-new");
        if (!s) break;
        app->reject(s->id);
        ASSERT_TRUE(test::waitFor([&] { const auto n = ui.find(file, "raw-new"); return !n || n->id != s->id; }));
    }
    EXPECT_FALSE(ui.find(file, "raw-new")) << "le funzioni restanti non vengono più segnalate";
}

/// Editor finto che parla il protocollo reale.
struct EditorTest : AppTest {
    integration::Socket s;
    std::string in, token;
    void connect() {
        start();
        const auto j = json::parse(*util::readFile(d.path() / "dati/editor.json"));
        token = j["token"];
        s = integration::Socket::connectLocal(j["port"]);
        send({{"type", "hello"}, {"token", token}, {"protocol", 1}, {"editor", "prova"}});
        EXPECT_EQ(read("welcome")["project"], root);
    }
    void send(const json& j) { auto t = j.dump() + "\n"; while (!t.empty()) if (s.send(t) == integration::Socket::Io::Closed) return; }
    void buffer(const std::string& text, int version, int cursor = 1) { send({{"type", "buffer"}, {"path", file}, {"text", text}, {"version", version}, {"cursorLine", cursor}}); }
    using AppTest::read;
    json read(const std::string& type) {
        json out;
        test::waitFor([&] {
            s.receive(in);
            for (auto n = in.find('\n'); n != std::string::npos; n = in.find('\n')) { auto j = json::parse(in.substr(0, n)); in.erase(0, n + 1); if (j["type"] == type) { out = j; return true; } }
            return false;
        });
        return out;
    }
};
TEST_F(EditorTest, AnalyzesUnsavedTextAndEditsTheBuffer) {
    write("int main() { return 0; }\n");
    connect();
    buffer(kCode, 3, 12);
    ASSERT_TRUE(waitFor("delete-mismatch"));
    EXPECT_TRUE(ui.eventually([&] { return ui.status.editors == 1; }));
    json items;
    ASSERT_TRUE(test::waitFor([&] { items = read("suggestions")["items"]; return !items.empty(); }));
    const auto id = ui.find(file, "delete-mismatch")->id;
    app->requestPatch(id);
    ASSERT_TRUE(ui.eventually([&] { return !ui.previews.empty(); }));
    app->approvePatch(id, {0});
    app->applyApproved();
    const auto e = read("applyEdit");
    ASSERT_EQ(e["version"], 3);
    EXPECT_EQ(e["text"], "    delete[] p;\n");
    EXPECT_EQ(e["startLine"], 12);
    buffer(util::replaceAll(kCode, "delete p;", "delete[] p;"), 4);
    send({{"type", "editResult"}, {"id", e["id"]}, {"ok", true}});
    ASSERT_TRUE(ui.eventually([&] { return ui.outcomes.size() == 2; }));
    EXPECT_TRUE(ui.outcomes[1].ok) << ui.outcomes[1].message;
    EXPECT_EQ(AppTest::read(), "int main() { return 0; }\n") << "il disco resta all'editor";
    ASSERT_TRUE(ui.eventually([&] { return ui.overview.changes.size() == 1; }));
    EXPECT_EQ(ui.overview.changes[0].target, "editor");
}
TEST_F(EditorTest, AcceptsTheTextShownInline) {
    write("int main() { return 0; }\n");
    connect();
    buffer(kCode, 3, 12);
    json shown;
    ASSERT_TRUE(test::waitFor([&] {
        const auto message = read("suggestions");
        for (const auto& t : message.value("inline", json::array())) if (t["text"] == "→ delete[] p;") shown = t;
        return !shown.is_null();
    }));
    EXPECT_EQ(shown["line"], 13);
    ASSERT_EQ(shown["complete"], true);
    send({{"type", "accept"}, {"path", file}, {"id", shown["id"]}, {"version", 3}});
    const auto e = read("applyEdit");
    ASSERT_EQ(e["text"], "    delete[] p;\n");
    buffer(util::replaceAll(kCode, "delete p;", "delete[] p;"), 4);
    send({{"type", "editResult"}, {"id", e["id"]}, {"ok", true}});
    ASSERT_TRUE(ui.eventually([&] { return ui.overview.changes.size() == 1; }));
    EXPECT_TRUE(ui.previews.empty());
    EXPECT_EQ(AppTest::read(), "int main() { return 0; }\n") << "il salvataggio resta all'utente";
}
TEST_F(EditorTest, RefusedEditChangesNothing) {
    write(kCode);
    connect();
    buffer(kCode, 1);
    ASSERT_TRUE(waitFor("delete-mismatch"));
    const auto id = ui.find(file, "delete-mismatch")->id;
    app->requestPatch(id);
    ASSERT_TRUE(ui.eventually([&] { return !ui.previews.empty(); }));
    app->approvePatch(id, {0});
    app->applyApproved();
    send({{"type", "editResult"}, {"id", read("applyEdit")["id"]}, {"ok", false}, {"error", "versione diversa"}});
    ASSERT_TRUE(ui.eventually([&] { return ui.outcomes.size() == 2; }));
    EXPECT_FALSE(ui.outcomes[1].ok);
    EXPECT_EQ(AppTest::read(), kCode);
    EXPECT_TRUE(ui.find(file, "delete-mismatch")) << "il suggerimento resta";
}
TEST_F(EditorTest, FilesOutsideTheProjectAreIgnored) {
    connect();
    const auto other = util::fromPath(d.path() / "fuori.cpp");
    send({{"type", "buffer"}, {"path", other}, {"text", kCode}, {"version", 1}, {"cursorLine", 1}});
    send({{"type", "analyze"}, {"path", other}});
    ASSERT_TRUE(ui.eventually([&] { return !ui.notices.empty(); }));
    app->drain();
    EXPECT_FALSE(ui.suggestions.contains(util::normalizePath(util::toPath(other))));
}
TEST_F(EditorTest, RealtimeCodeCompletesAtTheCursor) {
    write("int main() { return 0; }\n");
    util::writeFileAtomic(util::toPath(root + "/forma.h"), "struct Forma { double lato; double area() const; };\n");
    std::vector<ai::CompletionRequest> seen;
    script->complete = [&](const ai::CompletionRequest& r, std::stop_token) { std::lock_guard l(script->m); seen.push_back(r); return std::string("lato * lato;\n}\n"); };
    connect();
    buffer("#include \"forma.h\"\ndouble Forma::area() const {\n    return \n}\n", 2, 3);
    const auto ask = [&](int id, const std::string& where) {
        send({{"type", "complete"}, {"id", id}, {"path", where}, {"before", "#include \"forma.h\"\r\ndouble Forma::area() const {\r\n    return "}, {"after", "\r\n}\r\n"}});
        return read("completion");
    };
    // Il contesto del progetto arriva con la prima analisi del file; fino ad allora si completa senza.
    json r;
    ASSERT_TRUE(test::waitFor([&] { r = ask(5, file); std::lock_guard l(script->m); return !seen.empty() && !seen.back().context.empty(); }));
    EXPECT_EQ(r["id"], 5);
    EXPECT_EQ(r["text"], "lato * lato;");
    {
        std::lock_guard l(script->m);
        EXPECT_EQ(seen.back().file, "a.cpp");
        EXPECT_EQ(seen.back().before.find('\r'), std::string::npos);
        EXPECT_NE(seen.back().context.find("struct Forma"), std::string::npos) << seen.back().context;
    }
    EXPECT_EQ(ask(6, d.path().string() + "/fuori.cpp")["text"], "") << "fuori dal progetto";
    // Un problema si segnala una volta sola e l'editor riceve comunque risposta.
    { std::lock_guard l(script->m); script->complete = [](const ai::CompletionRequest&, std::stop_token) -> std::string { throw ai::AiError(ai::AiError::Kind::BadResponse, "guasto"); }; }
    EXPECT_EQ(ask(7, file)["text"], "");
    EXPECT_EQ(ask(8, file)["text"], "");
    EXPECT_TRUE(ui.eventually([&] { return std::ranges::count(ui.notices, "Realtime code: guasto") == 1; }));
    auto s2 = app->settings();
    s2.realtimeCode = false;
    app->updateSettings(s2);
    { std::lock_guard l(script->m); script->complete = [](const ai::CompletionRequest&, std::stop_token) { return std::string("x"); }; }
    EXPECT_EQ(ask(9, file)["text"], "") << "modalità spenta";
}
TEST_F(EditorTest, OnlyTheLastCompletionIsAnswered) {
    write("int main() { return 0; }\n");
    std::atomic<int> started{0};
    script->complete = [&](const ai::CompletionRequest& r, std::stop_token st) {
        ++started;
        if (r.before.ends_with("a")) { test::waitFor([&] { return st.stop_requested(); }); throw ai::AiError(ai::AiError::Kind::Cancelled, "annullata"); }
        return std::string("c");
    };
    connect();
    send({{"type", "complete"}, {"id", 1}, {"path", file}, {"before", "a"}, {"after", ""}});
    ASSERT_TRUE(test::waitFor([&] { return started == 1; }));
    send({{"type", "complete"}, {"id", 2}, {"path", file}, {"before", "ab"}, {"after", ""}});
    const auto r = read("completion");
    EXPECT_EQ(r["id"], 2);
    EXPECT_EQ(r["text"], "c");
}
