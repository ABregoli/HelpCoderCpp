#include <gtest/gtest.h>

#include <algorithm>

#include "analyzer/rules.h"
#include "utils/string_util.h"
using namespace hc;
using namespace hc::analyzer;

namespace {
std::vector<Suggestion> run(const std::string& code, RuleOptions o = {}) { return runRules(*CppParser().parse(makeSnapshot("/p/a.cpp", code)), o); }
bool has(const std::vector<Suggestion>& v, std::string_view id) { return std::any_of(v.begin(), v.end(), [&](const auto& s) { return s.ruleId == id; }); }
const Suggestion& get(const std::vector<Suggestion>& v, std::string_view id) { return *std::find_if(v.begin(), v.end(), [&](const auto& s) { return s.ruleId == id; }); }
struct Case { const char *rule, *bad, *good; };
} // namespace

/// Ogni regola ha un esempio da segnalare e uno simile, corretto, da non segnalare.
class RuleCases : public testing::TestWithParam<Case> {};
TEST_P(RuleCases, FlagsBadAndAcceptsGood) {
    const auto& c = GetParam();
    const auto v = run(c.bad);
    ASSERT_TRUE(has(v, c.rule)) << c.bad;
    const auto& s = get(v, c.rule);
    EXPECT_FALSE(s.title.empty()); EXPECT_FALSE(s.description.empty()); EXPECT_FALSE(s.reason.empty()); EXPECT_FALSE(s.solution.empty()); EXPECT_FALSE(s.affectedCode.empty());
    EXPECT_EQ(s.title.find('{'), std::string::npos) << s.title;
    EXPECT_FALSE(has(run(c.good), c.rule)) << c.good;
}
INSTANTIATE_TEST_SUITE_P(All, RuleCases, testing::Values(
    Case{"syntax-error", "int f( { return 1; }", "int f() { return 1; }"},
    Case{"unused-variable", "int f() { int a = 1; return 2; }", "int f() { int a = 1; return a; }"},
    Case{"null-dereference", "int f() { int* p = nullptr; return *p; }", "int f(int* q) { int* p = nullptr; p = q; return *p; }"},
    Case{"unchecked-pointer", "void f(B* b) { auto* d = dynamic_cast<D*>(b); d->run(); }", "void f(B* b) { auto* d = dynamic_cast<D*>(b); if (d) d->run(); }"},
    Case{"out-of-bounds", "int f() { int a[4]; return a[4]; }", "int f() { int a[4]; return a[3]; }"},
    Case{"off-by-one-loop", "void f(std::vector<int>& v) { for (size_t i = 0; i <= v.size(); ++i) v[i] = 0; }", "void f(std::vector<int>& v) { for (size_t i = 0; i < v.size(); ++i) v[i] = 0; }"},
    Case{"memory-leak", "void f() { int* p = new int(3); *p = 4; }", "int* f() { int* p = new int(3); return p; }"},
    Case{"memory-leak", "void f() { char* p = (char*)malloc(3); p[0] = 1; }", "void f() { char* p = (char*)malloc(3); if (p) free(p); }"},
    Case{"raw-new", "void f() { A* p = new A; p->x(); delete p; }", "void f() { auto p = std::make_unique<A>(); p->x(); }"},
    Case{"delete-mismatch", "void f() { int* p = new int[3]; delete p; }", "void f() { int* p = new int[3]; delete[] p; }"},
    Case{"use-after-delete", "int f(A* p) { delete p; return p->x; }", "int f(A* p) { int x = p->x; delete p; return x; }"},
    Case{"resource-leak", "void f() { FILE* h = fopen(\"a\", \"r\"); if (h) fgetc(h); }", "void f() { FILE* h = fopen(\"a\", \"r\"); if (h) fclose(h); }"},
    Case{"malloc-in-cpp", "void f() { void* p = malloc(3); free(p); }", "void f() { std::vector<char> p(3); }"},
    Case{"assignment-in-condition", "void f(int a) { if (a = 3) g(); }", "void f(int a) { if (a == 3) g(); if (int b = h()) g(); }"},
    Case{"return-local-address", "const std::string& f() { std::string s = \"a\"; return s; }", "std::string f() { std::string s = \"a\"; return s; }"},
    Case{"type-mismatch", "void f() { int a = \"x\"; g(a); }", "void f() { const char* a = \"x\"; g(a); }"},
    Case{"unsafe-c-function", "void f(char* a, const char* b) { strcpy(a, b); }", "void f(std::string& a, const char* b) { a = b; }"},
    Case{"command-execution", "void f(const std::string& c) { system(c.c_str()); }", "void f() { system(\"cls\"); }"},
    Case{"too-many-parameters", "void f(int a, int b, int c, int d, int e, int g, int h) {}", "void f(int a, int b) {}"},
    Case{"type-switching", "void f(B* b) { if (dynamic_cast<X*>(b)) x(); if (dynamic_cast<Y*>(b)) y(); if (dynamic_cast<Z*>(b)) z(); }", "void f(B* b) { if (dynamic_cast<X*>(b)) x(); }"},
    Case{"catch-by-value", "void f() { try { g(); } catch (std::exception e) { log(e); } }", "void f() { try { g(); } catch (const std::exception& e) { log(e); } }"},
    Case{"empty-catch", "void f() { try { g(); } catch (...) {} }", "void f() { try { g(); } catch (...) { /* già registrato */ } }"},
    Case{"throwing-destructor", "struct A { ~A() { throw 1; } };", "struct A { ~A() { try { throw 1; } catch (int) { log(); } } };"},
    Case{"thread-detach", "void f() { std::thread t(g); t.detach(); }", "void f() { std::thread t(g); t.join(); }"},
    Case{"thread-not-joined", "void f() { std::thread t(g); h(); }", "void f() { std::jthread t(g); h(); }"},
    Case{"data-race", "void f() { int n = 0; std::thread t([&] { ++n; }); ++n; t.join(); }", "void f() { std::atomic<int> n = 0; std::thread t([&] { ++n; }); t.join(); }"},
    Case{"manual-lock", "void f() { std::mutex m; m.lock(); g(); m.unlock(); }", "void f() { std::mutex m; std::scoped_lock l(m); g(); }"},
    Case{"pass-by-value", "size_t f(std::string s) { return s.size(); }", "struct A { std::string s_; A(std::string s) : s_(std::move(s)) {} };"},
    Case{"loop-copy", "void f(const std::vector<A>& v) { for (auto a : v) g(a.name); }", "void f(const std::vector<A>& v) { for (const auto& a : v) g(a.name); for (auto i : ids) h(i); }"},
    Case{"endl-in-loop", "void f() { for (int i = 0; i < 9; ++i) std::cout << i << std::endl; }", "void f() { std::cout << 1 << std::endl; }"},
    Case{"missing-virtual-destructor", "class A { public: virtual void f(); };", "class A { public: virtual ~A() = default; virtual void f(); };"},
    Case{"rule-of-five", "class A { int* p; public: ~A() { delete p; } };", "class A { int* p; public: A(const A&) = delete; A& operator=(const A&) = delete; ~A() { delete p; } };"},
    Case{"mixed-output", "void f() { printf(\"a\"); std::cout << 1; }", "void f() { std::cout << 1; }"},
    Case{"leak-on-early-exit", "int f(int a) { A* p = new A; if (a) return 1; delete p; return 0; }", "int f(int a) { A* p = new A; if (a) { delete p; return 1; } delete p; return 0; }"},
    Case{"linear-search-in-loop", "void f() { for (int x : a) if (std::find(b.begin(), b.end(), x) != b.end()) g(); }", "void f() { g(std::find(b.begin(), b.end(), 1)); }"},
    Case{"erase-front", "void f(std::vector<int>& v) { while (!v.empty()) v.erase(v.begin()); }", "void f(std::vector<int>& v) { v.erase(v.begin()); }"}));

TEST(Rules, ShapeOfFunctionsAndClasses) {
    std::string many = "int f(int a) {\n";
    for (int i = 0; i < 18; ++i) many += "  if (a == " + std::to_string(i) + ") return " + std::to_string(i) + ";\n";
    EXPECT_TRUE(has(run(many + "  return 0;\n}\n"), "high-complexity"));
    std::string longer = "void f() {\n";
    for (int i = 0; i < 90; ++i) longer += "  g(" + std::to_string(i) + ");\n";
    EXPECT_TRUE(has(run(longer + "}\n"), "long-function"));
    std::string god = "class A {\npublic:\n", wide = "class I {\npublic:\n  virtual ~I() = default;\n";
    for (int i = 0; i < 30; ++i) { god += "  void m" + std::to_string(i) + "();\n"; if (i < 14) wide += "  virtual void m" + std::to_string(i) + "() = 0;\n"; }
    EXPECT_TRUE(has(run(god + "};\n"), "god-class"));
    EXPECT_TRUE(has(run(wide + "};\n"), "fat-interface"));
}
TEST(Rules, DepthLimitsTheRulesThatRun) {
    RuleOptions o;
    o.depth = AnalysisDepth::Immediate;
    o.predictive = false;
    const std::string code = "void f() { std::thread t(g); t.detach(); int a = 1; }";
    EXPECT_FALSE(has(run(code, o), "thread-detach"));
    EXPECT_TRUE(has(run(code, o), "unused-variable"));
}
TEST(Rules, PredictsFromHistory) {
    std::string code = "int f(int a) {\n";
    for (int i = 0; i < 10; ++i) code += "  if (a == " + std::to_string(i) + ") return " + std::to_string(i) + ";\n";
    code += "  return 0;\n}\n";
    RuleOptions o;
    o.history = [](const std::string&, const std::string&) { return std::vector<int>{4, 7}; };
    const auto v = run(code, o);
    ASSERT_TRUE(has(v, "growing-complexity"));
    EXPECT_EQ(get(v, "growing-complexity").origin, Origin::Predictive);
    EXPECT_NE(get(v, "growing-complexity").description.find("4 → 7 → 11"), std::string::npos);
    o.history = [](const std::string&, const std::string&) { return std::vector<int>{12, 7}; };
    EXPECT_FALSE(has(run(code, o), "growing-complexity"));
}
TEST(Rules, ConventionsComeFromTheProject) {
    ConventionProfile p;
    p.naming["function"]["camelCase"] = 20;
    p.smartPointers = 15;
    RuleOptions o;
    o.conventions = &p;
    const auto v = run("void load_all_items() { items.push_back(new Item); }\nvoid loadMore() {}\n", o);
    ASSERT_TRUE(has(v, "naming-convention"));
    EXPECT_NE(get(v, "naming-convention").solution.find("loadAllItems"), std::string::npos);
    EXPECT_TRUE(has(v, "inconsistent-ownership"));
    p.naming["function"]["snake_case"] = 15;  // nessuno stile prevale
    EXPECT_FALSE(has(run("void load_all_items() {}\n", o), "naming-convention"));
}
TEST(Rules, PatchesAreMinimalAndValid) {
    const auto check = [](const std::string& code, std::string_view id, const std::string& expected) {
        const auto v = run(code);
        ASSERT_TRUE(has(v, id));
        const auto& s = get(v, id);
        ASSERT_TRUE(s.hasPatch());
        EXPECT_EQ(util::replaceAll(code, s.affectedCode, s.alternativeCode), expected);
    };
    check("void f() {\n  try { g(); }\n  catch (std::runtime_error e) { log(e); }\n}\n", "catch-by-value", "void f() {\n  try { g(); }\n  catch (const std::runtime_error& e) { log(e); }\n}\n");
    check("void f() {\n  int* p = new int[3];\n  delete p;\n}\n", "delete-mismatch", "void f() {\n  int* p = new int[3];\n  delete[] p;\n}\n");
    check("void f(int a) {\n  if (a = 3)\n    g();\n}\n", "assignment-in-condition", "void f(int a) {\n  if (a == 3)\n    g();\n}\n");
}
TEST(Rules, EnglishTextsAndCompleteCatalog) {
    RuleOptions o;
    o.language = "en";
    EXPECT_EQ(get(run("int f() { int a = 1; return 2; }", o), "unused-variable").title, "Unused variable \"a\"");
    EXPECT_GE(ruleCatalog("it").size(), 40u);
}
TEST(Rules, BrokenCodeDoesNotThrow) {
    for (const char* c : {"void f() { int* = new", "class { ~(", "for(;;", "template<", "int a[", "void f(){ delete ; if(=) ; for(auto:) ; }", "#include", "void f() { catch( ) {} }"}) EXPECT_NO_THROW(run(c));
}
