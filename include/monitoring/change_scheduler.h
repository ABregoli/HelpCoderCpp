#pragma once
#include <chrono>
#include <map>
#include <optional>
#include <string>
#include <vector>
#include "monitoring/edit_classifier.h"
namespace hc {
struct SchedulerOptions {
    bool whileTyping = true, onPause = true, onFunctionClosed = true;
    std::chrono::milliseconds debounce{900}, typingInterval{2500};
};
/// Decide quando una modifica va analizzata. Logica pura: l'ora viene passata dal chiamante.
class ChangeScheduler {
public:
    using Time = std::chrono::steady_clock::time_point;
    struct Due { std::string path; Trigger trigger; int firstLine, lastLine; };

    void setOptions(const SchedulerOptions& o) { options_ = o; }
    void edit(const std::string& path, const EditInfo& e, Time now);
    void forget(const std::string& path) { pending_.erase(path); }
    void clear() { pending_.clear(); }
    /// Analisi da avviare adesso.
    std::vector<Due> take(Time now);
    /// Istante del prossimo controllo utile.
    [[nodiscard]] std::optional<Time> next() const;
private:
    struct Pending {
        Time lastEdit{}, lastTyping{};
        int first = 0, last = 0;
        bool dirty = false;      ///< serve l'analisi completa
        bool typed = false;      ///< modifiche successive all'ultima analisi durante la digitazione
        std::optional<Trigger> closed;
    };
    SchedulerOptions options_;
    std::map<std::string, Pending> pending_;
};
} // namespace hc
