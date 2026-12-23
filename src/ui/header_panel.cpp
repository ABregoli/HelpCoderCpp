#include "ui/header_panel.h"

#include <algorithm>
#include <cstdio>

#include <FL/fl_draw.H>

namespace hc::ui {
Fl_Color engineColor(EngineState s) {
    const auto& t = theme();
    switch (s) {
        case EngineState::Ready: return t.severity[1];
        case EngineState::Loading:
        case EngineState::Busy: return t.accent;
        case EngineState::Offline: return t.severity[3];
        case EngineState::Disabled: break;
    }
    return t.muted;
}
const char* engineLabel(EngineState s) {
    switch (s) {
        case EngineState::Ready: return "Pronto";
        case EngineState::Loading: return "Caricamento…";
        case EngineState::Busy: return "In elaborazione";
        case EngineState::Offline: return "Non raggiungibile";
        case EngineState::Disabled: break;
    }
    return "Disattivato";
}

HeaderPanel::HeaderPanel(int x, int y, int w, int h) : Panel(x, y, w, h) {
    setPainter([this] { paint(); });
    end();
}
void HeaderPanel::paint() {
    const auto& t = theme();
    char ram[32], cpu[32], avg[32];
    std::snprintf(ram, sizeof ram, "%.0f MB", ram_);
    std::snprintf(cpu, sizeof cpu, "%.0f%%", cpu_);
    if (status_.averageAiMs > 0) std::snprintf(avg, sizeof avg, "%.1f s", status_.averageAiMs / 1000);
    else std::snprintf(avg, sizeof avg, "–");
    std::string file = status_.currentFile.empty() ? "–" : fileName(status_.currentFile);
    if (!status_.currentFunction.empty()) file += "  ›  " + status_.currentFunction;
    const std::string project = status_.projectName.empty() ? "Nessun progetto" : status_.projectName;
    const std::string analysis = status_.analysis.empty() ? "In attesa" : status_.analysis;
    const std::string engine = engineLabel(status_.engine) + (status_.engineDevice.empty() ? "" : " · " + status_.engineDevice);
    struct Cell { const char* title; std::string value; int weight; Fl_Color color; };
    std::vector<Cell> cells;
    if (compact_) cells = {{"File", file, 4, t.text}, {"Motore AI", engine, 3, engineColor(status_.engine)}, {"Analisi", analysis, 4, t.text}};
    else cells = {{"Progetto", project, 4, t.text}, {"File analizzato", file, 6, t.text}, {"Modello AI", status_.model.empty() ? "–" : status_.model, 5, t.text},
                  {"Motore AI", engine, 4, engineColor(status_.engine)}, {"Analisi", analysis, 6, status_.analyzing ? t.accent : t.text},
                  {"RAM", ram, 2, t.text}, {"CPU", cpu, 2, t.text}, {"Risposta media", avg, 3, t.text}};
    int total = 0;
    for (const auto& c : cells) total += c.weight;
    const int inner = w() - 24;
    int cx = x() + 12;
    for (const auto& c : cells) {
        const int cw = inner * c.weight / total;
        clippedText(c.title, cx, y() + 5, cw - 10, 16, kFont, t.smallSize, t.muted);
        clippedText(c.value, cx, y() + 22, cw - 10, 20, kBold, t.textSize, c.color);
        cx += cw;
    }
    fl_color(t.border);
    fl_xyline(x(), y() + h() - 1, x() + w());
}
} // namespace hc::ui
