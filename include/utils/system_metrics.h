#pragma once
#include <chrono>
#include <cstdint>
namespace hc::util {
struct ProcessUsage {
    std::uint64_t residentBytes = 0;
    double cpuPercent = 0;  ///< media dall'ultima lettura, 100 = tutti i core occupati
};
/// Misura RAM e CPU del processo corrente. Da usare da un solo thread.
class SystemMetrics {
public:
    SystemMetrics();
    ProcessUsage sample();
private:
    std::chrono::steady_clock::time_point lastWall_;
    double lastCpuSeconds_ = 0;
};
} // namespace hc::util
