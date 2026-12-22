#include "ui/platform.h"

#include <FL/Fl.H>
#include <FL/Fl_Window.H>
#include <FL/platform.H>

#ifdef _WIN32
#include <dwmapi.h>
#include <shellapi.h>
#else
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#endif

namespace hc::ui {
#ifdef _WIN32
void setAlwaysOnTop(Fl_Window& w, bool on) {
    if (w.shown()) SetWindowPos(fl_xid(&w), on ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}
void setDarkTitleBar(Fl_Window& w, bool dark) {
    if (!w.shown()) return;
    const BOOL v = dark;
    DwmSetWindowAttribute(fl_xid(&w), 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &v, sizeof v);
}
namespace {
std::wstring widen(const std::string& s) {
    std::wstring w(static_cast<std::size_t>(MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), static_cast<int>(w.size()));
    return w;
}
/// L'icona usa una finestra nascosta propria, così resta valida quando la dashboard viene nascosta.
class WindowsTray final : public Tray {
public:
    explicit WindowsTray(Callbacks cb) : cb_(std::move(cb)) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = &WindowsTray::proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"HelpCoderCppTray";
        RegisterClassW(&wc);
        hwnd_ = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, nullptr, nullptr, wc.hInstance, nullptr);
        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        taskbarCreated_ = RegisterWindowMessageW(L"TaskbarCreated");
        icon_.cbSize = sizeof icon_;
        icon_.hWnd = hwnd_;
        icon_.uID = 1;
        icon_.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
        icon_.uCallbackMessage = kMessage;
        icon_.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(1));
        if (!icon_.hIcon) icon_.hIcon = LoadIconW(nullptr, reinterpret_cast<LPCWSTR>(IDI_APPLICATION));
        setTip(L"HelpCoderCpp");
        ok_ = Shell_NotifyIconW(NIM_ADD, &icon_) != FALSE;
    }
    ~WindowsTray() override {
        if (ok_) Shell_NotifyIconW(NIM_DELETE, &icon_);
        DestroyWindow(hwnd_);
    }
    void setTooltip(const std::string& text) override {
        setTip(widen(text));
        if (ok_) Shell_NotifyIconW(NIM_MODIFY, &icon_);
    }
    [[nodiscard]] bool available() const override { return ok_; }
private:
    static constexpr UINT kMessage = WM_APP + 41;
    void setTip(const std::wstring& t) { lstrcpynW(icon_.szTip, t.c_str(), ARRAYSIZE(icon_.szTip)); }
    void menu() {
        HMENU m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING, 1, L"Apri dashboard");
        AppendMenuW(m, MF_STRING, 2, L"Analizza ora");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, 3, L"Esci");
        POINT p;
        GetCursorPos(&p);
        SetForegroundWindow(hwnd_);
        const auto id = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, hwnd_, nullptr);
        DestroyMenu(m);
        if (id == 1) cb_.open();
        else if (id == 2) cb_.analyze();
        else if (id == 3) cb_.quit();
    }
    static LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        auto* self = reinterpret_cast<WindowsTray*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (self && msg == kMessage) {
            if (LOWORD(lp) == WM_LBUTTONUP) self->cb_.open();
            else if (LOWORD(lp) == WM_RBUTTONUP) self->menu();
            return 0;
        }
        if (self && msg == self->taskbarCreated_) self->ok_ = Shell_NotifyIconW(NIM_ADD, &self->icon_) != FALSE;
        return DefWindowProcW(h, msg, wp, lp);
    }
    Callbacks cb_;
    HWND hwnd_ = nullptr;
    UINT taskbarCreated_ = 0;
    NOTIFYICONDATAW icon_{};
    bool ok_ = false;
};
} // namespace
std::unique_ptr<Tray> Tray::create(Fl_Window&, Callbacks cb) { return std::make_unique<WindowsTray>(std::move(cb)); }
#else
void setAlwaysOnTop(Fl_Window& w, bool on) {
    if (!w.shown()) return;
    XEvent e{};
    e.xclient.type = ClientMessage;
    e.xclient.window = fl_xid(&w);
    e.xclient.message_type = XInternAtom(fl_display, "_NET_WM_STATE", False);
    e.xclient.format = 32;
    e.xclient.data.l[0] = on ? 1 : 0;
    e.xclient.data.l[1] = static_cast<long>(XInternAtom(fl_display, "_NET_WM_STATE_ABOVE", False));
    XSendEvent(fl_display, DefaultRootWindow(fl_display), False, SubstructureRedirectMask | SubstructureNotifyMask, &e);
}
void setDarkTitleBar(Fl_Window&, bool) {}
namespace {
class NoTray final : public Tray {
public:
    void setTooltip(const std::string&) override {}
    [[nodiscard]] bool available() const override { return false; }
};
} // namespace
std::unique_ptr<Tray> Tray::create(Fl_Window&, Callbacks) { return std::make_unique<NoTray>(); }
#endif
} // namespace hc::ui
