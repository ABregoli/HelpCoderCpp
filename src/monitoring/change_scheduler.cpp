#include "monitoring/change_scheduler.h"

#include <algorithm>

namespace hc {
void ChangeScheduler::edit(const std::string& path, const EditInfo& e, Time now) {
    auto [it, fresh] = pending_.try_emplace(path);
    auto& p = it->second;
    if (fresh) p.lastTyping = now;  // la prima analisi durante la digitazione arriva dopo un intervallo intero
    if (p.dirty) { p.first = std::min(p.first, e.firstLine); p.last = std::max(p.last, e.lastLine); }
    else { p.first = e.firstLine; p.last = e.lastLine; }
    p.dirty = p.typed = true;
    p.lastEdit = now;
    p.closed.reset();
    if (options_.onFunctionClosed && (e.trigger == Trigger::FunctionClosed || e.trigger == Trigger::DeclarationClosed)) p.closed = e.trigger;
}
std::vector<ChangeScheduler::Due> ChangeScheduler::take(Time now) {
    std::vector<Due> out;
    for (auto& [path, p] : pending_) {
        if (!p.dirty) continue;
        if (p.closed || (options_.onPause && now - p.lastEdit >= options_.debounce)) {
            out.push_back({path, p.closed.value_or(Trigger::Pause), p.first, p.last});
            p.dirty = p.typed = false;
            p.closed.reset();
            p.lastTyping = now;
        } else if (options_.whileTyping && p.typed && now - p.lastTyping >= options_.typingInterval) {
            out.push_back({path, Trigger::Typing, p.first, p.last});
            p.typed = false;
            p.lastTyping = now;
        }
    }
    return out;
}
std::optional<ChangeScheduler::Time> ChangeScheduler::next() const {
    std::optional<Time> t;
    const auto consider = [&](Time x) { if (!t || x < *t) t = x; };
    for (const auto& [path, p] : pending_) {
        if (!p.dirty) continue;
        if (p.closed) consider(p.lastEdit);
        if (options_.onPause) consider(p.lastEdit + options_.debounce);
        if (options_.whileTyping && p.typed) consider(p.lastTyping + options_.typingInterval);
    }
    return t;
}
} // namespace hc
