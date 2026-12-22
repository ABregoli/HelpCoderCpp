#include <gtest/gtest.h>

#include <condition_variable>
#include <nlohmann/json.hpp>

#include "integration/editor_server.h"
#include "test_support.h"
#include "utils/string_util.h"
using namespace hc;
using namespace hc::integration;
using nlohmann::json;

TEST(MinimalEdit, ReplacesOnlyChangedLines) {
    const auto e = minimalEdit("a\r\nb\r\nc\r\n", "a\r\nB\r\nB2\r\nc\r\n");
    EXPECT_EQ(e.startLine, 1); EXPECT_EQ(e.endLine, 2); EXPECT_EQ(e.text, "B\r\nB2\r\n");
    const auto ins = minimalEdit("a\na\n", "a\na\na\n");
    EXPECT_EQ(ins.endLine - ins.startLine, 0); EXPECT_EQ(ins.text, "a\n");
    const auto del = minimalEdit("a\nb", "a\n");
    EXPECT_EQ(del.startLine, 1); EXPECT_EQ(del.endLine, 2); EXPECT_EQ(del.text, "");
}
namespace {
Suggestion fix(const std::string& text, int first, int last, const std::string& replacement, Severity severity = Severity::Warning) {
    Suggestion s;
    s.id = first * 10 + static_cast<int>(severity);
    s.title = "Titolo"; s.severity = severity;
    s.snapshot = makeSnapshot("/p/a.cpp", text);
    s.line = first; s.endLine = last;
    s.affectedCode = std::string(util::linesOf(text, first, last));
    s.alternativeCode = replacement;
    return s;
}
} // namespace
TEST(InlineTexts, OnlyWholeOneLineChangesCanBeAccepted) {
    const std::string text = "void f() {\n    delete p;\n    a();\n    b();\n}\n";
    auto plain = fix(text, 5, 5, "");
    auto v = inlineTexts({fix(text, 2, 2, "    delete[] p;\n"), fix(text, 3, 4, "    c();\n    d();\n"), plain}, "it");
    ASSERT_EQ(v.size(), 3u);
    EXPECT_EQ(v[0].text, "→ delete[] p;"); EXPECT_EQ(v[0].line, 2); EXPECT_TRUE(v[0].complete);
    EXPECT_EQ(v[1].text, "Titolo"); EXPECT_FALSE(v[1].complete);
    EXPECT_EQ(v[2].text, "Titolo"); EXPECT_FALSE(v[2].complete);
    v = inlineTexts({fix(text, 3, 4, "    b();\n")}, "it");
    EXPECT_EQ(v[0].text, "→ elimina questa riga"); EXPECT_EQ(v[0].line, 3); EXPECT_TRUE(v[0].complete);
    // Troppo lunga per essere letta per intero: si passa dal confronto.
    EXPECT_FALSE(inlineTexts({fix(text, 2, 2, "    " + std::string(300, 'x') + ";\n")}, "it")[0].complete);
    // Una sola indicazione per riga, la più grave.
    v = inlineTexts({fix(text, 2, 2, "    delete[] p;\n"), fix(text, 2, 2, "", Severity::Critical)}, "it");
    ASSERT_EQ(v.size(), 1u);
    EXPECT_EQ(v[0].severity, Severity::Critical);
}
struct TestClient {
    Socket s;
    std::string in;
    explicit TestClient(int port) : s(Socket::connectLocal(port)) {}
    void send(const json& j) { auto d = j.dump() + "\n"; while (!d.empty()) if (s.send(d) == Socket::Io::Closed) return; }
    void hello(const std::string& t) { send({{"type", "hello"}, {"token", t}, {"protocol", 1}, {"editor", "prova"}}); }
    json read(int ms = 3000) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
        while (std::chrono::steady_clock::now() < end) {
            if (const auto n = in.find('\n'); n != std::string::npos) { auto j = json::parse(in.substr(0, n)); in.erase(0, n + 1); return j; }
            if (s.receive(in) == Socket::Io::Closed && in.find('\n') == std::string::npos) return "chiuso";
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return nullptr;
    }
};
struct ServerTest : testing::Test {
    std::mutex m;
    std::map<std::string, std::string> buffers;
    std::vector<std::string> closed;
    int cursor = 0;
    std::atomic<int> clients{0};
    EditorServer server{{[this](const std::string& p, std::string t, std::int64_t, int c) { std::lock_guard l(m); buffers[p] = std::move(t); cursor = c; },
                         [this](const std::string& p) { std::lock_guard l(m); closed.push_back(p); },
                         [this](const std::string&, int c) { std::lock_guard l(m); cursor = c; }, [](const std::string&) {}, [this](int n) { clients = n; }, [] { return std::string("/p"); }, {}}};
    std::string path = util::normalizePath(util::toPath("/p/a.cpp"));
    void SetUp() override { server.start(0, "segreto"); }
    template <class F> bool eventually(F f) { return test::waitFor([&] { std::lock_guard l(m); return f(); }); }
};
TEST_F(ServerTest, RequiresToken) {
    TestClient bad(server.port());
    bad.hello("sbagliato");
    EXPECT_EQ(bad.read()["type"], "error");
    EXPECT_EQ(bad.read(), "chiuso");
    TestClient browser(server.port());
    std::string http = "POST / HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n{}\n";
    browser.s.send(http);
    EXPECT_EQ(browser.read(), "chiuso");
    TestClient early(server.port());
    early.send({{"type", "buffer"}, {"path", "/p/a.cpp"}, {"text", "x"}});
    early.read();
    EXPECT_TRUE(buffers.empty());
    EXPECT_EQ(clients, 0);
}
TEST_F(ServerTest, ReceivesUnsavedBufferAndCursor) {
    TestClient c(server.port());
    c.hello("segreto");
    EXPECT_EQ(c.read()["project"], "/p");
    const std::string big(3'000'000, 'x');
    c.send({{"type", "buffer"}, {"path", "/p/a.cpp"}, {"text", big}, {"version", 7}, {"cursorLine", 3}});
    ASSERT_TRUE(eventually([&] { return buffers[path] == big && cursor == 3; }));
    EXPECT_TRUE(server.owns(path));
    c.send({{"type", "cursor"}, {"path", "/p/a.cpp"}, {"cursorLine", 9}});
    EXPECT_TRUE(eventually([&] { return cursor == 9; }));
    c.s.close();
    EXPECT_TRUE(eventually([&] { return closed.size() == 1; }));
    EXPECT_FALSE(server.owns(path));
    EXPECT_EQ(server.clientCount(), 0);
}
TEST_F(ServerTest, EditsGoThroughTheEditor) {
    TestClient c(server.port());
    c.hello("segreto");
    c.read();
    c.send({{"type", "buffer"}, {"path", "/p/a.cpp"}, {"text", "a\nb\n"}, {"version", 7}});
    ASSERT_TRUE(eventually([&] { return !buffers.empty(); }));
    std::atomic<int> result{0};
    server.applyEdit(path, "vecchio\n", "x\n", [&](bool ok, const std::string&) { result = ok ? 1 : 2; });
    EXPECT_EQ(result, 2) << "testo diverso da quello dell'editor";
    result = 0;
    server.applyEdit(path, "a\nb\n", "a\nB\n", [&](bool ok, const std::string&) { result = ok ? 1 : 2; });
    const auto e = c.read();
    EXPECT_EQ(e["type"], "applyEdit"); EXPECT_EQ(e["version"], 7); EXPECT_EQ(e["path"], "/p/a.cpp"); EXPECT_EQ(e["text"], "B\n");
    c.send({{"type", "editResult"}, {"id", e["id"]}, {"ok", true}});
    EXPECT_TRUE(test::waitFor([&] { return result == 1; }));
    result = 0;
    server.applyEdit(path, "a\nb\n", "a\nB\n", [&](bool ok, const std::string&) { result = ok ? 1 : 2; });
    c.read();
    c.s.close();
    EXPECT_TRUE(test::waitFor([&] { return result == 2; })) << "lo scollegamento chiude la richiesta";
}
TEST_F(ServerTest, InlineActionsNeedWhatTheUserSaw) {
    std::vector<std::pair<std::int64_t, InlineAction>> acts;
    server.stop();
    EditorServer s({[](const std::string&, std::string, std::int64_t, int) {}, [](const std::string&) {}, [](const std::string&, int) {}, [](const std::string&) {}, [](int) {}, [] { return std::string(); },
                    [&](std::int64_t id, InlineAction a) { std::lock_guard l(m); acts.emplace_back(id, a); }});
    s.start(0, "segreto");
    TestClient c(s.port());
    c.hello("segreto");
    c.read();
    c.send({{"type", "buffer"}, {"path", "/p/a.cpp"}, {"text", "x"}, {"version", 5}});
    ASSERT_TRUE(eventually([&] { return s.owns(path); }));
    s.publish(path, {}, {{1, 2, "→ y", Severity::Error, true}, {2, 3, "Titolo", Severity::Error, false}});
    const auto m1 = c.read();
    EXPECT_EQ(m1["inline"][0]["text"], "→ y");
    EXPECT_EQ(m1["inline"][1]["complete"], false);
    const auto act = [&](const char* type, int id, int version) { c.send({{"type", type}, {"path", "/p/a.cpp"}, {"id", id}, {"version", version}}); };
    act("accept", 9, 5);     // mai mostrato
    act("accept", 1, 4);     // testo superato
    act("accept", 1, 5);
    act("accept", 2, 5);     // incompleto: solo confronto
    act("dismiss", 2, 5);
    ASSERT_TRUE(eventually([&] { return acts.size() >= 3; }));
    using A = InlineAction;
    EXPECT_EQ(acts, (std::vector<std::pair<std::int64_t, A>>{{1, A::Apply}, {2, A::Review}, {2, A::Dismiss}}));
}
TEST(ConnectionFile, KeepsTokenAcrossRestarts) {
    test::TempDir d;
    const auto f = util::fromPath(d.path() / "editor.json");
    const auto t = prepareConnectionFile(f, 1234);
    EXPECT_EQ(t.size(), 64u);
    EXPECT_EQ(prepareConnectionFile(f, 99), t);
    EXPECT_EQ(json::parse(*util::readFile(util::toPath(f)))["port"], 99);
}
