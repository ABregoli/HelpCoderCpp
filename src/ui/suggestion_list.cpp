#include "ui/suggestion_list.h"

#include <algorithm>

#include <FL/Fl.H>
#include <FL/fl_draw.H>

#include "ui/widgets.h"

namespace hc::ui {
namespace {
constexpr int kPad = 12, kCollapsed = 74, kGap = 8, kButtonH = 28;
}

SuggestionCard::SuggestionCard(int x, int y, int w, const Suggestion& s, const SuggestionActions& actions, bool expanded)
    : Fl_Group(x, y, w, kCollapsed), s_(s), actions_(actions), expanded_(expanded) {
    if (expanded_) {
        const auto add = [&](const char* text, const std::function<void(const Suggestion&)>& f, bool primary, bool enabled) {
            // La copia serve perché l'azione può ricostruire l'elenco e rimuovere questa scheda.
            auto* b = new FlatButton(0, 0, 10, kButtonH, text, [f, copy = s_] { if (f) f(copy); }, primary);
            if (!enabled) { b->deactivate(); b->tooltip("Questo suggerimento non contiene una modifica applicabile"); }
            buttons_.push_back(b);
        };
        add(s_.status == SuggestionStatus::Accepted ? "Accettato" : "Accetta", actions_.accept, false, true);
        add("Rifiuta", actions_.reject, false, true);
        add("Visualizza codice", actions_.viewCode, false, true);
        add("Applica modifica", actions_.applyPatch, true, s_.hasPatch());
        add("Ignora per ora", actions_.snooze, false, true);
        add("Approfondisci", actions_.explain, false, true);
    }
    end();
    resizable(nullptr);
}
int SuggestionCard::details(int x, int y, int w, bool draw) const {
    const auto& t = theme();
    int cy = y;
    const auto section = [&](const char* title, const std::string& body, bool code) {
        if (body.empty()) return;
        cy += wrappedText(title, x, cy, w, kBold, t.smallSize, t.muted, draw) + 2;
        if (code) {
            const int h = wrappedText(body, x + 8, cy + 6, w - 16, kCode, t.smallSize, t.text, false);
            if (draw) {
                fl_color(t.code);
                fl_rounded_rectf(x, cy, w, h + 12, t.radius);
                wrappedText(body, x + 8, cy + 6, w - 16, kCode, t.smallSize, t.text, true);
            }
            cy += h + 12;
        } else cy += wrappedText(body, x, cy, w, kFont, t.textSize, t.text, draw);
        cy += 8;
    };
    const auto shorten = [](const std::string& s) {
        const auto limit = std::size_t{1200};
        return s.size() > limit ? s.substr(0, s.rfind('\n', limit) == std::string::npos ? limit : s.rfind('\n', limit)) + "\n…" : s;
    };
    section("Problema", s_.description, false);
    section("Motivo tecnico", s_.reason, false);
    section("Codice interessato", shorten(s_.affectedCode), true);
    section("Soluzione proposta", s_.solution, false);
    section("Codice alternativo", shorten(s_.alternativeCode), true);
    section("Possibili effetti collaterali", s_.sideEffects, false);
    return cy - y;
}
int SuggestionCard::measure(int w) {
    if (!expanded_) return kCollapsed;
    const int inner = w - 2 * kPad;
    const int columns = inner >= 400 ? 3 : 2;
    const int rows = (6 + columns - 1) / columns;
    return kCollapsed + details(0, 0, inner, false) + rows * (kButtonH + 6) + 6;
}
void SuggestionCard::placeButtons() {
    if (buttons_.empty()) return;
    const int inner = w() - 2 * kPad, columns = inner >= 400 ? 3 : 2;
    const int rows = (static_cast<int>(buttons_.size()) + columns - 1) / columns;
    const int bw = (inner - (columns - 1) * 6) / columns;
    const int top = y() + h() - 6 - rows * (kButtonH + 6);
    for (int i = 0; i < static_cast<int>(buttons_.size()); ++i)
        buttons_[static_cast<std::size_t>(i)]->resize(x() + kPad + (i % columns) * (bw + 6), top + (i / columns) * (kButtonH + 6), bw, kButtonH);
}
void SuggestionCard::resize(int nx, int ny, int nw, int nh) { Fl_Widget::resize(nx, ny, nw, nh); placeButtons(); }
int SuggestionCard::handle(int e) {
    if (Fl_Group::handle(e)) return 1;
    if (e == FL_PUSH && Fl::event_button() == FL_LEFT_MOUSE) return 1;
    if (e == FL_RELEASE && Fl::event_inside(this)) { if (actions_.select) actions_.select(s_); return 1; }
    return 0;
}
void SuggestionCard::draw() {
    const auto& t = theme();
    const auto sev = t.severity[static_cast<int>(s_.severity)];
    fl_push_clip(x(), y(), w(), h());
    fl_color(t.background);
    fl_rectf(x(), y(), w(), h());
    fl_color(t.surface);
    fl_rounded_rectf(x(), y(), w(), h(), t.radius + 2);
    fl_color(expanded_ ? t.accent : t.border);
    fl_rounded_rect(x(), y(), w() - 1, h() - 1, t.radius + 2);
    const int ix = x() + kPad;
    if (auto* icon = categoryIcon(s_.category, sev, 22)) icon->draw(ix, y() + 12);
    const int tx = ix + 34, tw = x() + w() - kPad - tx;
    clippedText(s_.title, tx, y() + 8, tw - 64, 20, kBold, t.textSize, t.text);
    clippedText(formatTime(s_.detectedAt), tx, y() + 8, tw, 20, kFont, t.smallSize, t.muted, FL_ALIGN_RIGHT);
    clippedText(s_.description, tx, y() + 28, tw, 18, kFont, t.textSize, t.muted);
    fl_font(kBold, t.smallSize);
    const std::string badge(hc::label(s_.severity));
    const int bw = static_cast<int>(fl_width(badge.c_str()));
    clippedText(badge, tx, y() + 48, bw + 4, 18, kBold, t.smallSize, sev);
    std::string where = std::string(hc::label(s_.category)) + "  ·  " + fileName(s_.filePath) + ":" + std::to_string(s_.line);
    if (s_.origin == Origin::Ai) where += "  ·  AI";
    if (s_.status == SuggestionStatus::Accepted) where += "  ·  accettato";
    clippedText(where, tx + bw + 12, y() + 48, tw - bw - 12, 18, kFont, t.smallSize, t.muted);
    if (expanded_) details(ix, y() + kCollapsed, w() - 2 * kPad, true);
    draw_children();
    fl_pop_clip();
}

SuggestionList::SuggestionList(int x, int y, int w, int h, SuggestionActions actions) : Fl_Scroll(x, y, w, h), actions_(std::move(actions)) {
    type(Fl_Scroll::VERTICAL_ALWAYS);
    box(FL_FLAT_BOX);
    scrollbar_size(12);
    resizable(nullptr);
    auto external = actions_.select;
    actions_.select = [this, external](const Suggestion& s) {
        const auto copy = s;
        toggle(copy.id);
        if (external) external(copy);
    };
    end();
}
void SuggestionList::setSuggestions(std::vector<Suggestion> items) {
    std::stable_sort(items.begin(), items.end(), [](const auto& a, const auto& b) {
        return a.severity != b.severity ? a.severity > b.severity : a.detectedAt > b.detectedAt;
    });
    items_ = std::move(items);
    rebuild();
}
void SuggestionList::toggle(std::int64_t id) { expanded_ = expanded_ == id ? 0 : id; rebuild(); }
void SuggestionList::rebuild() {
    const int pos = yposition();
    // Le schede vengono eliminate dopo l'evento in corso, che può provenire da una di loro.
    for (int i = children() - 1; i >= 0; --i)
        if (auto* c = dynamic_cast<SuggestionCard*>(child(i))) { remove(c); c->hide(); Fl::delete_widget(c); }
    begin();
    for (std::size_t i = 0; i < std::min(items_.size(), kMaxCards); ++i)
        new SuggestionCard(x(), y(), std::max(40, w() - 20), items_[i], actions_, items_[i].id == expanded_);
    end();
    layout();
    int total = 0;
    for (int i = 0; i < children(); ++i) if (dynamic_cast<SuggestionCard*>(child(i))) total += child(i)->h() + kGap;
    scroll_to(0, std::clamp(pos, 0, std::max(0, total - h())));
    redraw();
}
void SuggestionList::layout() {
    int cy = y() - yposition();
    const int cw = std::max(40, w() - 20);
    for (int i = 0; i < children(); ++i)
        if (auto* c = dynamic_cast<SuggestionCard*>(child(i))) {
            const int ch = c->measure(cw);
            c->resize(x() + 2, cy, cw, ch);
            cy += ch + kGap;
        }
}
void SuggestionList::resize(int nx, int ny, int nw, int nh) { Fl_Scroll::resize(nx, ny, nw, nh); layout(); redraw(); }
void SuggestionList::draw() {
    color(theme().background);
    Fl_Scroll::draw();
    if (items_.empty() && (damage() & ~FL_DAMAGE_CHILD))
        wrappedText("Nessun suggerimento aperto. I nuovi compaiono qui mentre scrivi.", x() + 12, y() + 16, w() - 40, kFont, theme().textSize, theme().muted, true);
}
} // namespace hc::ui
