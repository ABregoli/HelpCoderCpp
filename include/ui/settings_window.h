#pragma once
#include <functional>
#include <memory>
#include <FL/Fl_Double_Window.H>
#include "core/app_interfaces.h"
class Fl_Input;
namespace hc::ui {
/// Finestra delle impostazioni. onSaved riceve i valori confermati, dopo il salvataggio.
class SettingsWindow : public Fl_Double_Window {
public:
    SettingsWindow(IAppActions& actions, std::function<void(const Settings&)> onSaved);
    ~SettingsWindow() override;
    void open();
    void setModels(const std::vector<std::string>& models, const std::string& error);
    void setEngine(const AppStatus& s);
    void setDownload(const DownloadStatus& d);
private:
    struct Fields;
    void load(const Settings& s);
    [[nodiscard]] Settings collect() const;
    void showBackend();     ///< mostra solo i campi del backend scelto
    void startServer();
    void stopServer();
    void chooseFile(Fl_Input* target, const char* title, const char* filter);
    void downloadClicked();
    IAppActions& actions_;
    std::function<void(const Settings&)> onSaved_;
    std::unique_ptr<Fields> f_;
};
} // namespace hc::ui
