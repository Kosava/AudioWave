// cpp/core/playback/player_api.cpp
#include "playback/player_api.h"

#include <algorithm>
#include <stdexcept>

namespace aw {

QString stateName(PlaybackState state) {
    switch (state) {
        case PlaybackState::Opening: return QStringLiteral("opening");
        case PlaybackState::Playing: return QStringLiteral("playing");
        case PlaybackState::Paused: return QStringLiteral("paused");
        case PlaybackState::Stopped: return QStringLiteral("stopped");
    }
    return QStringLiteral("stopped");
}

PlayerApi::PlayerApi(PlaylistPlayer* player, PlaylistManager* playlists, QObject* parent)
    : QObject(parent), player_(player), controller_(player->controller()), playlists_(playlists),
      modes_{shuffle(), repeat()} {
    connect(player_, &PlaylistPlayer::currentEntryChanged, this, &PlayerApi::trackChanged);
    connect(player_, &PlaylistPlayer::entryUpdated, this, [this](const PlaylistPtr& playlist, int entryId) {
        const auto now = player_->current();
        if (now && now->first == playlist && now->second.entryId == entryId) emit trackUpdated();
    });
    connect(controller_, &PlaybackController::stateChanged, this,
            [this](PlaybackState state) { emit stateChanged(stateName(state)); });
    connect(controller_, &PlaybackController::streamTitleChanged, this, &PlayerApi::streamTitleChanged);
    connect(controller_, &PlaybackController::seeked, this, &PlayerApi::seeked);
    connect(controller_, &PlaybackController::volumeChanged, this, &PlayerApi::volumeChanged);
    connect(player_, &PlaylistPlayer::queueChanged, this, [this] {
        const std::pair<bool, QString> now{shuffle(), repeat()};
        if (now == modes_) return;   // queueChanged javlja i druge promene reda
        modes_ = now;
        emit modesChanged(now.first, now.second);
    });
}

std::optional<NowPlaying> PlayerApi::current() const {
    if (const auto now = player_->current()) {
        const Track& t = *now->second.track;
        return NowPlaying{t.uri, t.displayTitle(), t.artist, t.album, t.durationMs};
    }
    const auto& info = controller_->track();
    if (!info) return std::nullopt;
    return NowPlaying{info->uri, info->tags.title, info->tags.artist, info->tags.album,
                      info->durationMs > 0 ? std::optional<qint64>(info->durationMs) : std::nullopt};
}

std::optional<qint64> PlayerApi::durationMs() const {
    const qint64 duration = controller_->duration();
    return duration > 0 ? std::optional<qint64>(duration) : std::nullopt;
}

void PlayerApi::setVolume(double volume) { controller_->setVolume(std::clamp(volume, 0.0, 1.0)); }

std::optional<PlayTarget> PlayerApi::firstOfActive() const {
    // Kad ništa nije izabrano, Play kreće od prve pesme prikazane plejliste (kao dugme Play).
    const PlaylistPtr active = playlists_ != nullptr ? playlists_->active() : nullptr;
    if (!active || active->isEmpty()) return std::nullopt;
    return PlayTarget{active, active->at(0).entryId};
}

void PlayerApi::play() {
    if (controller_->state() == PlaybackState::Paused) {
        controller_->play();
    } else if (controller_->state() == PlaybackState::Stopped) {
        player_->togglePlayPause([this] { return firstOfActive(); });
    }
}

void PlayerApi::togglePlayPause() { player_->togglePlayPause([this] { return firstOfActive(); }); }

void PlayerApi::setRepeat(const QString& mode) {
    if (mode != u"off" && mode != u"playlist" && mode != u"track") {
        throw std::invalid_argument("repeat must be one of off, playlist, track");
    }
    player_->setRepeat(repeatModeFromName(mode));
}

void PlayerApi::playUri(const QString& raw) {
    PlaylistPtr target = playlists_ != nullptr ? playlists_->active() : nullptr;
    if (!target && playlists_ != nullptr) target = playlists_->newPlaylist();
    if (!target) return;
    const TrackPtr track = Track::fromUri(raw);
    for (const PlaylistEntry& entry : target->entries()) {
        if (entry.track->uri == track->uri) {
            player_->playEntry(target, entry.entryId);
            return;
        }
    }
    const EntryList added = target->addTracks({track});
    if (!added.isEmpty()) player_->playEntry(target, added.first().entryId);
}

}  // namespace aw
