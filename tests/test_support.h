#pragma once
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <thread>

#include "utils/file_util.h"

namespace hc::test {
/// Cartella temporanea eliminata alla fine del test.
class TempDir {
public:
    TempDir() {
        static std::atomic<int> n{0};
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() / ("hc_test_" + std::to_string(stamp) + "_" + std::to_string(n++));
        std::filesystem::create_directories(path_);
        path_ = util::toPath(util::normalizePath(path_));
    }
    ~TempDir() { std::error_code ec; std::filesystem::remove_all(path_, ec); }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
    [[nodiscard]] const std::filesystem::path& path() const { return path_; }
    std::string write(const std::string& rel, const std::string& text) const {
        const auto p = path_ / util::toPath(rel);
        std::filesystem::create_directories(p.parent_path());
        std::ofstream(p, std::ios::binary) << text;
        return util::normalizePath(p);
    }
private:
    std::filesystem::path path_;
};
inline bool waitFor(const std::function<bool()>& f, int ms = 10000) {
    for (const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms); std::chrono::steady_clock::now() < end;) {
        if (f()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return f();
}
} // namespace hc::test
