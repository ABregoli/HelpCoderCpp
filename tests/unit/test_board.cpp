#include <gtest/gtest.h>

#include "app/suggestion_board.h"
#include "utils/string_util.h"
using namespace hc;
using namespace hc::app;
using learning::FeedbackKind;

struct BoardTest : testing::Test {
    db::Connection c{":memory:"};
    db::ProjectStore store{c};
    std::vector<FeedbackKind> seen;
    std::unique_ptr<SuggestionBoard> b;
    void SetUp() override {
        db::migrate(c);
        b = std::make_unique<SuggestionBoard>(store, [this](FeedbackKind k, const Suggestion&, const std::string&) { seen.push_back(k); });
        b->open(store.openProject("/p", "p"));
    }
    static Suggestion make(const SnapshotPtr& s, int line, const std::string& alt, Origin o = Origin::StaticRule, Category cat = Category::Memory) {
        Suggestion x;
        x.ruleId = o == Origin::Ai ? "ai.bug" : "r"; x.title = "Problema"; x.category = cat; x.severity = Severity::Warning; x.origin = o; x.filePath = s->path;
        x.line = x.endLine = line; x.affectedCode = std::string(util::linesOf(s->text, line, line)); x.alternativeCode = alt; x.snapshot = s; x.detectedAt = nowSeconds() - 60;
        return x;
    }
    static SnapshotPtr text(const std::string& t) { return makeSnapshot("/p/a.cpp", t); }
    std::vector<Suggestion> visible() { return b->visible("/p/a.cpp", {}, nullptr); }
};
TEST_F(BoardTest, FeedbackComesFromSettledTextNotFromTyping) {
    const auto v1 = text("a();\ndelete p;\n"), typing = text("a();\ndelete[ p;\n"), v2 = text("a();\ndelete[] p;\n");
    b->update({Source::Rules, v1, {make(v1, 2, "delete[] p;\n")}, Trigger::Pause, {}});
    b->update({Source::Rules, typing, {}, Trigger::Typing, {2, 2}});
    EXPECT_TRUE(visible().empty());
    EXPECT_TRUE(seen.empty()) << "a metà parola non c'è ancora una decisione";
    b->update({Source::Rules, v2, {}, Trigger::Pause, {}});
    EXPECT_EQ(seen, std::vector{FeedbackKind::Adopted});
}
TEST_F(BoardTest, NewProblemsWaitWhileTypingTheLine) {
    const auto v = text("a();\ndelete p;\n");
    b->update({Source::Rules, v, {make(v, 2, "")}, Trigger::Typing, {2, 2}});
    EXPECT_TRUE(visible().empty());
    b->update({Source::Rules, v, {make(v, 2, "")}, Trigger::Pause, {2, 2}});
    EXPECT_EQ(visible().size(), 1u);
}
TEST_F(BoardTest, AiResultForOldTextFollowsTheCode) {
    const auto v1 = text("a();\nb();\n"), v2 = text("nuova();\na();\nb();\n");
    b->update({Source::Rules, v1, {}, Trigger::Pause, {}});
    b->update({Source::Rules, v2, {}, Trigger::Typing, {1, 1}});
    b->update({Source::Ai, v1, {make(v1, 2, "c();\n", Origin::Ai)}, Trigger::Pause, {1, 2}});
    ASSERT_EQ(visible().size(), 1u);
    EXPECT_EQ(visible()[0].line, 3);
    // Riga scritta a metà: nascosto, ma torna se il codice torna com'era.
    b->update({Source::Rules, text("nuova();\na();\nb;\n"), {}, Trigger::Typing, {3, 3}});
    EXPECT_TRUE(visible().empty());
    b->update({Source::Rules, v2, {}, Trigger::Pause, {3, 3}});
    EXPECT_EQ(visible().size(), 1u);
}
TEST_F(BoardTest, SourcesDoNotRepeatEachOther) {
    const auto v = text("a();\ndelete p;\n");
    b->update({Source::Rules, v, {make(v, 2, "")}, Trigger::Pause, {}});
    b->update({Source::Clang, v, {make(v, 2, "", Origin::Clang, Category::Bug)}, Trigger::Pause, {}});
    b->update({Source::Ai, v, {make(v, 2, "", Origin::Ai), make(v, 1, "", Origin::Ai, Category::Performance)}, Trigger::Pause, {}});
    ASSERT_EQ(visible().size(), 2u);
    b->remove(visible()[0].id);
    EXPECT_EQ(b->files().size(), 1u);
}
