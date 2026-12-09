// cpp/gui/themes/colors.h
// Rad sa bojama bez Qt widgeta: parsiranje heks zapisa, mešanje i WCAG kontrast.
//
// Kontrast se računa po WCAG 2.x (relativna luminansa u linearnom sRGB), pa se teme mogu
// proveriti testovima: tekst mora biti čitljiv na svakoj podlozi. Zaokruživanje je isto kao
// u Python verziji (na najbliži paran broj), pa obe verzije izvode iste boje.
#pragma once

#include <optional>

#include <QColor>
#include <QString>

namespace aw {

struct Rgba {
    int r = 0;
    int g = 0;
    int b = 0;
    int a = 255;

    // `#rrggbb`, odnosno `#rrggbbaa` ako boja nije potpuno neprozirna.
    QString hex() const;
    // Zapis koji QSS razume i za providne boje (`rgba(r, g, b, a)`).
    QString css() const;
    QColor toQColor() const { return QColor(r, g, b, a); }
    bool operator==(const Rgba&) const = default;
};

bool isHexColor(const QString& value);
// nullopt ako zapis nije `#rrggbb` ili `#rrggbbaa`.
std::optional<Rgba> parseHex(const QString& value);

// `amount` = 0 daje `base`, 1 daje `other`. Rezultat je neproziran.
Rgba mix(const Rgba& base, const Rgba& other, double amount);
// Providna boja preko podloge, kako će se stvarno videti.
Rgba flatten(const Rgba& color, const Rgba& background);
double luminance(const Rgba& color);
// WCAG odnos kontrasta, od 1 (isto) do 21 (crno na belom).
double contrast(const Rgba& first, const Rgba& second);
// Pomera boju ka `toward` dok ne postigne traženi kontrast (ili dok ne stigne do nje).
Rgba ensureContrast(const Rgba& color, const Rgba& background, double ratio, const Rgba& toward);

}  // namespace aw
