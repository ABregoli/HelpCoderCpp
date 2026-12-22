#include "ui/mini_window.h"

#include <cstdlib>

#include <FL/Fl.H>
#include <FL/fl_draw.H>

#include "ui/header_panel.h"
#include "ui/widgets.h"

namespace hc::ui {
MiniWindow::MiniWindow(std::function<void()> expand) : Fl_Double_Window(236, 52, "HelpCoderCpp"), expand_(std::move(expand)) {
    border(0);
    end();
}
void MiniWindow::setState(EngineState s, bool analyzing, int count, Severity worst) {
    engine_ = s; analyzing_ = analyzing; count_ = count; worst_ = worst;
    redraw();
}
int MiniWindow::handle(int e) {
    switch (e) {
        case FL_PUSH:
            startX_ = Fl::event_x_root(); startY_ = Fl::event_y_root();
            dx_ = startX_ - x(); dy_ = startY_ - y();
            moved_ = false;
            return 1;
        case FL_DRAG:
            if (std::abs(Fl::event_x_root() - startX_) + std::abs(Fl::event_y_root() - startY_) > 4) moved_ = true;
            if (moved_) position(Fl::event_x_root() - dx_, Fl::event_y_root() - dy_);
            return 1;
        case FL_RELEASE:
            if (!moved_) expand_();
            return 1;
        case FL_ENTER: fl_cursor(FL_CURSOR_HAND); return 1;
        case FL_LEAVE: fl_cursor(FL_CURSOR_DEFAULT); return 1;
        default: return Fl_Double_Window::handle(e);
    }
}
void MiniWindow::draw() {
    const auto& t = theme();
    fl_color(t.surface); fl_rectf(0, 0, w(), h());
    fl_color(t.border); fl_rect(0, 0, w(), h());
    fl_color(analyzing_ ? t.accent : engineColor(engine_));
    fl_pie(14, 19, 14, 14, 0, 360);
    clippedText("AI", 38, 7, 120, 16, kFont, t.smallSize, t.muted);
    clippedText(analyzing_ ? "Analisi in corso" : engineLabel(engine_), 38, 23, 130, 20, kBold, t.textSize, t.text);
    fl_color(count_ ? t.severity[static_cast<int>(worst_)] : t.raised);
    fl_rounded_rectf(w() - 60, 11, 46, 30, 8);
    clippedText(std::to_string(count_), w() - 60, 11, 46, 30, kBold, t.titleSize, count_ ? t.background : t.muted, FL_ALIGN_CENTER);
}
} // namespace hc::ui
