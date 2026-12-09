// cpp/core/playback/audio_effects.h
// Podešavanja zvuka iznad ekvilajzera: ReplayGain, crossfade i širina stereo slike (ExtraStereo).
//
// Sam zvuk obrađuje engine (cpp/engine/dsp.h). Ovde su izbori korisnika u obliku u kome stoje u
// konfiguraciji i pravila koja zavise od plejliste: „auto“ ReplayGain (album dok se album sluša
// redom, pesma u shuffle-u) i bez preklapanja između uzastopnih pesama istog albuma.
#pragma once

#include <QString>

#include "engine.h"
#include "model/track.h"

namespace aw {

struct ReplayGainOptions {
    QString mode = QStringLiteral("off");   // off | track | album | auto
    double preampDb = 0.0;                  // dodaje se vrednosti iz taga (-15 .. +15)
    double untaggedDb = 0.0;                // za fajlove bez ReplayGain tagova (-15 .. +15)
    bool preventClipping = true;
    bool operator==(const ReplayGainOptions&) const = default;
};

struct CrossfadeOptions {
    bool enabled = false;
    double seconds = 4.0;       // preklapanje uzastopnih pesama (0,5 .. 12)
    int manualMs = 0;           // pretapanje kad korisnik sam promeni pesmu, 0 = isključeno (do 3000)
    bool sameAlbum = false;     // i između uzastopnih pesama istog albuma (živi albumi, miksevi)
    bool operator==(const CrossfadeOptions&) const = default;
};

inline const QStringList& replayGainModes() {
    static const QStringList modes{QStringLiteral("off"), QStringLiteral("track"), QStringLiteral("album"),
                                   QStringLiteral("auto")};
    return modes;
}

// Engine dobija Track ili Album; „auto“ znači album, osim u shuffle-u.
ReplayGainSettings toEngineSettings(const ReplayGainOptions& options, bool shuffle);
CrossfadeSettings toEngineSettings(const CrossfadeOptions& options);

// Da li su dve pesme uzastopne pesme istog albuma: isti (neprazan) album i isti izvođač albuma,
// ili, bez izvođača albuma, isti folder.
bool sameAlbum(const Track& a, const Track& b);

// Sme li se iz pesme `from` u pesmu `to` preći preklapanjem.
bool crossfadeAllowed(const CrossfadeOptions& options, const Track* from, const Track& to);

}  // namespace aw
