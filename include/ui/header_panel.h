#pragma once
#include "core/app_interfaces.h"
#include "ui/widgets.h"
namespace hc::ui {
/// Pannello superiore: progetto, file, modello, stato, RAM, CPU e tempo medio di risposta.
class HeaderPanel : public Panel {
public:
    HeaderPanel(int x, int y, int w, int h);
    void setStatus(const AppStatus& s) { status_ = s; redraw(); }
    void setUsage(double ramMb, double cpu) { ram_ = ramMb; cpu_ = cpu; redraw(); }
    void setCompact(bool c) { compact_ = c; redraw(); }
private:
    void paint();
    AppStatus status_;
    double ram_ = 0, cpu_ = 0;
    bool compact_ = false;
};
/// Colore e testo dello stato del motore AI.
Fl_Color engineColor(EngineState s);
const char* engineLabel(EngineState s);
} // namespace hc::ui
