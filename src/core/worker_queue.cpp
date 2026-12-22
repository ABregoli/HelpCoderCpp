#include "core/worker_queue.h"

#include "utils/logging.h"

namespace hc {

WorkerQueue::WorkerQueue(std::string name) : name_(std::move(name)) {
    std::lock_guard lock(mutex_);  // run() attende finché threadId_ non è impostato
    thread_ = std::thread([this] { run(); });
    threadId_ = thread_.get_id();
}

WorkerQueue::~WorkerQueue() { shutdown(); }

void WorkerQueue::submit(Priority priority, std::string key, Task task) {
    {
        std::lock_guard lock(mutex_);
        if (closing_) return;
        if (!key.empty()) {
            std::erase_if(items_, [&](const auto& kv) { return kv.second.key == key; });
            if (running_ && runningKey_ == key) runningStop_.request_stop();
        }
        items_.emplace(Order{static_cast<int>(priority), sequence_++}, Item{std::move(key), std::move(task), {}});
    }
    wake_.notify_one();
}

void WorkerQueue::cancel(const std::string& prefix) {
    std::stop_source running{std::nostopstate};
    {
        std::lock_guard lock(mutex_);
        std::erase_if(items_, [&](const auto& kv) { return kv.second.key.starts_with(prefix); });
        if (running_ && runningKey_.starts_with(prefix)) running = runningStop_;
        if (items_.empty() && !running_) idle_.notify_all();
    }
    running.request_stop();
}

void WorkerQueue::drain() {
    std::unique_lock lock(mutex_);
    idle_.wait(lock, [this] { return (items_.empty() && !running_) || closing_; });
}

void WorkerQueue::shutdown() {
    std::stop_source running{std::nostopstate};
    {
        std::lock_guard lock(mutex_);
        closing_ = true;
        items_.clear();
        if (running_) running = runningStop_;
    }
    running.request_stop();
    wake_.notify_all();
    idle_.notify_all();
    if (thread_.joinable() && std::this_thread::get_id() != thread_.get_id()) thread_.join();
}

std::size_t WorkerQueue::pending() const {
    std::lock_guard lock(mutex_);
    return items_.size();
}

bool WorkerQueue::busy() const {
    std::lock_guard lock(mutex_);
    return running_ || !items_.empty();
}

void WorkerQueue::run() {
    std::unique_lock lock(mutex_);
    for (;;) {
        wake_.wait(lock, [this] { return closing_ || !items_.empty(); });
        if (closing_) return;
        auto node = items_.extract(items_.begin());
        Item item = std::move(node.mapped());
        running_ = true;
        runningKey_ = item.key;
        runningStop_ = item.stop;
        lock.unlock();
        try {
            item.task(item.stop.get_token());
        } catch (const std::exception& e) {
            log::get()->error("[{}] attività '{}' fallita: {}", name_, item.key, e.what());
        } catch (...) {
            log::get()->error("[{}] attività '{}' fallita con un'eccezione sconosciuta", name_, item.key);
        }
        item.task = nullptr;  // libera le catture fuori dal lock
        lock.lock();
        running_ = false;
        runningKey_.clear();
        if (items_.empty()) idle_.notify_all();
    }
}
} // namespace hc
