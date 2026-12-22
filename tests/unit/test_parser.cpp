#include <gtest/gtest.h>

#include "analyzer/parsed_file.h"
using namespace hc;
using namespace hc::analyzer;

static ParsedPtr parse(const std::string& s) { return CppParser().parse(makeSnapshot("/p/a.cpp", s)); }

TEST(Parser, ExtractsEntities) {
    const auto p = parse(R"(#include <vector>
#include "x/y.h"
namespace app::core {
class Base { public: virtual ~Base() = default; virtual int run(int a) = 0; };
class Worker final : public Base {
public:
    explicit Worker(const std::string& name);
    Worker(const Worker& o);
    int run(int a) override { if (a > 0 && a < 9) { for (int i = 0; i < a; ++i) log(i); } return a; }
    template <class T> void add(T v) { items_.push_back(v); }
private:
    std::vector<int> items_;
    int* raw_ = nullptr;
    void (*hook_)(int);
};
}
int app::core::helper(std::vector<int> v, const char* s) { return static_cast<int>(v.size()); }
)");
    EXPECT_TRUE(p->syntaxProblems.empty());
    ASSERT_EQ(p->includes.size(), 2u);
    EXPECT_TRUE(p->includes[0].system);
    EXPECT_EQ(p->includes[1].target, "x/y.h");
    ASSERT_EQ(p->classes.size(), 2u);
    EXPECT_EQ(p->classes[0].pureVirtual, 1);
    EXPECT_TRUE(p->classes[0].virtualDestructor);
    const auto& w = p->classes[1];
    EXPECT_EQ(w.qualified, "app::core::Worker");
    EXPECT_EQ(w.bases, (std::vector<std::string>{"Base"}));
    EXPECT_TRUE(w.finalClass);
    EXPECT_TRUE(w.hasCopyControl);
    EXPECT_EQ(w.methods, 2);
    ASSERT_GE(w.fields.size(), 2u);
    EXPECT_EQ(w.fields[1].type, "int*");
    ASSERT_EQ(p->functions.size(), 3u);
    const auto& run = p->functions[0];
    EXPECT_EQ(run.qualified, "app::core::Worker::run");
    EXPECT_EQ(run.className, "Worker");
    EXPECT_EQ(run.complexity, 4);
    EXPECT_EQ(run.nesting, 2);
    EXPECT_EQ(run.calls, (std::vector<std::string>{"log"}));
    const auto& h = p->functions[2];
    EXPECT_EQ(h.name, "helper");
    ASSERT_EQ(h.parameters.size(), 2u);
    EXPECT_EQ(h.parameters[0].type, "std::vector<int>");
    EXPECT_EQ(h.parameters[1].type, "const char*");
    EXPECT_EQ(p->functionAt(9)->name, "run");
    EXPECT_EQ(p->classAt(9)->name, "Worker");
    EXPECT_EQ(p->functionAt(1), nullptr);
}
TEST(Parser, ReportsSyntaxProblemsAndSurvivesGarbage) {
    EXPECT_FALSE(parse("int f() { int a = 1 return a; }")->syntaxProblems.empty());
    EXPECT_FALSE(parse("class A { void f( ; };")->syntaxProblems.empty());
    EXPECT_NO_THROW(parse(std::string("\0\xff{{{((", 8)));
    EXPECT_NO_THROW(parse("int x = " + std::string(20000, '(') + "1" + std::string(20000, ')') + ";"));
    EXPECT_TRUE(parse("")->functions.empty());
}
TEST(Parser, DuplicateBodiesShareHashIgnoringFormatting) {
    const std::string body = "{ int t = 0; for (int i = 0; i < n; ++i) { t += v[i] * 2; if (t > 100) { t -= 100; } } return t; }";
    std::string spaced = body;
    for (std::size_t i; (i = spaced.find("; ")) != std::string::npos;) spaced.replace(i, 2, ";\n    // c\n ");
    const auto p = parse("int a(int* v, int n) " + body + "\nint b(int* v, int n) " + spaced + "\n");
    ASSERT_EQ(p->functions.size(), 2u);
    EXPECT_FALSE(p->functions[0].bodyHash.empty());
    EXPECT_EQ(p->functions[0].bodyHash, p->functions[1].bodyHash);
}
