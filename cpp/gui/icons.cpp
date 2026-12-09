// cpp/gui/icons.cpp
#include "icons.h"

#include <QFile>
#include <QLoggingCategory>
#include <QPainter>
#include <QPixmap>
#include <QSvgRenderer>

namespace aw {

Q_LOGGING_CATEGORY(lcIcons, "audiowave.gui.icons")

QIcon appIcon() {
    QIcon fallback;
    QSvgRenderer renderer(QStringLiteral(":/audiowave.svg"));
    if (renderer.isValid()) {
        for (int size : {16, 24, 32, 48, 64, 128, 256}) {
            QPixmap pixmap(size, size);
            pixmap.fill(Qt::transparent);
            QPainter painter(&pixmap);
            painter.setRenderHint(QPainter::Antialiasing);
            renderer.render(&painter, QRectF(0, 0, size, size));
            painter.end();
            fallback.addPixmap(pixmap);
        }
    }
    return QIcon::fromTheme(QStringLiteral("audiowave"), fallback);
}

QIcon themedAppIcon(const QColor& from, const QColor& to, const QColor& wave) {
    QFile file(QStringLiteral(":/audiowave.svg"));
    if (!file.open(QIODevice::ReadOnly)) return appIcon();
    QString svg = QString::fromUtf8(file.readAll());
    // Boje iz resources/audiowave.svg: gradijent pozadine i beli stubići talasa.
    svg.replace(QStringLiteral("#4f7cff"), from.name());
    svg.replace(QStringLiteral("#9b5cf6"), to.name());
    svg.replace(QStringLiteral("fill=\"#ffffff\" stroke=\"none\""),
                QStringLiteral("fill=\"%1\" stroke=\"none\"").arg(wave.name()));
    QSvgRenderer renderer(svg.toUtf8());
    if (!renderer.isValid()) return appIcon();
    QIcon icon;
    for (int size : {16, 24, 32, 48, 64, 128, 256}) {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        renderer.render(&painter, QRectF(0, 0, size, size));
        painter.end();
        icon.addPixmap(pixmap);
    }
    return icon;
}

IconProvider::IconProvider(QString directory)
    : directory_(directory.isEmpty() ? QStringLiteral(":/icons") : std::move(directory)) {}

QIcon IconProvider::icon(const QString& name, const QColor& color, const QColor& disabledColor,
                         const QColor& selectedColor) {
    const QColor disabled = disabledColor.isValid() ? disabledColor : QColor(color.red(), color.green(), color.blue(), 90);
    const QColor selected = selectedColor.isValid() ? selectedColor : color;
    const QString key = name + QChar(u'|') + color.name(QColor::HexArgb) + disabled.name(QColor::HexArgb) +
                        selected.name(QColor::HexArgb);
    if (auto it = icons_.constFind(key); it != icons_.constEnd()) return it.value();

    const QString source = load(name);
    if (source.isEmpty()) return {};
    QIcon result;
    const std::pair<QIcon::Mode, QColor> modes[] = {
        {QIcon::Normal, color}, {QIcon::Disabled, disabled}, {QIcon::Selected, selected}};
    for (const auto& [mode, tint] : modes) {
        for (int size : kIconSizes) result.addPixmap(render(source, tint, size), mode);
    }
    icons_.insert(key, result);
    return result;
}

QString IconProvider::load(const QString& name) {
    if (auto it = svg_.constFind(name); it != svg_.constEnd()) return it.value();
    QFile file(directory_ + QChar(u'/') + name + QStringLiteral(".svg"));
    if (!file.open(QIODevice::ReadOnly)) {
        qCWarning(lcIcons, "icon not found: %s", qUtf8Printable(name));
        return {};
    }
    const QString text = QString::fromUtf8(file.readAll());
    svg_.insert(name, text);
    return text;
}

QPixmap IconProvider::render(const QString& source, const QColor& color, int size) {
    QString svg = source;
    svg.replace(QStringLiteral("currentColor"), color.name(QColor::HexRgb));
    QSvgRenderer renderer(svg.toUtf8());
    QPixmap pixmap(size, size);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setOpacity(color.alphaF());
    renderer.render(&painter, QRectF(0, 0, size, size));
    painter.end();
    return pixmap;
}

}  // namespace aw
