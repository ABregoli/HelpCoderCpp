#include "ui/settings_window.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>

#include <FL/Fl_Box.H>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Choice.H>
#include <FL/Fl_Input.H>
#include <FL/Fl_Input_Choice.H>
#include <FL/Fl_Native_File_Chooser.H>
#include <FL/Fl_Secret_Input.H>
#include <FL/Fl_Spinner.H>
#include <FL/Fl_Tabs.H>
#include <FL/Fl_Value_Slider.H>
#include <FL/fl_ask.H>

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
    void back(int y) { y_ = y; }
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
constexpr std::array<const char*, 4> kBackends{"ollama", "llamacpp-local", "llamacpp", "external"};
constexpr std::size_t kLocalLlama = 1, kExternal = 3;
/// Servizi con un'API compatibile con OpenAI. L'ultima voce del menu lascia scrivere l'indirizzo.
/// context: contesto predefinito del server, 0 se è più grande di quanto serve.
struct Service { const char *name, *url; int context; };
constexpr std::array<Service, 6> kServices{{{"clusterAI (questo computer)", "http://127.0.0.1:8080/v1", 4096},
                                            {"OpenAI", "https://api.openai.com/v1", 0}, {"Anthropic (Claude)", "https://api.anthropic.com/v1", 0},
                                            {"Google Gemini", "https://generativelanguage.googleapis.com/v1beta/openai", 0}, {"Mistral", "https://api.mistral.ai/v1", 0},
                                            {"OpenRouter", "https://openrouter.ai/api/v1", 0}}};
Fl_Box* note(int x, int y, int w, int h = 28) {
    auto* b = new Fl_Box(x, y, w, h);
    b->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_CLIP);
    b->labelsize(theme().smallSize);
    b->labelcolor(theme().text);
    return b;
}
void setNote(Fl_Box* b, const std::string& text) { b->copy_label(text.c_str()); b->copy_tooltip(text.c_str()); }
void fill(Fl_Input_Choice* c, const std::vector<std::string>& names) {
    c->clear();
    // In FLTK '/' crea un sottomenu: va protetto.
    for (const auto& n : names) c->add(util::replaceAll(n, "/", "\\/").c_str());
}
std::string gigabytes(std::uintmax_t n) {
    char t[32];
    std::snprintf(t, sizeof t, "%.1f GB", static_cast<double>(n) / 1e9);
    if (auto* dot = std::strchr(t, '.')) *dot = ',';
    return t;
}
} // namespace

struct SettingsWindow::Fields {
    Settings original;
    Fl_Choice *backend, *depth, *verbosity, *language, *theme, *dock, *log;
    Fl_Input *url, *tidyPath, *excludedDirs, *excludedFiles, *learningExcluded;
    std::array<Fl_Input_Choice*, 4> models;
    Fl_Box *modelStatus, *engineStatus, *downloadStatus;
    Fl_Input* llamaModel;
    Fl_Choice *offer, *device;
    std::vector<std::string> devices;                ///< valori di llamaDevice, nell'ordine del menu
    FlatButton* download;
    std::vector<ModelOffer> offers;
    std::vector<std::string> gpus;
    bool downloading = false;
    Fl_Choice* service;
    Fl_Input *externalUrl, *apiKey;
    std::array<Fl_Input_Choice*, 3> externalModels;
    Fl_Box* externalStatus;
    std::vector<Fl_Widget*> remoteOnly, localOnly, externalOnly;   ///< campi alternativi, nello stesso spazio
    std::size_t shown = 0;
    Fl_Value_Slider* temperature;
    Fl_Spinner *context, *maxTokens, *timeout, *debounce, *typing, *poll, *port, *monitor, *sideWidth, *bottomHeight;
    Fl_Check_Button *ai, *whileTyping, *onPause, *onFunction, *predictive, *tidy, *learning, *remember, *network, *editor, *inlined, *realtime, *onTop, *toTray;
    std::array<Fl_Check_Button*, kCategoryCount> categories;
    std::map<std::string, std::string> urls;
};

SettingsWindow::SettingsWindow(IAppActions& a, std::function<void(const Settings&)> onSaved)
    : Fl_Double_Window(720, 640, "Impostazioni"), actions_(a), onSaved_(std::move(onSaved)), f_(std::make_unique<Fields>()) {
    auto& f = *f_;
    color(theme().background);
    fl_close = "Chiudi";  // pulsante degli avvisi
    auto* tabs = new Fl_Tabs(10, 10, w() - 20, h() - 66);
    const auto page = [&](const char* title) {
        auto* g = new Fl_Group(10, 40, w() - 20, h() - 96, title);
        g->labelsize(theme().textSize);
        return Form(30, 58, w() - 70);
    };
    {
        auto p = page("Modello AI");
        f.ai = p.check("Usa il modello AI");
        f.backend = p.add<Fl_Choice>("Backend AI");
        options(f.backend, {"Ollama", "llama.cpp integrato", "llama.cpp server già avviato", "API esterna"});
        const int top = p.y();
        f.url = p.add<Fl_Input>("URL del server locale", "Sono accettati solo indirizzi di questo computer (localhost, 127.x.x.x, ::1)");
        f.models[0] = p.add<Fl_Input_Choice>("Modello leggero (analisi veloce)");
        f.models[1] = p.add<Fl_Input_Choice>("Modello medio (ricerca bug)");
        f.models[2] = p.add<Fl_Input_Choice>("Modello avanzato (architettura)");
        f.models[3] = p.add<Fl_Input_Choice>("Modello per la ricerca semantica", "Vuoto: indice lessicale calcolato dal programma, senza modello");
        auto* check = new FlatButton(30 + kLabel, p.y(), 170, 28, "Verifica e leggi modelli", [this] { f_->modelStatus->copy_label("Collegamento in corso…"); actions_.queryModels(collect().models, {}); });
        f.modelStatus = note(30 + kLabel + 180, p.y(), w() - 70 - kLabel - 180);
        f.remoteOnly = {f.url, f.models[0], f.models[1], f.models[2], f.models[3], check, f.modelStatus};

        p.back(top);
        f.service = p.add<Fl_Choice>("Servizio", "Oppure un altro servizio con un'API compatibile con OpenAI: scrivi il suo indirizzo");
        for (const auto& s : kServices) f.service->add(s.name);
        f.service->add("Altro, anche in rete locale");
        f.service->callback([](Fl_Widget*, void* v) { static_cast<SettingsWindow*>(v)->serviceChosen(); }, this);
        f.externalUrl = p.add<Fl_Input>("Indirizzo dell'API", "https:// per un servizio su Internet. Per un server su questo computer o in rete locale va bene anche http://, per esempio http://192.168.1.20:8000/v1");
        f.externalUrl->when(FL_WHEN_CHANGED);
        f.externalUrl->callback([](Fl_Widget*, void* v) { static_cast<SettingsWindow*>(v)->showService(); }, this);
        f.apiKey = p.add<Fl_Secret_Input>("Chiave API", "Si crea nel sito del servizio. Viene cifrata e resta su questo computer. Facoltativa per un server in rete locale", w() - 70 - kLabel - 110);
        auto* forget = new FlatButton(w() - 140, p.y() - kRow, 100, 26, "Elimina", [this] { forgetKey(); });
        forget->tooltip("Elimina da questo computer la chiave salvata per questo servizio");
        f.externalModels[0] = p.add<Fl_Input_Choice>("Modello leggero (analisi veloce)", "Usato anche da Realtime code: scegline uno veloce ed economico");
        f.externalModels[1] = p.add<Fl_Input_Choice>("Modello medio (ricerca bug)", "Vuoto: usa uno degli altri");
        f.externalModels[2] = p.add<Fl_Input_Choice>("Modello avanzato (architettura)", "Vuoto: usa uno degli altri");
        auto* checkApi = new FlatButton(30 + kLabel, p.y(), 170, 28, "Verifica e leggi modelli", [this] { checkExternal(); });
        f.externalStatus = note(30 + kLabel + 180, p.y() - 4, w() - 70 - kLabel - 180, 36);
        f.externalStatus->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_CLIP | FL_ALIGN_WRAP);
        f.externalOnly = {f.service, f.externalUrl, f.apiKey, forget, f.externalModels[0], f.externalModels[1], f.externalModels[2], checkApi, f.externalStatus};
        const int bottom = p.y();

        p.back(top);
        const int field = w() - 70 - kLabel - 110, side = 30 + kLabel + field + 10;
        const auto beside = [&](const char* text, std::function<void()> action) { return new FlatButton(side, p.y() - kRow, 100, 26, text, std::move(action)); };
        f.llamaModel = p.add<Fl_Input>("File del modello (.gguf)", nullptr, field);
        auto* browseModel = beside("Sfoglia…", [this] { chooseFile(f_->llamaModel, "Modello GGUF", "Modelli GGUF\t*.gguf"); });
        f.offer = p.add<Fl_Choice>("Oppure scarica un modello", nullptr, field);
        f.offers = actions_.modelOffers();
        for (const auto& o : f.offers) f.offer->add(util::replaceAll(o.label + " (" + gigabytes(o.bytes) + ")", "/", "\\/").c_str());
        if (!f.offers.empty()) f.offer->value(static_cast<int>(std::min<std::size_t>(1, f.offers.size() - 1)));
        f.download = beside("Scarica…", [this] { downloadClicked(); });
        f.downloadStatus = note(30 + kLabel, p.y() - 6, w() - 70 - kLabel);
        p.skip(kRow - 8);
        f.device = p.add<Fl_Choice>("Esegui il modello su", "Automatico: la scheda grafica con più memoria libera; quello che non ci sta va sul processore");
        auto* start = new FlatButton(30 + kLabel, p.y(), 130, 28, "Salva e carica", [this] { loadModel(); }, true);
        auto* stop = new FlatButton(30 + kLabel + 140, p.y(), 130, 28, "Libera memoria", [this] { unloadModel(); });
        f.engineStatus = note(30 + kLabel, p.y() + 32, w() - 70 - kLabel, 52);
        f.engineStatus->align(FL_ALIGN_TOP_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_CLIP | FL_ALIGN_WRAP);
        f.localOnly = {f.llamaModel, browseModel, f.offer, f.download, f.downloadStatus, f.device, start, stop, f.engineStatus};
        p.back(bottom);
        p.skip(kRow + 4);
        f.temperature = p.add<Fl_Value_Slider>("Temperatura");
        f.temperature->type(FL_HOR_NICE_SLIDER);
        f.temperature->bounds(0, 2); f.temperature->step(0.05);
        f.context = p.add<Fl_Spinner>("Dimensione del contesto (token)", nullptr, 140); range(f.context, 2048, 262144, 1024);
        f.maxTokens = p.add<Fl_Spinner>("Lunghezza massima risposta", nullptr, 140); range(f.maxTokens, 128, 32768, 128);
        f.timeout = p.add<Fl_Spinner>("Tempo massimo (secondi)", nullptr, 140); range(f.timeout, 5, 3600, 5);
        f.remoteOnly.push_back(f.timeout);  // riguarda le risposte di un server
        Fl_Group::current()->end();
        f.backend->callback([](Fl_Widget*, void* v) { static_cast<SettingsWindow*>(v)->showBackend(); }, this);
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
        f.network = p.check("Consenti i collegamenti di rete", "Disattivato: il programma non apre alcun collegamento, nemmeno verso questo computer");
        f.editor = p.check("Accetta il collegamento degli editor");
        f.inlined = p.check("Mostra i suggerimenti nel codice, in trasparenza", "Negli editor collegati, a fine riga. Il file cambia solo se accetti");
        f.realtime = p.check("Realtime code: proponi il completamento mentre scrivi", "Negli editor collegati, nel punto del cursore. Tab lo accetta, Esc lo nasconde");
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
        if (!confirmExternal(s)) return;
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
    actions_.queryGpus();
    f_->modelStatus->copy_label("");
    show();
}
void SettingsWindow::load(const Settings& s) {
    auto& f = *f_;
    f.original = s;
    f.urls = s.models.urls;
    f.ai->value(s.aiEnabled);
    const auto backend = std::find(kBackends.begin(), kBackends.end(), s.models.backend);
    f.shown = backend == kBackends.end() ? 0 : static_cast<std::size_t>(backend - kBackends.begin());
    f.backend->value(static_cast<int>(f.shown));
    if (f.shown != kLocalLlama && f.shown != kExternal) f.url->value(f.urls[kBackends[f.shown]].c_str());
    f.externalUrl->value(f.urls[kBackends[kExternal]].c_str());
    f.apiKey->value("");
    f.externalModels[0]->value(s.models.externalFast.c_str());
    f.externalModels[1]->value(s.models.externalMedium.c_str());
    f.externalModels[2]->value(s.models.externalAdvanced.c_str());
    showService();
    f.llamaModel->value(s.models.llamaModel.c_str());
    showDevices(f.gpus, s.models.llamaDevice);
    showBackend();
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
    f.inlined->value(s.inlineSuggestions);
    f.realtime->value(s.realtimeCode);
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
    const std::string backend = kBackends[static_cast<std::size_t>(f.backend->value())];
    s.aiEnabled = f.ai->value() != 0;
    s.models.backend = backend;
    s.models.urls = f.urls;
    if (!s.models.inProcess() && !s.models.external()) s.models.urls[backend] = std::string(util::trim(f.url->value()));
    s.models.urls[kBackends[kExternal]] = std::string(util::trim(f.externalUrl->value()));
    const std::array<std::string*, 3> ext{&s.models.externalFast, &s.models.externalMedium, &s.models.externalAdvanced};
    for (std::size_t i = 0; i < 3; ++i) *ext[i] = std::string(util::trim(f.externalModels[i]->value() ? f.externalModels[i]->value() : ""));
    s.models.llamaModel = std::string(util::trim(f.llamaModel->value()));
    const std::array<std::string*, 4> m{&s.models.fast, &s.models.medium, &s.models.advanced, &s.models.embedding};
    for (std::size_t i = 0; i < 4; ++i) *m[i] = std::string(util::trim(f.models[i]->value() ? f.models[i]->value() : ""));
    if (f.device->value() >= 0) s.models.llamaDevice = f.devices[static_cast<std::size_t>(f.device->value())];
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
    s.inlineSuggestions = f.inlined->value() != 0;
    s.realtimeCode = f.realtime->value() != 0;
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
void SettingsWindow::showBackend() {
    auto& f = *f_;
    const auto now = static_cast<std::size_t>(f.backend->value());
    if (now != f.shown) {
        const auto usesUrl = [](std::size_t b) { return b != kLocalLlama && b != kExternal; };
        if (usesUrl(f.shown)) f.urls[kBackends[f.shown]] = f.url->value();
        if (usesUrl(now)) f.url->value(f.urls[kBackends[now]].c_str());
        f.shown = now;
    }
    const auto showIf = [](const std::vector<Fl_Widget*>& v, bool on) { for (auto* w : v) if (on) w->show(); else w->hide(); };
    showIf(f.remoteOnly, now != kLocalLlama && now != kExternal);
    showIf(f.localOnly, now == kLocalLlama);
    showIf(f.externalOnly, now == kExternal);
    if (now == kExternal) f.timeout->show();
    redraw();
}
void SettingsWindow::serviceChosen() {
    auto& f = *f_;
    const auto i = static_cast<std::size_t>(std::max(0, f.service->value()));
    const std::string url = i < kServices.size() ? kServices[i].url : "";
    if (url == f.externalUrl->value()) return;
    f.externalUrl->value(url.c_str());
    f.apiKey->value("");
    // I nomi dei modelli di un servizio non valgono per un altro.
    for (auto* c : f.externalModels) { c->clear(); c->value(""); }
    showService();
    if (i < kServices.size() && kServices[i].context > 0) {
        f.context->value(kServices[i].context);
        setNote(f.externalStatus, "Contesto: " + std::to_string(kServices[i].context) + ", come nel server. Se lo cambi lì, cambialo qui.");
    }
}
void SettingsWindow::showService() {
    auto& f = *f_;
    const std::string url(util::trim(f.externalUrl->value()));
    const auto it = std::find_if(kServices.begin(), kServices.end(), [&](const auto& s) { return url == s.url; });
    f.service->value(static_cast<int>(it - kServices.begin()));
    setNote(f.externalStatus, actions_.externalApi(url).hasKey ? "Chiave già salvata: lascia vuoto il campo per usarla." : "");
}
void SettingsWindow::checkExternal() {
    setNote(f_->externalStatus, "Collegamento in corso…");
    actions_.queryModels(collect().models, std::string(util::trim(f_->apiKey->value())));
}
void SettingsWindow::forgetKey() {
    const std::string url(util::trim(f_->externalUrl->value()));
    f_->apiKey->value("");
    const auto error = actions_.saveApiKey(url, {});
    setNote(f_->externalStatus, error.empty() ? "Nessuna chiave salvata per questo servizio." : error);
}
bool SettingsWindow::confirmExternal(Settings& s) {
    auto& m = s.models;
    if (!m.external()) return true;
    const auto url = m.url();
    const auto info = actions_.externalApi(url);
    const std::string key(util::trim(f_->apiKey->value()));
    const auto refuse = [](const std::string& why) { fl_alert("%s", why.c_str()); return false; };
    if (!info.error.empty()) return refuse(info.error);
    if (s.aiEnabled) {
        if (key.empty() && !info.hasKey && !info.local && !info.lan) return refuse("Inserisci la chiave API di " + info.host + ".");
        if (m.externalFast.empty() && m.externalMedium.empty() && m.externalAdvanced.empty()) return refuse("Indica almeno un modello. \"Verifica e leggi modelli\" mostra quelli disponibili.");
        if (!info.local && m.externalApproved != url) {
            if (fl_choice("Inviare il codice a %s%s?\n\nCon l'API esterna il programma invia da solo, mentre lavori:\n- il codice del file che stai modificando;\n- le parti del progetto collegate;\n"
                          "- le abitudini di scrittura apprese, se attive.\n\nIl servizio può far pagare ogni richiesta e conservare i dati secondo le proprie regole.%s\nCon Realtime code le richieste sono molte: una a ogni pausa.",
                          "Annulla", "Accetta e attiva", nullptr, info.host.c_str(), info.lan ? ", nella rete locale" : "", url.starts_with("http://") ? "\nCon http:// il codice passa in chiaro nella rete." : "") != 1) return false;
            m.externalApproved = url;
        }
    }
    if (!key.empty()) {
        if (const auto error = actions_.saveApiKey(url, key); !error.empty()) return refuse(error);
        f_->apiKey->value("");
    }
    return true;
}
void SettingsWindow::chooseFile(Fl_Input* target, const char* title, const char* filter) {
    Fl_Native_File_Chooser c(Fl_Native_File_Chooser::BROWSE_FILE);
    c.title(title);
#ifdef _WIN32
    c.filter(filter);
#else
    (void)filter;
#endif
    if (c.show() == 0) target->value(c.filename());
}
void SettingsWindow::loadModel() {
    f_->ai->value(1);
    auto s = collect();
    s.clamp();
    const auto old = actions_.settings();
    setNote(f_->engineStatus, "Caricamento in corso…");
    actions_.allowGpu();
    actions_.updateSettings(s);
    f_->original = s;
    // Una configurazione cambiata ricarica già il modello.
    if (s.models == old.models && s.aiEnabled == old.aiEnabled && s.networkEnabled == old.networkEnabled) actions_.startEngine();
    actions_.queryGpus();  // dopo un errore l'elenco può essere vuoto
}
void SettingsWindow::unloadModel() {
    f_->ai->value(0);
    auto s = actions_.settings();
    s.aiEnabled = false;
    f_->original.aiEnabled = false;
    actions_.updateSettings(s);
}
void SettingsWindow::downloadClicked() {
    auto& f = *f_;
    if (f.downloading) { actions_.cancelDownload(); return; }
    const auto i = f.offer->value();
    if (i < 0) return;
    const auto& o = f.offers[static_cast<std::size_t>(i)];
    if (fl_choice("Scaricare %s?\n\nDimensione: %s\nMemoria: %s\nDa: %s\nIn: %s\n\nAl termine il modello viene verificato e caricato. Il tuo codice non viene inviato.", "Annulla", "Scarica", nullptr,
                  o.label.c_str(), gigabytes(o.bytes).c_str(), o.note.c_str(), o.source.c_str(), o.folder.c_str()) == 1)
        actions_.downloadModel(o.id);
}
void SettingsWindow::setEngine(const AppStatus& s) {
    std::string text;
    switch (s.engine) {
        case EngineState::Disabled: text = "Modello non caricato. " + s.engineDetail; break;
        case EngineState::Loading: text = s.engineDetail; break;
        case EngineState::Offline: text = s.engineDetail; break;
        case EngineState::Ready:
        case EngineState::Busy: text = s.model + " caricato. " + s.engineDetail; break;
    }
    if (f_->engineStatus->label() && text == f_->engineStatus->label()) return;
    setNote(f_->engineStatus, text);
    f_->engineStatus->parent()->redraw();
}
void SettingsWindow::showDevices(const std::vector<std::string>& gpus, const std::string& chosen) {
    auto& f = *f_;
    f.gpus = gpus;
    f.devices = {std::string(kGpuAuto), std::string(kGpuNone)};
    f.device->clear();
    f.device->add("Automatico");
    f.device->add("Solo processore");
    auto names = gpus;
    // La scheda scelta resta nell'elenco anche se ora non risponde.
    if (chosen != kGpuAuto && chosen != kGpuNone && std::find(names.begin(), names.end(), chosen) == names.end()) names.push_back(chosen);
    for (const auto& n : names) {
        if (std::find(f.devices.begin(), f.devices.end(), n) != f.devices.end()) continue;  // due schede uguali
        // replace() non interpreta '/' e '&' come fa add().
        const int i = f.device->add("-");
        f.device->replace(i, util::replaceAll(n, "&", "&&").c_str());
        f.devices.push_back(n);
    }
    f.device->value(static_cast<int>(std::find(f.devices.begin(), f.devices.end(), chosen) - f.devices.begin()));
}
void SettingsWindow::setGpus(const std::vector<std::string>& names) {
    const auto i = static_cast<std::size_t>(std::max(0, f_->device->value()));
    showDevices(names, f_->devices.empty() ? std::string(kGpuAuto) : f_->devices[i]);
    f_->device->redraw();
}
void SettingsWindow::setDownload(const DownloadStatus& d) {
    auto& f = *f_;
    f.downloading = d.active;
    f.download->copy_label(d.active ? "Annulla" : "Scarica…");
    setNote(f.downloadStatus, d.message);
    if (!d.path.empty()) {
        f.llamaModel->value(d.path.c_str());
        f.backend->value(static_cast<int>(kLocalLlama));
        f.ai->value(1);
        showBackend();
    }
    f.downloadStatus->parent()->redraw();
}
void SettingsWindow::setModels(const std::vector<std::string>& models, const std::string& error) {
    auto& f = *f_;
    if (static_cast<std::size_t>(f.backend->value()) == kExternal) {
        setNote(f.externalStatus, error.empty() ? (models.size() == 1 ? "1 modello disponibile" : std::to_string(models.size()) + " modelli disponibili") : error);
        if (error.empty()) {
            for (auto* c : f.externalModels) fill(c, models);
            const bool none = std::all_of(f.externalModels.begin(), f.externalModels.end(), [](auto* c) { return !c->value() || !*c->value(); });
            if (none && models.size() == 1) f.externalModels[0]->value(models[0].c_str());
        }
        f.externalStatus->parent()->redraw();
        return;
    }
    if (!error.empty()) { f.modelStatus->copy_label(error.c_str()); f.modelStatus->copy_tooltip(error.c_str()); return; }
    f.modelStatus->copy_label((std::to_string(models.size()) + " modelli disponibili").c_str());
    for (auto* c : f.models) fill(c, models);
}
} // namespace hc::ui
