#include <gtest/gtest.h>

#include <atomic>
#include <mutex>

#include "core/settings.h"
#include "core/worker_queue.h"
#include "test_support.h"
using namespace hc;
using namespace std::chrono_literals;

TEST(WorkerQueue, RespectsPriorityThenArrival) {
    WorkerQueue q("t");
    std::promise<void> gate;
    std::string order;
    q.submit(Priority::ImmediateSyntax, "", [&](std::stop_token) { gate.get_future().wait(); });
    ASSERT_TRUE(test::waitFor([&] { return q.pending() == 0; }));
    q.submit(Priority::Architectural, "", [&](std::stop_token) { order += '5'; });
    q.submit(Priority::Local, "", [&](std::stop_token) { order += 'a'; });
    q.submit(Priority::Local, "", [&](std::stop_token) { order += 'b'; });
    q.submit(Priority::ImmediateSyntax, "", [&](std::stop_token) { order += '1'; });
    gate.set_value();
    q.drain();
    EXPECT_EQ(order, "1ab5");
}
TEST(WorkerQueue, SameKeyCancelsRunningAndQueued) {
    WorkerQueue q("t");
    std::atomic<bool> started = false, stopped = false, queued = false;
    std::atomic<int> executed = 0;
    q.submit(Priority::Local, "k", [&](std::stop_token st) {
        started = true;
        stopped = test::waitFor([&] { return st.stop_requested(); });
        // Occupa il thread finché le altre due sono in coda: altrimenti la prima potrebbe partire prima che arrivi la seconda.
        test::waitFor([&] { return queued.load(); });
    });
    ASSERT_TRUE(test::waitFor([&] { return started.load(); }));
    q.submit(Priority::Local, "k", [&](std::stop_token) { executed += 1; });
    q.submit(Priority::Local, "k", [&](std::stop_token) { executed += 10; });
    queued = true;
    q.drain();
    EXPECT_TRUE(stopped);
    EXPECT_EQ(executed, 10);
}
TEST(WorkerQueue, ExceptionDoesNotKillThreadAndCallReturns) {
    WorkerQueue q("t");
    q.submit(Priority::Local, "", [](std::stop_token) { throw std::runtime_error("previsto dal test"); });
    EXPECT_EQ(q.call([&] { return q.call([] { return 7; }); }), 7);
    EXPECT_THROW(q.call([]() -> int { throw std::logic_error("x"); }), std::logic_error);
    q.shutdown();
    EXPECT_THROW(q.call([] { return 1; }), std::future_error);
}
TEST(WorkerQueue, ConcurrentProducers) {
    WorkerQueue q("t");
    std::atomic<int> n = 0;
    {
        std::vector<std::jthread> ts;
        for (int t = 0; t < 8; ++t)
            ts.emplace_back([&] { for (int i = 0; i < 500; ++i) q.submit(Priority::Local, "", [&](std::stop_token) { ++n; }); });
    }
    q.drain();
    EXPECT_EQ(n, 4000);
}
TEST(Settings, RoundTripAndClamp) {
    test::TempDir d;
    SettingsStore store(d.path());
    Settings s = store.load();
    EXPECT_EQ(s, Settings{});
    s.debounceMs = 5;
    s.language = "en";
    s.categories[2] = false;
    s.window.mode = DashboardMode::Compact;
    s.window.dock = DockSide::Right;
    s.models.urls["ollama"] = "http://localhost:9999";
    s.excludedFiles = {"generated_*.cpp"};
    s.models.externalFast = "veloce";
    s.models.externalApproved = "https://esempio.it/v1";
    store.save(s);
    auto r = store.load();
    EXPECT_EQ(r.debounceMs, 100);
    r.debounceMs = 5;
    EXPECT_EQ(r, s);
}
TEST(Settings, CorruptAndWrongTypes) {
    test::TempDir d;
    d.write("settings.json", "{ rotto");
    d.write("models.json", R"({"temperature":"calda","contextSize":4096,"models":[1]})");
    SettingsStore store(d.path());
    const auto s = store.load();
    EXPECT_EQ(store.warnings().size(), 1u);
    EXPECT_TRUE(std::filesystem::exists(d.path() / "settings.json.bak"));
    EXPECT_DOUBLE_EQ(s.models.temperature, 0.2);
    EXPECT_EQ(s.models.contextSize, 4096);
}
TEST(Types, EnumsRoundTrip) {
    for (int i = 0; i < kCategoryCount; ++i) EXPECT_EQ(categoryFromString(toString(static_cast<Category>(i))), static_cast<Category>(i));
    EXPECT_FALSE(severityFromString("boh"));
}
