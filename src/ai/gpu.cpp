#include "ai/gpu.h"

#include <ggml-backend.h>
#ifdef HC_GPU_VULKAN
#include <ggml-vulkan.h>
#endif

#include <algorithm>
#include <atomic>
#include <mutex>
#include <numeric>

#include "utils/file_util.h"
#include "utils/logging.h"

namespace fs = std::filesystem;
namespace hc::ai {
namespace {
std::atomic<int>& runningTrials() { static std::atomic<int> n{0}; return n; }
} // namespace

GpuTrial::GpuTrial(fs::path marker) : marker_(std::move(marker)) {
    if (marker_.empty()) return;
    ++runningTrials();
    try { util::writeFileAtomic(marker_, "Il modello AI sta usando la scheda grafica per la prima volta.\n"); }
    catch (const std::exception& e) { log::get()->warn("[AI] {}", e.what()); }
}
GpuTrial::~GpuTrial() {
    if (marker_.empty()) return;
    std::error_code ec;
    fs::remove(marker_, ec);
    --runningTrials();
}
bool GpuTrial::failedBefore(const fs::path& marker) {
    std::error_code ec;
    return !marker.empty() && runningTrials() == 0 && fs::exists(marker, ec);
}
void GpuTrial::forget(const fs::path& marker) {
    std::error_code ec;
    if (!marker.empty() && runningTrials() == 0) fs::remove(marker, ec);
}

bool gpuSupported() noexcept {
#if defined(HC_GPU_VULKAN) || defined(HC_GPU_CUDA)
    return true;
#else
    return false;
#endif
}
std::vector<Gpu> findGpus() {
#ifdef HC_GPU_VULKAN
    // llama_model.cpp impedisce a llama.cpp di avviare Vulkan da solo: così chi sceglie il processore non tocca il driver.
    static std::once_flag once;
    std::call_once(once, [] { if (auto* reg = ggml_backend_vk_reg()) ggml_backend_register(reg); });
#endif
    std::vector<Gpu> out;
    for (std::size_t i = 0; i < ggml_backend_dev_count(); ++i) {
        auto* dev = ggml_backend_dev_get(i);
        const auto type = ggml_backend_dev_type(dev);
        if (type != GGML_BACKEND_DEVICE_TYPE_GPU && type != GGML_BACKEND_DEVICE_TYPE_IGPU) continue;
        std::size_t free = 0, total = 0;
        ggml_backend_dev_memory(dev, &free, &total);
        out.push_back({ggml_backend_dev_description(dev), free, total, type == GGML_BACKEND_DEVICE_TYPE_IGPU, dev});
    }
    return out;
}

int GpuPlan::layers() const { return std::accumulate(shares.begin(), shares.end(), 0, [](int n, const Share& s) { return n + s.layers; }); }

int gpuLayers(std::uint64_t free, const ModelSize& m) noexcept {
    constexpr std::uint64_t kReserve = 768ull << 20;  // calcoli intermedi e schermo
    if (m.layers <= 0 || free <= kReserve) return 0;
    const auto total = static_cast<std::uint64_t>(m.layers) + 1;
    return static_cast<int>(std::min(total, (free - kReserve) / (m.bytes / total + m.cachePerLayer + 1)));
}
GpuPlan planGpu(const std::vector<Gpu>& gpus, const std::string& choice, const ModelSize& m) {
    if (choice == kGpuNone) return {};
    if (!gpuSupported()) return {{}, "questa versione del programma non usa la scheda grafica", false};
    if (gpus.empty()) return {{}, "nessuna scheda grafica utilizzabile, prova ad aggiornare il driver", false};
    std::vector<std::size_t> order;
    const bool dedicated = std::any_of(gpus.begin(), gpus.end(), [](const Gpu& g) { return !g.integrated; });
    for (std::size_t i = 0; i < gpus.size(); ++i) if (choice == kGpuAuto ? gpus[i].integrated != dedicated : gpus[i].name == choice) order.push_back(i);
    if (order.empty()) return {{}, "la scheda " + choice + " non è stata trovata", false};
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return gpus[a].free > gpus[b].free; });

    GpuPlan plan;
    int left = m.layers + 1;
    for (const auto i : order) {
        const int n = std::min(left, gpuLayers(gpus[i].free, m));
        if (n <= 0) break;
        plan.shares.push_back({i, n});
        left -= n;
    }
    if (plan.shares.empty()) plan.note = "la memoria libera di " + gpus[order.front()].name + " non basta";
    return plan;
}
} // namespace hc::ai
