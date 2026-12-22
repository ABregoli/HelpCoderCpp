#include <gtest/gtest.h>

#include "patch/patch_engine.h"
#include "test_support.h"
#include "utils/hash.h"
using namespace hc;
using namespace hc::patch;

static Suggestion sug(const std::string& text, int line, const std::string& a, const std::string& b) {
    Suggestion s;
    s.line = line; s.affectedCode = a; s.alternativeCode = b; s.snapshot = makeSnapshot("/a.cpp", text);
    return s;
}
TEST(Propose, FollowsMovedCodeButRefusesAmbiguity) {
    const auto s = sug("a\nb\nc\n", 2, "b\n", "B\n");
    EXPECT_EQ(propose("a\nb\nc\n", s), "a\nB\nc\n");
    EXPECT_EQ(propose("nuova\na\nb\nc\n", s), "nuova\na\nB\nc\n");
    EXPECT_FALSE(propose("a\nb2\nc\n", s));
    EXPECT_FALSE(propose("b\nb\n", s));
    EXPECT_EQ(propose("b\nx\nb\n", sug("b\nx\nb\n", 3, "b\n", "B\n")), "b\nx\nB\n");
    EXPECT_FALSE(propose("ab\n", s)) << "una riga che termina uguale non è la stessa riga";
}
TEST(Rebase, KeepsLaterUserEdits) {
    const ApprovedPatch p{1, "", "1\n2\n3\n4\n5\n6\n7\n8\n", "1\n2\n3\nQUATTRO\n5\n6\n7\n8\n"};
    EXPECT_EQ(rebase(p, "zero\n1\n2\n3\n4\n5\n6\n7\notto\n"), "zero\n1\n2\n3\nQUATTRO\n5\n6\n7\notto\n");
    EXPECT_FALSE(rebase(p, "1\n2\n3\n4 cambiata\n5\n6\n7\n8\n"));
    EXPECT_FALSE(rebase(p, "1\n2\n3 cambiata\n4\n5\n6\n7\n8\n")) << "contesto diverso: serve una nuova decisione";
}
struct EngineTest : testing::Test {
    test::TempDir d;
    PatchEngine e{d.path() / "p", d.path() / "backup"};
    std::string file = d.write("p/a.cpp", "uno\r\ndue\r\ntre\r\n");
    std::string read() { return *util::readFile(util::toPath(file)); }
};
TEST_F(EngineTest, AppliesWithBackupAndRollsBack) {
    const auto r = e.apply({1, file, "uno\r\ndue\r\ntre\r\n", "uno\r\nDUE\r\ntre\r\n"});
    ASSERT_TRUE(r.ok) << r.message;
    EXPECT_EQ(read(), "uno\r\nDUE\r\ntre\r\n");
    EXPECT_EQ(*util::readFile(util::toPath(r.backupPath)), "uno\r\ndue\r\ntre\r\n");
    ASSERT_TRUE(e.rollback(file, r.backupPath, r.afterHash).ok);
    EXPECT_EQ(read(), "uno\r\ndue\r\ntre\r\n");
}
TEST_F(EngineTest, RefusesConflictsAndLaterEditsOnRollback) {
    d.write("p/a.cpp", "tutto diverso\n");
    EXPECT_FALSE(e.apply({1, file, "uno\r\ndue\r\ntre\r\n", "uno\r\nDUE\r\ntre\r\n"}).ok);
    EXPECT_EQ(read(), "tutto diverso\n");
    EXPECT_FALSE(std::filesystem::exists(d.path() / "backup"));
    const auto r = e.apply({1, file, "tutto diverso\n", "x\n"});
    d.write("p/a.cpp", "x\nlavoro dell'utente\n");
    EXPECT_FALSE(e.rollback(file, r.backupPath, r.afterHash).ok);
    EXPECT_EQ(read(), "x\nlavoro dell'utente\n");
}
TEST_F(EngineTest, NeverWritesOutsideProject) {
    const auto out = d.write("fuori.cpp", "a\n");
    EXPECT_FALSE(e.apply({1, out, "a\n", "b\n"}).ok);
    EXPECT_FALSE(e.apply({1, util::fromPath(d.path()) + "/p/../fuori.cpp", "a\n", "b\n"}).ok);
#ifndef _WIN32
    std::filesystem::create_symlink(util::toPath(out), d.path() / "p/link.cpp");
    EXPECT_FALSE(e.apply({1, util::fromPath(d.path() / "p/link.cpp"), "a\n", "b\n"}).ok);
#endif
    EXPECT_EQ(*util::readFile(util::toPath(out)), "a\n");
    EXPECT_FALSE(e.rollback(file, out, util::sha256("uno\r\ndue\r\ntre\r\n")).ok);
}
