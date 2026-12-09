// cpp/core/playback/equalizer_curve.cpp
#include "equalizer_curve.h"

#include <algorithm>
#include <cmath>
#include <complex>

#include <QJsonArray>

namespace aw::eq {

namespace {

const double kQ = std::sqrt(2.0);   // širina jedne oktave, isto kao u engine-u

struct Coeffs {
    double b0, b1, b2, a1, a2;
};

Coeffs peaking(double freq, double gainDb, double rate) {
    if (gainDb == 0.0 || freq >= rate * 0.49) return {1.0, 0.0, 0.0, 0.0, 0.0};
    const double a = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * M_PI * freq / rate;
    const double alpha = std::sin(w0) / (2.0 * kQ);
    const double cosw = std::cos(w0);
    const double a0 = 1.0 + alpha / a;
    return {(1.0 + alpha * a) / a0, (-2.0 * cosw) / a0, (1.0 - alpha * a) / a0, (-2.0 * cosw) / a0,
            (1.0 - alpha / a) / a0};
}

Gains finish(Gains values, double limit) {
    while (values.size() < kBands) values.append(0.0);
    for (double& g : values) g = round1(std::clamp(g, -limit, limit));
    return values;
}

}  // namespace

const QList<std::pair<QString, Gains>>& presets() {
    static const QList<std::pair<QString, Gains>> list{
        {QStringLiteral("Flat"), {0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
        {QStringLiteral("Acoustic"), {4, 4, 3, 1, 2, 2, 3, 3, 3, 2}},
        {QStringLiteral("Bass Boost"), {7, 6, 5, 3, 1, 0, 0, 0, 0, 0}},
        {QStringLiteral("Classical"), {4, 3, 2, 1, -1, -1, 0, 2, 3, 4}},
        {QStringLiteral("Dance"), {5, 6, 3, 0, 0, -1, 0, 2, 3, 3}},
        {QStringLiteral("Electronic"), {5, 4, 1, 0, -2, 2, 1, 2, 4, 5}},
        {QStringLiteral("Headphones"), {3, 2, 1, 0, -1, 0, 1, 2, 3, 3}},
        {QStringLiteral("Hip-Hop"), {6, 5, 2, 3, -1, -1, 1, -1, 2, 3}},
        {QStringLiteral("Jazz"), {3, 2, 1, 2, -1, -1, 0, 1, 2, 3}},
        {QStringLiteral("Loudness"), {6, 4, 1, 0, -1, 0, 0, 1, 4, 5}},
        {QStringLiteral("Pop"), {-1, 1, 3, 4, 4, 2, 0, -1, -1, -1}},
        {QStringLiteral("Rock"), {5, 4, 3, 1, -1, -1, 1, 3, 4, 5}},
        {QStringLiteral("Treble Boost"), {0, 0, 0, 0, 0, 1, 3, 5, 6, 7}},
        {QStringLiteral("Vocal"), {-2, -3, -2, 1, 4, 4, 3, 1, 0, -2}},
    };
    return list;
}

double round1(double value) {
    // Python round(): najbliži, a tačne polovine ka parnom (nad binarnom vrednošću x * 10).
    return std::nearbyint(value * 10.0) / 10.0;
}

double EqState::effectivePreamp() const {
    if (!preventClipping) return preampDb;
    return preampDb - std::max(0.0, peakGainDb(gainsDb));
}

Gains clampGains(const Gains& gains, double limit) {
    Gains values;
    for (qsizetype i = 0; i < std::min<qsizetype>(gains.size(), kBands); ++i) {
        values.append(std::isfinite(gains[i]) ? gains[i] : 0.0);
    }
    return finish(values, limit);
}

Gains clampGains(const QJsonValue& gains, double limit) {
    Gains values;
    const QJsonArray array = gains.toArray();
    for (qsizetype i = 0; i < std::min<qsizetype>(array.size(), kBands); ++i) {
        const QJsonValue v = array.at(i);
        double g = 0.0;
        if (v.isDouble()) g = v.toDouble();
        else if (v.isBool()) g = v.toBool() ? 1.0 : 0.0;   // u Pythonu je bool podtip int-a
        values.append(std::isfinite(g) ? g : 0.0);
    }
    return finish(values, limit);
}

double responseDb(const Gains& gains, double freq, double preampDb, double rate) {
    const double w = 2.0 * M_PI * freq / rate;
    const std::complex<double> z1 = std::exp(std::complex<double>(0.0, -w));
    const std::complex<double> z2 = z1 * z1;
    double total = preampDb;
    const qsizetype n = std::min<qsizetype>(gains.size(), kBands);
    for (qsizetype i = 0; i < n; ++i) {
        const Coeffs c = peaking(kFrequencies[static_cast<size_t>(i)], gains[i], rate);
        const std::complex<double> h = (c.b0 + c.b1 * z1 + c.b2 * z2) / (1.0 + c.a1 * z1 + c.a2 * z2);
        total += 20.0 * std::log10(std::max(std::abs(h), 1e-9));
    }
    return total;
}

QList<double> curveFrequencies(int points, double low, double high) {
    QList<double> out;
    out.reserve(points);
    const double step = (std::log10(high) - std::log10(low)) / (points - 1);
    for (int i = 0; i < points; ++i) out.append(std::pow(10.0, std::log10(low) + i * step));
    return out;
}

double peakGainDb(const Gains& gains) {
    if (std::all_of(gains.begin(), gains.end(), [](double g) { return g == 0.0; })) return 0.0;
    double peak = -1e300;
    for (double f : curveFrequencies(160)) peak = std::max(peak, responseDb(gains, f));
    return peak;
}

}  // namespace aw::eq
