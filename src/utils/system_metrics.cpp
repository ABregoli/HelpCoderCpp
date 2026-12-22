#include "utils/system_metrics.h"

#include <algorithm>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#else
#include <sys/resource.h>
#include <unistd.h>
#include <fstream>
#endif

namespace hc::util {
namespace {
double cpuSeconds() {
#ifdef _WIN32
    FILETIME c, e, k, u;
    if (!GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) return 0;
    const auto s = [](FILETIME t) { return static_cast<double>((std::uint64_t{t.dwHighDateTime} << 32) | t.dwLowDateTime) * 1e-7; };
    return s(k) + s(u);
#else
    rusage r{};
    getrusage(RUSAGE_SELF, &r);
    const auto s = [](timeval t) { return static_cast<double>(t.tv_sec) + static_cast<double>(t.tv_usec) * 1e-6; };
    return s(r.ru_utime) + s(r.ru_stime);
#endif
}
std::uint64_t residentBytes() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS m{};
    return GetProcessMemoryInfo(GetCurrentProcess(), &m, sizeof m) ? m.WorkingSetSize : 0;
#else
    std::ifstream in("/proc/self/statm");
    std::uint64_t total = 0, resident = 0;
    in >> total >> resident;
    return resident * static_cast<std::uint64_t>(sysconf(_SC_PAGESIZE));
#endif
}
} // namespace

SystemMetrics::SystemMetrics() : lastWall_(std::chrono::steady_clock::now()), lastCpuSeconds_(cpuSeconds()) {}

ProcessUsage SystemMetrics::sample() {
    const auto now = std::chrono::steady_clock::now();
    const double cpu = cpuSeconds();
    const double wall = std::chrono::duration<double>(now - lastWall_).count();
    ProcessUsage u;
    u.residentBytes = residentBytes();
    if (wall > 0) u.cpuPercent = std::clamp(100.0 * (cpu - lastCpuSeconds_) / wall / std::max(1u, std::thread::hardware_concurrency()), 0.0, 100.0);
    lastWall_ = now;
    lastCpuSeconds_ = cpu;
    return u;
}
} // namespace hc::util
