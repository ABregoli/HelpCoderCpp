#include "utils/logging.h"

#include <mutex>

#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/stdout_sinks.h>

#include "utils/string_util.h"

namespace hc::log {
namespace {
struct State {
    std::mutex mutex;
    std::shared_ptr<spdlog::logger> logger;
};
State& state() {
    static State s;
    return s;
}
spdlog::level::level_enum parse(std::string_view level) {
    const auto l = util::toLower(level);
    if (l == "trace") return spdlog::level::trace;
    if (l == "debug") return spdlog::level::debug;
    if (l == "warning") return spdlog::level::warn;
    if (l == "error") return spdlog::level::err;
    if (l == "critical") return spdlog::level::critical;
    return spdlog::level::info;
}
} // namespace

void init(const std::filesystem::path& file, std::string_view level) {
    std::filesystem::create_directories(file.parent_path());
    auto sink = std::make_shared<spdlog::sinks::rotating_file_sink_mt>(file.native(), 5u * 1024 * 1024, 3);
    auto logger = std::make_shared<spdlog::logger>("helpcoder", sink);
    logger->set_pattern("%Y-%m-%d %H:%M:%S.%e [%l] [t%t] %v");
    logger->set_level(parse(level));
    logger->flush_on(spdlog::level::info);
    std::lock_guard lock(state().mutex);
    state().logger = std::move(logger);
}

void setLevel(std::string_view level) { get()->set_level(parse(level)); }

std::shared_ptr<spdlog::logger> get() {
    auto& s = state();
    std::lock_guard lock(s.mutex);
    if (!s.logger) {
        s.logger = std::make_shared<spdlog::logger>("helpcoder", std::make_shared<spdlog::sinks::stderr_sink_mt>());
        s.logger->set_level(spdlog::level::warn);
    }
    return s.logger;
}

void shutdown() {
    std::lock_guard lock(state().mutex);
    if (state().logger) state().logger->flush();
    state().logger.reset();
}
} // namespace hc::log
