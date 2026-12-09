// cpp/tests/gui/gui_support.h
// Pomoćni alati za GUI testove: hvatanje Qt upozorenja, boja ikone i odvajanje pluginova od računara
// na kome testovi rade.
#pragma once

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QImage>
#include <QList>
#include <QString>
#include <QtGlobal>

namespace aw::test {

// Skuplja Qt poruke (osim debug) dok objekat živi.
class QtWarnings {
public:
    QtWarnings() {
        messages().clear();
        previous_ = qInstallMessageHandler(&QtWarnings::handler);
    }
    ~QtWarnings() { qInstallMessageHandler(previous_); }
    static QStringList& messages() {
        static QStringList list;
        return list;
    }

private:
    static void handler(QtMsgType type, const QMessageLogContext&, const QString& message) {
        if (type != QtDebugMsg && type != QtInfoMsg) messages().append(message);
    }
    QtMessageHandler previous_;
};

// Najneprozirniji piksel ikone (boja linije), bez alfe.
inline QColor iconColor(const QIcon& icon, QIcon::Mode mode = QIcon::Normal) {
    const QImage image = icon.pixmap(24, 24, mode).toImage();
    QColor best(0, 0, 0, 0);
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const QColor pixel = image.pixelColor(x, y);
            if (pixel.alpha() > best.alpha()) best = pixel;
        }
    }
    return QColor(best.red(), best.green(), best.blue());
}

// Ugrađeni Gamepad plugin bi inače čitao prave kontrolere (/proc/bus/input/devices, /dev/input).
// Na računaru sa kontrolerom ili ulaznim uređajima to menja tok testa (upozorenja „permission
// denied“, pravi pritisci dugmadi), pa ga testovi koji pokreću ugrađene pluginove usmere na
// prazne putanje. Postojeća podešavanja (npr. iz test_gamepad) se ne diraju.
inline void isolatePluginsFromHost(const QString& settingsRoot) {
    const QString path = settingsRoot + QStringLiteral("/gamepad.json");
    if (QFileInfo::exists(path)) return;
    QDir().mkpath(settingsRoot);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) qFatal("cannot write %s", qPrintable(path));
    const QString none = settingsRoot + QStringLiteral("/no-input");
    file.write(QStringLiteral("{\"devices_file\": \"%1/devices\", \"dev_dir\": \"%1\"}\n").arg(none).toUtf8());
}

}  // namespace aw::test
