#pragma once
/// @file platform.h
/// Funzioni del sistema a finestre assenti in FLTK.
#include <functional>
#include <memory>
#include <string>
class Fl_Window;
namespace hc::ui {
/// Tiene la finestra sopra le altre. Va chiamata quando la finestra è visibile.
void setAlwaysOnTop(Fl_Window& w, bool on);
/// Barra del titolo scura su Windows 11 (nessun effetto altrove).
void setDarkTitleBar(Fl_Window& w, bool dark);

/// Icona nell'area di notifica. available() è false dove non è supportata.
class Tray {
public:
    struct Callbacks { std::function<void()> open, analyze, quit; };
    static std::unique_ptr<Tray> create(Fl_Window& owner, Callbacks cb);
    virtual ~Tray() = default;
    virtual void setTooltip(const std::string& text) = 0;
    [[nodiscard]] virtual bool available() const = 0;
};
} // namespace hc::ui
