#include <gtest/gtest.h>

#include <algorithm>

#include "analyzer/clang_tidy.h"
#include "test_support.h"
#include "utils/process.h"
using namespace hc;
using namespace hc::analyzer;

TEST(Process, CapturesOutputTimesOutAndReportsMissing) {
#ifdef _WIN32
    const std::vector<std::string> echo{"cmd", "/c", "echo ciao"}, slow{"ping", "-n", "20", "127.0.0.1"};
#else
    const std::vector<std::string> echo{"echo", "ciao"}, slow{"sleep", "20"};
#endif
    using namespace std::chrono_literals;
    const auto r = util::runProcess(echo, {}, 5s);
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_EQ(r.output.substr(0, 4), "ciao");
    const auto t = std::chrono::steady_clock::now();
    EXPECT_TRUE(util::runProcess(slow, {}, 300ms).timedOut);
    std::stop_source s;
    s.request_stop();
    EXPECT_TRUE(util::runProcess(slow, {}, 10s, s.get_token()).cancelled);
    EXPECT_LT(std::chrono::steady_clock::now() - t, 5s);
    EXPECT_THROW(util::runProcess({"programma-che-non-esiste-hc"}, {}, 1s), std::runtime_error);
}
TEST(ClangTidy, ParsesOutput) {
    test::TempDir d;
    const auto p = d.write("a.cpp", "int a;\nint b;\n");
    const auto s = makeSnapshot(p, "int a;\nint b;\n");
    const std::string out = p + ":2:5: warning: messaggio [bugprone-x,cert-y]\n  int b;\n" + p + ":1:1: error: tipo sconosciuto 'X' [clang-diagnostic-error]\n/altro.h:1:1: warning: fuori [bugprone-z]\n" + p + ":2:9: warning: messaggio [bugprone-x]\n";
    const auto v = parseClangTidy(out, s, "it");
    ASSERT_EQ(v.size(), 2u);
    EXPECT_EQ(v[0].affectedCode, "int b;\n");
    EXPECT_EQ(v[1].severity, Severity::Error);
    std::string note;
    EXPECT_EQ(parseClangTidy(p + ":1:10: error: 'q.h' file not found [clang-diagnostic-error]\n" + out, s, "it", &note).size(), 1u);
    EXPECT_NE(note.find("q.h"), std::string::npos);
}
TEST(ClangTidy, AnalysesUnsavedContentWithTypes) {
    test::TempDir d;
    const auto p = d.write("src/a.cpp", "int salvato;\n");
    ClangTidyOptions o;
    o.projectRoot = d.path();
    o.scratchDir = d.path() / "scratch";
    o.checks = "-*,clang-diagnostic-*,bugprone-*,clang-analyzer-*";
    const auto r = runClangTidy(makeSnapshot(p, "struct A {};\nint f(int c) {\n  A a;\n  int x = a;\n  int* q = nullptr;\n  return c ? *q : x;\n}\n", true), o, {});
    if (!r.available) GTEST_SKIP() << "clang-tidy non installato";
    EXPECT_TRUE(std::any_of(r.suggestions.begin(), r.suggestions.end(), [](const auto& s) { return s.severity == Severity::Error && s.line == 4; }));
    EXPECT_EQ(util::readFile(util::toPath(p)), "int salvato;\n");
    EXPECT_TRUE(std::filesystem::is_empty(d.path() / "scratch"));
    o.executable = "clang-tidy-inesistente";
    EXPECT_FALSE(runClangTidy(makeSnapshot(p, ""), o, {}).available);
}
