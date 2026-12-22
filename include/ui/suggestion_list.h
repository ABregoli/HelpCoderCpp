#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include <FL/Fl_Scroll.H>

#include "core/types.h"
namespace hc::ui {
class FlatButton;

/// Azioni disponibili su un suggerimento.
struct SuggestionActions {
    std::function<void(const Suggestion&)> select, accept, reject, viewCode, applyPatch, snooze, explain;
};

/// Scheda di un suggerimento: compatta oppure espansa con spiegazione e pulsanti.
class SuggestionCard : public Fl_Group {
public:
    SuggestionCard(int x, int y, int w, const Suggestion& s, const SuggestionActions& actions, bool expanded);
    [[nodiscard]] const Suggestion& suggestion() const { return s_; }
    int handle(int event) override;
    void resize(int x, int y, int w, int h) override;
    /// Altezza necessaria alla larghezza indicata.
    int measure(int w);
protected:
    void draw() override;
private:
    int details(int x, int y, int w, bool draw) const;
    void placeButtons();
    Suggestion s_;
    const SuggestionActions& actions_;
    bool expanded_;
    std::vector<FlatButton*> buttons_;
};

/// Elenco scorrevole ordinato per gravità e poi per ora di rilevamento.
class SuggestionList : public Fl_Scroll {
public:
    SuggestionList(int x, int y, int w, int h, SuggestionActions actions);
    void setSuggestions(std::vector<Suggestion> items);
    void toggle(std::int64_t id);
    void resize(int x, int y, int w, int h) override;
    [[nodiscard]] std::int64_t expanded() const { return expanded_; }
protected:
    void draw() override;
private:
    void rebuild();
    void layout();
    static constexpr std::size_t kMaxCards = 250;
    SuggestionActions actions_;
    std::vector<Suggestion> items_;
    std::int64_t expanded_ = 0;
};
} // namespace hc::ui
