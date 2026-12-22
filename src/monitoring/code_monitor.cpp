#include "monitoring/code_monitor.h"

#include <filesystem>
#include <future>

#include "utils/file_util.h"
#include "utils/logging.h"
#include "utils/string_util.h"

namespace hc {
namespace {
constexpr std::size_t kHistory = 200;
constexpr std::chrono::milliseconds kRetry{100};
}

CodeMonitor::CodeMonitor(Callbacks cb) : cb_(std::move(cb)), thread_([this](std::stop_token st) { run(std::move(st)); }) {}
CodeMonitor::~CodeMonitor() {
    thread_.request_stop();
    wake_.notify_all();
    if (thread_.joinable()) thread_.join();
    watcher_.reset();  // il thread è fermo: il watcher può solo accodare lavoro che non verrà eseguito
}
SchedulerOptions CodeMonitor::options(const Settings& s) {
    return {s.analyzeWhileTyping, s.analyzeOnPause, s.analyzeOnFunctionClosed, std::chrono::milliseconds(s.debounceMs), std::chrono::milliseconds(s.typingIntervalMs)};
}
void CodeMonitor::post(std::function<void()> f) {
    { std::lock_guard lock(mutex_); inbox_.push_back(std::move(f)); }
    wake_.notify_one();
}
void CodeMonitor::open(ProjectFilter filter, const Settings& s) {
    post([this, filter = std::move(filter), o = options(s), ms = s.pollIntervalMs] {
        watcher_.reset();
        retries_.clear();
        scheduler_.clear();
        scheduler_.setOptions(o);
        { std::lock_guard lock(mutex_); files_.clear(); history_.clear(); filter_ = filter; }
        watcher_ = makeFileWatcher(filter, ms, [this](const std::string& p, bool removed) {
            post([this, p, removed] { retries_.erase(p); diskChanged(p, removed); });
        });
    });
}
void CodeMonitor::diskChanged(const std::string& p, bool removed) {
    { std::lock_guard lock(mutex_); if (const auto it = files_.find(p); it != files_.end() && it->second.buffer) return; }
    if (!removed) if (auto text = util::readFile(util::toPath(p))) { retries_.erase(p); ingest(p, makeSnapshot(p, std::move(*text)), 0); return; }
    auto [it, first] = retries_.try_emplace(p, Retry{{}, 10});
    if (first || --it->second.left > 0) { it->second.due = std::chrono::steady_clock::now() + kRetry; return; }
    retries_.erase(it);
    std::error_code ec;
    if (std::filesystem::exists(util::toPath(p), ec)) { log::get()->warn("file non leggibile: {}", p); return; }
    scheduler_.forget(p);
    { std::lock_guard lock(mutex_); files_.erase(p); }
    cb_.removed(p);
}
void CodeMonitor::recheck() {
    const auto now = std::chrono::steady_clock::now();
    std::vector<std::string> due;
    for (const auto& [p, r] : retries_) if (r.due <= now) due.push_back(p);
    for (const auto& p : due) diskChanged(p, false);
}
void CodeMonitor::sync() {
    auto done = std::make_shared<std::promise<void>>();
    auto f = done->get_future();
    post([done] { done->set_value(); });
    f.wait();
}
void CodeMonitor::configure(const Settings& s) { post([this, o = options(s)] { scheduler_.setOptions(o); }); }
void CodeMonitor::close() {
    post([this] { watcher_.reset(); retries_.clear(); scheduler_.clear(); std::lock_guard lock(mutex_); files_.clear(); filter_ = {}; });
}
void CodeMonitor::updateBuffer(const std::string& path, std::string text, std::int64_t version, int cursor) {
    post([this, path, text = std::move(text), version, cursor]() mutable {
        bool opened = false;
        {
            std::lock_guard lock(mutex_);
            if (!filter_.accepts(util::toPath(path))) return;
            auto& f = files_[path];
            opened = !f.buffer;
            f.buffer = true;
        }
        auto snap = makeSnapshot(path, std::move(text), true, version);
        if (opened) {  // primo contenuto: è un'apertura, non una modifica
            { std::lock_guard lock(mutex_); auto& f = files_[path]; f.latest = snap; f.cursor = cursor; }
            scheduler_.forget(path);
            emit(path, Trigger::FileOpened, 1, util::lineOfOffset(snap->text, snap->text.size()));
        } else ingest(path, std::move(snap), cursor);
        if (cursor > 0) cb_.cursor(path, cursor);
    });
}
void CodeMonitor::closeBuffer(const std::string& path) {
    post([this, path] {
        {
            std::lock_guard lock(mutex_);
            const auto it = files_.find(path);
            if (it == files_.end() || !it->second.buffer) return;
            it->second.buffer = false;
        }
        // Il buffer poteva contenere modifiche abbandonate.
        if (auto text = util::readFile(util::toPath(path))) ingest(path, makeSnapshot(path, std::move(*text)), 0);
    });
}
void CodeMonitor::closeAllBuffers() {
    std::vector<std::string> open;
    { std::lock_guard lock(mutex_); for (const auto& [p, f] : files_) if (f.buffer) open.push_back(p); }
    for (const auto& p : open) closeBuffer(p);
}
void CodeMonitor::setCursor(const std::string& path, int line) {
    post([this, path, line] {
        { std::lock_guard lock(mutex_); const auto it = files_.find(path); if (it == files_.end()) return; it->second.cursor = line; }
        cb_.cursor(path, line);
    });
}
void CodeMonitor::request(const std::string& path, Trigger t) {
    post([this, path, t] {
        auto snap = current(path);
        if (!snap) { log::get()->warn("file non leggibile: {}", path); return; }
        { std::lock_guard lock(mutex_); files_[path].latest = snap; }
        scheduler_.forget(path);
        emit(path, t, 1, util::lineOfOffset(snap->text, snap->text.size()));
    });
}
SnapshotPtr CodeMonitor::current(const std::string& path) const {
    {
        std::lock_guard lock(mutex_);
        if (const auto it = files_.find(path); it != files_.end() && it->second.buffer && it->second.latest) return it->second.latest;
        if (!filter_.accepts(util::toPath(path))) return nullptr;
    }
    auto text = util::readFile(util::toPath(path));
    return text ? makeSnapshot(path, std::move(*text)) : nullptr;
}
std::vector<ChangeRecord> CodeMonitor::history(const std::string& path) const {
    std::lock_guard lock(mutex_);
    const auto it = history_.find(path);
    return it == history_.end() ? std::vector<ChangeRecord>{} : std::vector<ChangeRecord>(it->second.begin(), it->second.end());
}
void CodeMonitor::ingest(const std::string& path, SnapshotPtr snap, int cursor) {
    EditInfo info;
    {
        std::lock_guard lock(mutex_);
        auto& f = files_[path];
        if (f.latest && f.latest->hash == snap->hash) { f.latest = std::move(snap); if (cursor) f.cursor = cursor; return; }
        if (f.latest) info = classifyEdit(f.latest->text, snap->text);
        else { info.changed = true; info.lastLine = util::lineOfOffset(snap->text, snap->text.size()); }
        f.latest = snap;
        if (cursor) f.cursor = cursor;
        auto& h = history_[path];
        h.push_back({nowSeconds(), info.trigger, info.firstLine, info.lastLine, snap->hash});
        if (h.size() > kHistory) h.pop_front();
    }
    scheduler_.edit(path, info, std::chrono::steady_clock::now());
}
void CodeMonitor::emit(const std::string& path, Trigger t, int first, int last) {
    ChangeEvent e;
    {
        std::lock_guard lock(mutex_);
        const auto it = files_.find(path);
        if (it == files_.end() || !it->second.latest) return;
        auto& f = it->second;
        // Contenuto tornato identico a quello già analizzato: niente da rifare.
        if (t != Trigger::Manual && t != Trigger::FileOpened && f.analyzed && !f.typed && f.analyzed->hash == f.latest->hash) return;
        e = {f.latest, f.analyzed, t, first, last, f.cursor};
        f.typed = t == Trigger::Typing;
        if (!f.typed) f.analyzed = f.latest;
    }
    cb_.changed(std::move(e));
}
void CodeMonitor::run(std::stop_token st) {
    while (!st.stop_requested()) {
        std::deque<std::function<void()>> batch;
        {
            std::unique_lock lock(mutex_);
            const auto ready = [this] { return !inbox_.empty(); };
            auto t = scheduler_.next();
            for (const auto& [p, r] : retries_) if (!t || r.due < *t) t = r.due;
            if (t) wake_.wait_until(lock, st, *t, ready);
            else wake_.wait(lock, st, ready);
            batch.swap(inbox_);
        }
        if (st.stop_requested()) return;
        try {
            for (auto& f : batch) f();
            recheck();
            for (const auto& d : scheduler_.take(std::chrono::steady_clock::now())) emit(d.path, d.trigger, d.firstLine, d.lastLine);
        } catch (const std::exception& e) { log::get()->error("[monitor] {}", e.what()); }
    }
}
} // namespace hc
