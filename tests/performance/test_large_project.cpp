#include <gtest/gtest.h>

#include "context/context_manager.h"
#include "database/store.h"
#include "test_support.h"
#include "utils/system_metrics.h"
using namespace hc;
using Clock = std::chrono::steady_clock;

/// Progetto generato: 600 file, circa 100.000 righe. I limiti sono larghi per reggere macchine lente.
TEST(LargeProject, IndexesAndAnswersQuickly) {
    test::TempDir d;
    for (int f = 0; f < 600; ++f) {
        std::string s = "#include \"mod" + std::to_string((f + 1) % 600) + ".h\"\nnamespace app {\n";
        for (int k = 0; k < 16; ++k) {
            const auto n = std::to_string(f * 100 + k);
            s += "int processRecord" + n + "(const std::vector<int>& values, int limit) {\n  int total = 0;\n  for (int v : values) {\n    if (v > limit) {\n      total += v * " + n + ";\n    } else {\n      total -= 1;\n    }\n  }\n  return helper" + n + "(total);\n}\n";
        }
        d.write("src/mod" + std::to_string(f) + ".cpp", s + "}\n");
    }
    const auto p = d.path() / "src/mod7.cpp";
    db::Connection c(d.path() / "index.db");
    db::migrate(c);
    WorkerQueue q("db");
    context::ContextManager cm(q, c);
    cm.open(db::ProjectStore(c).openProject(util::fromPath(d.path()), "grande"), ProjectFilter(d.path(), {}, {}));
    const auto ms = [](Clock::time_point t) { return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t).count(); };
    auto t = Clock::now();
    EXPECT_EQ(cm.indexProject({}), 600);
    const auto full = ms(t);
    t = Clock::now();
    EXPECT_EQ(cm.indexProject({}), 0);
    const auto again = ms(t);
    const auto snap = makeSnapshot(util::normalizePath(p), *util::readFile(p));
    t = Clock::now();
    const auto parsed = analyzer::CppParser().parse(snap);
    (void)analyzer::runRules(*parsed, {});
    const auto rules = ms(t);
    t = Clock::now();
    EXPECT_FALSE(cm.build({parsed, 3, 13, 2000}, {}).empty());
    const auto build = ms(t);
    const auto ram = util::SystemMetrics().sample().residentBytes / 1048576;
    std::cout << "indice completo " << full << " ms, riapertura " << again << " ms, regole su un file " << rules << " ms, contesto " << build << " ms, RAM " << ram << " MB\n";
    EXPECT_LT(full, 90000);
    EXPECT_LT(again, 10000);
    EXPECT_LT(rules, 2000);
    EXPECT_LT(build, 3000);
    EXPECT_LT(ram, 600u);
}
