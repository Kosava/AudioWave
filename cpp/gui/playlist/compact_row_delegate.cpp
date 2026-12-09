// cpp/gui/playlist/compact_row_delegate.cpp
#include "playlist/compact_row_delegate.h"

#include <algorithm>

#include <QApplication>
#include <QPainter>
#include <QPainterPath>

#include "playlist/playlist_model.h"

namespace aw {

namespace {

constexpr int kSidePadding = 8;    // levo i desno od teksta
constexpr int kGap = 10;           // između broja, naslova i trajanja
constexpr int kIconSize = 14;

QString cell(const QModelIndex& index, Column column) {
    return index.sibling(index.row(), static_cast<int>(column)).data(Qt::DisplayRole).toString();
}

QColor softer(QColor color, int alpha) {
    color.setAlpha(alpha);
    return color;
}

}  // namespace

QString CompactRowDelegate::rowText(const QModelIndex& index) {
    const QString title = cell(index, Column::Title);
    const QString artist = cell(index, Column::Artist).trimmed();
    return artist.isEmpty() ? title : artist + QStringLiteral(" - ") + title;
}

void CompactRowDelegate::setRadioStyle(const QColor& color, const QIcon& icon) {
    radioColor_ = color;
    radioIcon_ = icon;
}

QSize CompactRowDelegate::sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const {
    QSize size = QStyledItemDelegate::sizeHint(option, index);
    size.setHeight(std::max({size.height(), option.fontMetrics.height() + 10, kStationIconSize + 6}));
    return size;
}

void CompactRowDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const {
    QStyleOptionViewItem opt(option);
    initStyleOption(&opt, index);
    const QWidget* widget = opt.widget;
    QStyle* style = widget != nullptr ? widget->style() : QApplication::style();

    // Pozadina reda (naizmenične boje, selekcija, miš) iz stila; tekst crtamo sami.
    QStyleOptionViewItem background(opt);
    background.text.clear();
    background.icon = QIcon();
    background.features &= ~(QStyleOptionViewItem::HasDisplay | QStyleOptionViewItem::HasDecoration);
    style->drawControl(QStyle::CE_ItemViewItem, &background, painter, widget);

    const bool selected = opt.state.testFlag(QStyle::State_Selected);
    const QPalette::ColorGroup group = !opt.state.testFlag(QStyle::State_Enabled) ? QPalette::Disabled
                                       : opt.state.testFlag(QStyle::State_Active)  ? QPalette::Active
                                                                                    : QPalette::Inactive;
    QColor text = opt.palette.color(group, selected ? QPalette::HighlightedText : QPalette::Text);
    const QVariant foreground = index.data(Qt::ForegroundRole);   // pesma koja svira, fajl koji ne postoji
    if (!selected && foreground.isValid()) text = foreground.value<QColor>();
    QColor muted = selected ? softer(text, 190) : opt.palette.color(group, QPalette::PlaceholderText);
    if (!selected && foreground.isValid()) muted = softer(text, 200);

    QFont font = opt.font;
    const QVariant fontData = index.data(Qt::FontRole);
    if (fontData.isValid()) font = fontData.value<QFont>();
    const QFontMetrics metrics(font);
    const bool stream = index.data(kStreamRole).toBool();

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setFont(font);
    QRect rect = opt.rect.adjusted(kSidePadding, 0, -kSidePadding, 0);

    // Redni broj: mesto za najveći broj u listi, poravnat desno („ 7.“, „12.“, „128.“).
    const QString numberCell = cell(index, Column::Number);   // „7“ ili „7 [2]“ (u redu Up Next)
    const qsizetype space = numberCell.indexOf(u' ');
    const QString number = (space < 0 ? numberCell : numberCell.left(space)) + QStringLiteral(".");
    const QString queued = space < 0 ? QString() : numberCell.mid(space + 1);
    const int rows = index.model() != nullptr ? index.model()->rowCount() : 1;
    const int digits = std::max(2, static_cast<int>(QString::number(std::max(rows, 1)).size()));
    const int numberWidth = metrics.horizontalAdvance(QString(digits, u'9') + QStringLiteral("."));
    painter->setPen(muted);
    painter->drawText(QRect(rect.left(), rect.top(), numberWidth, rect.height()), Qt::AlignRight | Qt::AlignVCenter, number);
    rect.setLeft(rect.left() + numberWidth + kGap);

    // Trajanje uz desnu ivicu (brojevi iste širine, pa se kolona ne „ljulja“), ispred njega oznaka reda.
    // Stanica nema trajanje: umesto njega je oznaka LIVE.
    const QString duration = cell(index, Column::Duration);
    if (stream && duration.isEmpty()) {
        QFont badgeFont = font;
        badgeFont.setBold(true);
        badgeFont.setPointSizeF(std::max(font.pointSizeF() * 0.78, 6.5));
        badgeFont.setLetterSpacing(QFont::PercentageSpacing, 108);
        const QFontMetrics badgeMetrics(badgeFont);
        const QString live = liveText();
        const int width = badgeMetrics.horizontalAdvance(live) + 12;
        const int height = badgeMetrics.height() + 2;
        const QRectF pill(rect.right() - width + 1, rect.top() + (rect.height() - height) / 2.0, width, height);
        const QColor ink = selected ? text : radioColor_;
        painter->setPen(QPen(softer(ink, 170), 1.0));
        painter->setBrush(softer(ink, selected ? 40 : 34));
        painter->drawRoundedRect(pill.adjusted(0.5, 0.5, -0.5, -0.5), height / 2.0, height / 2.0);
        painter->setFont(badgeFont);
        painter->setPen(ink);
        painter->drawText(pill, Qt::AlignCenter, live);
        painter->setFont(font);
        rect.setRight(rect.right() - width - kGap);
    } else if (!duration.isEmpty()) {
        QFont digitsFont = font;
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
        digitsFont.setFeature(QFont::Tag("tnum"), 1);   // cifre iste širine
#endif
        painter->setFont(digitsFont);
        painter->setPen(muted);
        const int width = QFontMetrics(digitsFont).horizontalAdvance(duration);
        painter->drawText(QRect(rect.right() - width + 1, rect.top(), width, rect.height()), Qt::AlignRight | Qt::AlignVCenter,
                          duration);
        rect.setRight(rect.right() - width - kGap);
        painter->setFont(font);
    }
    if (!queued.isEmpty()) {
        painter->setPen(muted);
        const int width = metrics.horizontalAdvance(queued);
        painter->drawText(QRect(rect.right() - width + 1, rect.top(), width, rect.height()), Qt::AlignRight | Qt::AlignVCenter,
                          queued);
        rect.setRight(rect.right() - width - kGap);
    }

    // Pesma (ili stanica) koja svira: ikona pred naslovom.
    const QIcon::Mode mode = selected ? QIcon::Selected : QIcon::Normal;
    const QVariant stationData = index.data(kStationIconRole);
    const QIcon stationIcon = stationData.isValid() ? stationData.value<QIcon>() : QIcon();
    const QIcon playingIcon = opt.icon;
    const bool playingRow = !playingIcon.isNull() && index.data(kPlayingRole).toBool();
    if (playingRow) {
        const QRect iconRect(rect.left(), rect.top() + (rect.height() - kIconSize) / 2, kIconSize, kIconSize);
        playingIcon.paint(painter, iconRect, Qt::AlignCenter, mode);
        rect.setLeft(rect.left() + kIconSize + 6);
    }

    // Stanica: logotip (zaobljen) ili ikonica radija dok logotipa nema.
    if (stream) {
        const QRect logo(rect.left(), rect.top() + (rect.height() - kStationIconSize) / 2, kStationIconSize, kStationIconSize);
        if (!stationIcon.isNull()) {
            QPainterPath clip;
            clip.addRoundedRect(QRectF(logo), 4, 4);
            painter->save();
            painter->setClipPath(clip);
            stationIcon.paint(painter, logo, Qt::AlignCenter, QIcon::Normal);
            painter->restore();
        } else if (!radioIcon_.isNull()) {
            const QRect inner = logo.adjusted(2, 2, -2, -2);
            painter->setPen(Qt::NoPen);
            painter->setBrush(softer(radioColor_, 36));
            painter->drawRoundedRect(QRectF(logo), 4, 4);
            radioIcon_.paint(painter, inner, Qt::AlignCenter, mode);
        }
        rect.setLeft(rect.left() + kStationIconSize + 8);
    }

    const int available = std::max(rect.width(), 0);
    const QString label = metrics.elidedText(rowText(index), Qt::ElideRight, available);
    painter->setPen(text);
    painter->drawText(rect, Qt::AlignLeft | Qt::AlignVCenter, label);

    // Stanica koja svira: pesma koju trenutno javlja, posle imena, u sporednoj boji.
    const QString nowPlaying = stream ? index.data(kNowPlayingRole).toString().trimmed() : QString();
    const int used = metrics.horizontalAdvance(label);
    if (!nowPlaying.isEmpty() && label == rowText(index) && used < available) {
        QFont extraFont = opt.font;   // bez podebljanja, da ime stanice ostane glavno
        const QFontMetrics extraMetrics(extraFont);
        const QString extra = extraMetrics.elidedText(QStringLiteral("  ·  ") + nowPlaying, Qt::ElideRight, available - used);
        if (extra.size() > 5) {
            painter->setFont(extraFont);
            painter->setPen(muted);
            painter->drawText(rect.adjusted(used, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, extra);
        }
    }
    painter->restore();
}

}  // namespace aw
