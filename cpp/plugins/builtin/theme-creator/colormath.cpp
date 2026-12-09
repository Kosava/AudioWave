// cpp/plugins/builtin/theme-creator/colormath.cpp
#include "theme-creator/colormath.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include <QRegularExpression>

namespace aw::builtin::colormath {

namespace {

const QRegularExpression& hexPattern() {
    static const QRegularExpression pattern(QStringLiteral("^#([0-9a-fA-F]{6})([0-9a-fA-F]{2})?$"));
    return pattern;
}

}  // namespace

bool isHex(const QString& value) {
    return hexPattern().match(value.trimmed()).hasMatch();
}

Rgb rgb(const QString& value) {
    const QRegularExpressionMatch match = hexPattern().match(value.trimmed());
    if (!match.hasMatch()) throw std::invalid_argument("not a color: " + value.toStdString());
    const QString digits = match.captured(1);
    return {static_cast<double>(digits.mid(0, 2).toInt(nullptr, 16)), static_cast<double>(digits.mid(2, 2).toInt(nullptr, 16)),
            static_cast<double>(digits.mid(4, 2).toInt(nullptr, 16))};
}

QString toHex(const Rgb& color, const QString& alpha) {
    QString out = QStringLiteral("#");
    for (double c : color) {
        const int value = static_cast<int>(std::nearbyint(std::clamp(c, 0.0, 255.0)));
        out += QStringLiteral("%1").arg(value, 2, 16, QLatin1Char('0'));
    }
    return out + alpha;
}

QString alphaSuffix(const QString& value) {
    const QRegularExpressionMatch match = hexPattern().match(value.trimmed());
    return match.hasMatch() ? match.captured(2).toLower() : QString();
}

double luminance(const Rgb& color) {
    auto channel = [](double c) {
        c /= 255.0;
        return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * channel(color[0]) + 0.7152 * channel(color[1]) + 0.0722 * channel(color[2]);
}

double contrast(const QString& first, const QString& second) {
    const double a = luminance(rgb(first));
    const double b = luminance(rgb(second));
    return (std::max(a, b) + 0.05) / (std::min(a, b) + 0.05);
}

QString readable(const QString& foreground, const QString& background, double minimum) {
    const double target = minimum + 0.05;
    if (contrast(foreground, background) >= target) return foreground;
    const Rgb base = rgb(foreground);
    const Rgb bg = rgb(background);
    const Rgb toward = luminance(bg) < 0.18 ? Rgb{255.0, 255.0, 255.0} : Rgb{0.0, 0.0, 0.0};
    const QString alpha = alphaSuffix(foreground);
    QString best = toHex(toward);
    const QString bgHex = toHex(bg);
    for (int step = 1; step <= 100; ++step) {
        const double amount = step / 100.0;
        const QString candidate = toHex({base[0] + (toward[0] - base[0]) * amount, base[1] + (toward[1] - base[1]) * amount,
                                         base[2] + (toward[2] - base[2]) * amount});
        if (contrast(candidate, bgHex) >= target) {
            best = candidate;
            break;
        }
    }
    return best + alpha;
}

}  // namespace aw::builtin::colormath
