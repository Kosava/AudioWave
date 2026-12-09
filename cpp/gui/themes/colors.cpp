// cpp/gui/themes/colors.cpp
#include "themes/colors.h"

#include <algorithm>
#include <cmath>

namespace aw {

namespace {

int hexDigit(QChar c) {
    const char16_t u = c.unicode();
    if (u >= u'0' && u <= u'9') return u - u'0';
    if (u >= u'a' && u <= u'f') return u - u'a' + 10;
    if (u >= u'A' && u <= u'F') return u - u'A' + 10;
    return -1;
}

int byteAt(const QString& value, int index) {
    return hexDigit(value.at(index)) * 16 + hexDigit(value.at(index + 1));
}

// Python round(): polovine idu na paran broj (std::nearbyint u podrazumevanom režimu radi isto).
int pyRound(double value) { return static_cast<int>(std::nearbyint(value)); }

double channel(int value) {
    const double c = value / 255.0;
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

}  // namespace

QString Rgba::hex() const {
    auto two = [](int v) { return QStringLiteral("%1").arg(v, 2, 16, QChar(u'0')); };
    QString base = QChar(u'#') + two(r) + two(g) + two(b);
    return a == 255 ? base : base + two(a);
}

QString Rgba::css() const {
    if (a == 255) return hex();
    return QStringLiteral("rgba(%1, %2, %3, %4)").arg(r).arg(g).arg(b).arg(a);
}

bool isHexColor(const QString& value) {
    if ((value.size() != 7 && value.size() != 9) || !value.startsWith(u'#')) return false;
    for (int i = 1; i < value.size(); ++i) {
        if (hexDigit(value.at(i)) < 0) return false;
    }
    return true;
}

std::optional<Rgba> parseHex(const QString& value) {
    if (!isHexColor(value)) return std::nullopt;
    Rgba color{byteAt(value, 1), byteAt(value, 3), byteAt(value, 5), 255};
    if (value.size() == 9) color.a = byteAt(value, 7);
    return color;
}

Rgba mix(const Rgba& base, const Rgba& other, double amount) {
    amount = std::clamp(amount, 0.0, 1.0);
    auto one = [amount](int x, int y) { return pyRound(x + (y - x) * amount); };
    return Rgba{one(base.r, other.r), one(base.g, other.g), one(base.b, other.b), 255};
}

Rgba flatten(const Rgba& color, const Rgba& background) { return mix(background, color, color.a / 255.0); }

double luminance(const Rgba& color) {
    return 0.2126 * channel(color.r) + 0.7152 * channel(color.g) + 0.0722 * channel(color.b);
}

double contrast(const Rgba& first, const Rgba& second) {
    const double a = luminance(first);
    const double b = luminance(second);
    return (std::max(a, b) + 0.05) / (std::min(a, b) + 0.05);
}

Rgba ensureContrast(const Rgba& color, const Rgba& background, double ratio, const Rgba& toward) {
    double step = 0.0;
    Rgba result = color;
    while (contrast(result, background) < ratio && step < 1.0) {
        step = std::min(step + 0.05, 1.0);
        result = mix(color, toward, step);
    }
    return result;
}

}  // namespace aw
