#include "ui/learning_window.h"

#include <cstdio>

#include <FL/Fl_Native_File_Chooser.H>
#include <FL/fl_ask.H>

namespace hc::ui {
namespace {
std::string kindLabel(const std::string& k) {
    if (k == "accepted") return "Accettato";
    if (k == "rejected") return "Rifiutato";
    if (k == "applied") return "Applicato";
    if (k == "adopted") return "Adottato a mano";
    if (k == "corrected") return "Correzione di un errore";
    if (k == "patch_edited") return "Patch ritoccata";
    if (k == "intentional") return "Modifica intenzionale";
    if (k == "completion") return "Completamento";
    if (k == "rolled_back") return "Patch annullata";
    return k;
}
} // namespace

LearningWindow::LearningWindow(IAppActions& a) : Fl_Double_Window(860, 600, "Apprendimento"), actions_(a) {
    auto* top = new Panel(0, 0, w(), 44);
    top->setPainter([this] {
        const auto& t = theme();
        std::string s = view_.enabled ? "Apprendimento attivo" : "Apprendimento disattivato (si attiva dalle Impostazioni)";
        if (view_.projectExcluded) s += ", questo progetto è escluso";
        s += "  ·  " + std::to_string(view_.feedback) + " riscontri, " + std::to_string(view_.samples) + " esempi esportabili";
        clippedText(s, 14, 0, w() - 28, 44, kBold, t.textSize, t.text);
    });
    top->end();
    auto* body = new Panel(0, 44, w(), h() - 94, &Theme::background);
    preferences_ = new TextTable(10, 52, w() - 20, 250, {{"Gruppo", 170}, {"Preferenza", 0}, {"Valore", 240}, {"Peso", 80}});
    feedback_ = new TextTable(10, 310, w() - 20, h() - 366, {{"Ora", 130}, {"Riscontro", 190}, {"Regola", 210}, {"File", 0}, {"Funzione", 180}});
    body->resizable(feedback_);
    body->end();
    auto* bar = new Panel(0, h() - 50, w(), 50);
    const int y = h() - 40;
    exclude_ = new FlatButton(10, y, 180, 30, "Escludi questo progetto", [this] { actions_.setProjectLearningExcluded(!view_.projectExcluded); });
    new FlatButton(196, y, 150, 30, "Esporta dataset…", [this] {
        Fl_Native_File_Chooser c(Fl_Native_File_Chooser::BROWSE_SAVE_DIRECTORY);
        c.title("Cartella in cui esportare il dataset");
        if (c.show() == 0) actions_.exportDataset(c.filename());
    });
    new FlatButton(352, y, 170, 30, "Azzera preferenze", [this] {
        if (fl_choice("Azzerare le preferenze apprese? I riscontri restano salvati, ma quelli precedenti non influenzeranno più i suggerimenti.", "Annulla", "Azzera", nullptr) == 1) actions_.resetPreferences();
    });
    new FlatButton(528, y, 170, 30, "Elimina la memoria", [this] {
        if (fl_choice("Eliminare tutti i dati di apprendimento di tutti i progetti? L'operazione non si può annullare.", "Annulla", "Elimina", nullptr) == 1) actions_.clearLearning();
    });
    auto* close = new FlatButton(w() - 110, y, 100, 30, "Chiudi", [this] { hide(); }, true);
    bar->resizable(nullptr);
    (void)close;
    bar->end();
    end();
    resizable(body);
    size_range(820, 420);
}
void LearningWindow::open() { actions_.refreshLearning(); show(); }
void LearningWindow::setData(const LearningView& v) {
    view_ = v;
    std::vector<std::vector<std::string>> rows;
    for (const auto& p : v.preferences) {
        char weight[24];
        std::snprintf(weight, sizeof weight, "%.2f", p.weight);
        rows.push_back({p.group, p.name, p.value, weight});
    }
    preferences_->setRows(std::move(rows));
    rows.clear();
    for (const auto& f : v.recent) rows.push_back({formatTime(f.when, true), kindLabel(f.kind), f.rule, fileName(f.file), f.function});
    feedback_->setRows(std::move(rows));
    exclude_->copy_label(v.projectExcluded ? "Includi questo progetto" : "Escludi questo progetto");
    redraw();
}
} // namespace hc::ui
