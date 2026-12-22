#include <gtest/gtest.h>

#include "database/store.h"
#include "test_support.h"
using namespace hc;

struct DatabaseTest : testing::Test {
    db::Connection c{":memory:"};
    db::ProjectStore store{c};
    std::int64_t project = 0;
    void SetUp() override { db::migrate(c); project = store.openProject("/p", "p"); }
    static Suggestion make(const std::string& code, Origin o = Origin::StaticRule) {
        Suggestion s;
        s.ruleId = "r"; s.title = "t"; s.filePath = "/p/a.cpp"; s.affectedCode = code; s.origin = o; s.line = 3; s.endLine = 4;
        return s;
    }
};
TEST_F(DatabaseTest, MigrationsAreIdempotentAndRejectFuture) {
    db::migrate(c);
    auto st = c.prepare("PRAGMA user_version");
    ASSERT_TRUE(st.step());
    EXPECT_EQ(st.integer(0), db::latestSchemaVersion());
    st.reset();
    c.exec("PRAGMA user_version=999");
    EXPECT_THROW(db::migrate(c), db::Error);
}
TEST_F(DatabaseTest, SuggestionLifecycle) {
    auto v = store.syncSuggestions(project, "/p/a.cpp", {Origin::StaticRule}, {make("x"), make("y"), make("y")});
    ASSERT_EQ(v.size(), 2u);
    const auto x = v[0].id, y = v[1].id;
    store.setStatus(x, SuggestionStatus::Rejected);
    store.setStatus(y, SuggestionStatus::Snoozed, nowSeconds() + 1000);
    EXPECT_TRUE(store.syncSuggestions(project, "/p/a.cpp", {Origin::StaticRule}, {make("x"), make("y")}).empty());
    store.setStatus(y, SuggestionStatus::Snoozed, nowSeconds() - 1);
    v = store.syncSuggestions(project, "/p/a.cpp", {Origin::StaticRule}, {make("x"), make("y")});
    ASSERT_EQ(v.size(), 1u);
    EXPECT_EQ(v[0].id, y);
    // L'analisi AI non tocca i risultati delle regole; una nuova analisi statica vuota li supera.
    EXPECT_EQ(store.syncSuggestions(project, "/p/a.cpp", {Origin::Ai}, {make("z", Origin::Ai)}).size(), 1u);
    EXPECT_EQ(store.suggestion(y)->status, SuggestionStatus::New);
    store.syncSuggestions(project, "/p/a.cpp", {Origin::StaticRule}, {});
    EXPECT_EQ(store.suggestion(y)->status, SuggestionStatus::Obsolete);
    EXPECT_EQ(store.suggestion(x)->status, SuggestionStatus::Rejected);
    const auto st = store.stats(project);
    EXPECT_EQ(st.open, 1);
    EXPECT_EQ(st.rejected, 1);
}
TEST_F(DatabaseTest, HistoryMetricsAndChanges) {
    store.recordAnalysis(project, {"/p/a.cpp", "ai", "pause", "m", 10, 300, 2, "ok"});
    store.recordAnalysis(project, {"/p/a.cpp", "ai", "pause", "m", 11, 100, 0, "ok"});
    EXPECT_DOUBLE_EQ(store.stats(project).averageAiMs, 200);
    EXPECT_EQ(store.recentAnalyses(project, 1).at(0).startedAt, 11);
    for (const int v : {3, 3, 5, 9}) store.recordMetrics(project, "/p/a.cpp", {{"f", "complexity", v}});
    EXPECT_EQ(store.metricHistory(project, "/p/a.cpp", "f", "complexity", 10), (std::vector<int>{3, 5, 9}));
    const auto id = store.recordAccepted(project, {0, 0, "/p/a.cpp", "h1", "h2", "/b", "disk", 5, false});
    store.markRolledBack(id);
    EXPECT_TRUE(store.acceptedChanges(project, 5).at(0).rolledBack);
    store.removeFile(project, "/p/a.cpp");
    EXPECT_EQ(store.stats(project).analyses, 0);
}
TEST_F(DatabaseTest, TransactionRollsBackOnException) {
    try { db::Transaction t(c); store.openProject("/q", "q"); throw 1; } catch (int) {}
    auto st = c.prepare("SELECT COUNT(*) FROM projects");
    st.step();
    EXPECT_EQ(st.integer(0), 1);
}
TEST(DatabaseFile, PersistsWithUnicodePath) {
    test::TempDir d;
    const auto f = d.path() / util::toPath("dati è/x.db");
    { db::Connection c(f); db::migrate(c); db::ProjectStore(c).openProject("/p", "è"); }
    db::Connection c(f);
    db::migrate(c);
    auto st = c.prepare("SELECT name FROM projects");
    ASSERT_TRUE(st.step());
    EXPECT_EQ(st.text(0), "è");
}
