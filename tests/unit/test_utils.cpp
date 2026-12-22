#include <gtest/gtest.h>

#include "test_support.h"
#include "utils/hash.h"
#include "utils/string_util.h"
#include "utils/system_metrics.h"
using namespace hc::util;

TEST(Hash, Sha256KnownVectors) {
    EXPECT_EQ(sha256(""), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    EXPECT_EQ(sha256("abc"), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    EXPECT_EQ(sha256("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"), "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    EXPECT_EQ(sha256(std::string(1000000, 'a')), "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}
TEST(Strings, Glob) {
    EXPECT_TRUE(globMatch("*.cpp", "a.cpp"));
    EXPECT_FALSE(globMatch("*.cpp", "d/a.cpp"));
    EXPECT_TRUE(globMatch("**/*.cpp", "d/e/a.cpp"));
    EXPECT_TRUE(globMatch("**/*.cpp", "a.cpp"));
    EXPECT_TRUE(globMatch("build*", "build-debug"));
    EXPECT_FALSE(globMatch("build", "builder"));
}
TEST(Strings, LinesAndOffsets) {
    const std::string t = "uno\r\ndue\n\ntre";
    EXPECT_EQ(splitLines(t), (std::vector<std::string>{"uno", "due", "", "tre"}));
    EXPECT_EQ(linesOf(t, 2, 3), "due\n\n");
    EXPECT_EQ(lineOfOffset(t, offsetOfLine(t, 4)), 4);
    EXPECT_EQ(linesOf(t, 9, 12), "");
}
TEST(Strings, Words) {
    EXPECT_EQ(identifierWords("parseHTTPRequest_fast"), (std::vector<std::string>{"parse", "http", "request", "fast"}));
    EXPECT_EQ(identifiers("int a1 = 0x1F + b;").size(), 3u);
}
TEST(Strings, SimilarityAndUtf8) {
    EXPECT_DOUBLE_EQ(similarity("a = b;", "a  =  b ;"), 1.0);
    EXPECT_LT(similarity("return x;", "throw std::runtime_error(y);"), 0.4);
    EXPECT_EQ(sanitizeUtf8("a\xff" "b"), "a\xEF\xBF\xBD" "b");
    EXPECT_EQ(ellipsize("perché", 6), "perch…");
}
TEST(Files, AtomicWriteAndContainment) {
    hc::test::TempDir d;
    const auto f = d.path() / toPath("è nuovo/file.cpp");
    writeFileAtomic(f, "x\r\n");
    writeFileAtomic(f, "y");
    EXPECT_EQ(readFile(f), "y");
    EXPECT_EQ(std::distance(std::filesystem::directory_iterator(f.parent_path()), {}), 1);
    EXPECT_TRUE(isInside(d.path(), f));
    EXPECT_FALSE(isInside(d.path() / "a", d.path() / "ab"));
    EXPECT_FALSE(isInside(d.path() / "a", d.path() / "a" / ".." / "b"));
    EXPECT_FALSE(readFile(d.path()));
}
TEST(Metrics, Sample) {
    SystemMetrics m;
    const auto u = m.sample();
    EXPECT_GT(u.residentBytes, 100000u);
    EXPECT_GE(u.cpuPercent, 0);
}
