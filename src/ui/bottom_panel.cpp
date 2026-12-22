#include "ui/bottom_panel.h"

#include <algorithm>
#include <cstdio>

#include <FL/fl_draw.H>

namespace hc::ui {
namespace {
constexpr int kTabBar = 36;
std::string kindLabel(const std::string& k) { return k == "static" ? "Regole" : k == "clang" ? "clang-tidy" : k == "ai" ? "AI" : k; }
std::string triggerLabel(const std::string& t) {
    if (t == "typing") return "digitazione";
    if (t == "pause") return "pausa";
    if (t == "statement") return "istruzione completata";
    if (t == "function_closed") return "funzione chiusa";
    if (t == "declaration_closed") return "dichiarazione chiusa";
    if (t == "file_opened") return "file aperto";
    return t == "manual" ? "richiesta" : t;
}
std::string outcomeLabel(const std::string& o) { return o == "ok" ? "Completata" : o == "cancelled" ? "Annullata (superata)" : o; }
} // namespace

BottomPanel::BottomPanel(int x, int y, int w, int h, Actions actions) : Panel(x, y, w, h), actions_(std::move(actions)) {
    static constexpr std::array<const char*, kTabs> names{"Errori", "Avvisi", "Miglioramenti", "Statistiche", "Storico", "Modifiche"};
    for (int i = 0; i < kTabs; ++i) tabs_[static_cast<std::size_t>(i)] = new FlatButton(0, 0, 10, 26, names[static_cast<std::size_t>(i)], [this, i] { showTab(i); });
    for (int i = 0; i < 3; ++i) {
        auto* t = new TextTable(x, y, w, h, {{"Gravità", 110}, {"Problema", 0}, {"Categoria", 130}, {"File", 240}, {"Ora", 90}});
        t->onActivate([this, i](int row) {
            const auto& l = lists_[static_cast<std::size_t>(i)];
            if (row >= 0 && static_cast<std::size_t>(row) < l.size() && actions_.open) actions_.open(Suggestion(l[static_cast<std::size_t>(row)]));
        });
        pages_[static_cast<std::size_t>(i)] = t;
    }
    auto* stats = new Panel(x, y, w, h);
    stats->setPainter([this] { paintStats(); });
    stats->end();
    pages_[Stats] = stats;
    pages_[History] = new TextTable(x, y, w, h, {{"Ora", 130}, {"File", 0}, {"Analisi", 100}, {"Causa", 160}, {"Modello", 190}, {"Durata", 90}, {"Risultati", 80}, {"Esito", 200}});
    pages_[Applied] = new TextTable(x, y, w, h, {{"Ora", 130}, {"File", 0}, {"Destinazione", 160}, {"Stato", 180}});
    rollback_ = new FlatButton(0, 0, 10, 26, "Ripristina la versione precedente", [this] {
        const int r = static_cast<TextTable*>(pages_[Applied])->selectedRow();
        if (r >= 0 && static_cast<std::size_t>(r) < overview_.changes.size() && actions_.rollback) actions_.rollback(overview_.changes[static_cast<std::size_t>(r)].id);
    });
    rollback_->tooltip("Seleziona una modifica nell'elenco, poi premi qui");
    end();
    resizable(nullptr);
    layout();
    showTab(Errors);
}
void BottomPanel::layout() {
    int cx = x() + 10;
    const int bw = std::clamp((w() - 20) / kTabs - 6, 60, 150);
    for (auto* b : tabs_) { b->resize(cx, y() + 5, bw, 26); cx += bw + 6; }
    rollback_->resize(std::max(cx + 10, x() + w() - 270), y() + 5, std::min(260, std::max(40, x() + w() - cx - 20)), 26);
    for (auto* p : pages_) p->resize(x() + 10, y() + kTabBar, w() - 20, std::max(10, h() - kTabBar - 8));
}
void BottomPanel::resize(int nx, int ny, int nw, int nh) { Fl_Widget::resize(nx, ny, nw, nh); layout(); }
void BottomPanel::showTab(int index) {
    current_ = index;
    for (int i = 0; i < kTabs; ++i) {
        tabs_[static_cast<std::size_t>(i)]->setSelected(i == index);
        i == index ? pages_[static_cast<std::size_t>(i)]->show() : pages_[static_cast<std::size_t>(i)]->hide();
    }
    index == Applied ? rollback_->show() : rollback_->hide();
    redraw();
}
void BottomPanel::setSuggestions(const std::vector<Suggestion>& all) {
    for (auto& l : lists_) l.clear();
    for (const auto& s : all) lists_[s.severity >= Severity::Error ? 0u : s.severity == Severity::Warning ? 1u : 2u].push_back(s);
    static constexpr std::array<const char*, 3> names{"Errori", "Avvisi", "Miglioramenti"};
    for (std::size_t i = 0; i < 3; ++i) {
        auto& l = lists_[i];
        std::stable_sort(l.begin(), l.end(), [](const auto& a, const auto& b) { return a.severity > b.severity; });
        std::vector<std::vector<std::string>> rows;
        std::vector<Fl_Color> colors;
        for (const auto& s : l) {
            rows.push_back({std::string(hc::label(s.severity)), s.title, std::string(hc::label(s.category)), fileName(s.filePath) + ":" + std::to_string(s.line), formatTime(s.detectedAt)});
            colors.push_back(theme().severity[static_cast<int>(s.severity)]);
        }
        static_cast<TextTable*>(pages_[i])->setRows(std::move(rows), std::move(colors));
        tabs_[i]->copy_label((std::string(names[i]) + " (" + std::to_string(l.size()) + ")").c_str());
    }
    redraw();
}
void BottomPanel::setOverview(const ProjectOverview& o) {
    overview_ = o;
    std::vector<std::vector<std::string>> rows;
    for (const auto& r : o.history)
        rows.push_back({formatTime(r.when, true), fileName(r.file), kindLabel(r.kind), triggerLabel(r.trigger), r.model, std::to_string(r.durationMs) + " ms", std::to_string(r.findings), outcomeLabel(r.outcome)});
    static_cast<TextTable*>(pages_[History])->setRows(std::move(rows));
    rows.clear();
    for (const auto& r : o.changes)
        rows.push_back({formatTime(r.when, true), fileName(r.file), r.target == "editor" ? "Buffer dell'editor" : "File su disco", r.rolledBack ? "Ripristinata" : r.canRollback ? "Applicata" : "Applicata nell'editor"});
    static_cast<TextTable*>(pages_[Applied])->setRows(std::move(rows));
    redraw();
}
void BottomPanel::paintStats() {
    const auto& t = theme();
    const auto* p = pages_[Stats];
    char avg[32];
    std::snprintf(avg, sizeof avg, "%.1f s", overview_.averageAiMs / 1000);
    const std::array<std::pair<const char*, std::string>, 8> cells{{
        {"File conosciuti", std::to_string(overview_.files)}, {"Simboli indicizzati", std::to_string(overview_.symbols)},
        {"Analisi eseguite", std::to_string(overview_.analyses)}, {"Risposta AI media", overview_.averageAiMs > 0 ? avg : "–"},
        {"Suggerimenti aperti", std::to_string(overview_.open)}, {"Accettati", std::to_string(overview_.accepted)},
        {"Rifiutati", std::to_string(overview_.rejected)}, {"Applicati", std::to_string(overview_.applied)}}};
    const int cw = p->w() / 4;
    for (int i = 0; i < 8; ++i) {
        const int cx = p->x() + (i % 4) * cw + 8, cy = p->y() + (i / 4) * 58 + 8;
        clippedText(cells[static_cast<std::size_t>(i)].first, cx, cy, cw - 12, 16, kFont, t.smallSize, t.muted);
        clippedText(cells[static_cast<std::size_t>(i)].second, cx, cy + 18, cw - 12, 24, kBold, t.titleSize, t.text);
    }
}
} // namespace hc::ui
