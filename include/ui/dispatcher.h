#pragma once
#include <functional>
#include <memory>
namespace hc::ui {
/// Porta funzioni da qualunque thread al Main Thread di FLTK, in ordine.
/// Le funzioni ancora in coda alla distruzione vengono scartate.
class Dispatcher {
public:
    Dispatcher();
    ~Dispatcher();
    void post(std::function<void()> f);
    /// Esegue subito quanto è in coda. Solo Main Thread.
    void flush();
private:
    struct Queue;
    std::shared_ptr<Queue> queue_;
};
} // namespace hc::ui
