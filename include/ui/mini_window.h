#pragma once
#include <functional>
#include <FL/Fl_Double_Window.H>
#include "core/app_interfaces.h"
namespace hc::ui {
/// Finestra flottante con lo stato del motore e il numero di suggerimenti. Trascinabile; un clic la espande.
class MiniWindow : public Fl_Double_Window {
public:
    explicit MiniWindow(std::function<void()> expand);
    void setState(EngineState s, bool analyzing, int count, Severity worst);
    int handle(int event) override;
protected:
    void draw() override;
private:
    std::function<void()> expand_;
    EngineState engine_ = EngineState::Disabled;
    bool analyzing_ = false, moved_ = false;
    int count_ = 0, dx_ = 0, dy_ = 0, startX_ = 0, startY_ = 0;
    Severity worst_ = Severity::Info;
};
} // namespace hc::ui
