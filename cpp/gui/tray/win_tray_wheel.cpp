// cpp/gui/tray/win_tray_wheel.cpp
#include "tray/win_tray_wheel.h"

#include <QCursor>
#include <QLoggingCategory>
#include <QMetaObject>

#include <mutex>

#ifdef _WIN32
#include <windows.h>
#endif

namespace aw {

Q_DECLARE_LOGGING_CATEGORY(lcTray)

namespace {

#ifdef _WIN32
// Hook nema korisnički podatak, pa je primalac globalan (jedna tray ikona po programu).
std::mutex g_mutex;
WinTrayWheel* g_target = nullptr;

LRESULT CALLBACK mouseHook(int code, WPARAM message, LPARAM data) {
    if (code == HC_ACTION && message == WM_MOUSEWHEEL) {
        const auto* info = reinterpret_cast<const MSLLHOOKSTRUCT*>(data);
        const int delta = static_cast<short>(HIWORD(info->mouseData));
        std::lock_guard lock(g_mutex);
        if (g_target != nullptr && delta != 0) {
            WinTrayWheel* target = g_target;
            // Samo prosledi u glavnu nit; hook mora da se vrati odmah.
            QMetaObject::invokeMethod(target, [target, delta] { target->wheel(delta, true); }, Qt::QueuedConnection);
        }
    }
    return CallNextHookEx(nullptr, code, message, data);
}
#endif

}  // namespace

WinTrayWheel::WinTrayWheel(QSystemTrayIcon* icon, QObject* parent) : QObject(parent), icon_(icon) {
#ifdef _WIN32
    {
        std::lock_guard lock(g_mutex);
        g_target = this;
    }
    thread_ = std::thread([this] { run(); });
#endif
}

WinTrayWheel::~WinTrayWheel() {
#ifdef _WIN32
    {
        std::lock_guard lock(g_mutex);
        if (g_target == this) g_target = nullptr;
    }
    if (thread_.joinable()) {
        // Thread objavi svoj id čim napravi red poruka (odmah po pokretanju); tada prima WM_QUIT.
        while (threadId_.load() == 0) std::this_thread::yield();
        PostThreadMessageW(threadId_.load(), WM_QUIT, 0, 0);
        thread_.join();
    }
#endif
}

void WinTrayWheel::run() {
#ifdef _WIN32
    MSG msg;
    // Red poruka ovog threada mora da postoji pre objave id-a (inače PostThreadMessage ne uspeva).
    PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
    HHOOK hook = SetWindowsHookExW(WH_MOUSE_LL, mouseHook, GetModuleHandleW(nullptr), 0);
    if (hook == nullptr) {
        qCWarning(lcTray, "tray: mouse wheel over the icon is not available (SetWindowsHookEx error %lu)",
                  GetLastError());
    }
    hooked_.store(hook != nullptr);
    threadId_.store(GetCurrentThreadId());
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (hook != nullptr) UnhookWindowsHookEx(hook);
#endif
}

void WinTrayWheel::wheel(int delta, bool checkPosition) {
    if (checkPosition) {
        // Kursor se ne pomera dok se točkić okreće, pa je QCursor::pos() isto mesto (u Qt koordinatama,
        // kao i geometry()).
        if (icon_.isNull() || !icon_->isVisible()) return;
        const QRect rect = icon_->geometry();
        if (rect.isEmpty() || !rect.contains(QCursor::pos())) {
            remainder_ = 0;
            return;
        }
    }
    remainder_ += delta;
    const int steps = remainder_ / kWinWheelNotch;   // ka nuli: touchpad sabira do punog zuba
    remainder_ -= steps * kWinWheelNotch;
    if (steps != 0) emit scrolled(steps);
}

}  // namespace aw
