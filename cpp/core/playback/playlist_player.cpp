// cpp/core/playback/playlist_player.cpp
#include "playlist_player.h"

#include <algorithm>

#include "playlist/availability.h"

namespace aw {

PlaylistPlayer::PlaylistPlayer(PlaybackController* controller, std::optional<unsigned> seed, QObject* parent)
    : QObject(parent), controller_(controller), queue_(seed) {
    connect(&queue_, &PlaybackQueue::changed, this, &PlaylistPlayer::onQueueChanged);
    connect(controller, &PlaybackController::trackFinished, this, &PlaylistPlayer::onTrackFinished);
    connect(controller, &PlaybackController::trackChanged, this, &PlaylistPlayer::onTrackInfo);
    connect(controller, &PlaybackController::stateChanged, this, [this](PlaybackState) { syncNext(); });
    // Uključen/isključen crossfade menja način prelaza već pripremljene sledeće pesme.
    connect(controller, &PlaybackController::audioEffectsChanged, this, &PlaylistPlayer::syncNext);
}

void PlaylistPlayer::setStopAfterCurrent(bool enabled) {
    if (enabled == stopAfterCurrent_) return;
    stopAfterCurrent_ = enabled;
    emit stopAfterCurrentChanged(enabled);
    syncNext();
}

std::optional<std::pair<PlaylistPtr, PlaylistEntry>> PlaylistPlayer::current() const {
    const PlaylistEntry* entry = queue_.currentEntry();
    if (!entry || !queue_.playlist()) return std::nullopt;
    return std::make_pair(queue_.playlist(), *entry);
}

// ---- komande -------------------------------------------------------------------

void PlaylistPlayer::playEntry(const PlaylistPtr& playlist, int entryId) {
    failures_ = 0;
    queue_.jump(playlist, entryId);
    startCurrent();
}

void PlaylistPlayer::playSelection(const PlaylistPtr& playlist, const QList<int>& entryIds) {
    if (entryIds.isEmpty()) return;
    QList<Target> rest;
    for (qsizetype i = 1; i < entryIds.size(); ++i) rest.append(Target{playlist, entryIds[i]});
    queue_.enqueue(rest, true);
    playEntry(playlist, entryIds.first());
}

void PlaylistPlayer::playNext(const PlaylistPtr& playlist, const QList<int>& entryIds) {
    QList<Target> targets;
    for (int id : entryIds) targets.append(Target{playlist, id});
    queue_.enqueue(targets, true);
}

void PlaylistPlayer::addToQueue(const PlaylistPtr& playlist, const QList<int>& entryIds) {
    QList<Target> targets;
    for (int id : entryIds) targets.append(Target{playlist, id});
    queue_.enqueue(targets);
}

void PlaylistPlayer::setCurrent(const PlaylistPtr& playlist, int entryId) {
    queue_.jump(playlist, entryId);
    emit currentEntryChanged(playlist, entryId);
}

bool PlaylistPlayer::next() {
    if (!queue_.takeNext(false)) return false;
    failures_ = 0;
    startCurrent();
    return true;
}

bool PlaylistPlayer::previous() {
    if (!queue_.takePrevious()) return false;
    failures_ = 0;
    startCurrent();
    return true;
}

void PlaylistPlayer::togglePlayPause(const std::function<std::optional<PlayTarget>()>& fallback) {
    const PlaybackState state = controller_->state();
    if (state == PlaybackState::Playing || state == PlaybackState::Paused || state == PlaybackState::Opening) {
        controller_->togglePlayPause();
        return;
    }
    if (const auto now = current()) {
        playEntry(now->first, now->second.entryId);
        return;
    }
    if (fallback) {
        if (const auto target = fallback()) playEntry(target->first, target->second);
    }
}

void PlaylistPlayer::stop() {
    request_.reset();
    pending_.reset();
    controller_->stop();
}

// ---- interno ---------------------------------------------------------------------

void PlaylistPlayer::startCurrent() {
    const auto now = current();
    if (!now) return;
    pending_.reset();   // novo otvaranje briše i pripremljenu sledeću u engine-u
    request_ = controller_->playUri(now->second.track->uri);
    emit currentEntryChanged(now->first, now->second.entryId);
    syncNext();
}

void PlaylistPlayer::onQueueChanged() {
    controller_->setShuffleHint(queue_.shuffle());   // „auto“ ReplayGain: album ili pesma
    emit queueChanged();
    syncNext();
}

void PlaylistPlayer::syncNext() {
    // Usklađuje pripremljenu gapless/crossfade pesmu sa onim što red trenutno kaže da sledi.
    if (syncing_) return;
    syncing_ = true;
    std::optional<NextStep> desired;
    const PlaybackState state = controller_->state();
    if (request_ && !stopAfterCurrent_ && (state == PlaybackState::Playing || state == PlaybackState::Paused)) {
        desired = queue_.peekNext(true);
    }
    bool overlap = false;
    if (desired) {
        const auto now = current();
        const Track* from = now ? now->second.track.get() : nullptr;
        overlap = crossfadeAllowed(controller_->crossfade(), from, *desired->target.entry().track);
    }
    if (!(pending_ && desired && *desired == pending_->step && overlap == pending_->overlap)) {
        if (pending_) {
            controller_->clearNext(pending_->requestId);
            pending_.reset();
        }
        if (desired) {
            const QString uri = desired->target.entry().track->uri;
            pending_ = Pending{controller_->enqueueNext(uri, overlap), *desired, overlap};
        }
    }
    syncing_ = false;
}

void PlaylistPlayer::onTrackInfo(const EngineTrackInfo& info) {
    if (pending_ && info.requestId == pending_->requestId) {
        // Engine je bez pauze prešao na pripremljenu pesmu.
        const Pending pending = *pending_;
        pending_.reset();
        request_ = pending.requestId;
        failures_ = 0;
        if (pending.step.target.valid()) queue_.apply(pending.step);
        emit currentEntryChanged(pending.step.target.playlist, pending.step.target.entryId);
        syncNext();
    }
    if (request_ && info.requestId == *request_) updateMetadata(info);
}

void PlaylistPlayer::updateMetadata(const EngineTrackInfo& info) {
    // Dopunjuje metapodatke pesme koja upravo svira (tagovi iz engine-a, kad keš još nije stigao).
    const auto now = current();
    if (!now) return;
    const auto& [playlist, entry] = *now;
    Track& track = *entry.track;
    if (track.isStream()) {
        // Radio: tagovi streama opisuju trenutnu pesmu ili stanicu, ne stavku plejliste.
        // Popunjava se samo ime koje nedostaje (icy-name).
        if (track.title.isEmpty() && !info.tags.station.isEmpty()) {
            track.title = info.tags.station;
            emit entryUpdated(playlist, entry.entryId);
        }
        return;
    }
    bool changed = false;
    const auto fill = [&changed](QString& field, const QString& value) {
        if (!value.isEmpty() && field != value) {
            field = value;
            changed = true;
        }
    };
    fill(track.title, info.tags.title);
    fill(track.artist, info.tags.artist);
    fill(track.album, info.tags.album);
    if (info.durationMs > 0 && track.durationMs != info.durationMs) {
        track.durationMs = info.durationMs;
        changed = true;
    }
    if (!info.format.codec.isEmpty() && track.codec.isEmpty()) {
        track.codec = info.format.codec;
        track.sampleRate = info.format.sampleRate ? std::optional<int>(info.format.sampleRate) : std::nullopt;
        track.channels = info.format.channels ? std::optional<int>(info.format.channels) : std::nullopt;
        track.bitrate = info.format.bitrate ? std::optional<int>(static_cast<int>(info.format.bitrate)) : std::nullopt;
    }
    if (changed) emit entryUpdated(playlist, entry.entryId);
}

void PlaylistPlayer::markIfMissing(const std::optional<Target>& target) {
    if (!target || !target->valid()) return;
    Track& track = *target->entry().track;
    if (!track.isStream() && !isRegularFile(track.uri)) {
        track.available = false;
        emit trackUnavailable(target->playlist, target->entryId);
    }
}

void PlaylistPlayer::onTrackFinished(quint64 requestId, int reason) {
    if (pending_ && requestId == pending_->requestId) {
        // Pripremljena sledeća nije mogla da se otvori; trenutna svira do kraja, pa se posle
        // nje sledeća bira na uobičajen način (i preskače neispravnu).
        const Target target = pending_->step.target;
        pending_.reset();
        markIfMissing(target);
        return;
    }
    if (!request_ || requestId != *request_) return;
    const bool finished = reason == static_cast<int>(EndReason::Finished);
    if (pending_ && finished) return;   // engine nastavlja pripremljenom pesmom; preuzima se u onTrackInfo
    request_.reset();
    if (finished) {
        failures_ = 0;
        if (stopAfterCurrent_) {
            setStopAfterCurrent(false);
            return;
        }
    } else {
        ++failures_;
        markIfMissing(queue_.currentTarget());
        const PlaylistPtr playlist = queue_.playlist();
        if (failures_ >= std::max(playlist ? playlist->size() : 1, 1)) return;   // nijedna pesma ne može da se pusti
    }
    if (queue_.takeNext(true)) startCurrent();
}

}  // namespace aw
