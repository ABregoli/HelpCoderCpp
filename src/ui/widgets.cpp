#include "ui/widgets.h"

#include <algorithm>
#include <ctime>

#include <FL/Fl.H>
#include <FL/fl_draw.H>
#include <FL/fl_utf8.h>

namespace hc::ui {

FlatButton::FlatButton(int x, int y, int w, int h, const char* label, std::function<void()> action, bool primary)
    : Fl_Button(x, y, w, h), action_(std::move(action)), primary_(primary) {
    copy_label(label);
    box(FL_NO_BOX);
    labelfont(kFont);
    callback([](Fl_Widget* self, void*) {
        const auto f = static_cast<FlatButton*>(self)->action_;  // copia: l'azione può eliminare il pulsante
        if (f) f();
    });
}
int FlatButton::handle(int e) {
    if (e == FL_ENTER || e == FL_LEAVE) { hover_ = e == FL_ENTER; redraw(); Fl_Button::handle(e); return 1; }
    return Fl_Button::handle(e);
}
void FlatButton::draw() {
    const auto& t = theme();
    Fl_Color bg = primary_ ? t.accent : t.raised;
    if (selected_ && !primary_) bg = fl_color_average(t.accent, t.raised, 0.25f);
    if (!active_r()) bg = fl_color_average(bg, t.surface, 0.4f);
    else if (value()) bg = fl_color_average(bg, t.background, 0.7f);
    else if (hover_) bg = fl_color_average(bg, t.text, 0.88f);
    fl_color(bg);
    fl_rounded_rectf(x(), y(), w(), h(), t.radius);
    if (Fl::focus() == this || (selected_ && !primary_)) {
        fl_color(t.accent);
        fl_rounded_rect(x(), y(), w() - 1, h() - 1, t.radius);
    }
    clippedText(label() ? label() : "", x() + 6, y(), w() - 12, h(), kFont, t.textSize,
                !active_r() ? t.muted : primary_ ? t.onAccent : t.text, FL_ALIGN_CENTER);
}

TextTable::TextTable(int x, int y, int w, int h, std::vector<Column> columns) : Fl_Table_Row(x, y, w, h), columns_(std::move(columns)) {
    box(FL_FLAT_BOX);
    type(SELECT_SINGLE);
    col_header(1);
    col_header_height(24);
    row_height_all(24);
    col_resize(1);
    cols(static_cast<int>(columns_.size()));
    layoutColumns();
    when(FL_WHEN_RELEASE);
    callback(&TextTable::clicked, this);
    end();
}
void TextTable::clicked(Fl_Widget*, void* p) {
    auto* self = static_cast<TextTable*>(p);
    if (self->callback_context() == CONTEXT_CELL && self->activate_ && self->callback_row() < static_cast<int>(self->rows_.size()))
        self->activate_(self->callback_row());
}
void TextTable::layoutColumns() {
    int fixed = 0, flexible = 0;
    for (const auto& c : columns_) { fixed += c.width; flexible += c.width == 0; }
    const int rest = flexible ? std::max(120, (w() - 20 - fixed) / flexible) : 0;
    for (int i = 0; i < static_cast<int>(columns_.size()); ++i) {
        const int cw = columns_[static_cast<std::size_t>(i)].width;
        col_width(i, cw ? cw : rest);
    }
}
void TextTable::resize(int x, int y, int w, int h) { Fl_Table_Row::resize(x, y, w, h); layoutColumns(); }
void TextTable::setRows(std::vector<std::vector<std::string>> rows, std::vector<Fl_Color> colors) {
    rows_ = std::move(rows);
    colors_ = std::move(colors);
    this->rows(static_cast<int>(rows_.size()));
    row_height_all(24);
    redraw();
}
int TextTable::selectedRow() {
    for (int i = 0; i < rows(); ++i) if (row_selected(i)) return i;
    return -1;
}
void TextTable::draw_cell(TableContext ctx, int r, int c, int x, int y, int w, int h) {
    const auto& t = theme();
    if (ctx == CONTEXT_STARTPAGE) { color(t.surface); return; }
    if (ctx != CONTEXT_COL_HEADER && ctx != CONTEXT_CELL) return;
    fl_push_clip(x, y, w, h);
    const bool header = ctx == CONTEXT_COL_HEADER;
    fl_color(header ? t.raised : row_selected(r) ? fl_color_average(t.accent, t.surface, 0.25f) : r % 2 ? fl_color_average(t.raised, t.surface, 0.35f) : t.surface);
    fl_rectf(x, y, w, h);
    const auto col = static_cast<std::size_t>(c);
    if (header) clippedText(columns_[col].title, x + 8, y, w - 12, h, kBold, t.smallSize, t.muted);
    else if (static_cast<std::size_t>(r) < rows_.size() && col < rows_[static_cast<std::size_t>(r)].size()) {
        const auto row = static_cast<std::size_t>(r);
        clippedText(rows_[row][col], x + 8, y, w - 12, h, kFont, t.textSize, c == 0 && row < colors_.size() ? colors_[row] : t.text);
    }
    fl_pop_clip();
}

CodeView::CodeView(int x, int y, int w, int h) : Fl_Text_Display(x, y, w, h) {
    box(FL_FLAT_BOX);
    buffer(&text_);
    linenumber_width(52);
    scrollbar_size(12);
    applyTheme();
}
CodeView::~CodeView() { buffer(nullptr); }
void CodeView::applyTheme() {
    const auto& t = theme();
    color(t.code);
    textcolor(t.text);
    textfont(kCode);
    textsize(t.textSize);
    linenumber_fgcolor(t.muted);
    linenumber_bgcolor(t.surface);
    linenumber_font(kCode);
    linenumber_size(t.smallSize);
    styles_ = {{t.text, kCode, t.textSize, 0, 0}, {t.text, kCode, t.textSize, ATTR_BGCOLOR_EXT, t.modified}};
    highlight_data(&style_, styles_.data(), static_cast<int>(styles_.size()), 'A', nullptr, nullptr);
    redraw();
}
void CodeView::setCode(const std::string& code, int first, int last) {
    std::string style(code.size(), 'A');
    int line = 1;
    for (std::size_t i = 0; i < code.size(); ++i) {
        if (line >= first && line <= last) style[i] = 'B';
        if (code[i] == '\n') ++line;
    }
    style_.text(style.c_str());
    text_.text(code.c_str());
    scroll(std::max(1, first - 5), 0);
    redraw();
}

void Panel::draw() {
    if (damage() & ~FL_DAMAGE_CHILD) {
        fl_push_clip(x(), y(), w(), h());
        fl_color(theme().*color_);
        fl_rectf(x(), y(), w(), h());
        if (painter_) painter_();
        fl_pop_clip();
        draw_children();
    } else {
        for (int i = 0; i < children(); ++i) update_child(*child(i));
    }
}

int wrappedText(const std::string& text, int x, int y, int w, Fl_Font font, int size, Fl_Color color, bool draw) {
    if (text.empty()) return 0;
    fl_font(font, size);
    fl_color(color);
    const int lh = fl_height();
    int cy = y;
    std::size_t pos = 0;
    const auto emit = [&](const std::string& s) {
        if (draw) fl_draw(s.c_str(), static_cast<int>(s.size()), x, cy + lh - fl_descent());
        cy += lh;
    };
    while (pos <= text.size()) {
        const auto nl = std::min(text.find('\n', pos), text.size());
        std::string line;
        std::size_t i = pos;
        while (i < nl) {
            auto sp = std::min(text.find(' ', i), nl);
            if (sp == i) sp = i + 1; else if (sp < nl) ++sp;
            auto word = text.substr(i, sp - i);
            if (!line.empty() && fl_width(line.c_str(), static_cast<int>(line.size())) + fl_width(word.c_str(), static_cast<int>(word.size())) > w) { emit(line); line.clear(); }
            while (fl_width(word.c_str(), static_cast<int>(word.size())) > w) {  // parola più lunga della riga
                std::size_t n = 0;
                while (n < word.size()) {
                    const auto step = static_cast<std::size_t>(std::max(1, fl_utf8len1(word[n])));
                    if (n && fl_width(word.c_str(), static_cast<int>(n + step)) > w) break;
                    n += step;
                }
                if (n >= word.size()) break;
                emit(word.substr(0, n));
                word.erase(0, n);
            }
            line += word;
            i = sp;
        }
        emit(line);
        if (nl == text.size()) break;
        pos = nl + 1;
    }
    return cy - y;
}

void clippedText(const std::string& text, int x, int y, int w, int h, Fl_Font font, int size, Fl_Color color, Fl_Align align) {
    if (w <= 0) return;
    fl_font(font, size);
    std::string s = text;
    std::replace(s.begin(), s.end(), '\n', ' ');
    std::replace(s.begin(), s.end(), '\t', ' ');
    if (fl_width(s.c_str()) > w) {
        const double dots = fl_width("…");
        while (!s.empty() && fl_width(s.c_str()) + dots > w) {
            do { const bool cont = (static_cast<unsigned char>(s.back()) & 0xC0) == 0x80; s.pop_back(); if (!cont) break; } while (!s.empty());
        }
        s += "…";
    }
    double tx = x;
    if (align == FL_ALIGN_CENTER) tx = x + (w - fl_width(s.c_str())) / 2;
    else if (align == FL_ALIGN_RIGHT) tx = x + w - fl_width(s.c_str());
    fl_color(color);
    fl_draw(s.c_str(), static_cast<int>(tx), y + (h + fl_height()) / 2 - fl_descent());
}

std::string formatTime(std::int64_t s, bool withDate) {
    const auto t = static_cast<std::time_t>(s);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char buf[32];
    return {buf, std::strftime(buf, sizeof buf, withDate ? "%d/%m %H:%M:%S" : "%H:%M:%S", &tm)};
}
std::string fileName(const std::string& p) {
    const auto s = p.rfind('/');
    return s == std::string::npos ? p : p.substr(s + 1);
}
} // namespace hc::ui
