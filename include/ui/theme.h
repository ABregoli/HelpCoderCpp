#pragma once
/// @file theme.h
/// Colori e caratteri letti da resources/themes e resources/styles.
#include <filesystem>
#include <string>

#include <FL/Enumerations.H>

#include "core/types.h"
class Fl_Image;
namespace hc::ui {
struct Theme {
    Fl_Color background{}, surface{}, raised{}, border{}, text{}, muted{}, accent{}, onAccent{};
    Fl_Color severity[5]{};
    Fl_Color added{}, removed{}, modified{}, code{};
    int textSize = 13, smallSize = 11, titleSize = 16, radius = 6;
    bool dark = true;
};
/// Tema attivo. Solo Main Thread.
const Theme& theme();
/// Carica il tema e lo applica ai colori di sistema di FLTK. In assenza dei file usa valori incorporati.
void loadTheme(const std::filesystem::path& resources, const std::string& name);
/// Cartella resources accanto all'eseguibile oppure nei sorgenti.
std::filesystem::path findResources();
/// Icona della categoria nel colore indicato, oppure nullptr se il file manca. Resta di proprietà della cache.
Fl_Image* categoryIcon(Category c, Fl_Color color, int size);
inline constexpr Fl_Font kFont = FL_HELVETICA;
inline constexpr Fl_Font kBold = FL_HELVETICA_BOLD;
inline constexpr Fl_Font kCode = FL_COURIER;
} // namespace hc::ui
