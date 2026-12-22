#pragma once
/// @file worker_queue.h
/// Coda di lavoro con priorità servita da un solo thread dedicato.
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <future>
#include <map>
#include <mutex>
#include <stop_token>
#include <string>
#include <thread>
#include <type_traits>

namespace hc {

/// Ordine di esecuzione: il valore più basso passa per primo.
enum class Priority { ImmediateSyntax = 1, Critical = 2, Local = 3, Deep = 4, Architectural = 5 };

/// Un thread, una coda ordinata per priorità e poi per arrivo.
///
/// Un'attività inviata con una chiave rende obsolete quelle precedenti con la stessa chiave:
/// se erano in coda vengono scartate, se erano in esecuzione ricevono la richiesta di stop.
/// Le eccezioni delle attività vengono registrate nel log e non fermano il thread.
class WorkerQueue {
public:
    using Task = std::function<void(std::stop_token)>;

    explicit WorkerQueue(std::string name);
    ~WorkerQueue();
    WorkerQueue(const WorkerQueue&) = delete;
    WorkerQueue& operator=(const WorkerQueue&) = delete;

    /// Accoda un'attività. Con key vuota non sostituisce nulla. Dopo shutdown() è ignorata.
    void submit(Priority priority, std::string key, Task task);
    /// Annulla tutte le attività la cui chiave inizia con il prefisso indicato ("" = tutte).
    void cancel(const std::string& keyPrefix);
    /// Esegue f sul thread della coda e ne attende il risultato. Sicura anche se chiamata dal thread stesso.
    template <class F>
    auto call(F f, Priority priority = Priority::Critical) -> std::invoke_result_t<F> {
        using R = std::invoke_result_t<F>;
        if (std::this_thread::get_id() == threadId_) return f();
        auto task = std::make_shared<std::packaged_task<R()>>(std::move(f));
        auto future = task->get_future();
        // La coda deve possedere l'unico riferimento: se scarta l'attività, future.get() si sblocca.
        submit(priority, {}, [t = std::move(task)](std::stop_token) { (*t)(); });
        return future.get();  // broken_promise se la coda è stata chiusa
    }
    /// Attende che la coda sia vuota e nessuna attività sia in esecuzione.
    void drain();
    /// Annulla tutto e ferma il thread. Idempotente.
    void shutdown();

    [[nodiscard]] std::size_t pending() const;
    [[nodiscard]] bool busy() const;
    [[nodiscard]] const std::string& name() const noexcept { return name_; }

private:
    struct Item {
        std::string key;
        Task task;
        std::stop_source stop;
    };
    using Order = std::pair<int, std::uint64_t>;

    void run();

    std::string name_;
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::condition_variable idle_;
    std::map<Order, Item> items_;
    std::string runningKey_;
    std::stop_source runningStop_{std::nostopstate};
    bool running_ = false;
    bool closing_ = false;
    std::uint64_t sequence_ = 0;
    std::thread thread_;
    std::thread::id threadId_;
};

} // namespace hc
