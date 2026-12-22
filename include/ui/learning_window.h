#pragma once
#include <FL/Fl_Double_Window.H>
#include "core/app_interfaces.h"
#include "ui/widgets.h"
namespace hc::ui {
/// Consultazione, esportazione ed eliminazione dei dati di apprendimento.
class LearningWindow : public Fl_Double_Window {
public:
    explicit LearningWindow(IAppActions& actions);
    void open();
    void setData(const LearningView& v);
private:
    IAppActions& actions_;
    LearningView view_;
    TextTable *preferences_, *feedback_;
    FlatButton* exclude_;
};
} // namespace hc::ui
