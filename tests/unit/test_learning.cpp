#include <gtest/gtest.h>

#include <nlohmann/json.hpp>

#include "database/store.h"
#include "learning/learning.h"
#include "test_support.h"
#include "utils/string_util.h"
using namespace hc;
using namespace hc::learning;

TEST(ManualEdit, DistinguishesIntentions) {
    const auto k = [](const char* b, const char* a, const char* p, bool gone) { return classifyManualEdit(b, a, p, gone); };
    EXPECT_EQ(k("x = 1;", "x = 1;", "", false), std::nullopt);
    EXPECT_EQ(k("int a = f();", "int a = f();", "", true), FeedbackKind::Completion) << "risolto continuando a scrivere altrove";
    EXPECT_EQ(k("catch (std::exception e) {", "catch (const std::exception& e) {", "catch (const std::exception& e) {", true), FeedbackKind::Adopted);
    EXPECT_EQ(k("delete p;", "p.reset();", "delete[] p;", true), FeedbackKind::Corrected);
    EXPECT_EQ(k("foo(a);", "bar(b, c);", "", false), FeedbackKind::Intentional);
    EXPECT_EQ(k("foo(a);", "", "foo(b);", true), FeedbackKind::Intentional);
    EXPECT_EQ(k("if (a", "if (a && b) {", "", true), FeedbackKind::Completion);
    EXPECT_EQ(k("foo(a);", "foo(a); bar();", "", false), FeedbackKind::Completion);
}
TEST(ManualEdit, RegionFollowsTheCode) {
    EXPECT_EQ(regionAfter("a\nb\nc\n", "n\na\nB\nc\n", 2, 2), "B\n");
    EXPECT_EQ(regionAfter("a\nb\nc\n", "a\nc\n", 2, 2), "");
    EXPECT_EQ(regionAfter("a\nb\nc\nd\n", "a\nb\nx\nc\nd\n", 2, 3), "b\nx\nc\n");
    EXPECT_EQ(regionAfter("a\nb\n", "n\na\nb\n", 1, 1), "a\n");
}
TEST(Preferences, LearnsGraduallyAndNeverHidesErrors) {
    PreferenceModel m;
    Suggestion s;
    s.ruleId = "raw-new"; s.category = Category::Memory; s.severity = Severity::Improvement;
    m.add("raw-new", Category::Memory, -1, 0);
    EXPECT_FALSE(m.suppresses(s)) << "un solo rifiuto non basta";
    for (int i = 0; i < 4; ++i) m.add("raw-new", Category::Memory, -1, 0);
    EXPECT_TRUE(m.suppresses(s));
    s.severity = Severity::Error;
    EXPECT_FALSE(m.suppresses(s));
    PreferenceModel old;
    for (int i = 0; i < 5; ++i) old.add("raw-new", Category::Memory, -1, 720);
    s.severity = Severity::Improvement;
    EXPECT_FALSE(old.suppresses(s)) << "i rifiuti vecchi perdono peso";
    PreferenceModel mixed;
    for (int i = 0; i < 5; ++i) { mixed.add("raw-new", Category::Memory, -1, 0); mixed.add("raw-new", Category::Memory, 1, 0); }
    EXPECT_FALSE(mixed.suppresses(s));
}
struct LearningTest : testing::Test {
    db::Connection c{":memory:"};
    LearningStore store{c};
    std::int64_t project = 0;
    void SetUp() override { db::migrate(c); project = db::ProjectStore(c).openProject("/p", "prova"); }
    Feedback make(FeedbackKind k, const std::string& final = {}) {
        Feedback f;
        f.project = project; f.kind = k; f.finalCode = final; f.context = "void f()";
        f.suggestion.ruleId = "delete-mismatch"; f.suggestion.title = "T"; f.suggestion.affectedCode = "delete p;\n"; f.suggestion.alternativeCode = "delete[] p;\n"; f.suggestion.filePath = "/p/a.cpp";
        return f;
    }
    int count(const char* sql) { auto s = c.prepare(sql); s.step(); return static_cast<int>(s.integer(0)); }
};
TEST_F(LearningTest, OnlyExplicitChoicesBecomeSamples) {
    store.record(make(FeedbackKind::Completion));
    store.record(make(FeedbackKind::Intentional, "altro"));
    EXPECT_EQ(count("SELECT COUNT(*) FROM training_samples"), 0);
    EXPECT_DOUBLE_EQ(store.preferences().score("delete-mismatch", Category::Bug), 0.5);
    store.record(make(FeedbackKind::Applied, "delete[] p;\n"));
    store.record(make(FeedbackKind::PatchEdited, "v.clear();\n"));
    EXPECT_EQ(count("SELECT COUNT(*) FROM training_samples"), 2);
    EXPECT_GT(store.preferences().score("delete-mismatch", Category::Bug), 0.6);
    EXPECT_NE(store.promptSummary(project).find("v.clear();"), std::string::npos);
}
TEST_F(LearningTest, ExportsValidDataset) {
    test::TempDir d;
    for (int i = 0; i < 30; ++i) { auto f = make(FeedbackKind::Applied, "delete[] p;\n"); f.context = "void f" + std::to_string(i) + "() \xff"; store.record(f); }
    store.record(make(FeedbackKind::Rejected));
    const auto r = store.exportDataset(d.path() / "out");
    EXPECT_EQ(r.training + r.validation, 30);
    EXPECT_GT(r.validation, 0);
    EXPECT_EQ(r.preference, 31);
    for (const char* f : {"train.jsonl", "valid.jsonl", "preference.jsonl"})
        for (const auto& l : util::splitLines(*util::readFile(d.path() / "out" / f))) EXPECT_TRUE(nlohmann::json::accept(l));
    const auto first = nlohmann::json::parse(util::splitLines(*util::readFile(d.path() / "out/train.jsonl")).front());
    EXPECT_EQ(first["messages"][2]["content"], "delete[] p;\n");
    EXPECT_TRUE(std::filesystem::exists(d.path() / "out/LEGGIMI.md"));
}
TEST_F(LearningTest, HabitsResetAndClear) {
    c.exec("INSERT INTO patterns VALUES(1,'/p/a.cpp','naming.function','camelCase',40),(1,'/p/a.cpp','naming.function','snake_case',3),(1,'/p/a.cpp','library','vector',9),(1,'/p/a.cpp','braces','stessa riga',5),(1,'/p/a.cpp','braces','riga successiva',5)");
    store.learnHabits(project);
    const auto s = store.promptSummary(project);
    EXPECT_NE(s.find("camelCase"), std::string::npos);
    EXPECT_NE(s.find("vector"), std::string::npos);
    EXPECT_EQ(s.find("stessa riga"), std::string::npos) << "nessuno stile prevale";
    EXPECT_NE(store.promptSummary(99).find("camelCase"), std::string::npos) << "un progetto nuovo eredita le abitudini";
    for (int i = 0; i < 5; ++i) store.record(make(FeedbackKind::Rejected));
    EXPECT_LT(store.preferences().score("delete-mismatch", Category::Bug), 0.3);
    store.resetPreferences();
    EXPECT_DOUBLE_EQ(store.preferences().score("delete-mismatch", Category::Bug), 0.5);
    EXPECT_EQ(store.view().feedback, 5);
    store.clear();
    EXPECT_EQ(store.view().feedback, 0);
    EXPECT_TRUE(store.view().preferences.empty());
}
