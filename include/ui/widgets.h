#pragma once
/// @file widgets.h
/// Controlli con lo stile dell'applicazione.
#include <functional>
#include <string>
#include <vector>

#include <FL/Fl_Button.H>
#include <FL/Fl_Group.H>
#include <FL/Fl_Table_Row.H>
#include <FL/Fl_Text_Display.H>

#include "ui/theme.h"

namespace hc::ui {

/// Pulsante piatto con angoli arrotondati; primary usa il colore di accento.
class FlatButton : public Fl_Button {
public:
    FlatButton(int x, int y, int w, int h, const char* label, std::function<void()> action = {}, bool primary = false);
    int handle(int event) override;
    void setPrimary(bool p) { primary_ = p; redraw(); }
    void setSelected(bool s) { if (selected_ != s) { selected_ = s; redraw(); } }
protected:
    void draw() override;
private:
    std::function<void()> action_;
    bool primary_, selected_ = false, hover_ = false;
};

/// Tabella di testo in sola lettura.
class TextTable : public Fl_Table_Row {
public:
    struct Column { std::string title; int width; };  ///< width 0: occupa lo spazio rimanente
    TextTable(int x, int y, int w, int h, std::vector<Column> columns);
    /// colors, se presente, dà il colore della prima colonna di ogni riga.
    void setRows(std::vector<std::vector<std::string>> rows, std::vector<Fl_Color> colors = {});
    void onActivate(std::function<void(int)> f) { activate_ = std::move(f); }  ///< clic su una riga
    void resize(int x, int y, int w, int h) override;
    [[nodiscard]] int selectedRow();
protected:
    void draw_cell(TableContext ctx, int r, int c, int x, int y, int w, int h) override;
private:
    void layoutColumns();
    static void clicked(Fl_Widget*, void*);
    std::vector<Column> columns_;
    std::vector<std::vector<std::string>> rows_;
    std::vector<Fl_Color> colors_;
    std::function<void(int)> activate_;
};

/// Visualizzatore di codice con numeri di riga e intervallo evidenziato.
class CodeView : public Fl_Text_Display {
public:
    CodeView(int x, int y, int w, int h);
    ~CodeView() override;
    void setCode(const std::string& text, int firstHighlighted = 0, int lastHighlighted = 0);
    void applyTheme();
private:
    Fl_Text_Buffer text_, style_;
    std::vector<Style_Table_Entry> styles_;
};

/// Gruppo con sfondo del tema.
class Panel : public Fl_Group {
public:
    Panel(int x, int y, int w, int h, Fl_Color Theme::*color = &Theme::surface) : Fl_Group(x, y, w, h), color_(color) {}
    void setPainter(std::function<void()> f) { painter_ = std::move(f); }
protected:
    void draw() override;
private:
    Fl_Color Theme::*color_;
    std::function<void()> painter_;
};

/// Disegna testo a capo automatico e restituisce l'altezza; con draw=false misura soltanto.
int wrappedText(const std::string& text, int x, int y, int w, Fl_Font font, int size, Fl_Color color, bool draw);
/// Testo su una riga, troncato con "…" alla larghezza indicata.
void clippedText(const std::string& text, int x, int y, int w, int h, Fl_Font font, int size, Fl_Color color, Fl_Align align = FL_ALIGN_LEFT);
std::string formatTime(std::int64_t unixSeconds, bool withDate = false);
std::string fileName(const std::string& path);
} // namespace hc::ui
