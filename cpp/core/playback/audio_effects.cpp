// cpp/core/playback/audio_effects.cpp
#include "playback/audio_effects.h"

#include <algorithm>
#include <cmath>

#include <QFileInfo>
#include <QUrl>

namespace aw {

namespace {

float clampDb(double db) { return std::isfinite(db) ? static_cast<float>(std::clamp(db, -15.0, 15.0)) : 0.0f; }

QString folderOf(const Track& track) {
    const QUrl url(track.uri);
    const QString path = url.isLocalFile() ? url.toLocalFile() : track.uri;
    return QFileInfo(path).absolutePath();
}

}  // namespace

ReplayGainSettings toEngineSettings(const ReplayGainOptions& options, bool shuffle) {
    ReplayGainSettings s;
    if (options.mode == u"track") s.mode = ReplayGainMode::Track;
    else if (options.mode == u"album") s.mode = ReplayGainMode::Album;
    else if (options.mode == u"auto") s.mode = shuffle ? ReplayGainMode::Track : ReplayGainMode::Album;
    else s.mode = ReplayGainMode::Off;
    s.preamp_db = clampDb(options.preampDb);
    s.untagged_db = clampDb(options.untaggedDb);
    s.prevent_clipping = options.preventClipping;
    return s;
}

CrossfadeSettings toEngineSettings(const CrossfadeOptions& options) {
    CrossfadeSettings s;
    const double seconds = std::isfinite(options.seconds) ? std::clamp(options.seconds, 0.5, 12.0) : 4.0;
    s.auto_ms = options.enabled ? static_cast<int>(std::lround(seconds * 1000.0)) : 0;
    s.manual_ms = std::clamp(options.manualMs, 0, kMaxManualFadeMs);
    return s;
}

bool sameAlbum(const Track& a, const Track& b) {
    if (a.album.trimmed().isEmpty() || a.album.trimmed().compare(b.album.trimmed(), Qt::CaseInsensitive) != 0) {
        return false;
    }
    if (!a.albumArtist.isEmpty() || !b.albumArtist.isEmpty()) {
        return a.albumArtist.trimmed().compare(b.albumArtist.trimmed(), Qt::CaseInsensitive) == 0;
    }
    return folderOf(a) == folderOf(b);
}

bool crossfadeAllowed(const CrossfadeOptions& options, const Track* from, const Track& to) {
    if (!options.enabled) return false;
    if (to.isStream() || (from && from->isStream())) return false;
    if (from && !options.sameAlbum && sameAlbum(*from, to)) return false;
    return true;
}

}  // namespace aw
