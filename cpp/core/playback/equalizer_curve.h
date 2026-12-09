// cpp/core/playback/equalizer_curve.h
// Ekvilajzer: opsezi, ugrađeni preseti i proračun krive odziva.
//
// Sam zvuk obrađuje engine (cpp/engine/equalizer.cpp, 10 peaking filtera po RBJ formulama i
// preamp, u audio callback-u). Ovde je ista matematika za iscrtavanje krive i za „Prevent
// clipping“: preamp se automatski spušta za najveće pojačanje krive, pa glasni delovi pesme ne
// „pucaju“ kad se opsezi pojačaju.
#pragma once

#include <array>
#include <utility>

#include <QJsonValue>
#include <QList>
#include <QString>

namespace aw::eq {

inline constexpr int kBands = 10;
inline constexpr std::array<double, kBands> kFrequencies{31.25, 62.5, 125.0, 250.0, 500.0,
                                                         1000.0, 2000.0, 4000.0, 8000.0, 16000.0};
inline constexpr std::array<const char*, kBands> kBandLabels{"31", "62", "125", "250", "500",
                                                             "1K", "2K", "4K", "8K", "16K"};
inline constexpr double kMaxDb = 12.0;   // opseg klizača u prozoru (engine prihvata do ±24)

using Gains = QList<double>;

// Ugrađeni preseti (dB po opsegu, 31 Hz → 16 kHz), redom kao u Python verziji.
const QList<std::pair<QString, Gains>>& presets();

struct EqState {
    bool enabled = false;
    double preampDb = 0.0;
    Gains gainsDb = Gains(kBands, 0.0);
    bool preventClipping = true;

    // Preamp koji ide u engine: korisnikov, umanjen za vrh krive kad je „Prevent clipping“ uključen.
    double effectivePreamp() const;
    bool operator==(const EqState&) const = default;
};

// Tačno 10 vrednosti, zaokruženih na 0,1 dB i ograničenih na ±limit; nevažeće vrednosti → 0.
Gains clampGains(const Gains& gains, double limit = kMaxDb);
// Isto, iz JSON niza (konfiguracija); brojevi i true/false se prihvataju kao u Pythonu.
Gains clampGains(const QJsonValue& gains, double limit = kMaxDb);

// Pojačanje (dB) ekvilajzera na frekvenciji `freq` — isto što računa engine.
double responseDb(const Gains& gains, double freq, double preampDb = 0.0, double rate = 48000.0);

QList<double> curveFrequencies(int points = 120, double low = 20.0, double high = 20000.0);

// Najveće pojačanje krive (susedni pojačani opsezi se sabiraju, pa je vrh i iznad najvećeg klizača).
double peakGainDb(const Gains& gains);

// round(x, 1) kao u Pythonu (polovine ka parnom, posle množenja sa 10).
double round1(double value);

}  // namespace aw::eq
