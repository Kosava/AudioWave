// cpp/gui/tray/tray.h
// Ikona u sistemskoj traci (system tray): stanje plejera, osnovne komande i prikaz/sakrivanje prozora.
//
// - levi klik: prikaži ili sakrij prozor;
// - srednji klik: play/pauza;
// - točkić miša: jačina zvuka (gore glasnije, dole tiše);
// - meni: pesma koja svira, Play/Pause, Stop, Previous, Next, Show/Hide, Quit;
// - tooltip: naslov, izvođač ili ime stanice i stanje.
//
// Dve izvedbe sa istim ponašanjem:
// - SniTray (sni_tray.h): sopstvena StatusNotifierItem ikona preko QtDBus-a (KDE Plasma, GNOME sa
//   AppIndicator dodatkom, Waybar…). Jedino ona dobija točkić miša, jer ga Qt-ova ikona na Linuxu
//   ignoriše (QStatusNotifierItemAdaptor::Scroll je „unsupported“).
// - QtTrayIcon: Qt-ova QSystemTrayIcon, kad StatusNotifierItem nije dostupan (nema panela koji ga
//   podržava ili nema D-Bus-a) — npr. stari X11 panel sa XEmbed-om — i uvek na Windowsu. Na Windowsu
//   točkić stiže preko WinTrayWheel (win_tray_wheel.h), jer ga sistem ikonama u traci ne šalje.
//
// Stavke menija su iste QAction komande kao u prozoru, pa uvek imaju isto stanje.
#pragma once

#include <functional>
#include <memory>

#include <QAction>
#include "platform/bus.h"
#include <QIcon>
#include <QMenu>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QWidget>

namespace aw {

inline constexpr int kTooltipLimit = 120;
inline constexpr int kVolumeNoteMs = 2500;

using WindowVisibleFn = std::function<bool()>;

class TrayBase : public QObject {
    Q_OBJECT

public:
    // `actions`: stavke menija (nullptr = separator). Meni je dete prozora.
    TrayBase(const QIcon& icon, const QList<QAction*>& actions, QWidget* window, WindowVisibleFn isWindowVisible,
             QObject* parent = nullptr);

    virtual QString backend() const = 0;
    virtual void setVisible(bool visible) = 0;
    virtual bool isVisible() const = 0;
    virtual void notify(const QString& title, const QString& message) = 0;

    void setTrack(const QString& title, const QString& subtitle, const QString& state);
    // Posle točkića: jačina se kratko vidi u tooltip-u (negativno = „Muted“).
    void showVolume(int percent);
    QStringList tooltipBody() const;
    // Nova ikona (npr. u bojama nove teme).
    void setIcon(const QIcon& newIcon) {
        icon = newIcon;
        iconChanged();
    }
    void toggleWindow();
    // Tekst stavke Show/Hide prema prozoru; vraća da li se promenio.
    bool updateToggleText();

    QIcon icon;
    QPointer<QMenu> menu;
    QAction* nowPlaying;
    QAction* toggleAction;
    QAction* quitAction;
    QString tooltipTitle = QStringLiteral("AudioWave");
    QStringList tooltipLines{QStringLiteral("Stopped")};

signals:
    void showRequested();
    void hideRequested();
    void playPauseRequested();
    void quitRequested();
    void volumeScrolled(int steps);   // + glasnije, - tiše

protected:
    virtual void tooltipChanged() = 0;
    virtual void iconChanged() {}

private:
    WindowVisibleFn windowVisible_;
    QString volumeNote_;
    QTimer volumeTimer_;
};

class WinTrayWheel;

// Qt-ova ikona (točkić miša samo na Windowsu, preko WinTrayWheel).
class QtTrayIcon : public TrayBase {
    Q_OBJECT

public:
    QtTrayIcon(const QIcon& icon, const QList<QAction*>& actions, QWidget* window, WindowVisibleFn isWindowVisible,
               QObject* parent = nullptr);

    static bool available() { return QSystemTrayIcon::isSystemTrayAvailable(); }
    QString backend() const override { return QStringLiteral("qt"); }
    void setVisible(bool visible) override { tray_->setVisible(visible); }
    bool isVisible() const override { return tray_->isVisible(); }
    void notify(const QString& title, const QString& message) override;
    // Klik na ikonu (levi: prozor, srednji: play/pauza).
    void activate(QSystemTrayIcon::ActivationReason reason);
    QSystemTrayIcon* systemTrayIcon() const { return tray_; }
    WinTrayWheel* wheel() const { return wheel_; }   // nullptr van Windowsa

protected:
    void tooltipChanged() override;
    void iconChanged() override { tray_->setIcon(icon); }

private:
    QSystemTrayIcon* tray_;
    WinTrayWheel* wheel_ = nullptr;
};

// StatusNotifierItem ikona kad desktop to podržava, inače Qt-ova. AUDIOWAVE_TRAY=qt uvek bira
// Qt-ovu ikonu (za slučaj da neki panel ne radi dobro sa našom). Prazna veza = sesijska magistrala.
TrayBase* createTray(const QIcon& icon, const QList<QAction*>& actions, QWidget* window, WindowVisibleFn isWindowVisible,
                     QObject* parent = nullptr, const BusConnection& bus = sessionBus());

}  // namespace aw
