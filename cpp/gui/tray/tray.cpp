// cpp/gui/tray/tray.cpp
#include "tray/tray.h"

#include <QLoggingCategory>

#include "tray/win_tray_wheel.h"

#ifdef AW_HAVE_DBUS
#include "tray/sni_tray.h"
#endif

namespace aw {

Q_LOGGING_CATEGORY(lcTray, "audiowave.gui.tray")

TrayBase::TrayBase(const QIcon& icon_, const QList<QAction*>& actions, QWidget* window, WindowVisibleFn isWindowVisible,
                   QObject* parent)
    : QObject(parent), icon(icon_), menu(new QMenu(window)), windowVisible_(std::move(isWindowVisible)) {
    nowPlaying = menu->addAction(QStringLiteral("Nothing is playing"));
    nowPlaying->setEnabled(false);
    menu->addSeparator();
    for (QAction* action : actions) {
        if (action == nullptr) {
            menu->addSeparator();
        } else {
            menu->addAction(action);
        }
    }
    menu->addSeparator();
    toggleAction = menu->addAction(QStringLiteral("Hide Window"));
    connect(toggleAction, &QAction::triggered, this, &TrayBase::toggleWindow);
    quitAction = menu->addAction(QStringLiteral("Quit"));
    connect(quitAction, &QAction::triggered, this, &TrayBase::quitRequested);
    connect(menu, &QMenu::aboutToShow, this, [this] { updateToggleText(); });
    volumeTimer_.setSingleShot(true);
    connect(&volumeTimer_, &QTimer::timeout, this, [this] {
        volumeNote_.clear();
        tooltipChanged();
    });
}

void TrayBase::setTrack(const QString& title, const QString& subtitle, const QString& state) {
    if (!title.isEmpty()) {
        const QString line = subtitle.isEmpty() ? title : title + QStringLiteral(" — ") + subtitle;
        nowPlaying->setText(line.size() <= 60 ? line : line.left(59) + u'…');
        tooltipTitle = title.left(kTooltipLimit);
        tooltipLines = subtitle.isEmpty() ? QStringList{state} : QStringList{subtitle.left(kTooltipLimit), state};
    } else {
        nowPlaying->setText(QStringLiteral("Nothing is playing"));
        tooltipTitle = QStringLiteral("AudioWave");
        tooltipLines = {state};
    }
    tooltipChanged();
}

void TrayBase::showVolume(int percent) {
    volumeNote_ = percent < 0 ? QStringLiteral("Muted") : QStringLiteral("Volume %1 %").arg(percent);
    volumeTimer_.start(kVolumeNoteMs);
    tooltipChanged();
}

QStringList TrayBase::tooltipBody() const {
    QStringList body = tooltipLines;
    if (!volumeNote_.isEmpty()) body.append(volumeNote_);
    return body;
}

void TrayBase::toggleWindow() {
    if (windowVisible_ && windowVisible_()) {
        emit hideRequested();
    } else {
        emit showRequested();
    }
}

bool TrayBase::updateToggleText() {
    const QString text = windowVisible_ && windowVisible_() ? QStringLiteral("Hide Window") : QStringLiteral("Show Window");
    const bool changed = toggleAction->text() != text;
    toggleAction->setText(text);
    return changed;
}

// ---- Qt-ova ikona -------------------------------------------------------------------------

QtTrayIcon::QtTrayIcon(const QIcon& icon_, const QList<QAction*>& actions, QWidget* window, WindowVisibleFn isWindowVisible,
                       QObject* parent)
    : TrayBase(icon_, actions, window, std::move(isWindowVisible), parent), tray_(new QSystemTrayIcon(icon_, this)) {
    tray_->setContextMenu(menu);
    connect(tray_, &QSystemTrayIcon::activated, this, &QtTrayIcon::activate);
#ifdef _WIN32
    // Windows ikonama u traci ne šalje točkić: hvata ga WinTrayWheel.
    wheel_ = new WinTrayWheel(tray_, this);
    connect(wheel_, &WinTrayWheel::scrolled, this, &TrayBase::volumeScrolled);
#endif
    setTrack({}, {}, QStringLiteral("Stopped"));
}

void QtTrayIcon::activate(QSystemTrayIcon::ActivationReason reason) {
    if (reason == QSystemTrayIcon::Trigger) {
        toggleWindow();
    } else if (reason == QSystemTrayIcon::MiddleClick) {
        emit playPauseRequested();
    }
}

void QtTrayIcon::notify(const QString& title, const QString& message) {
    if (tray_->isVisible() && QSystemTrayIcon::supportsMessages()) tray_->showMessage(title, message, tray_->icon(), 4000);
}

void QtTrayIcon::tooltipChanged() { tray_->setToolTip((QStringList{tooltipTitle} + tooltipBody()).join(u'\n')); }

TrayBase* createTray(const QIcon& icon, const QList<QAction*>& actions, QWidget* window, WindowVisibleFn isWindowVisible,
                     QObject* parent, const BusConnection& bus) {
#ifdef AW_HAVE_DBUS
    if (qEnvironmentVariable("AUDIOWAVE_TRAY").toLower() != u"qt") {
        QString why;
        if (SniTray* tray = SniTray::create(icon, actions, window, isWindowVisible, parent, bus, &why)) return tray;
        qCInfo(lcTray, "tray: StatusNotifierItem not available (%s); using Qt's tray icon", qUtf8Printable(why));
    }
#else
    Q_UNUSED(bus);   // Windows: sistemska traka preko QSystemTrayIcon
#endif
    return new QtTrayIcon(icon, actions, window, std::move(isWindowVisible), parent);
}

}  // namespace aw
