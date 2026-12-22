#include "ui/diff_window.h"

#include <algorithm>

#include <FL/Fl.H>
#include <FL/Fl_Box.H>
#include <FL/fl_draw.H>
#include <FL/fl_utf8.h>

#include "utils/string_util.h"

namespace hc::ui {

DiffCanvas::DiffCanvas(int x, int y, int w, int h) : Fl_Group(x, y, w, h) {
    vbar_ = new Fl_Scrollbar(x, y, kBar, h);
    hbar_ = new Fl_Scrollbar(x, y, w, kBar);
    hbar_->type(FL_HORIZONTAL);
    for (auto* b : {vbar_, hbar_}) b->callback([](Fl_Widget* s, void*) { s->parent()->redraw(); });
    end();
    resizable(nullptr);
    updateBars();
}
void DiffCanvas::setDiff(patch::Diff d) {
    diff_ = std::move(d);
    rows_ = diff_.sideBySide();
    selected_.clear();
    for (int i = 0; i < diff_.hunkCount; ++i) selected_.insert(static_cast<std::size_t>(i));
    // Si mostrano sei righe di contesto attorno a ogni modifica.
    constexpr int kContext = 6;
    const int n = static_cast<int>(rows_.size());
    std::vector<bool> keep(rows_.size(), false);
    longest_ = 0;
    for (int i = 0; i < n; ++i) {
        const auto& r = rows_[static_cast<std::size_t>(i)];
        const bool changed = r.left != r.right;
        if (changed) for (int k = std::max(0, i - kContext); k < std::min(n, i + kContext + 1); ++k) keep[static_cast<std::size_t>(k)] = true;
        for (const int s : {r.left, r.right}) if (s >= 0) longest_ = std::max(longest_, static_cast<int>(diff_.lines[static_cast<std::size_t>(s)].text.size()));
    }
    visible_.clear();
    for (int i = 0; i < n; ++i) {
        if (keep[static_cast<std::size_t>(i)]) visible_.push_back(i);
        else if (visible_.empty() || visible_.back() != -1) visible_.push_back(-1);
    }
    vbar_->value(0);
    hbar_->value(0);
    updateBars();
    redraw();
}
void DiffCanvas::updateBars() {
    vbar_->resize(x() + w() - kBar, y() + kHead, kBar, h() - kHead - kBar);
    hbar_->resize(x(), y() + h() - kBar, w() - kBar, kBar);
    const int page = std::max(1, (h() - kHead - kBar) / kRow), total = std::max(1, static_cast<int>(visible_.size()));
    vbar_->value(std::clamp(vbar_->value(), 0, std::max(0, total - page)), page, 0, std::max(total, page));
    vbar_->linesize(3);
    const int cols = std::max(1, (w() - kBar) / 2 / 8 - 9), width = std::max(cols, longest_ + 2);
    hbar_->value(std::clamp(hbar_->value(), 0, std::max(0, width - cols)), cols, 0, width);
    hbar_->linesize(4);
}
void DiffCanvas::resize(int nx, int ny, int nw, int nh) { Fl_Widget::resize(nx, ny, nw, nh); updateBars(); }
int DiffCanvas::handle(int e) {
    if (e == FL_MOUSEWHEEL) return Fl::event_dx() ? hbar_->handle(e) : vbar_->handle(e);
    if (Fl_Group::handle(e)) return 1;
    if (e == FL_PUSH) {
        const int r = (Fl::event_y() - y() - kHead) / kRow + vbar_->value();
        if (Fl::event_y() >= y() + kHead && r >= 0 && r < static_cast<int>(visible_.size()) && visible_[static_cast<std::size_t>(r)] >= 0) {
            const auto& row = rows_[static_cast<std::size_t>(visible_[static_cast<std::size_t>(r)])];
            const int line = row.left >= 0 ? row.left : row.right;
            if (const int hunk = diff_.lines[static_cast<std::size_t>(line)].hunk; hunk >= 0) {
                const auto id = static_cast<std::size_t>(hunk);
                if (!selected_.erase(id)) selected_.insert(id);
                redraw();
            }
        }
        return 1;
    }
    return 0;
}
void DiffCanvas::draw() {
    const auto& t = theme();
    const int half = (w() - kBar) / 2;
    fl_push_clip(x(), y(), w(), h());
    fl_color(t.code);
    fl_rectf(x(), y(), w(), h());
    fl_color(t.raised);
    fl_rectf(x(), y(), w(), kHead);
    clippedText("CODICE ORIGINALE", x() + 30, y(), half - 40, kHead, kBold, t.smallSize, t.text);
    clippedText("CODICE PROPOSTO", x() + half + 12, y(), half - 20, kHead, kBold, t.smallSize, t.text);
    fl_push_clip(x(), y() + kHead, w() - kBar, h() - kHead - kBar);
    int lastHunk = -1;
    for (int i = vbar_->value(), cy = y() + kHead; i < static_cast<int>(visible_.size()) && cy < y() + h(); ++i, cy += kRow) {
        const int vi = visible_[static_cast<std::size_t>(i)];
        if (vi < 0) {
            fl_color(t.surface);
            fl_rectf(x(), cy, w(), kRow);
            clippedText("… righe invariate", x() + 30, cy, w() - 40, kRow, kFont, t.smallSize, t.muted);
            continue;
        }
        const auto& row = rows_[static_cast<std::size_t>(vi)];
        const bool equal = row.left == row.right;
        const auto side = [&](int index, int sx, bool left) {
            const int sw = left ? half : w() - kBar - half;
            if (!equal) {
                fl_color(index < 0 ? t.surface : row.modified ? t.modified : left ? t.removed : t.added);
                fl_rectf(sx, cy, sw, kRow);
            }
            if (index < 0) return;
            const auto& l = diff_.lines[static_cast<std::size_t>(index)];
            const int gutter = left ? 26 : 4;
            clippedText(std::to_string(left ? l.oldLine : l.newLine), sx + gutter, cy, 38, kRow, kCode, t.smallSize, t.muted, FL_ALIGN_RIGHT);
            clippedText(equal ? " " : row.modified ? "~" : left ? "-" : "+", sx + gutter + 44, cy, 12, kRow, kCode, t.textSize, t.text);
            std::string text = util::replaceAll(l.text, "\t", "    ");
            while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
            std::size_t skip = 0;
            for (int k = 0; k < hbar_->value() && skip < text.size(); ++k) skip += static_cast<std::size_t>(std::max(1, fl_utf8len1(text[skip])));
            const int tx = sx + gutter + 58;
            fl_push_clip(tx, cy, sx + sw - tx, kRow);
            fl_font(kCode, t.textSize);
            fl_color(t.text);
            fl_draw(text.c_str() + std::min(skip, text.size()), tx, cy + (kRow + fl_height()) / 2 - fl_descent());
            fl_pop_clip();
        };
        side(row.left, x(), true);
        side(row.right, x() + half, false);
        const int hunk = equal ? -1 : diff_.lines[static_cast<std::size_t>(row.left >= 0 ? row.left : row.right)].hunk;
        if (hunk >= 0 && hunk != lastHunk) {  // casella di selezione sulla prima riga del blocco
            const bool on = selected_.contains(static_cast<std::size_t>(hunk));
            fl_color(on ? t.accent : t.surface);
            fl_rounded_rectf(x() + 6, cy + 2, 14, 14, 3);
            fl_color(on ? t.accent : t.muted);
            fl_rounded_rect(x() + 6, cy + 2, 13, 13, 3);
            if (on) {
                fl_color(t.onAccent);
                fl_line_style(FL_SOLID, 2);
                fl_line(x() + 9, cy + 9, x() + 12, cy + 12, x() + 17, cy + 6);
                fl_line_style(0);
            }
        }
        lastHunk = hunk;
    }
    fl_pop_clip();
    fl_color(t.border);
    fl_yxline(x() + half, y(), y() + h() - kBar);
    fl_pop_clip();
    draw_children();
}

DiffWindow::DiffWindow(IAppActions& a) : Fl_Double_Window(1100, 680, "Confronto della modifica"), actions_(a) {
    top_ = new Panel(0, 0, w(), 62);
    top_->setPainter([this] {
        const auto& t = theme();
        clippedText(preview_.title, 14, 8, w() - 28, 22, kBold, t.titleSize, t.text);
        std::string sub = message_;
        if (sub.empty()) {
            sub = preview_.path;
            if (!preview_.sideEffects.empty()) sub += "  ·  Attenzione: " + preview_.sideEffects;
        }
        clippedText(sub, 14, 34, w() - 28, 20, kFont, t.textSize, message_.empty() ? t.muted : failed_ ? t.severity[3] : t.severity[1]);
    });
    top_->end();
    canvas_ = new DiffCanvas(0, 62, w(), h() - 62 - 50);
    auto* bar = new Panel(0, h() - 50, w(), 50);
    const int y = h() - 40;
    accept_ = new FlatButton(12, y, 150, 30, "Accetta modifica", [this] {
        std::vector<std::size_t> all;
        for (int i = 0; i < canvas_->hunkCount(); ++i) all.push_back(static_cast<std::size_t>(i));
        decided_ = true;
        updateButtons();
        actions_.approvePatch(preview_.suggestionId, all);
    });
    selection_ = new FlatButton(170, y, 150, 30, "Accetta selezione", [this] {
        if (canvas_->selection().empty()) { setOutcome({false, "Seleziona almeno un blocco: clicca sulle righe colorate.", approved_}); return; }
        decided_ = true;
        updateButtons();
        actions_.approvePatch(preview_.suggestionId, canvas_->selection());
    });
    reject_ = new FlatButton(328, y, 150, 30, "Rifiuta modifica", [this] { actions_.reject(preview_.suggestionId); hide(); });
    auto* filler = new Fl_Box(486, y, 10, 30);
    apply_ = new FlatButton(w() - 412, y, 290, 30, "Applica tutte le modifiche approvate", [this] { actions_.applyApproved(); }, true);
    cancel_ = new FlatButton(w() - 112, y, 100, 30, "Annulla", [this] { hide(); });
    bar->resizable(filler);
    bar->end();
    end();
    resizable(canvas_);
    size_range(980, 420);
    set_modal();
    updateButtons();
}
void DiffWindow::open(const PatchPreview& p) {
    preview_ = p;
    message_.clear();
    failed_ = decided_ = false;
    approved_ = p.approvedCount;
    canvas_->setDiff(patch::diffLines(p.originalText, p.proposedText));
    updateButtons();
    show();
    redraw();
}
void DiffWindow::setOutcome(const PatchOutcome& o) {
    message_ = o.message;
    failed_ = !o.ok;
    approved_ = o.approvedCount;
    if (failed_) decided_ = false;
    updateButtons();
    redraw();
}
void DiffWindow::updateButtons() {
    decided_ ? accept_->deactivate() : accept_->activate();
    decided_ ? selection_->deactivate() : selection_->activate();
    decided_ ? reject_->deactivate() : reject_->activate();
    apply_->copy_label(("Applica tutte le modifiche approvate (" + std::to_string(approved_) + ")").c_str());
    approved_ ? apply_->activate() : apply_->deactivate();
    cancel_->copy_label(decided_ && approved_ == 0 ? "Chiudi" : "Annulla");
}
} // namespace hc::ui
