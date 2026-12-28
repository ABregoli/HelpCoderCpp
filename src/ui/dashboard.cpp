#include "ui/dashboard.h"

#include <algorithm>
#include <cstdlib>

#include <FL/Fl.H>
#include <FL/Fl_Input.H>
#include <FL/Fl_Multiline_Input.H>
#include <FL/Fl_Native_File_Chooser.H>
#include <FL/Fl_Text_Buffer.H>
#include <FL/Fl_Text_Display.H>
#include <FL/fl_draw.H>

#include "ui/bottom_panel.h"
#include "ui/diff_window.h"
#include "ui/header_panel.h"
#include "ui/learning_window.h"
#include "ui/mini_window.h"
#include "ui/platform.h"
#include "ui/settings_window.h"
#include "ui/suggestion_list.h"
#include "ui/widgets.h"
#include "utils/file_util.h"
#include "utils/string_util.h"

namespace hc::ui {
namespace { constexpr const char* kCodeHint = "// Seleziona un suggerimento per vedere qui il codice interessato."; }

namespace {
constexpr int kToolbar = 46, kHeader = 50, kNotice = 30, kGap = 8;
constexpr std::size_t kLeftTools = 5;  ///< pulsanti a sinistra; gli altri scelgono la modalità della finestra
constexpr const char* kChatHint = "Fai una domanda sul codice: il modello vede il file aperto e le parti del progetto pertinenti.\nInvio per inviare, Maiusc+Invio per andare a capo.\n\n";

/// Campo di testo su più righe in cui Invio invia e Maiusc+Invio va a capo.
class PromptInput : public Fl_Multiline_Input {
public:
    using Fl_Multiline_Input::Fl_Multiline_Input;
    int handle(int e) override {
        const bool enter = e == FL_KEYBOARD && (Fl::event_key() == FL_Enter || Fl::event_key() == FL_KP_Enter);
        if (enter && !Fl::event_state(FL_SHIFT)) { do_callback(); return 1; }
        return Fl_Multiline_Input::handle(e);
    }
};
}

/// Finestra principale: segnala ridimensionamento e trascinamento dei separatori.
class Dashboard::MainWindow : public Fl_Double_Window {
public:
    explicit MainWindow(Dashboard& d) : Fl_Double_Window(1240, 800, "HelpCoderCpp"), d_(d) {}
    void resize(int x, int y, int w, int h) override {
        const bool sized = w != this->w() || h != this->h();
        Fl_Double_Window::resize(x, y, w, h);
        if (sized && d_.list_) d_.layout();
    }
    int handle(int e) override {
        if (d_.list_ && d_.window_.mode == DashboardMode::Full) {
            const int sx = d_.side_->x(), by = d_.bottom_->y();
            const bool overSide = std::abs(Fl::event_x() - (sx - kGap / 2)) <= kGap / 2 && Fl::event_y() > kToolbar + kHeader && Fl::event_y() < by;
            const bool overBottom = std::abs(Fl::event_y() - (by - kGap / 2)) <= kGap / 2;
            if (e == FL_MOVE || e == FL_LEAVE) cursor(e == FL_LEAVE ? FL_CURSOR_DEFAULT : overSide ? FL_CURSOR_WE : overBottom ? FL_CURSOR_NS : FL_CURSOR_DEFAULT);
            if (e == FL_PUSH && (overSide || overBottom)) { drag_ = overSide ? 1 : 2; return 1; }
            if (e == FL_DRAG && drag_) {
                if (drag_ == 1) d_.window_.sideWidth = std::clamp(w() - Fl::event_x() - kGap / 2, 300, std::max(300, w() - 320));
                else d_.window_.bottomHeight = std::clamp(h() - Fl::event_y() - kGap / 2, 110, std::max(110, h() - 300));
                d_.layout();
                return 1;
            }
            if (e == FL_RELEASE && drag_) { drag_ = 0; d_.saveWindow(); return 1; }
        }
        return Fl_Double_Window::handle(e);
    }
private:
    Dashboard& d_;
    int drag_ = 0;
};

Dashboard::Dashboard(std::filesystem::path resources) : resources_(std::move(resources)) {
    Fl::lock();  // abilita Fl::awake dai thread di lavoro
}
Dashboard::~Dashboard() {
    Fl::remove_timeout(&Dashboard::tick, this);
    if (answer_) answer_->buffer(nullptr);
    if (chat_) chat_->buffer(nullptr);
}

Fl_Window& Dashboard::mainWindow() { return *main_; }

void Dashboard::attach(IAppActions& actions) {
    actions_ = &actions;
    window_ = actions.settings().window;
    loadTheme(resources_, window_.theme);
    build();
}

void Dashboard::build() {
    main_ = std::make_unique<MainWindow>(*this);
    main_->xclass("HelpCoderCpp");
    toolbar_ = new Panel(0, 0, 100, kToolbar);
    const auto tool = [this](const char* text, std::function<void()> f, bool primary = false) {
        auto* b = new FlatButton(0, 0, 10, 30, text, std::move(f), primary);
        tools_.push_back(b);
        return b;
    };
    tool("Apri progetto…", [this] { chooseProject(); }, true);
    tool("Analizza ora", [this] { actions_->analyzeNow(); })->tooltip("Analizza subito il file corrente (F5)");
    tools_.back()->shortcut(FL_F + 5);
    tool("Impostazioni", [this] { openSettings(); });
    tool("Apprendimento", [this] { openLearning(); });
    realtime_ = tool("Realtime code", [this] { toggleRealtime(); });
    realtime_->tooltip("Mentre scrivi, l'editor propone il completamento in trasparenza. Tab lo accetta, Esc lo nasconde");
    full_ = tool("Completa", [this] { setMode(DashboardMode::Full); });
    compact_ = tool("Compatta", [this] { setMode(DashboardMode::Compact); });
    miniButton_ = tool("Riduci", [this] { setMode(DashboardMode::Mini); });
    miniButton_->tooltip("Riduce la dashboard a una piccola finestra flottante");
    top_ = tool("In primo piano", [this] {
        window_.alwaysOnTop = !window_.alwaysOnTop;
        top_->setSelected(window_.alwaysOnTop);
        setAlwaysOnTop(*main_, window_.alwaysOnTop);
        saveWindow();
    });
    toolbar_->end();
    header_ = new HeaderPanel(0, kToolbar, 100, kHeader);

    noticeBar_ = new Panel(0, 0, 100, kNotice, &Theme::raised);
    noticeBar_->setPainter([this] { clippedText(notice_, noticeBar_->x() + 12, noticeBar_->y(), noticeBar_->w() - 24, noticeBar_->h(), kFont, theme().textSize, theme().severity[static_cast<int>(noticeLevel_)]); });
    noticeBar_->end();
    noticeBar_->hide();

    center_ = new Panel(0, 0, 400, 400);
    tabCode_ = new FlatButton(0, 0, 10, 26, "Codice", [this] { showCenter(Center::Code); });
    tabAnswer_ = new FlatButton(0, 0, 10, 26, "Approfondimento", [this] { showCenter(Center::Explanation); });
    tabChat_ = new FlatButton(0, 0, 10, 26, "Domande", [this] { showCenter(Center::Chat); prompt_->take_focus(); });
    code_ = new CodeView(0, 0, 100, 100);
    code_->setCode(kCodeHint);
    explanation_ = std::make_unique<Fl_Text_Buffer>();
    explanation_->text("Scegli \"Approfondisci\" in un suggerimento per chiedere al modello una spiegazione.");
    answer_ = new Fl_Text_Display(0, 0, 100, 100);
    answer_->buffer(explanation_.get());
    answer_->box(FL_FLAT_BOX);
    answer_->wrap_mode(Fl_Text_Display::WRAP_AT_BOUNDS, 0);
    answer_->scrollbar_size(12);
    question_ = new Fl_Input(0, 0, 100, 28);
    question_->box(FL_FLAT_BOX);
    question_->when(FL_WHEN_ENTER_KEY_ALWAYS);
    question_->tooltip("Domanda sul suggerimento selezionato");
    question_->callback([](Fl_Widget*, void* p) { auto* d = static_cast<Dashboard*>(p); d->startExplanation(d->selected_, d->question_->value()); }, this);
    ask_ = new FlatButton(0, 0, 80, 28, "Chiedi", [this] { startExplanation(selected_, question_->value()); }, true);
    chatText_ = std::make_unique<Fl_Text_Buffer>();
    chatText_->text(kChatHint);
    chat_ = new Fl_Text_Display(0, 0, 100, 100);
    chat_->buffer(chatText_.get());
    chat_->box(FL_FLAT_BOX);
    chat_->wrap_mode(Fl_Text_Display::WRAP_AT_BOUNDS, 0);
    chat_->scrollbar_size(12);
    prompt_ = new PromptInput(0, 0, 100, 56);
    prompt_->box(FL_FLAT_BOX);
    prompt_->wrap(1);
    prompt_->tooltip("Domanda sul codice (Invio per inviare, Maiusc+Invio per andare a capo)");
    prompt_->when(FL_WHEN_NEVER);
    prompt_->callback([](Fl_Widget*, void* p) { auto* d = static_cast<Dashboard*>(p); d->sendQuestion(d->prompt_->value()); }, this);
    send_ = new FlatButton(0, 0, 80, 26, "Chiedi", [this] { if (asking_) stopQuestion(); else sendQuestion(prompt_->value()); }, true);
    reset_ = new FlatButton(0, 0, 80, 26, "Nuova", [this] { newConversation(); });
    reset_->tooltip("Inizia una nuova conversazione");
    center_->end();

    side_ = new Panel(0, 0, 400, 400, &Theme::background);
    side_->setPainter([this] {
        const auto n = visibleSuggestions().size();
        clippedText("Suggerimenti AI", side_->x() + 4, side_->y(), 200, 28, kBold, theme().titleSize, theme().text);
        clippedText(std::to_string(n) + (n == 1 ? " aperto" : " aperti"), side_->x(), side_->y(), side_->w() - 14, 28, kFont, theme().textSize, theme().muted, FL_ALIGN_RIGHT);
    });
    SuggestionActions sa;
    sa.select = [this](const Suggestion& s) { selected_ = s; if (window_.mode == DashboardMode::Full && view_ == Center::Code) showCode(s); };
    sa.accept = [this](const Suggestion& s) { actions_->accept(s.id); };
    sa.reject = [this](const Suggestion& s) { actions_->reject(s.id); };
    sa.snooze = [this](const Suggestion& s) { actions_->snooze(s.id); };
    sa.viewCode = [this](const Suggestion& s) { selected_ = s; if (window_.mode != DashboardMode::Full) setMode(DashboardMode::Full); showCode(s); };
    sa.applyPatch = [this](const Suggestion& s) { actions_->requestPatch(s.id); };
    sa.explain = [this](const Suggestion& s) { if (window_.mode != DashboardMode::Full) setMode(DashboardMode::Full); startExplanation(s, {}); };
    list_ = new SuggestionList(0, 0, 400, 300, std::move(sa));
    side_->end();

    bottom_ = new BottomPanel(0, 0, 400, 200, {[this](const Suggestion& s) { selected_ = s; showCode(s); if (list_->expanded() != s.id) list_->toggle(s.id); },
                                              [this](std::int64_t id) { actions_->rollback(id); }});
    main_->end();
    main_->resizable(nullptr);
    main_->size_range(380, 320);
    main_->callback([](Fl_Widget*, void* p) {
        auto* d = static_cast<Dashboard*>(p);
        if (Fl::event() == FL_SHORTCUT && Fl::event_key() == FL_Escape) return;  // Esc non chiude il programma
        d->saveWindow();
        if (d->window_.closeToTray && d->tray_ && d->tray_->available()) d->main_->hide();
        else d->quit();
    }, this);
    mini_ = std::make_unique<MiniWindow>([this] { setMode(DashboardMode::Compact); });
    mini_->callback([](Fl_Widget*, void* p) { static_cast<Dashboard*>(p)->setMode(DashboardMode::Compact); }, this);
    diff_ = std::make_unique<DiffWindow>(*actions_);
    settings_ = std::make_unique<SettingsWindow>(*actions_, [this](const Settings& s) { settingsSaved(s); });
    learning_ = std::make_unique<LearningWindow>(*actions_);
    realtime_->setSelected(actions_->settings().realtimeCode);
    applyWindowSettings(window_);
    showCenter(Center::Code);
}

void Dashboard::show() {
    const auto mode = window_.mode;
    if (!tray_) tray_ = Tray::create(*main_, {[this] { if (window_.mode == DashboardMode::Mini) setMode(DashboardMode::Compact); else { main_->show(); main_->take_focus(); } },
                                              [this] { actions_->analyzeNow(); }, [this] { quit(); }});
    if (mode == DashboardMode::Mini) window_.mode = DashboardMode::Compact;
    main_->show();
    setDarkTitleBar(*main_, theme().dark);
    setAlwaysOnTop(*main_, window_.alwaysOnTop);
    if (mode == DashboardMode::Mini) setMode(DashboardMode::Mini);
    Fl::add_timeout(0.2, &Dashboard::tick, this);
}
void Dashboard::run() { while (!quit_) Fl::wait(1.0); }
void Dashboard::quit() { quit_ = true; Fl::awake(); }

void Dashboard::applyWindowSettings(const WindowSettings& w) {
    window_ = w;
    window_.monitor = std::clamp(w.monitor, 0, Fl::screen_count() - 1);
    int sx, sy, sw, sh;
    Fl::screen_work_area(sx, sy, sw, sh, window_.monitor);
    const int ww = std::min(w.w, sw), wh = std::min(w.h, sh);
    int px = w.x, py = w.y;
    // Posizione salvata su un monitor non più collegato, oppure mai salvata: centra.
    if (px < sx - ww / 2 || py < sy || px > sx + sw - 80 || py > sy + sh - 80) { px = sx + (sw - ww) / 2; py = sy + (sh - wh) / 2; }
    main_->resize(px, py, ww, wh);
    if (w.dock != DockSide::None) dockTo(w.dock);
    top_->setSelected(w.alwaysOnTop);
    layout();
}
void Dashboard::dockTo(DockSide side) {
    window_.dock = side;
    if (side == DockSide::None) return;
    int sx, sy, sw, sh;
    Fl::screen_work_area(sx, sy, sw, sh, window_.monitor);
    // Le dimensioni comprendono solo l'area interna: si toglie lo spazio della cornice.
    const int frameW = main_->shown() ? main_->decorated_w() - main_->w() : 0;
    const int frameH = main_->shown() ? main_->decorated_h() - main_->h() : 32;
    const int border = frameW / 2, title = frameH - border;
    const int w = std::min(main_->w(), sw - frameW), h = std::min(main_->h(), sh - frameH);
    switch (side) {
        case DockSide::Left: main_->resize(sx + border, sy + title, w, sh - frameH); break;
        case DockSide::Right: main_->resize(sx + sw - w - border, sy + title, w, sh - frameH); break;
        case DockSide::Top: main_->resize(sx + border, sy + title, sw - frameW, h); break;
        case DockSide::Bottom: main_->resize(sx + border, sy + sh - h - border, sw - frameW, h); break;
        case DockSide::None: break;
    }
}
void Dashboard::saveWindow() {
    if (window_.mode == DashboardMode::Full || main_->visible()) {
        window_.x = main_->x();
        window_.y = main_->y();
        if (window_.mode == DashboardMode::Full) { window_.w = main_->w(); window_.h = main_->h(); }
        window_.monitor = Fl::screen_num(main_->x(), main_->y(), main_->w(), main_->h());
    }
    auto s = actions_->settings();
    if (s.window == window_) return;
    s.window = window_;
    actions_->updateSettings(s);
}
void Dashboard::setMode(DashboardMode m) {
    const auto old = window_.mode;
    if (old == DashboardMode::Full && main_->visible()) { window_.w = main_->w(); window_.h = main_->h(); }
    window_.mode = m;
    if (m == DashboardMode::Mini) {
        mini_->position(std::max(0, main_->x() + main_->w() - mini_->w()), std::max(0, main_->y()));
        main_->hide();
        mini_->show();
        setAlwaysOnTop(*mini_, true);  // la finestra flottante resta sempre visibile
        refreshSuggestions();
    } else {
        mini_->hide();
        int sx, sy, sw, sh;
        Fl::screen_work_area(sx, sy, sw, sh, window_.monitor);
        const int nw = m == DashboardMode::Compact ? std::min(460, sw) : std::min(window_.w, sw);
        const int nh = m == DashboardMode::Compact ? std::min(std::max(520, main_->h()), sh) : std::min(window_.h, sh);
        main_->resize(std::clamp(main_->x(), sx, std::max(sx, sx + sw - nw)), std::clamp(main_->y(), sy, std::max(sy, sy + sh - nh)), nw, nh);
        if (window_.dock != DockSide::None) dockTo(window_.dock);
        layout();
        main_->show();
        setAlwaysOnTop(*main_, window_.alwaysOnTop);
    }
    saveWindow();
}

void Dashboard::layout() {
    const bool full = window_.mode == DashboardMode::Full;
    const int w = main_->w(), h = main_->h();
    main_->color(theme().background);
    toolbar_->Fl_Widget::resize(0, 0, w, kToolbar);
    // Nella modalità compatta restano i comandi essenziali.
    const std::vector<int> widths = full ? std::vector<int>{130, 110, 110, 120, w >= 1060 ? 120 : 0, 90, 90, 80, 120} : std::vector<int>{0, 104, 0, 0, 0, 86, 86, 70, 0};
    int left = 10, right = w - 10;
    for (std::size_t i = 0; i < tools_.size(); ++i) {
        if (widths[i] == 0) { tools_[i]->hide(); continue; }
        tools_[i]->show();
        if (i < kLeftTools) { tools_[i]->resize(left, 8, widths[i], 30); left += widths[i] + 6; }
    }
    for (std::size_t i = tools_.size(); i-- > kLeftTools;)
        if (widths[i]) { right -= widths[i]; tools_[i]->resize(right, 8, widths[i], 30); right -= 6; }
    full_->setSelected(full);
    compact_->setSelected(window_.mode == DashboardMode::Compact);
    header_->resize(0, kToolbar, w, kHeader);
    header_->setCompact(!full);
    int top = kToolbar + kHeader;
    if (!notice_.empty()) { noticeBar_->Fl_Widget::resize(0, top, w, kNotice); noticeBar_->show(); top += kNotice; } else noticeBar_->hide();
    top += kGap;
    const auto placeSide = [&](int x, int y, int sw, int sh) {
        side_->Fl_Widget::resize(x, y, sw, sh);
        list_->resize(x, y + 32, sw, std::max(20, sh - 32));
    };
    if (!full) {
        center_->hide();
        bottom_->hide();
        placeSide(8, top, w - 16, h - top - 8);
    } else {
        const int bh = std::clamp(window_.bottomHeight, 110, std::max(110, h - top - 200));
        const int sw = std::clamp(window_.sideWidth, 300, std::max(300, w - 320));
        const int mh = h - top - bh - 2 * kGap;
        center_->show();
        bottom_->show();
        const int cx = kGap, cw = w - sw - 3 * kGap;
        center_->Fl_Widget::resize(cx, top, cw, mh);
        tabCode_->resize(cx + 8, top + 6, 74, 26);
        tabAnswer_->resize(cx + 86, top + 6, 128, 26);
        tabChat_->resize(cx + 218, top + 6, 70, 26);
        code_->resize(cx + 8, top + 38, cw - 16, std::max(20, mh - 46));
        answer_->resize(cx + 8, top + 38, cw - 16, std::max(20, mh - 82));
        question_->resize(cx + 8, top + mh - 36, cw - 104, 28);
        ask_->resize(cx + cw - 88, top + mh - 36, 80, 28);
        chat_->resize(cx + 8, top + 38, cw - 16, std::max(20, mh - 110));
        prompt_->resize(cx + 8, top + mh - 64, cw - 104, 56);
        send_->resize(cx + cw - 88, top + mh - 64, 80, 26);
        reset_->resize(cx + cw - 88, top + mh - 34, 80, 26);
        placeSide(cx + cw + kGap, top, sw, mh);
        bottom_->resize(kGap, h - bh - kGap, w - 2 * kGap, bh);
    }
    main_->redraw();
}

void Dashboard::showCenter(Center view) {
    view_ = view;
    tabCode_->setSelected(view == Center::Code);
    tabAnswer_->setSelected(view == Center::Explanation);
    tabChat_->setSelected(view == Center::Chat);
    const auto visible = [view](Center c, std::initializer_list<Fl_Widget*> widgets) {
        for (auto* w : widgets) view == c ? w->show() : w->hide();
    };
    visible(Center::Code, {code_});
    visible(Center::Explanation, {answer_, question_, ask_});
    visible(Center::Chat, {chat_, prompt_, send_, reset_});
    const auto& t = theme();
    for (auto* d : {answer_, chat_}) { d->color(t.code); d->textcolor(t.text); d->textfont(kFont); d->textsize(t.textSize); }
    question_->color(t.raised); question_->textcolor(t.text); question_->textsize(t.textSize); question_->cursor_color(t.text);
    prompt_->color(t.raised); prompt_->textcolor(t.text); prompt_->textsize(t.textSize); prompt_->cursor_color(t.text);
    center_->redraw();
}
void Dashboard::appendChat(const std::string& text) {
    chatText_->append(text.c_str());
    chat_->insert_position(chatText_->length());
    chat_->show_insert_position();
}
std::string Dashboard::conversation() const {
    char* text = chatText_->text();
    std::string out = text;
    std::free(text);
    return out;
}
void Dashboard::sendQuestion(const std::string& question) {
    const std::string q{util::trim(question)};
    if (q.empty() || asking_) return;
    if (turns_.empty()) chatText_->text("");
    pending_ = {q, {}};
    asking_ = ++requests_;
    const auto file = status_.currentFile.empty() ? std::string{} : " (" + fileName(status_.currentFile) + ")";
    appendChat("Tu" + file + ": " + q + "\n\nIA: ");
    prompt_->value("");
    send_->copy_label("Interrompi");
    actions_->ask(asking_, q, turns_);
}
void Dashboard::finishTurn(bool keep) {
    if (keep && !pending_.answer.empty()) turns_.push_back(std::move(pending_));
    pending_ = {};
    asking_ = 0;
    send_->copy_label("Chiedi");
    appendChat("\n\n");
}
void Dashboard::stopQuestion() {
    if (!asking_) return;
    actions_->stopAnswer();
    appendChat(" [interrotta]");
    finishTurn(true);
}
void Dashboard::newConversation() {
    stopQuestion();
    turns_.clear();
    chatText_->text(kChatHint);
}
void Dashboard::onAnswer(std::int64_t request, const std::string& chunk, bool done, bool failed) {
    dispatcher_.post([this, request, chunk, done, failed] {
        if (request != asking_) return;
        appendChat(chunk);
        if (!failed) pending_.answer += chunk;
        if (done) finishTurn(!failed);
    });
}
void Dashboard::showCode(const Suggestion& s) {
    showCenter(Center::Code);
    if (s.snapshot) code_->setCode(s.snapshot->text, s.line, s.endLine);
    else code_->setCode(s.affectedCode, 0, 0);
}
void Dashboard::startExplanation(const Suggestion& s, const std::string& question) {
    if (s.id == 0) { notice(Severity::Info, "Seleziona prima un suggerimento dall'elenco."); return; }
    selected_ = s;
    explaining_ = s.id;
    explanation_->text((s.title + "\n\n" + (question.empty() ? "" : "Domanda: " + question + "\n\n")).c_str());
    question_->value("");
    showCenter(Center::Explanation);
    actions_->explain(s.id, question);
}
void Dashboard::chooseProject() {
    Fl_Native_File_Chooser c(Fl_Native_File_Chooser::BROWSE_DIRECTORY);
    c.title("Cartella del progetto C++");
    if (!status_.projectRoot.empty()) c.directory(status_.projectRoot.c_str());
    if (c.show() == 0) actions_->openProject(util::normalizePath(util::toPath(c.filename())));
}
void Dashboard::toggleRealtime() {
    auto s = actions_->settings();
    s.realtimeCode = !s.realtimeCode;
    actions_->updateSettings(s);
    realtime_->setSelected(s.realtimeCode);
    if (!s.realtimeCode) notice(Severity::Info, "Realtime code disattivato: l'editor non propone più completamenti.");
    else if (!s.aiEnabled) notice(Severity::Warning, "Realtime code richiede il modello AI: attivalo in Impostazioni, scheda Modello AI.");
    else if (status_.editors == 0) notice(Severity::Warning, "Realtime code attivo, ma nessun editor è collegato: serve l'estensione di HelpCoderCpp.");
    else notice(Severity::Improvement, "Realtime code attivo: scrivi nell'editor, Tab accetta il completamento.");
}
void Dashboard::openSettings() {
    settings_->position(main_->x() + std::max(0, (main_->w() - settings_->w()) / 2), main_->y() + std::max(0, (main_->h() - settings_->h()) / 2));
    settings_->open();
    setDarkTitleBar(*settings_, theme().dark);
}
void Dashboard::openLearning() {
    learning_->position(main_->x() + std::max(0, (main_->w() - learning_->w()) / 2), main_->y() + std::max(0, (main_->h() - learning_->h()) / 2));
    learning_->open();
    setDarkTitleBar(*learning_, theme().dark);
}

void Dashboard::settingsSaved(const Settings& s) {
    const bool themeChanged = s.window.theme != window_.theme;
    const bool place = s.window.dock != window_.dock || s.window.monitor != window_.monitor;
    if (themeChanged) {
        loadTheme(resources_, s.window.theme);
        code_->applyTheme();
        settings_->color(theme().background);
        setDarkTitleBar(*main_, theme().dark);
        showCenter(view_);
        refreshSuggestions();
    }
    auto w = s.window;
    if (place) { w.x = -1; w.y = -1; }
    if (place) applyWindowSettings(w); else { window_ = w; layout(); }
    top_->setSelected(w.alwaysOnTop);
    realtime_->setSelected(s.realtimeCode);
    setAlwaysOnTop(*main_, w.alwaysOnTop);
    Fl::redraw();
}

std::vector<Suggestion> Dashboard::visibleSuggestions() const {
    std::vector<Suggestion> all;
    for (const auto& [file, items] : suggestions_) all.insert(all.end(), items.begin(), items.end());
    return all;
}
void Dashboard::refreshSuggestions() {
    const auto all = visibleSuggestions();
    Severity worst = Severity::Info;
    for (const auto& s : all) worst = std::max(worst, s.severity);
    mini_->setState(status_.engine, status_.analyzing, static_cast<int>(all.size()), worst);
    if (tray_) tray_->setTooltip("HelpCoderCpp: " + std::to_string(all.size()) + " suggerimenti");
    list_->setSuggestions(all);
    bottom_->setSuggestions(all);
    if (selected_.id != 0 && std::none_of(all.begin(), all.end(), [this](const auto& s) { return s.id == selected_.id; })) {
        selected_ = {};
        code_->setCode(kCodeHint);
    }
    side_->redraw();
}
void Dashboard::notice(Severity s, const std::string& text) {
    notice_ = text;
    noticeLevel_ = s;
    noticeTicks_ = s >= Severity::Warning ? 12 : 6;
    layout();
}
void Dashboard::tick(void* p) {
    auto* d = static_cast<Dashboard*>(p);
    const auto u = d->metrics_.sample();
    d->header_->setUsage(static_cast<double>(u.residentBytes) / 1048576.0, u.cpuPercent);
    if (d->noticeTicks_ > 0 && --d->noticeTicks_ == 0) { d->notice_.clear(); d->layout(); }
    Fl::repeat_timeout(1.5, &Dashboard::tick, p);
}

void Dashboard::onStatus(const AppStatus& s) {
    dispatcher_.post([this, s] {
        const bool mini = s.engine != status_.engine || s.analyzing != status_.analyzing;
        status_ = s;
        header_->setStatus(s);
        if (settings_) settings_->setEngine(s);
        main_->copy_label(s.projectName.empty() ? "HelpCoderCpp" : ("HelpCoderCpp – " + s.projectName).c_str());
        if (mini) {
            const auto all = visibleSuggestions();
            Severity worst = Severity::Info;
            for (const auto& x : all) worst = std::max(worst, x.severity);
            mini_->setState(s.engine, s.analyzing, static_cast<int>(all.size()), worst);
        }
    });
}
void Dashboard::onSuggestions(const std::string& file, const std::vector<Suggestion>& items) {
    dispatcher_.post([this, file, items] {
        if (items.empty()) suggestions_.erase(file); else suggestions_[file] = items;
        refreshSuggestions();
    });
}
void Dashboard::onOverview(const ProjectOverview& o) { dispatcher_.post([this, o] { bottom_->setOverview(o); }); }
void Dashboard::onPatchReady(const PatchPreview& p) { dispatcher_.post([this, p] { diff_->open(p); setDarkTitleBar(*diff_, theme().dark); }); }
void Dashboard::onPatchOutcome(const PatchOutcome& o) {
    dispatcher_.post([this, o] {
        if (diff_->shown()) diff_->setOutcome(o);
        notice(o.ok ? Severity::Improvement : Severity::Error, o.message);
    });
}
void Dashboard::onExplanation(std::int64_t id, const std::string& chunk, bool) {
    dispatcher_.post([this, id, chunk] {
        if (id != explaining_) return;
        explanation_->append(chunk.c_str());
        answer_->insert_position(explanation_->length());
        answer_->show_insert_position();
    });
}
void Dashboard::onLearning(const LearningView& v) { dispatcher_.post([this, v] { learning_->setData(v); }); }
void Dashboard::onModels(const std::vector<std::string>& m, const std::string& e) { dispatcher_.post([this, m, e] { settings_->setModels(m, e); }); }
void Dashboard::onGpus(const std::vector<std::string>& n) { dispatcher_.post([this, n] { settings_->setGpus(n); }); }
void Dashboard::onDownload(const DownloadStatus& d) {
    dispatcher_.post([this, d] {
        settings_->setDownload(d);
        if (d.active) return;
        notice(d.path.empty() ? Severity::Warning : Severity::Improvement, d.message);
        if (d.path.empty()) return;
        // Come annunciato nella conferma, il modello scaricato diventa quello in uso.
        auto s = actions_->settings();
        s.models.backend = kLocalLlama;
        s.models.llamaModel = d.path;
        s.aiEnabled = true;
        actions_->updateSettings(s);
    });
}
void Dashboard::onNotice(Severity s, const std::string& t) { dispatcher_.post([this, s, t] { notice(s, t); }); }
void Dashboard::onProjectOpened(const std::string&) {
    dispatcher_.post([this] { newConversation(); suggestions_.clear(); selected_ = {}; code_->setCode(kCodeHint); refreshSuggestions(); });
}
} // namespace hc::ui
