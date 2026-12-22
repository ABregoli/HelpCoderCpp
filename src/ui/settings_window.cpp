#include "ui/settings_window.h"

#include <array>

#include <FL/Fl_Box.H>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Choice.H>
#include <FL/Fl_Input.H>
#include <FL/Fl_Input_Choice.H>
#include <FL/Fl_Spinner.H>
#include <FL/Fl_Tabs.H>
#include <FL/Fl_Value_Slider.H>

#include "ui/widgets.h"
#include "utils/string_util.h"

namespace hc::ui {
namespace {
constexpr int kLabel = 230, kRow = 36;

/// Dispone i campi uno sotto l'altro con l'etichetta a sinistra.
class Form {
public:
    Form(int x, int y, int w) : x_(x), y_(y), w_(w) {}
    template <class W>
    W* add(const char* label, const char* tip = nullptr, int width = 0) {
        auto* w = new W(x_ + kLabel, y_, width ? width : w_ - kLabel, 26, label);
        w->align(FL_ALIGN_LEFT);
        style(w, tip);
        return w;
    }
    Fl_Check_Button* check(const char* label, const char* tip = nullptr) {
        auto* b = new Fl_Check_Button(x_, y_, w_, 26, label);
        style(b, tip);
        return b;
    }
    void skip(int h) { y_ += h; }
    [[nodiscard]] int y() const { return y_; }
private:
    void style(Fl_Widget* w, const char* tip) {
        w->labelsize(theme().textSize);
        w->labelcolor(theme().text);
        if (tip) w->tooltip(tip);
        y_ += kRow;
    }
    int x_, y_, w_;
};
void range(Fl_Spinner* s, double lo, double hi, double step) { s->range(lo, hi); s->step(step); }
void options(Fl_Choice* c, std::initializer_list<const char*> items) { for (const auto* i : items) c->add(i); c->value(0); }
constexpr std::array<const char*, 2> kBackends{"ollama", "llamacpp"};
} // namespace

struct SettingsWindow::Fields {
    Settings original;
    Fl_Choice *backend, *depth, *verbosity, *language, *theme, *dock, *log;
    Fl_Input *url, *tidyPath, *excludedDirs, *excludedFiles, *learningExcluded;
    std::array<Fl_Input_Choice*, 4> models;
    Fl_Box* modelStatus;
    Fl_Value_Slider* temperature;
    Fl_Spinner *context, *maxTokens, *timeout, *debounce, *typing, *poll, *port, *monitor, *sideWidth, *bottomHeight;
    Fl_Check_Button *ai, *whileTyping, *onPause, *onFunction, *predictive, *tidy, *learning, *remember, *network, *editor, *onTop, *toTray;
    std::array<Fl_Check_Button*, kCategoryCount> categories;
    std::map<std::string, std::string> urls;
};

SettingsWindow::SettingsWindow(IAppActions& a, std::function<void(const Settings&)> onSaved)
    : Fl_Double_Window(720, 600, "Impostazioni"), actions_(a), onSaved_(std::move(onSaved)), f_(std::make_unique<Fields>()) {
    auto& f = *f_;
    color(theme().background);
    auto* tabs = new Fl_Tabs(10, 10, w() - 20, h() - 66);
    const auto page = [&](const char* title) {
        auto* g = new Fl_Group(10, 40, w() - 20, h() - 96, title);
        g->labelsize(theme().textSize);
        return Form(30, 58, w() - 70);
    };
    {
        auto p = page("Modello AI");
        f.ai = p.check("Usa il modello AI locale");
        f.backend = p.add<Fl_Choice>("Backend AI");
        options(f.backend, {"Ollama", "llama.cpp server"});
        f.url = p.add<Fl_Input>("URL del server locale", "Sono accettati solo indirizzi di questo computer (localhost, 127.x.x.x, ::1)");
        f.models[0] = p.add<Fl_Input_Choice>("Modello leggero (analisi veloce)");
        f.models[1] = p.add<Fl_Input_Choice>("Modello medio (ricerca bug)");
        f.models[2] = p.add<Fl_Input_Choice>("Modello avanzato (architettura)");
        f.models[3] = p.add<Fl_Input_Choice>("Modello per la ricerca semantica", "Vuoto: indice lessicale calcolato dal programma, senza modello");
        new FlatButton(30 + kLabel, p.y(), 170, 28, "Verifica e leggi modelli", [this] { f_->modelStatus->copy_label("Collegamento in corso…"); actions_.queryModels(collect().models); });
        f.modelStatus = new Fl_Box(30 + kLabel + 180, p.y(), w() - 70 - kLabel - 180, 28);
        f.modelStatus->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_CLIP);
        f.modelStatus->labelsize(theme().smallSize);
        p.skip(kRow + 4);
        f.temperature = p.add<Fl_Value_Slider>("Temperatura");
        f.temperature->type(FL_HOR_NICE_SLIDER);
        f.temperature->bounds(0, 2); f.temperature->step(0.05);
        f.context = p.add<Fl_Spinner>("Dimensione del contesto (token)", nullptr, 140); range(f.context, 2048, 262144, 1024);
        f.maxTokens = p.add<Fl_Spinner>("Lunghezza massima risposta", nullptr, 140); range(f.maxTokens, 128, 32768, 128);
        f.timeout = p.add<Fl_Spinner>("Tempo massimo (secondi)", nullptr, 140); range(f.timeout, 5, 3600, 5);
        Fl_Group::current()->end();
        f.backend->callback([](Fl_Widget*, void* v) {
            auto& x = *static_cast<Fields*>(v);
            const auto now = static_cast<std::size_t>(x.backend->value());
            x.urls[kBackends[1 - now]] = x.url->value();
            x.url->value(x.urls[kBackends[now]].c_str());
        }, f_.get());
    }
    {
        auto p = page("Analisi");
        f.whileTyping = p.check("Analizza durante la digitazione");
        f.onPause = p.check("Analizza dopo una pausa");
        f.onFunction = p.check("Analizza alla chiusura di una funzione");
        f.debounce = p.add<Fl_Spinner>("Debounce (ms)", "Pausa necessaria prima dell'analisi completa", 140); range(f.debounce, 100, 30000, 100);
        f.typing = p.add<Fl_Spinner>("Frequenza analisi (ms)", "Intervallo minimo fra due analisi mentre scrivi", 140); range(f.typing, 500, 60000, 100);
        f.poll = p.add<Fl_Spinner>("Scansione dei file (ms)", "Usata solo se il sistema non notifica le modifiche", 140); range(f.poll, 200, 10000, 100);
        f.depth = p.add<Fl_Choice>("Profondità dell'analisi");
        options(f.depth, {"Immediata (solo regole veloci)", "Standard (regole, clang-tidy, AI)", "Approfondita (anche architettura)"});
        f.predictive = p.check("Analisi predittiva");
        f.tidy = p.check("Usa clang-tidy");
        f.tidyPath = p.add<Fl_Input>("Percorso di clang-tidy");
        f.verbosity = p.add<Fl_Choice>("Dettaglio dei suggerimenti");
        options(f.verbosity, {"Sintetico", "Normale", "Dettagliato"});
        f.language = p.add<Fl_Choice>("Lingua delle spiegazioni");
        options(f.language, {"Italiano", "English"});
        Fl_Group::current()->end();
    }
    {
        auto p = page("Categorie ed esclusioni");
        for (int i = 0; i < kCategoryCount; ++i) {
            auto* c = new Fl_Check_Button(30 + (i % 3) * 210, 62 + (i / 3) * 32, 200, 26);
            c->copy_label(std::string(hc::label(static_cast<Category>(i))).c_str());
            c->labelsize(theme().textSize);
            f.categories[static_cast<std::size_t>(i)] = c;
        }
        p.skip(140);
        f.excludedDirs = p.add<Fl_Input>("Directory escluse", "Nomi separati da punto e virgola; * vale qualsiasi testo");
        f.excludedFiles = p.add<Fl_Input>("File esclusi", "Esempio: generated_*.cpp; src/vecchio/**");
        Fl_Group::current()->end();
    }
    {
        auto p = page("Apprendimento e rete");
        f.learning = p.check("Apprendimento automatico", "Registra le decisioni sui suggerimenti e le abitudini di scrittura, solo su questo computer");
        f.remember = p.check("Usa le preferenze apprese nei suggerimenti");
        f.learningExcluded = p.add<Fl_Input>("Progetti esclusi", "Percorsi separati da punto e virgola");
        p.skip(20);
        f.network = p.check("Consenti i collegamenti locali", "Disattivato: il programma non apre alcun collegamento, nemmeno verso questo computer");
        f.editor = p.check("Accetta il collegamento degli editor");
        f.port = p.add<Fl_Spinner>("Porta per gli editor", nullptr, 140); range(f.port, 1024, 65535, 1);
        f.log = p.add<Fl_Choice>("Livello del log");
        options(f.log, {"trace", "debug", "info", "warning", "error", "critical"});
        Fl_Group::current()->end();
    }
    {
        auto p = page("Aspetto");
        f.theme = p.add<Fl_Choice>("Tema grafico");
        options(f.theme, {"Scuro", "Chiaro"});
        f.dock = p.add<Fl_Choice>("Posizione dashboard");
        options(f.dock, {"Libera", "Bordo sinistro", "Bordo destro", "Bordo superiore", "Bordo inferiore"});
        f.monitor = p.add<Fl_Spinner>("Monitor", nullptr, 140); range(f.monitor, 1, 16, 1);
        f.sideWidth = p.add<Fl_Spinner>("Larghezza suggerimenti", nullptr, 140); range(f.sideWidth, 300, 1200, 10);
        f.bottomHeight = p.add<Fl_Spinner>("Altezza pannello analisi", nullptr, 140); range(f.bottomHeight, 110, 900, 10);
        f.onTop = p.check("Tieni sempre in primo piano");
        f.toTray = p.check("Alla chiusura resta nell'area di notifica");
        Fl_Group::current()->end();
    }
    tabs->end();
    new FlatButton(w() - 232, h() - 44, 110, 32, "Salva", [this] {
        auto s = collect();
        s.clamp();
        actions_.updateSettings(s);
        hide();
        onSaved_(s);
    }, true);
    new FlatButton(w() - 114, h() - 44, 104, 32, "Annulla", [this] { hide(); });
    end();
    set_modal();
}
SettingsWindow::~SettingsWindow() = default;

void SettingsWindow::open() {
    load(actions_.settings());
    f_->modelStatus->copy_label("");
    show();
}
void SettingsWindow::load(const Settings& s) {
    auto& f = *f_;
    f.original = s;
    f.urls = s.models.urls;
    f.ai->value(s.aiEnabled);
    f.backend->value(s.models.backend == "llamacpp" ? 1 : 0);
    f.url->value(f.urls[kBackends[static_cast<std::size_t>(f.backend->value())]].c_str());
    const std::array<const std::string*, 4> m{&s.models.fast, &s.models.medium, &s.models.advanced, &s.models.embedding};
    for (std::size_t i = 0; i < 4; ++i) f.models[i]->value(m[i]->c_str());
    f.temperature->value(s.models.temperature);
    f.context->value(s.models.contextSize);
    f.maxTokens->value(s.models.maxOutputTokens);
    f.timeout->value(s.models.timeoutSeconds);
    f.whileTyping->value(s.analyzeWhileTyping);
    f.onPause->value(s.analyzeOnPause);
    f.onFunction->value(s.analyzeOnFunctionClosed);
    f.debounce->value(s.debounceMs);
    f.typing->value(s.typingIntervalMs);
    f.poll->value(s.pollIntervalMs);
    f.depth->value(static_cast<int>(s.depth));
    f.predictive->value(s.predictive);
    f.tidy->value(s.clangTidyEnabled);
    f.tidyPath->value(s.clangTidyPath.c_str());
    f.verbosity->value(s.verbosity);
    f.language->value(s.language == "en" ? 1 : 0);
    for (std::size_t i = 0; i < f.categories.size(); ++i) f.categories[i]->value(s.categories[i]);
    f.excludedDirs->value(util::join(s.excludedDirs, "; ").c_str());
    f.excludedFiles->value(util::join(s.excludedFiles, "; ").c_str());
    f.learning->value(s.learningEnabled);
    f.remember->value(s.rememberPreferences);
    f.learningExcluded->value(util::join(s.learningExcludedProjects, "; ").c_str());
    f.network->value(s.networkEnabled);
    f.editor->value(s.editorServerEnabled);
    f.port->value(s.editorPort);
    f.log->value(std::max(0, f.log->find_index(s.logLevel.c_str())));
    f.theme->value(s.window.theme == "light" ? 1 : 0);
    f.dock->value(static_cast<int>(s.window.dock));
    f.monitor->value(s.window.monitor + 1);
    f.sideWidth->value(s.window.sideWidth);
    f.bottomHeight->value(s.window.bottomHeight);
    f.onTop->value(s.window.alwaysOnTop);
    f.toTray->value(s.window.closeToTray);
}
Settings SettingsWindow::collect() const {
    const auto& f = *f_;
    Settings s = f.original;
    const auto backend = kBackends[static_cast<std::size_t>(f.backend->value())];
    s.aiEnabled = f.ai->value() != 0;
    s.models.backend = backend;
    s.models.urls = f.urls;
    s.models.urls[backend] = std::string(util::trim(f.url->value()));
    const std::array<std::string*, 4> m{&s.models.fast, &s.models.medium, &s.models.advanced, &s.models.embedding};
    for (std::size_t i = 0; i < 4; ++i) *m[i] = std::string(util::trim(f.models[i]->value() ? f.models[i]->value() : ""));
    s.models.temperature = f.temperature->value();
    s.models.contextSize = static_cast<int>(f.context->value());
    s.models.maxOutputTokens = static_cast<int>(f.maxTokens->value());
    s.models.timeoutSeconds = static_cast<int>(f.timeout->value());
    s.analyzeWhileTyping = f.whileTyping->value() != 0;
    s.analyzeOnPause = f.onPause->value() != 0;
    s.analyzeOnFunctionClosed = f.onFunction->value() != 0;
    s.debounceMs = static_cast<int>(f.debounce->value());
    s.typingIntervalMs = static_cast<int>(f.typing->value());
    s.pollIntervalMs = static_cast<int>(f.poll->value());
    s.depth = static_cast<AnalysisDepth>(f.depth->value());
    s.predictive = f.predictive->value() != 0;
    s.clangTidyEnabled = f.tidy->value() != 0;
    s.clangTidyPath = std::string(util::trim(f.tidyPath->value()));
    s.verbosity = f.verbosity->value();
    s.language = f.language->value() == 1 ? "en" : "it";
    for (std::size_t i = 0; i < f.categories.size(); ++i) s.categories[i] = f.categories[i]->value() != 0;
    s.excludedDirs = util::split(f.excludedDirs->value(), ';');
    s.excludedFiles = util::split(f.excludedFiles->value(), ';');
    s.learningEnabled = f.learning->value() != 0;
    s.rememberPreferences = f.remember->value() != 0;
    s.learningExcludedProjects = util::split(f.learningExcluded->value(), ';');
    s.networkEnabled = f.network->value() != 0;
    s.editorServerEnabled = f.editor->value() != 0;
    s.editorPort = static_cast<int>(f.port->value());
    s.logLevel = f.log->text() ? f.log->text() : "info";
    s.window.theme = f.theme->value() == 1 ? "light" : "dark";
    s.window.dock = static_cast<DockSide>(f.dock->value());
    s.window.monitor = static_cast<int>(f.monitor->value()) - 1;
    s.window.sideWidth = static_cast<int>(f.sideWidth->value());
    s.window.bottomHeight = static_cast<int>(f.bottomHeight->value());
    s.window.alwaysOnTop = f.onTop->value() != 0;
    s.window.closeToTray = f.toTray->value() != 0;
    return s;
}
void SettingsWindow::setModels(const std::vector<std::string>& models, const std::string& error) {
    auto& f = *f_;
    if (!error.empty()) { f.modelStatus->copy_label(error.c_str()); f.modelStatus->copy_tooltip(error.c_str()); return; }
    f.modelStatus->copy_label((std::to_string(models.size()) + " modelli disponibili").c_str());
    for (auto* c : f.models) {
        c->clear();
        // In FLTK '/' crea un sottomenu: va protetto.
        for (const auto& m : models) c->add(util::replaceAll(m, "/", "\\/").c_str());
    }
}
} // namespace hc::ui
