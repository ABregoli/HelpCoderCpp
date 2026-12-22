#include <gtest/gtest.h>

#include <random>

#include "patch/diff.h"
using namespace hc::patch;

TEST(Diff, HunksAndSelection) {
    const auto d = diffLines("a\nb\nc\nd\ne\n", "a\nB\nc\nd\ne\nf\n");
    ASSERT_EQ(d.hunkCount, 2);
    EXPECT_EQ(d.apply({}), "a\nb\nc\nd\ne\n");
    EXPECT_EQ(d.apply({0}), "a\nB\nc\nd\ne\n");
    EXPECT_EQ(d.apply({1}), "a\nb\nc\nd\ne\nf\n");
    EXPECT_EQ(d.apply({0, 1}), "a\nB\nc\nd\ne\nf\n");
    const auto rows = d.sideBySide();
    EXPECT_TRUE(rows[1].modified);
    EXPECT_EQ(rows.back().left, -1);
}
TEST(Diff, PreservesCrLfAndMissingFinalNewline) {
    const std::string a = "x\r\ny\r\nz", b = "x\r\nY\r\nz\r\n";
    const auto d = diffLines(a, b);
    std::vector<std::size_t> all;
    for (int i = 0; i < d.hunkCount; ++i) all.push_back(static_cast<std::size_t>(i));
    EXPECT_EQ(d.apply({}), a);
    EXPECT_EQ(d.apply(all), b);
}
TEST(Diff, RandomRoundTrip) {
    std::mt19937 rng(7);
    for (int it = 0; it < 2000; ++it) {
        std::string a, b;
        for (auto* s : {&a, &b}) for (auto n = rng() % 12; n; --n) { *s += static_cast<char>('a' + rng() % 4); *s += '\n'; }
        const auto d = diffLines(a, b);
        std::vector<std::size_t> all;
        for (int i = 0; i < d.hunkCount; ++i) all.push_back(static_cast<std::size_t>(i));
        ASSERT_EQ(d.apply({}), a);
        ASSERT_EQ(d.apply(all), b);
    }
}
TEST(Diff, Unified) {
    EXPECT_EQ(unifiedDiff(diffLines("a\nb\n", "a\nc\n"), "f"), "--- a/f\n+++ b/f\n@@ -1,2 +1,2 @@\n a\n-b\n+c\n");
}
