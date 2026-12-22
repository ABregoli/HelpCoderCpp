#include "app/download_service.h"

#include <algorithm>

#include "ai/backend.h"
#include "ai/model_download.h"
#include "utils/file_util.h"
#include "utils/logging.h"

namespace hc::app {
std::vector<ModelOffer> DownloadService::offers() const {
    std::vector<ModelOffer> out;
    for (const auto& m : ai::modelCatalog()) out.push_back({m.id, m.label, m.note, m.page, util::fromPath(util::modelsDir()), m.bytes});
    return out;
}
void DownloadService::start(const std::string& id) {
    const auto& all = ai::modelCatalog();
    const auto it = std::find_if(all.begin(), all.end(), [&](const auto& m) { return m.id == id; });
    if (it == all.end()) return;
    DownloadStatus s;
    s.label = it->label;
    s.total = it->bytes;
    if (!core_.settings().networkEnabled) {
        s.message = "La rete è disattivata nelle impostazioni: il modello non è stato scaricato.";
        core_.events.onDownload(s);
        return;
    }
    s.active = true;
    s.message = "Collegamento a huggingface.co…";
    core_.events.onDownload(s);
    queue_.submit(Priority::Critical, "model", [this, m = *it, s](std::stop_token st) mutable {
        std::string last;
        try {
            const auto file = ai::downloadModel(m, {util::modelsDir(), core_.paths.data / "logs" / "download.log"}, [&](const ai::DownloadProgress& p) {
                s.done = p.done;
                s.message = p.verifying ? "Verifica del file…" : "Scaricati " + std::to_string(p.done / 1000000) + " di " + std::to_string(m.bytes / 1000000) + " MB (" + std::to_string(p.done * 100 / m.bytes) + "%)";
                if (s.message != last) { last = s.message; core_.events.onDownload(s); }
            }, st);
            s.done = m.bytes;
            s.path = util::fromPath(file);
            s.message = m.label + " è pronto.";
        } catch (const std::exception& e) { s.message = e.what(); }
        s.active = false;
        log::get()->info("modello {}: {}", m.id, s.message);
        core_.events.onDownload(s);
    });
}
} // namespace hc::app
