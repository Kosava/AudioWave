// cpp/gui/playlist/compact_row_delegate.h
// Red plejliste u jednom redu, kao u PyQt6 verziji:
//
//     12.  ▶ Artist - Naslov pesme                      [1]  3:58
//      3.  ▶ [logo] Radio Stanica · Izvođač - Pesma          LIVE
//
// Redni broj levo (poravnat desno, u boji sporednog teksta), izvođač i naslov u sredini (skraćeni
// sa „…“ kad nema mesta), a trajanje uvek uz desnu ivicu, koliko god da je prozor širok.
// Pesma koja svira ima ikonu i boju teme; pesma u redu „Up Next“ ima oznaku [n] pred trajanjem.
// Radio stanica (stream) ima logotip (ili ikonicu radija), ime, pesmu koju trenutno javlja dok
// svira i oznaku LIVE umesto trajanja.
// Crta se u koloni naslova, dok su ostale kolone sakrivene (PlaylistView, raspored „compact“).
#pragma once

#include <QColor>
#include <QIcon>
#include <QStyledItemDelegate>

namespace aw {

class CompactRowDelegate : public QStyledItemDelegate {
    Q_OBJECT

public:
    static constexpr int kStationIconSize = 20;

    using QStyledItemDelegate::QStyledItemDelegate;

    // Tekst u sredini reda: „Artist - Naslov“, odnosno samo naslov kad izvođač nije poznat.
    static QString rowText(const QModelIndex& index);
    // Tekst oznake umesto trajanja za stanice.
    static QString liveText() { return QStringLiteral("LIVE"); }

    // Boja oznake LIVE i ikonica za stanice bez logotipa (iz teme).
    void setRadioStyle(const QColor& color, const QIcon& icon);
    QColor radioColor() const { return radioColor_; }

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;

private:
    QColor radioColor_{0xf5, 0x9e, 0x0b};
    QIcon radioIcon_;
};

}  // namespace aw
