// Prova con un modello vero. Si attiva con HC_LIVE_GGUF = file da caricare nel programma, oppure con HC_LIVE_OLLAMA o
// HC_LIVE_LLAMACPP = indirizzo del server e HC_LIVE_MODEL = nome del modello; senza queste variabili viene saltata.
#include <gtest/gtest.h>

#include <chrono>
#include <cstdlib>

#include "ai/engine.h"
#include "utils/logging.h"
#include "utils/string_util.h"
using namespace hc;
using namespace hc::ai;

static std::string env(const char* n) {
#ifdef _MSC_VER
    char* v = nullptr; std::size_t len = 0;
    if (_dupenv_s(&v, &len, n) || !v) return {};
    std::string s(v); free(v); return s;
#else
    const char* v = std::getenv(n); return v ? v : "";
#endif
}
struct Live : testing::TestWithParam<const char*> {
    AiEngine engine;
    void SetUp() override {
        const std::string backend = GetParam();
        const auto target = env(backend == kLocalLlama ? "HC_LIVE_GGUF" : backend == "ollama" ? "HC_LIVE_OLLAMA" : "HC_LIVE_LLAMACPP");
        if (target.empty()) GTEST_SKIP() << "modello o server non indicato";
        ModelSettings m;
        m.backend = backend;
        if (backend == kLocalLlama) m.llamaModel = target; else m.urls[backend] = target;
        m.fast = m.medium = m.advanced = env("HC_LIVE_MODEL");
        m.contextSize = 4096; m.maxOutputTokens = 700; m.timeoutSeconds = 170;
        log::setLevel("trace");
        engine.configure(m, true);
    }
};
TEST_P(Live, ReviewsRealCode) {
    ASSERT_TRUE(engine.health().reachable) << engine.health().error;
    ReviewRequest r;
    r.snapshot = makeSnapshot("/p/buffer.cpp", "#include <cstring>\nchar* copyName(const char* name) {\n    char* out = new char[strlen(name)];\n    strcpy(out, name);\n    return out;\n}\n\nint average(int total, int count) {\n    return total / count;\n}\n");
    r.lastLine = 10;
    for (int i = 0; i < kCategoryCount; ++i) r.categories.push_back(static_cast<Category>(i));
    const auto out = engine.review(r, {});
    for (const auto& s : out.suggestions) std::cout << "[" << toString(s.severity) << "] " << s.line << "-" << s.endLine << " " << s.title << "\n  " << s.description << "\n  patch: " << s.alternativeCode << "\n";
    EXPECT_FALSE(out.suggestions.empty());
    for (const auto& s : out.suggestions) { EXPECT_GE(s.line, 1); EXPECT_LE(s.endLine, 10); EXPECT_FALSE(s.affectedCode.empty()); }
}
TEST_P(Live, ExplainsAndCanBeCancelled) {
    ExplainRequest e;
    e.suggestion.title = "Divisione per zero";
    e.suggestion.description = "count può valere zero.";
    e.code = "int average(int total, int count) { return total / count; }";
    std::stop_source stop;
    std::string text;
    try { engine.explain(e, [&](const std::string& c) { text += c; if (text.size() > 60) stop.request_stop(); }, stop.get_token()); }
    catch (const AiError& x) { EXPECT_EQ(x.kind, AiError::Kind::Cancelled) << x.what(); }
    EXPECT_GT(text.size(), 60u);
    std::cout << text << "\n";
}
TEST_P(Live, CompletesCode) {
    ASSERT_TRUE(engine.health().reachable) << engine.health().error;
    const struct { const char *before, *after, *expected; } cases[] = {
        {"#include <vector>\n\nint sum(const std::vector<int>& values) {\n    int total = 0;\n    for (int v : values) ", "\n    return total;\n}\n", "total"},
        {"struct Point { double x, y; };\n\ndouble dot(const Point& a, const Point& b) {\n    ", "\n}\n", "a.x * b.x"},
        {"int maxOf(int a, int b) { return a > b ? a : b; }\n\nint main() {\n    int first = 3, second = 4;\n    int m = maxOf(", ");\n    return m;\n}\n", "first"},
        {"int maxOf(int a, int b) { return a > b ? a : b; }\n\nint main() {\n    int first = 3, second = 4;\n    int m = maxOf(fi", ");\n    return m;\n}\n", "rst"},
    };
    for (const auto& c : cases) {
        const auto t = std::chrono::steady_clock::now();
        const auto text = engine.complete({{}, c.before, c.after, "prova.cpp", "// header incluso\nstruct Unused { int id; };\n", 128, {}}, {});
        std::cout << "[" << text << "] " << std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t).count() << " ms\n";
        EXPECT_NE(text.find(c.expected), std::string::npos) << text;
    }
}
INSTANTIATE_TEST_SUITE_P(Backends, Live, testing::Values("ollama", "llamacpp", kLocalLlama.data()), [](const auto& i) { return util::replaceAll(i.param, "-", "_"); });
