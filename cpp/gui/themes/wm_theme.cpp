// cpp/gui/themes/wm_theme.cpp
#include "themes/wm_theme.h"

#include <signal.h>

#include <system_error>

#include <QColor>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

#include "themes/theme.h"
#include "util/atomic_write.h"

namespace aw::wmtheme {

namespace {

QString hex(const Theme& theme, const char* token) {
    return theme.color(QString::fromLatin1(token)).toQColor().name(QColor::HexRgb);
}

}  // namespace

QString themerc(const Theme& theme) {
    QString out;
    auto line = [&out](const QString& key, const QString& value) { out += key + QStringLiteral(": ") + value + u'\n'; };
    auto color = [&](const char* key, const char* token) { line(QString::fromLatin1(key), hex(theme, token)); };

    out += QStringLiteral("# AudioWave — „%1“\n").arg(theme.name);
    out += QStringLiteral("# Napravljeno automatski iz AudioWave teme; izmene se gube pri sledećem upisu.\n\n");

    out += QStringLiteral("# ---- prozor ----\n");
    line(QStringLiteral("border.width"), QStringLiteral("1"));
    line(QStringLiteral("padding.width"), QStringLiteral("6"));
    line(QStringLiteral("padding.height"), QStringLiteral("5"));
    line(QStringLiteral("window.handle.width"), QStringLiteral("0"));
    line(QStringLiteral("window.client.padding.width"), QStringLiteral("0"));
    line(QStringLiteral("window.client.padding.height"), QStringLiteral("0"));
    line(QStringLiteral("window.label.text.justify"), QStringLiteral("center"));
    color("window.active.border.color", "accent");
    color("window.inactive.border.color", "border");
    color("window.active.client.color", "window");
    color("window.inactive.client.color", "window");

    out += QStringLiteral("\n# ---- naslovna traka: aktivan prozor u gradijentu plejera, neaktivan mirno ----\n");
    line(QStringLiteral("window.active.title.bg"), QStringLiteral("Flat Gradient Vertical"));
    color("window.active.title.bg.color", "player_top");
    color("window.active.title.bg.colorTo", "player_bottom");
    color("window.active.title.separator.color", "border");
    line(QStringLiteral("window.inactive.title.bg"), QStringLiteral("Flat Solid"));
    color("window.inactive.title.bg.color", "surface");
    color("window.inactive.title.separator.color", "border");
    line(QStringLiteral("window.active.label.bg"), QStringLiteral("Parentrelative"));
    line(QStringLiteral("window.inactive.label.bg"), QStringLiteral("Parentrelative"));
    color("window.active.label.text.color", "player_text");
    color("window.inactive.label.text.color", "text_muted");

    out += QStringLiteral("\n# ---- dugmad ----\n");
    for (const char* state : {"active", "inactive"}) {
        const char* ink = qstrcmp(state, "active") == 0 ? "player_text" : "text_muted";
        for (const char* press : {"unpressed", "pressed", "hover"}) {
            const QString prefix = QStringLiteral("window.%1.button.%2").arg(QString::fromLatin1(state), QString::fromLatin1(press));
            line(prefix + QStringLiteral(".bg"), QStringLiteral("Parentrelative"));
            line(prefix + QStringLiteral(".image.color"), hex(theme, ink));
        }
    }
    color("window.button.hover.bg.color", "hover");

    out += QStringLiteral("\n# ---- meniji radne površine ----\n");
    line(QStringLiteral("menu.border.width"), QStringLiteral("1"));
    color("menu.border.color", "border");
    line(QStringLiteral("menu.title.bg"), QStringLiteral("Flat Gradient Vertical"));
    color("menu.title.bg.color", "player_top");
    color("menu.title.bg.colorTo", "player_bottom");
    color("menu.title.text.color", "player_text");
    line(QStringLiteral("menu.title.text.justify"), QStringLiteral("center"));
    line(QStringLiteral("menu.items.bg"), QStringLiteral("Flat Solid"));
    color("menu.items.bg.color", "surface");
    color("menu.items.text.color", "text");
    color("menu.items.disabled.text.color", "text_muted");
    line(QStringLiteral("menu.items.active.bg"), QStringLiteral("Flat Solid"));
    color("menu.items.active.bg.color", "accent");
    color("menu.items.active.text.color", "on_accent");
    color("menu.separator.color", "border");

    out += QStringLiteral("\n# ---- prozorčići (Alt+Tab, pomeranje) ----\n");
    line(QStringLiteral("osd.bg"), QStringLiteral("Flat Solid"));
    color("osd.bg.color", "surface");
    color("osd.border.color", "accent");
    line(QStringLiteral("osd.border.width"), QStringLiteral("1"));
    color("osd.label.text.color", "text");
    color("osd.window-switcher.item.active.border.color", "accent");
    return out;
}

QString defaultThemesDir() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/themes");
}

QString themercPath(const QString& themesDir) {
    return themesDir + u'/' + QString::fromUtf16(kName) + QStringLiteral("/openbox-3/themerc");
}

QString write(const Theme& theme, const QString& themesDir, QString* error) {
    const QString path = themercPath(themesDir);
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        if (error != nullptr) *error = QStringLiteral("Cannot create %1").arg(QFileInfo(path).absolutePath());
        return {};
    }
    try {
        atomicWriteBytes(path, themerc(theme).toUtf8());
    } catch (const std::system_error& e) {
        if (error != nullptr) *error = QString::fromLocal8Bit(e.what());
        return {};
    }
    return path;
}

bool reloadLabwc() {
    // labwc upisuje svoj PID u okruženje programa koje pokreće; SIGHUP = `labwc --reconfigure`.
    bool ok = false;
    const qint64 pid = qEnvironmentVariable("LABWC_PID").toLongLong(&ok);
    if (!ok || pid <= 1) return false;
    return ::kill(static_cast<pid_t>(pid), SIGHUP) == 0;
}

QString labwcSnippet() {
    return QStringLiteral("<theme><name>%1</name></theme>").arg(QString::fromUtf16(kName));
}

}  // namespace aw::wmtheme
