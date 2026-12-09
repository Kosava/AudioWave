// cpp/plugins/builtin/theme-creator/colormath.h
// Računanje boja za uređivač: WCAG odnos kontrasta i pomeranje boje dok tekst ne postane čitljiv.
// Zaokruživanje je kao u Python verziji (na najbliži paran broj), pa obe verzije daju iste boje.
#pragma once

#include <array>

#include <QString>

namespace aw::builtin::colormath {

using Rgb = std::array<double, 3>;

bool isHex(const QString& value);
// Baca std::invalid_argument za vrednost koja nije #rrggbb ili #rrggbbaa.
Rgb rgb(const QString& value);
QString toHex(const Rgb& color, const QString& alpha = {});
QString alphaSuffix(const QString& value);
double luminance(const Rgb& color);
double contrast(const QString& first, const QString& second);
// Najmanja promena boje `foreground` (ka beloj ili crnoj, šta je dalje od pozadine) posle koje je
// kontrast sa `background` bar `minimum`. Providnost (#rrggbbaa) ostaje.
QString readable(const QString& foreground, const QString& background, double minimum);

}  // namespace aw::builtin::colormath
