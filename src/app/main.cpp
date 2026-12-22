#include <exception>
#include <string>

#include <FL/fl_ask.H>

#include "app/app_controller.h"
#include "ui/dashboard.h"
#include "utils/file_util.h"
#include "utils/logging.h"

namespace {
std::filesystem::path besideProgram(const char* name) {
    const auto p = hc::util::executableDir() / name;
    return std::filesystem::exists(p) ? p : hc::util::executableDir().parent_path() / "share" / "helpcoder" / name;
}
int run(const std::string& project) {
    const auto data = hc::util::userDataDir();
    std::filesystem::create_directories(data);
    hc::log::init(data / "logs" / "helpcoder.log", "info");
    hc::log::get()->info("avvio");
    int code = 0;
    try {
        hc::ui::Dashboard dashboard(besideProgram("resources"));
        hc::app::AppController controller({data, besideProgram("config")}, dashboard);
        hc::log::setLevel(controller.settings().logLevel);
        dashboard.attach(controller);
        dashboard.show();
        controller.start(project);
        dashboard.run();
    } catch (const std::exception& e) {
        hc::log::get()->critical("{}", e.what());
        fl_alert("HelpCoderCpp non può proseguire:\n%s", e.what());
        code = 1;
    }
    hc::log::get()->info("chiusura");
    hc::log::shutdown();
    return code;
}
} // namespace

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    // Una sola istanza: il database e la porta degli editor non si condividono.
    const HANDLE single = CreateMutexW(nullptr, TRUE, L"Local\\HelpCoderCpp");
    if (GetLastError() == ERROR_ALREADY_EXISTS) { fl_alert("%s", "HelpCoderCpp è già aperto. Controlla l'area di notifica."); return 0; }
    std::string project;
    int n = 0;
    if (LPWSTR* args = CommandLineToArgvW(GetCommandLineW(), &n)) {
        if (n > 1) project = hc::util::fromPath(std::filesystem::path(args[1]));
        LocalFree(args);
    }
    const int code = run(project);
    if (single) CloseHandle(single);
    return code;
}
#else
int main(int argc, char** argv) { return run(argc > 1 ? argv[1] : ""); }
#endif
