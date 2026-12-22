#pragma once
/// @file download_service.h
/// Scaricamento dei modelli su un thread dedicato.
#include <string>
#include <vector>

#include "app/app_core.h"

namespace hc::app {
class DownloadService {
public:
    explicit DownloadService(AppCore& core) : core_(core) {}
    [[nodiscard]] std::vector<ModelOffer> offers() const;
    /// Riferisce avanzamento ed esito con IAppEvents::onDownload.
    void start(const std::string& id);
    void cancel() { queue_.cancel(""); }
    void shutdown() { queue_.shutdown(); }
private:
    AppCore& core_;
    WorkerQueue queue_{"download"};
};
} // namespace hc::app
