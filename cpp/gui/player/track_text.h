// cpp/gui/player/track_text.h
// Tekstovi za prikaz trenutne pesme: naslov, podnaslov i opis formata (čiste funkcije, lako testabilne).
#pragma once

#include <QString>

#include "playback/audio_engine.h"

namespace aw {

// URL streama (a ne file:// putanja).
bool isUrl(const QString& uri);
// Ime internet radio stanice: iz plejliste (npr. Radio Finder), iz icy-name zaglavlja ili host.
QString stationName(const EngineTrackInfo& info, const QString& nameHint = {});
// Naslov u plejeru. Za radio: pesma koja trenutno svira, a dok je stanica ne javi — ime stanice.
// `nameHint` je naslov iz plejliste (za stream to je obično ime stanice).
QString displayTitle(const EngineTrackInfo& info, const QString& streamTitle = {}, const QString& nameHint = {});
QString displaySubtitle(const EngineTrackInfo& info, const QString& streamTitle = {}, const QString& nameHint = {});
// Npr. „FLAC · 44.1 kHz · 16-bit · Stereo · 912 kbps“.
QString describeFormat(const StreamFormat& format);
// Ime kodeka koje korisnik prepoznaje (FFmpeg „mp3float“ → „MP3“).
QString codecDisplayName(const QString& codec);

}  // namespace aw
