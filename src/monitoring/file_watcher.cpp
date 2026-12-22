#include "monitoring/file_watcher.h"

#include <array>
#include <condition_variable>
#include <map>
#include <mutex>
#include <thread>

#include "utils/file_util.h"
#include "utils/logging.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace hc {
namespace fs = std::filesystem;
namespace {
struct Stamp { fs::file_time_type time; std::uintmax_t size; bool operator==(const Stamp&) const = default; };
using Stamps = std::map<std::string, Stamp>;

Stamps scan(const ProjectFilter& f, const std::stop_token& st) {
    Stamps out;
    f.walk([&](const fs::directory_entry& e) {
        std::error_code a, b;
        const Stamp s{e.last_write_time(a), e.file_size(b)};
        if (!a && !b) out.emplace(util::normalizePath(e.path()), s);
        return !st.stop_requested();
    });
    return out;
}
/// Confronta due scansioni e notifica le differenze.
void report(const Stamps& before, const Stamps& now, const IFileWatcher::Callback& cb) {
    for (const auto& [p, s] : now) if (const auto it = before.find(p); it == before.end() || !(it->second == s)) cb(p, false);
    for (const auto& [p, s] : before) if (!now.contains(p)) cb(p, true);
}

class PollingWatcher final : public IFileWatcher {
public:
    PollingWatcher(ProjectFilter f, int ms, Callback cb) : filter_(std::move(f)), cb_(std::move(cb)), interval_(ms), known_(scan(filter_, {})) {
        thread_ = std::jthread([this](std::stop_token st) {
            std::unique_lock lock(mutex_);
            while (!wake_.wait_for(lock, st, interval_, [] { return false; }) && !st.stop_requested()) {
                auto now = scan(filter_, st);
                if (st.stop_requested()) return;
                report(known_, now, cb_);
                known_ = std::move(now);
            }
        });
    }
private:
    ProjectFilter filter_;
    Callback cb_;
    std::chrono::milliseconds interval_;
    Stamps known_;
    std::mutex mutex_;
    std::condition_variable_any wake_;
    std::jthread thread_;  // ultimo membro: si ferma prima della distruzione degli altri
};

#ifdef _WIN32
struct HandleCloser { using pointer = HANDLE; void operator()(HANDLE h) const { if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h); } };
using Handle = std::unique_ptr<HANDLE, HandleCloser>;

class DirectoryWatcher final : public IFileWatcher {
public:
    DirectoryWatcher(ProjectFilter f, Callback cb) : filter_(std::move(f)), cb_(std::move(cb)) {
        dir_.reset(CreateFileW(filter_.root().c_str(), FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                               OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr));
        if (dir_.get() == INVALID_HANDLE_VALUE) throw std::runtime_error("cartella non osservabile");
        stop_.reset(CreateEventW(nullptr, TRUE, FALSE, nullptr));
        ready_.reset(CreateEventW(nullptr, TRUE, FALSE, nullptr));
        if (!arm()) throw std::runtime_error("ReadDirectoryChangesW non disponibile");
        known_ = scan(filter_, {});
        thread_ = std::thread([this] { run(); });
    }
    ~DirectoryWatcher() override {
        SetEvent(stop_.get());
        thread_.join();
    }
private:
    bool arm() {
        overlapped_ = {};
        overlapped_.hEvent = ready_.get();
        ResetEvent(ready_.get());
        return ReadDirectoryChangesW(dir_.get(), buffer_.data(), static_cast<DWORD>(sizeof buffer_), TRUE,
                                     FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE,
                                     nullptr, &overlapped_, nullptr) != FALSE;
    }
    void rescan() {
        auto now = scan(filter_, {});
        report(known_, now, cb_);
        known_ = std::move(now);
    }
    void run() {
        const std::array<HANDLE, 2> handles{stop_.get(), ready_.get()};
        while (WaitForMultipleObjects(2, handles.data(), FALSE, INFINITE) == WAIT_OBJECT_0 + 1) {
            DWORD bytes = 0;
            const bool ok = GetOverlappedResult(dir_.get(), &overlapped_, &bytes, FALSE) != FALSE;
            std::vector<std::pair<std::string, bool>> events;
            bool full = !ok || bytes == 0;  // bytes == 0: troppe modifiche per il buffer
            if (!full) {
                const auto* base = reinterpret_cast<const std::byte*>(buffer_.data());
                for (DWORD off = 0;;) {
                    const auto* info = reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(base + off);
                    const fs::path rel(std::wstring(info->FileName, info->FileNameLength / sizeof(wchar_t)));
                    const auto path = filter_.root() / rel;
                    const bool removed = info->Action == FILE_ACTION_REMOVED || info->Action == FILE_ACTION_RENAMED_OLD_NAME;
                    std::error_code ec;
                    if (filter_.accepts(path)) events.emplace_back(util::normalizePath(path), removed);
                    // Una directory spostata o eliminata non elenca i file che contiene.
                    else if (info->Action != FILE_ACTION_MODIFIED && !util::isCppFile(path) && (removed || fs::is_directory(path, ec))) full = true;
                    if (info->NextEntryOffset == 0) break;
                    off += info->NextEntryOffset;
                }
            }
            if (!arm()) { log::get()->error("monitoraggio della cartella interrotto (errore {})", GetLastError()); return; }
            try {
                if (full) { rescan(); continue; }
                std::map<std::string, bool> last;
                for (const auto& [p, removed] : events) last[p] = removed;
                for (const auto& [p, removed] : last) {
                    std::error_code a, b;
                    const auto fp = util::toPath(p);
                    const Stamp s{fs::last_write_time(fp, a), fs::file_size(fp, b)};
                    if (a || b) { if (known_.erase(p)) cb_(p, true); continue; }
                    // Lo stesso salvataggio produce più notifiche: conta solo un cambiamento effettivo.
                    if (const auto it = known_.find(p); it != known_.end() && it->second == s) continue;
                    known_[p] = s;
                    cb_(p, false);
                }
            } catch (const std::exception& e) { log::get()->error("monitoraggio file: {}", e.what()); }
        }
        CancelIoEx(dir_.get(), &overlapped_);
        DWORD bytes = 0;
        GetOverlappedResult(dir_.get(), &overlapped_, &bytes, TRUE);
    }
    ProjectFilter filter_;
    Callback cb_;
    Handle dir_, stop_, ready_;
    OVERLAPPED overlapped_{};
    std::array<DWORD, 16384> buffer_{};
    Stamps known_;
    std::thread thread_;
};
#endif
} // namespace

std::unique_ptr<IFileWatcher> makePollingWatcher(ProjectFilter f, int ms, IFileWatcher::Callback cb) {
    return std::make_unique<PollingWatcher>(std::move(f), ms, std::move(cb));
}
std::unique_ptr<IFileWatcher> makeFileWatcher(ProjectFilter f, int ms, IFileWatcher::Callback cb) {
#ifdef _WIN32
    try { return std::make_unique<DirectoryWatcher>(f, cb); }
    catch (const std::exception& e) { log::get()->warn("notifiche del filesystem non disponibili ({}), uso la scansione periodica", e.what()); }
#endif
    return makePollingWatcher(std::move(f), ms, std::move(cb));
}
} // namespace hc
