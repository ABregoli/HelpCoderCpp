#include <gtest/gtest.h>

#include "context/context_manager.h"
#include "database/store.h"
#include "test_support.h"
using namespace hc;
using namespace hc::context;

struct ContextTest : testing::Test {
    test::TempDir d;
    db::Connection c{":memory:"};
    WorkerQueue queue{"db"};
    ContextManager cm{queue, c};
    void SetUp() override { db::migrate(c); }
    void open() { cm.open(db::ProjectStore(c).openProject(util::fromPath(d.path()), "p"), ProjectFilter(d.path(), {"build"}, {})); }
    analyzer::ParsedPtr parsed(const std::string& path) { return analyzer::CppParser().parse(makeSnapshot(path, *util::readFile(util::toPath(path)))); }
    int count(const char* sql) { auto s = c.prepare(sql); s.step(); return static_cast<int>(s.integer(0)); }
};
TEST_F(ContextTest, IndexesOnlyWhatChanged) {
    d.write("src/a.cpp", "int area(int w, int h) { return w * h; }\n");
    d.write("CMakeLists.txt", "project(x)\n");
    const auto b = d.write("src/b.cpp", "int b() { return area(1, 2); }\n");
    open();
    EXPECT_EQ(cm.indexProject({}), 3);
    EXPECT_EQ(cm.indexProject({}), 0);
    d.write("src/b.cpp", "int b2() { return area(1, 3); }\n");
    EXPECT_EQ(cm.indexProject({}), 1);
    EXPECT_EQ(count("SELECT COUNT(*) FROM symbols WHERE name='b'"), 0);
    std::filesystem::remove(util::toPath(b));
    cm.indexProject({});
    EXPECT_EQ(count("SELECT COUNT(*) FROM files"), 2);
    EXPECT_EQ(count("SELECT COUNT(*) FROM patterns WHERE file LIKE '%b.cpp'"), 0);
}
TEST_F(ContextTest, GathersRelatedCode) {
    d.write("include/cart.h", "#pragma once\nclass Cart {\npublic:\n  double total() const;\n  void addItem(double price) { prices_.push_back(price); }\nprivate:\n  std::vector<double> prices_;\n};\n");
    d.write("src/tax.cpp", "double applyTax(double amount) { return amount * 1.22; }\n");
    d.write("src/invoice.cpp", "#include \"cart.h\"\nvoid printInvoice(const Cart& cart) { show(cart.total()); }\n");
    d.write("src/audio.cpp", "void playSound(int frequency) { beep(frequency); }\n");
    const auto main = d.write("src/cart.cpp", "#include \"cart.h\"\ndouble Cart::total() const {\n  double sum = 0;\n  for (double p : prices_) sum += p;\n  return applyTax(sum);\n}\n");
    d.write("CMakeLists.txt", "project(shop)\nadd_executable(shop src/cart.cpp)\n");
    open();
    cm.indexProject({});
    const auto text = cm.build({parsed(main), 2, 6, 3000}, {});
    EXPECT_NE(text.find("class Cart"), std::string::npos) << text;
    EXPECT_NE(text.find("applyTax(double amount)"), std::string::npos);
    EXPECT_NE(text.find("printInvoice"), std::string::npos);
    EXPECT_NE(text.find("project(shop)"), std::string::npos);
    EXPECT_NE(text.find("include, src"), std::string::npos);
    EXPECT_NE(text.find("addItem(double price) ;"), std::string::npos) << "nella classe i corpi dei metodi si omettono";
    EXPECT_EQ(text.find("playSound"), std::string::npos) << "codice non pertinente";
    EXPECT_LE(util::fromPath(d.path()).size(), 4096u);
    EXPECT_EQ(text.find(util::fromPath(d.path())), std::string::npos) << "percorsi relativi";
    EXPECT_LT(cm.build({parsed(main), 2, 6, 60}, {}).size(), 200u);
}
TEST_F(ContextTest, SemanticSearchRanksByMeaning) {
    d.write("a.cpp", "void saveUserProfile(User user) { database.write(user.profile); }\nvoid drawCircle(int radius) { canvas.arc(radius); }\n");
    open();
    cm.indexProject({});
    const auto h = cm.search("load the profile of a user from the database", 1, "", {});
    ASSERT_EQ(h.size(), 1u);
    EXPECT_EQ(h[0].title, "saveUserProfile");
}
TEST_F(ContextTest, FindsDuplicatesAndConventionsAcrossFiles) {
    const std::string body = "(int* v, int n) { int t = 0; for (int i = 0; i < n; ++i) { t += v[i] * 2; if (t > 100) { t -= 100; } } return t; }\n";
    d.write("a.cpp", "int sumTwice" + body);
    const auto b = d.write("b.cpp", "int computeAll" + body);
    std::string many;
    for (int i = 0; i < 15; ++i) many += "void doThing" + std::to_string(i) + "() {}\n";
    d.write("c.cpp", many);
    open();
    cm.indexProject({});
    EXPECT_EQ(cm.duplicates(*parsed(b)).at("computeAll").qualified, "sumTwice");
    EXPECT_EQ(cm.conventions().dominant("function"), "camelCase");
}
TEST_F(ContextTest, FallsBackWhenEmbeddingModelFails) {
    d.write("a.cpp", "void saveUser() { store(); }\n");
    open();
    cm.setEmbedder(std::make_shared<ModelEmbedder>("m", [](const auto&, std::stop_token) -> std::vector<std::vector<float>> { throw std::runtime_error("spento (test)"); }));
    EXPECT_EQ(cm.indexProject({}), 1);
    EXPECT_EQ(cm.search("save user", 3, "", {}).size(), 1u);
}
