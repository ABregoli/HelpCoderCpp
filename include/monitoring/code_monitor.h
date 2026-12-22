#pragma once
/// @file code_monitor.h
/// Osserva file e buffer degli editor e decide quando chiedere un'analisi.
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/settings.h"
#include "core/types.h"
#include "monitoring/change_scheduler.h"
#include "monitoring/file_watcher.h"

namespace hc {

/// Voce della cronologia delle modifiche di un file.
struct ChangeRecord { std::int64_t when = 0; Trigger trigger = Trigger::Typing; int firstLine = 0, lastLine = 0; std::string hash; };

/// Tutto il lavoro avviene sul Monitoring Thread; i metodi pubblici sono thread-safe e non bloccano.
class CodeMonitor {
public:
    struct Callbacks {
        std::function<void(ChangeEvent)> changed;             ///< un'analisi è dovuta
        std::function<void(const std::string&)> removed;      ///< file eliminato
        std::function<void(const std::string&, int)> cursor;  ///< file e riga correnti nell'editor
    };
    explicit CodeMonitor(Callbacks cb);
    ~CodeMonitor();
    CodeMonitor(const CodeMonitor&) = delete;
    CodeMonitor& operator=(const CodeMonitor&) = delete;

    /// Inizia a osservare un progetto, sostituendo il precedente.
    void open(ProjectFilter filter, const Settings& settings);
    void configure(const Settings& settings);
    void close();

    /// Contenuto corrente di un buffer, anche non salvato. cursorLine 0 = sconosciuta.
    void updateBuffer(const std::string& path, std::string text, std::int64_t version, int cursorLine);
    /// Il buffer è stato chiuso: torna a valere il file su disco.
    void closeBuffer(const std::string& path);
    /// Dimentica tutti i buffer (editor scollegato).
    void closeAllBuffers();
    void setCursor(const std::string& path, int line);
    /// Emette subito un evento Manual (o quello indicato) con il contenuto più recente del file.
    void request(const std::string& path, Trigger trigger = Trigger::Manual);

    /// Attende che quanto richiesto finora sia stato eseguito.
    void sync();
    /// Ultimo contenuto noto: buffer dell'editor se aperto, altrimenti disco. Nullo se non leggibile.
    [[nodiscard]] SnapshotPtr current(const std::string& path) const;
    [[nodiscard]] std::vector<ChangeRecord> history(const std::string& path) const;

private:
    struct FileState { SnapshotPtr latest, analyzed; bool buffer = false, typed = false; int cursor = 0; };  // typed: esaminato durante la digitazione dopo l'ultima analisi completa
    void run(std::stop_token st);
    void post(std::function<void()> f);
    void ingest(const std::string& path, SnapshotPtr snap, int cursor);
    void emit(const std::string& path, Trigger t, int first, int last);
    void diskChanged(const std::string& path, bool removed);
    void recheck();
    [[nodiscard]] static SchedulerOptions options(const Settings& s);

    Callbacks cb_;
    mutable std::mutex mutex_;
    std::condition_variable_any wake_;
    std::deque<std::function<void()>> inbox_;
    std::map<std::string, FileState> files_;
    std::map<std::string, std::deque<ChangeRecord>> history_;
    ProjectFilter filter_;
    ChangeScheduler scheduler_;               ///< usato solo dal Monitoring Thread
    /// File momentaneamente assenti o illeggibili: molti programmi salvano sostituendo il file.
    struct Retry { std::chrono::steady_clock::time_point due; int left = 0; };
    std::map<std::string, Retry> retries_;    ///< idem
    std::unique_ptr<IFileWatcher> watcher_;   ///< idem
    std::jthread thread_;
};
} // namespace hc
