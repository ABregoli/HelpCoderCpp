#pragma once
#include <memory>
#include <set>
#include <FL/Fl_Double_Window.H>
#include <FL/Fl_Scrollbar.H>
#include "core/app_interfaces.h"
#include "patch/diff.h"
#include "ui/widgets.h"
namespace hc::ui {
/// Vista affiancata "codice originale / codice proposto" con selezione dei blocchi.
class DiffCanvas : public Fl_Group {
public:
    DiffCanvas(int x, int y, int w, int h);
    void setDiff(patch::Diff d);
    [[nodiscard]] std::vector<std::size_t> selection() const { return {selected_.begin(), selected_.end()}; }
    [[nodiscard]] int hunkCount() const { return diff_.hunkCount; }
    int handle(int event) override;
    void resize(int x, int y, int w, int h) override;
protected:
    void draw() override;
private:
    static constexpr int kRow = 18, kHead = 26, kBar = 14;
    void updateBars();
    patch::Diff diff_;
    std::vector<patch::SideRow> rows_;
    std::vector<int> visible_;  ///< indici in rows_, -1 = righe uguali omesse
    std::set<std::size_t> selected_;
    Fl_Scrollbar *vbar_, *hbar_;
    int longest_ = 0;
};

class DiffWindow : public Fl_Double_Window {
public:
    explicit DiffWindow(IAppActions& actions);
    void open(const PatchPreview& p);
    void setOutcome(const PatchOutcome& o);
private:
    void updateButtons();
    IAppActions& actions_;
    PatchPreview preview_;
    DiffCanvas* canvas_;
    Panel* top_;
    std::string message_;
    bool failed_ = false, decided_ = false;
    int approved_ = 0;
    FlatButton *accept_, *selection_, *reject_, *apply_, *cancel_;
};
} // namespace hc::ui
