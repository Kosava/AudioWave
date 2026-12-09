// cpp/gui/tray/win_tray_wheel.h
// Točkić miša iznad tray ikone na Windowsu.
//
// Windows ikonama u traci (Shell_NotifyIcon) ne šalje točkić, pa ga QSystemTrayIcon nikad ne vidi.
// Zato poseban thread drži globalni „low-level“ hook za miš (WH_MOUSE_LL) i javlja samo okretanje
// točkića (ostali događaji odmah idu dalje). U glavnoj niti se proverava da li je kursor iznad naše
// ikone (QSystemTrayIcon::geometry), sabira se do punog zuba (120, kao Windows) i šalje broj koraka.
//
// Hook je u svom threadu sa svojom petljom poruka, pa zauzeta glavna nit nikad ne usporava miš
// u ostatku sistema. Točkić se ne „guta“: traka ga ionako ne koristi.
#pragma once

#include <QObject>
#include <QPointer>
#include <QSystemTrayIcon>

#include <atomic>
#include <thread>

namespace aw {

inline constexpr int kWinWheelNotch = 120;   // WHEEL_DELTA

class WinTrayWheel : public QObject {
    Q_OBJECT

public:
    explicit WinTrayWheel(QSystemTrayIcon* icon, QObject* parent = nullptr);
    ~WinTrayWheel() override;

    // Hook je postavljen (na Windowsu; drugde nikad).
    bool hooked() const { return hooked_.load(); }
    // Okretanje točkića za `delta` (+ = od korisnika, gore); poziva se u glavnoj niti. `checkPosition`:
    // računa se samo ako je kursor iznad ikone (testovi to preskaču). Javno zbog testova.
    void wheel(int delta, bool checkPosition);

signals:
    void scrolled(int steps);   // + glasnije, - tiše

private:
    void run();

    QPointer<QSystemTrayIcon> icon_;
    std::thread thread_;
    std::atomic<unsigned long> threadId_{0};
    std::atomic<bool> hooked_{false};
    int remainder_ = 0;
};

}  // namespace aw
