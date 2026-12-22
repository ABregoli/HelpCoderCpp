#pragma once
#include <array>
#include "core/app_interfaces.h"
#include "ui/widgets.h"
namespace hc::ui {
/// Pannello inferiore: errori, avvisi, miglioramenti, statistiche, storico e modifiche applicate.
class BottomPanel : public Panel {
public:
    struct Actions {
        std::function<void(const Suggestion&)> open;
        std::function<void(std::int64_t)> rollback;
    };
    BottomPanel(int x, int y, int w, int h, Actions actions);
    void setSuggestions(const std::vector<Suggestion>& all);
    void setOverview(const ProjectOverview& o);
    void resize(int x, int y, int w, int h) override;
    void showTab(int index);
private:
    enum Tab { Errors, Warnings, Improvements, Stats, History, Applied, kTabs };
    void layout();
    void paintStats();
    Actions actions_;
    ProjectOverview overview_;
    std::array<std::vector<Suggestion>, 3> lists_;
    std::array<FlatButton*, kTabs> tabs_{};
    std::array<Fl_Widget*, kTabs> pages_{};
    FlatButton* rollback_ = nullptr;
    int current_ = 0;
};
} // namespace hc::ui
