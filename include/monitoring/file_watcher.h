#pragma once
#include <functional>
#include <memory>
#include <string>
#include "monitoring/project_filter.h"
namespace hc {
/// Segnala i file modificati, creati o eliminati sotto la radice del filtro.
class IFileWatcher {
public:
    /// path è normalizzato; removed indica l'eliminazione. Chiamata da un thread interno.
    using Callback = std::function<void(const std::string& path, bool removed)>;
    virtual ~IFileWatcher() = default;
};
/// Scansione periodica di data e dimensione. Funziona ovunque, unità di rete comprese.
std::unique_ptr<IFileWatcher> makePollingWatcher(ProjectFilter filter, int intervalMs, IFileWatcher::Callback cb);
/// ReadDirectoryChangesW su Windows, altrimenti (o se non disponibile) scansione periodica.
std::unique_ptr<IFileWatcher> makeFileWatcher(ProjectFilter filter, int intervalMs, IFileWatcher::Callback cb);
} // namespace hc
