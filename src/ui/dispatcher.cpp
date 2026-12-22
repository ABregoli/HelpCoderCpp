#include "ui/dispatcher.h"

#include <mutex>
#include <vector>

#include <FL/Fl.H>

#include "utils/logging.h"

namespace hc::ui {
struct Dispatcher::Queue {
    std::mutex mutex;
    std::vector<std::function<void()>> items;
    bool scheduled = false;
    bool alive = true;
    void run() {
        std::vector<std::function<void()>> batch;
        {
            std::lock_guard lock(mutex);
            scheduled = false;
            if (!alive) return;
            batch.swap(items);
        }
        for (auto& f : batch) {
            try { f(); } catch (const std::exception& e) { log::get()->error("[UI] {}", e.what()); }
        }
    }
};

Dispatcher::Dispatcher() : queue_(std::make_shared<Queue>()) {}
Dispatcher::~Dispatcher() {
    std::lock_guard lock(queue_->mutex);
    queue_->alive = false;
    queue_->items.clear();
}

void Dispatcher::post(std::function<void()> f) {
    {
        std::lock_guard lock(queue_->mutex);
        queue_->items.push_back(std::move(f));
        if (queue_->scheduled) return;
        queue_->scheduled = true;
    }
    // Il messaggio possiede un riferimento: resta valido anche se il Dispatcher viene distrutto prima.
    auto* ref = new std::shared_ptr<Queue>(queue_);
    const auto handler = [](void* p) {
        const std::unique_ptr<std::shared_ptr<Queue>> q(static_cast<std::shared_ptr<Queue>*>(p));
        (*q)->run();
    };
    if (Fl::awake(handler, ref) != 0) {  // anello di FLTK pieno: riproverà il prossimo post
        delete ref;
        std::lock_guard lock(queue_->mutex);
        queue_->scheduled = false;
    }
}
void Dispatcher::flush() { queue_->run(); }
} // namespace hc::ui
