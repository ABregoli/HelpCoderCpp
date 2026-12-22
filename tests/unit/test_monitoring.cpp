#include <gtest/gtest.h>

#include <mutex>

#include "monitoring/code_monitor.h"
#include "test_support.h"
using namespace hc;
using namespace std::chrono_literals;

TEST(EditClassifier, RecognisesWhatWasCompleted) {
    const auto t = [](std::string a, std::string b) { return classifyEdit(a, b).trigger; };
    EXPECT_EQ(t("int f() {\n  int a = 1", "int f() {\n  int a = 1;"), Trigger::StatementCompleted);
    EXPECT_EQ(t("int f() {\n  return 1;\n", "int f() {\n  return 1;\n}"), Trigger::FunctionClosed);
    EXPECT_EQ(t("int A::f(std::string s = \"{\") const noexcept {\n  return 1;\n", "int A::f(std::string s = \"{\") const noexcept {\n  return 1;\n}\n"), Trigger::FunctionClosed);
    EXPECT_EQ(t("struct S {\n  int a;\n", "struct S {\n  int a;\n};\n"), Trigger::DeclarationClosed);
    EXPECT_EQ(t("void f() { if (a) { b();", "void f() { if (a) { b(); }"), Trigger::StatementCompleted);
    EXPECT_EQ(t("void f() ", "void f() {}"), Trigger::Typing);
    EXPECT_EQ(t("// nota", "// nota;"), Trigger::Typing);
    EXPECT_EQ(t("int a = 1'00", "int a = 1'000;"), Trigger::StatementCompleted);
    const auto e = classifyEdit("a\nb\nc\n", "a\nX\nY\nc\n");
    EXPECT_EQ(e.firstLine, 2);
    EXPECT_EQ(e.lastLine, 3);
}
TEST(Scheduler, DebounceAndTypingInterval) {
    ChangeScheduler s;
    s.setOptions({true, true, true, 500ms, 1000ms});
    const ChangeScheduler::Time t0{};
    int typing = 0, pause = 0;
    // Digitazione continua per 3 secondi, un tasto ogni 100 ms.
    for (int i = 0; i <= 30; ++i) {
        s.edit("f", {i + 1, i + 1, Trigger::Typing, true}, t0 + i * 100ms);
        for (const auto& d : s.take(t0 + i * 100ms)) (d.trigger == Trigger::Typing ? typing : pause)++;
    }
    EXPECT_EQ(typing, 3);
    EXPECT_EQ(pause, 0);
    EXPECT_TRUE(s.take(t0 + 3400ms).empty());
    ASSERT_TRUE(s.next());
    const auto d = s.take(*s.next());
    ASSERT_EQ(d.size(), 1u);
    EXPECT_EQ(d[0].trigger, Trigger::Pause);
    EXPECT_EQ(d[0].firstLine, 1);
    EXPECT_EQ(d[0].lastLine, 31);
    EXPECT_FALSE(s.next());
}
TEST(Scheduler, FunctionClosedIsImmediateAndReplacesPause) {
    ChangeScheduler s;
    s.setOptions({true, true, true, 500ms, 1000ms});
    s.edit("f", {1, 1, Trigger::FunctionClosed, true}, {});
    ASSERT_EQ(s.take({}).size(), 1u);
    EXPECT_TRUE(s.take(ChangeScheduler::Time{} + 10s).empty());
    s.setOptions({false, false, false, 500ms, 1000ms});
    s.edit("f", {1, 1, Trigger::FunctionClosed, true}, {});
    EXPECT_TRUE(s.take(ChangeScheduler::Time{} + 10s).empty());
}
TEST(ProjectFilter, StaysInsideProjectAndExcludes) {
    test::TempDir d;
    d.write("p/src/a.cpp", ""); d.write("p/build-x/b.cpp", ""); d.write("p/gen_x.cpp", ""); d.write("p/CMakeLists.txt", ""); d.write("p/n.txt", ""); d.write("fuori.cpp", "");
    const ProjectFilter f(d.path() / "p", {"build*"}, {"gen_*.cpp"});
    std::vector<std::string> seen;
    f.walk([&](const auto& e) { seen.push_back(e.path().filename().string()); return true; });
    std::sort(seen.begin(), seen.end());
    EXPECT_EQ(seen, (std::vector<std::string>{"CMakeLists.txt", "a.cpp"}));
    EXPECT_TRUE(f.accepts(d.path() / "p/src/nuovo.h"));
    EXPECT_FALSE(f.accepts(d.path() / "p/build-x/b.cpp"));
    EXPECT_FALSE(f.accepts(d.path() / "p/../fuori.cpp"));
}

struct MonitorTest : testing::Test {
    test::TempDir d;
    std::mutex m;
    std::vector<ChangeEvent> events;
    std::vector<std::string> removed;
    CodeMonitor monitor{{[this](ChangeEvent e) { std::lock_guard l(m); events.push_back(std::move(e)); },
                         [this](const std::string& p) { std::lock_guard l(m); removed.push_back(p); }, [](const std::string&, int) {}}};
    std::size_t count() { std::lock_guard l(m); return events.size(); }
    ChangeEvent last() { std::lock_guard l(m); return events.back(); }
    void open() {
        Settings s;
        s.debounceMs = 100; s.pollIntervalMs = 200; s.analyzeWhileTyping = false;
        monitor.open(ProjectFilter(d.path(), s.excludedDirs, {}), s);
        monitor.sync();
    }
};
TEST_F(MonitorTest, DetectsDiskChangesAndRemoval) {
    const auto a = d.write("a.cpp", "int a;\n");
    open();
    EXPECT_EQ(count(), 0u);
    d.write("a.cpp", "int a;\nint b;\n");
    ASSERT_TRUE(test::waitFor([&] { return count() == 1; }));
    EXPECT_EQ(last().snapshot->path, a);
    EXPECT_FALSE(last().snapshot->fromEditor);
    d.write("sub/n.h", "struct N {};\n");
    ASSERT_TRUE(test::waitFor([&] { return count() == 2; }));
    std::filesystem::remove(d.path() / "a.cpp");
    ASSERT_TRUE(test::waitFor([&] { std::lock_guard l(m); return removed.size() == 1; }));
}
TEST_F(MonitorTest, SavingByReplacementIsNotARemoval) {
    d.write("a.cpp", "int a;\n");
    open();
    // Eliminazione notata a metà del salvataggio.
    std::filesystem::remove(d.path() / "a.cpp");
    std::this_thread::sleep_for(350ms);
    d.write("a.cpp", "int a;\nint b;\n");
    ASSERT_TRUE(test::waitFor([&] { return count() == 1; }));
    std::this_thread::sleep_for(1300ms);
    std::lock_guard l(m);
    EXPECT_TRUE(removed.empty());
}
TEST_F(MonitorTest, UnsavedBufferWinsOverDisk) {
    const auto a = d.write("a.cpp", "int a;\n");
    open();
    monitor.updateBuffer(a, "int a;\n", 1, 1);
    ASSERT_TRUE(test::waitFor([&] { return count() == 1; }));
    EXPECT_EQ(last().trigger, Trigger::FileOpened);
    monitor.updateBuffer(a, "int a;\nint f() {\n  return 1;\n}\n", 2, 4);
    ASSERT_TRUE(test::waitFor([&] { return count() == 2; }));
    EXPECT_EQ(last().trigger, Trigger::FunctionClosed);
    EXPECT_TRUE(last().snapshot->fromEditor);
    EXPECT_EQ(last().previous->text, "int a;\n");
    d.write("a.cpp", "disco\n");
    std::this_thread::sleep_for(500ms);
    EXPECT_EQ(count(), 2u);
    EXPECT_EQ(monitor.current(a)->version, 2);
    EXPECT_FALSE(monitor.history(a).empty());
    monitor.closeBuffer(a);
    ASSERT_TRUE(test::waitFor([&] { return count() == 3; }));
    EXPECT_EQ(last().snapshot->text, "disco\n");
}
TEST_F(MonitorTest, FastTypingProducesOneAnalysis) {
    const auto a = d.write("a.cpp", "");
    open();
    monitor.updateBuffer(a, "", 0, 1);
    std::string text;
    for (int i = 0; i < 40; ++i) { text += "x"; monitor.updateBuffer(a, text, i + 1, 1); std::this_thread::sleep_for(5ms); }
    ASSERT_TRUE(test::waitFor([&] { return count() >= 2; }));
    std::this_thread::sleep_for(300ms);
    EXPECT_EQ(count(), 2u);
    EXPECT_EQ(last().snapshot->text, text);
}
