// Prova la dashboard reale con azioni registrate al posto della logica applicativa.
#include <gtest/gtest.h>

#include <cstdlib>
#include <thread>

#include <FL/Fl.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Choice.H>
#include <FL/Fl_Double_Window.H>
#include <FL/Fl_Input.H>
#include <FL/Fl_Input_Choice.H>

#include "test_support.h"
#include "ui/dashboard.h"
#include "ui/theme.h"
#include "ui/widgets.h"
#include "utils/system_metrics.h"
using namespace hc;

namespace {
struct RecordedActions final : IAppActions {
    std::vector<std::string> log;
    Settings current;
    void openProject(const std::string&) override { log.push_back("open"); }
    void analyzeNow(const std::string&) override { log.push_back("analyze"); }
    void accept(std::int64_t i) override { log.push_back("accept " + std::to_string(i)); }
    void reject(std::int64_t i) override { log.push_back("reject " + std::to_string(i)); }
    void snooze(std::int64_t i) override { log.push_back("snooze " + std::to_string(i)); }
    void explain(std::int64_t i, const std::string&) override { log.push_back("explain " + std::to_string(i)); }
    std::size_t history = 0;
    void ask(std::int64_t i, const std::string& q, const std::vector<ChatTurn>& h) override { history = h.size(); log.push_back("ask " + std::to_string(i) + " " + q); }
    void stopAnswer() override { log.push_back("stop"); }
    void requestPatch(std::int64_t i) override { log.push_back("patch " + std::to_string(i)); }
    void approvePatch(std::int64_t i, const std::vector<std::size_t>& h) override { log.push_back("approve " + std::to_string(i) + " " + std::to_string(h.size())); }
    void applyApproved() override { log.push_back("apply"); }
    void rollback(std::int64_t) override { log.push_back("rollback"); }
    Settings settings() const override { return current; }
    void updateSettings(const Settings& s) override { current = s; log.push_back("settings"); }
    void queryModels(const ModelSettings&, const std::string& key) override { log.push_back("models " + key); }
    ExternalApiInfo externalApi(const std::string& url) const override { return {url.starts_with("https://") ? "" : "indirizzo non ammesso", "api.esempio", false, false, false}; }
    std::string saveApiKey(const std::string&, const std::string& key) override { log.push_back("key " + key); return {}; }
    void refreshLearning() override {}
    void clearLearning() override {}
    void resetPreferences() override {}
    void setProjectLearningExcluded(bool) override {}
    void queryGpus() override {}
    void allowGpu() override {}
    void startEngine() override { ++started; }
    std::vector<ModelOffer> modelOffers() const override { return {{"m", "Modello di prova", "nota", "https://esempio", "/modelli", 1000}}; }
    void downloadModel(const std::string&) override {}
    void cancelDownload() override {}
    int started = 0;
    void exportDataset(const std::string&) override {}
};
Suggestion sample(int id, Severity sev) {
    Suggestion s;
    s.id = id;
    s.title = "Puntatore dereferenziato senza controllo " + std::to_string(id);
    s.category = static_cast<Category>(id % kCategoryCount);
    s.severity = sev;
    s.description = "Il puntatore può essere nullo quando la ricerca non trova l'elemento.";
    s.reason = "find() restituisce nullptr se la chiave manca.";
    s.affectedCode = "auto* p = find(k);\nreturn p->value;\n";
    s.alternativeCode = "auto* p = find(k);\nreturn p ? p->value : 0;\n";
    s.solution = "Controllare il puntatore prima dell'uso.";
    s.filePath = "/p/src/main.cpp";
    s.line = 2; s.endLine = 3;
    s.detectedAt = nowSeconds();
    s.snapshot = makeSnapshot(s.filePath, "int f(int k) {\n  auto* p = find(k);\n  return p->value;\n}\n");
    return s;
}
void pump(int ms = 60) { for (int i = 0; i < ms / 10; ++i) Fl::wait(0.01); }
ui::FlatButton* findButton(Fl_Group* g, const std::string& label) {
    for (int i = 0; i < g->children(); ++i) {
        auto* c = g->child(i);
        if (auto* b = dynamic_cast<ui::FlatButton*>(c); b && b->visible_r() && b->label() && label == b->label()) return b;
        if (auto* sub = c->as_group()) if (auto* b = findButton(sub, label)) return b;
    }
    return nullptr;
}
struct DashboardTest : testing::Test {
    RecordedActions actions;
    std::unique_ptr<ui::Dashboard> d;
    void SetUp() override {
#ifndef _WIN32
        if (!std::getenv("DISPLAY")) GTEST_SKIP() << "nessun display disponibile";
#endif
        d = std::make_unique<ui::Dashboard>(ui::findResources());
        d->attach(actions);
        d->show();
        pump();
    }
};
} // namespace

TEST_F(DashboardTest, ThreeModes) {
    EXPECT_TRUE(d->mainWindow().visible());
    const int w = d->mainWindow().w();
    d->setMode(DashboardMode::Compact);
    pump();
    EXPECT_LT(d->mainWindow().w(), w);
    d->setMode(DashboardMode::Mini);
    pump();
    EXPECT_FALSE(d->mainWindow().visible());
    EXPECT_EQ(actions.current.window.mode, DashboardMode::Mini);
    d->setMode(DashboardMode::Full);
    pump();
    EXPECT_TRUE(d->mainWindow().visible());
    EXPECT_EQ(d->mainWindow().w(), w);
}
TEST_F(DashboardTest, CardButtonsCallActions) {
    d->onSuggestions("/p/src/main.cpp", {sample(7, Severity::Error)});
    pump();
    EXPECT_EQ(findButton(&d->mainWindow(), "Rifiuta"), nullptr);
    // Un clic sulla scheda la espande.
    auto items = d->visibleSuggestions();
    ASSERT_EQ(items.size(), 1u);
    d->showCode(items[0]);
    Fl::e_x = 0;
    for (const char* text : {"Accetta", "Rifiuta", "Applica modifica", "Ignora per ora", "Approfondisci"}) {
        if (!findButton(&d->mainWindow(), text)) {
            // La scheda è il primo figlio dell'elenco: la si attiva con un rilascio del mouse al suo interno.
            std::function<Fl_Widget*(Fl_Group*)> card = [&](Fl_Group* g) -> Fl_Widget* {
                for (int i = 0; i < g->children(); ++i) {
                    if (g->child(i)->h() == 74 && g->child(i)->as_group()) return g->child(i);
                    if (auto* sub = g->child(i)->as_group()) if (auto* r = card(sub)) return r;
                }
                return nullptr;
            };
            auto* c = card(&d->mainWindow());
            ASSERT_NE(c, nullptr);
            Fl::e_x = c->x() + 5; Fl::e_y = c->y() + 5;
            c->handle(FL_RELEASE);
            pump();
        }
        auto* b = findButton(&d->mainWindow(), text);
        ASSERT_NE(b, nullptr) << text;
        b->do_callback();
        pump();
    }
    EXPECT_EQ(actions.log, (std::vector<std::string>{"accept 7", "reject 7", "patch 7", "snooze 7", "explain 7"}));
}
TEST_F(DashboardTest, QuestionsKeepTheConversation) {
    actions.log.clear();
    d->sendQuestion("  ");
    d->sendQuestion("Prima?");
    d->sendQuestion("ignorata mentre arriva la risposta");
    d->onAnswer(1, "Risposta", true, false);
    pump();
    d->sendQuestion("Seconda?");
    EXPECT_EQ(actions.history, 1u);
    d->stopQuestion();
    d->onAnswer(2, "in ritardo", true, false);
    pump();
    EXPECT_EQ(actions.log, (std::vector<std::string>{"ask 1 Prima?", "ask 2 Seconda?", "stop"}));
    EXPECT_NE(d->conversation().find("Risposta"), std::string::npos);
    EXPECT_EQ(d->conversation().find("in ritardo"), std::string::npos);
}
TEST_F(DashboardTest, DiffWindowApprovesBeforeApplying) {
    d->onPatchReady({7, "t", "/p/a.cpp", "", "a\nb\nc\nd\n", "a\nB\nc\nD\n", 0});
    pump();
    Fl_Group* diff = nullptr;
    for (auto* w = Fl::first_window(); w; w = Fl::next_window(w)) if (findButton(w, "Accetta modifica")) diff = w;
    ASSERT_NE(diff, nullptr);
    EXPECT_FALSE(findButton(diff, "Applica tutte le modifiche approvate (0)")->active());
    findButton(diff, "Accetta modifica")->do_callback();
    d->onPatchOutcome({true, "ok", 1});
    pump();
    findButton(diff, "Applica tutte le modifiche approvate (1)")->do_callback();
    EXPECT_EQ(actions.log, (std::vector<std::string>{"approve 7 2", "apply"}));
}
TEST_F(DashboardTest, StaysStableUnderEventsFromManyThreads) {
    const auto before = util::SystemMetrics().sample().residentBytes;
    std::atomic<bool> done = false;
    std::vector<std::jthread> ts;
    std::atomic<int> left = 4;
    for (int t = 0; t < 4; ++t)
        ts.emplace_back([&, t] {
            for (int i = 0; i < 150; ++i) {
                std::vector<Suggestion> v;
                for (int k = 0; k < i % 40; ++k) v.push_back(sample(t * 1000 + k + 1, static_cast<Severity>(k % 5)));
                d->onSuggestions("/p/" + std::to_string(t) + ".cpp", v);
                AppStatus s;
                s.engine = static_cast<EngineState>(i % 4);
                s.analyzing = i % 2;
                d->onStatus(s);
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
            if (--left == 0) done = true;
        });
    int n = 0;
    while (!done) { Fl::wait(0.005); if (++n % 40 == 0) d->setMode(static_cast<DashboardMode>((n / 40) % 3)); }
    ts.clear();
    pump(200);
    EXPECT_EQ(d->visibleSuggestions().size(), 4u * (149 % 40));
    const auto after = util::SystemMetrics().sample().residentBytes;
    EXPECT_LT(after, before + 150u * 1024 * 1024);
}
TEST_F(DashboardTest, SecondaryWindowsOpen) {
    d->openSettings();
    d->openLearning();
    pump();
    int n = 0;
    for (auto* w = Fl::first_window(); w; w = Fl::next_window(w)) ++n;
    EXPECT_GE(n, 3);
}
TEST_F(DashboardTest, ExternalApiAsksBeforeSendingCode) {
    d->openSettings();
    pump();
    auto* window = dynamic_cast<Fl_Group*>(Fl::modal());
    ASSERT_NE(window, nullptr);
    std::function<Fl_Widget*(Fl_Group*, const std::string&)> field = [&](Fl_Group* g, const std::string& label) -> Fl_Widget* {
        for (int i = 0; i < g->children(); ++i) {
            auto* c = g->child(i);
            if (c->visible_r() && c->label() && label == c->label()) return c;
            if (auto* sub = c->as_group()) if (auto* r = field(sub, label)) return r;
        }
        return nullptr;
    };
    auto* backend = dynamic_cast<Fl_Choice*>(field(window, "Backend AI"));
    ASSERT_NE(backend, nullptr);
    backend->value(3);
    backend->do_callback();
    auto* key = dynamic_cast<Fl_Input*>(field(window, "Chiave API"));
    auto* model = dynamic_cast<Fl_Input_Choice*>(field(window, "Modello leggero (analisi veloce)"));
    ASSERT_NE(key, nullptr);
    ASSERT_NE(model, nullptr);
    key->value("sk-prova");
    findButton(window, "Verifica e leggi modelli")->do_callback();
    d->onModels({"m"}, "");
    pump();
    EXPECT_STREQ(model->value(), "m") << "un solo modello disponibile si sceglie da solo";
    // Le finestre di conferma fermano il test: un timer preme il pulsante indicato.
    struct Answer { std::string button; bool pressed = false; } answer;
    const auto press = [](void* p) {
        auto& a = *static_cast<Answer*>(p);
        auto* box = dynamic_cast<Fl_Group*>(Fl::modal());
        for (int i = 0; box && i < box->children(); ++i)
            if (auto* b = dynamic_cast<Fl_Button*>(box->child(i)); b && b->visible() && b->label() && a.button == b->label()) { a.pressed = true; b->do_callback(); return; }
    };
    answer.button = "Annulla";
    Fl::add_timeout(0.3, press, &answer);
    findButton(window, "Salva")->do_callback();
    EXPECT_TRUE(answer.pressed);
    EXPECT_TRUE(window->visible());
    EXPECT_EQ(actions.log, (std::vector<std::string>{"models sk-prova"})) << "senza consenso non si salva nulla";
    answer = {"Accetta e attiva"};
    Fl::add_timeout(0.3, press, &answer);
    findButton(window, "Salva")->do_callback();
    EXPECT_TRUE(answer.pressed);
    EXPECT_FALSE(window->visible());
    EXPECT_EQ(actions.log, (std::vector<std::string>{"models sk-prova", "key sk-prova", "settings"}));
    EXPECT_EQ(actions.current.models.externalApproved, actions.current.models.url());
    EXPECT_EQ(actions.current.models.externalFast, "m");
}
