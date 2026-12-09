// cpp/core/playback/controller.cpp
#include "controller.h"

#include <algorithm>
#include <cmath>

#include "util/log.h"

namespace aw {

double perceivedToGain(double volume) {
    const double v = std::clamp(volume, 0.0, 1.0);
    return v * v * v;
}

PlaybackController::PlaybackController(AudioEngine* engine, QObject* parent, int pollIntervalMs)
    : QObject(parent),
      engine_(engine),
      fastMs_(pollIntervalMs),
      idleMs_(std::max(pollIntervalMs, kIdlePollIntervalMs)) {
    clock_.start();
    engine_->setVolume(perceivedToGain(volume_));
    // Dok nešto svira, red događaja se prazni ~30 puta u sekundi; kad je plejer zaustavljen
    // ili pauziran, retko (manje buđenja procesora). Svaka komanda vraća brz ritam.
    timer_.setInterval(pollIntervalMs);
    connect(&timer_, &QTimer::timeout, this, &PlaybackController::poll);
    timer_.start();
}

PlaybackController::~PlaybackController() { shutdown(); }

void PlaybackController::ownEngine(std::unique_ptr<AudioEngine> engine) {
    engine_ = engine.get();
    owned_ = std::move(engine);
}

bool PlaybackController::seekable() const {
    return track_ && track_->seekable && duration_ > 0 && state_ != PlaybackState::Stopped;
}

void PlaybackController::setEqualizer(const eq::EqState& state) {
    equalizer_ = state;
    engine_->setEqualizer(state.enabled, state.effectivePreamp(), state.gainsDb);
    emit equalizerChanged();
}

void PlaybackController::setReplayGain(const ReplayGainOptions& options) {
    ReplayGainOptions o = options;
    if (!replayGainModes().contains(o.mode)) o.mode = QStringLiteral("off");
    replayGain_ = o;
    engine_->setReplayGain(toEngineSettings(replayGain_, shuffle_));
    // Engine primenjuje novu vrednost na sledeći blok zvuka; podaci o pesmi se osveže malo kasnije.
    QTimer::singleShot(150, this, [this] {
        if (!track_) return;
        const auto info = engine_->currentTrack();
        if (info && info->requestId == track_->requestId) track_->replayGain = info->replayGain;
    });
    emit audioEffectsChanged();
}

void PlaybackController::setShuffleHint(bool shuffle) {
    if (shuffle == shuffle_) return;
    shuffle_ = shuffle;
    if (replayGain_.mode == u"auto") setReplayGain(replayGain_);
}

void PlaybackController::setCrossfade(const CrossfadeOptions& options) {
    crossfade_ = options;
    engine_->setCrossfade(toEngineSettings(crossfade_));
    emit audioEffectsChanged();
}

OutputLevel PlaybackController::outputLevel() {
    const qint64 t = now();
    if (t - levelAtMs_ >= kLevelWindowMs) {
        level_ = engine_->outputLevel();
        levelAtMs_ = t;
    }
    return level_;
}

void PlaybackController::setStereoWidth(double width) {
    if (!std::isfinite(width)) width = 1.0;
    stereoWidth_ = std::clamp(width, 0.0, 3.0);
    engine_->setStereoWidth(stereoWidth_);
    emit audioEffectsChanged();
}

// ---- komande ---------------------------------------------------------------

quint64 PlaybackController::playUri(const QString& uri) {
    wake();
    const quint64 requestId = nextId_++;
    live_.clear();
    live_.insert(requestId, uri);
    currentId_ = requestId;
    lastUri_ = uri;
    engine_->open(uri, requestId, true);
    return requestId;
}

quint64 PlaybackController::enqueueNext(const QString& uri, bool allowCrossfade) {
    wake();
    const quint64 requestId = nextId_++;
    live_.insert(requestId, uri);
    engine_->enqueueNext(uri, requestId, allowCrossfade);
    return requestId;
}

void PlaybackController::clearNext(std::optional<quint64> requestId) {
    wake();
    if (requestId) live_.remove(*requestId);
    engine_->clearNext();
}

void PlaybackController::play() {
    wake();
    if (state_ == PlaybackState::Paused) engine_->play();
    else if (state_ == PlaybackState::Stopped && !lastUri_.isEmpty()) playUri(lastUri_);
}

void PlaybackController::pause() {
    wake();
    if (state_ == PlaybackState::Playing) engine_->pause();
}

void PlaybackController::togglePlayPause() {
    wake();
    if (state_ == PlaybackState::Playing) pause();
    else play();
}

void PlaybackController::stop() {
    wake();
    engine_->stop();
}

void PlaybackController::seek(qint64 ms) {
    wake();
    if (!seekable()) return;
    ms = std::clamp<qint64>(ms, 0, std::max<qint64>(duration_ - 1, 0));
    engine_->seek(ms);
    setPosition(ms);   // odmah, da se klizač ne vrati na staru poziciju
}

void PlaybackController::seekRelative(qint64 deltaMs) { seek(position_ + deltaMs); }

void PlaybackController::setVolume(double volume) {
    if (!std::isfinite(volume)) return;
    volume = std::clamp(volume, 0.0, 1.0);
    engine_->setVolume(perceivedToGain(volume));
    if (volume != volume_) {
        volume_ = volume;
        emit volumeChanged(volume);
    }
}

void PlaybackController::setMuted(bool muted) {
    engine_->setMuted(muted);
    if (muted != muted_) {
        muted_ = muted;
        emit mutedChanged(muted);
    }
}

void PlaybackController::toggleMute() { setMuted(!muted_); }

void PlaybackController::setOutputDevice(const QString& name) {
    wake();
    engine_->setDevice(name);
}

void PlaybackController::shutdown() {
    if (shutDown_) return;
    shutDown_ = true;
    timer_.stop();
    engine_->shutdown();
}

// ---- obrada događaja ---------------------------------------------------------

void PlaybackController::wake() {
    // Komanda: odgovor engine-a stiže uskoro, pa se red prazni brzo bar još sekundu.
    fastUntilMs_ = now() + 1000;
    if (timer_.interval() != fastMs_ && !shutDown_) timer_.setInterval(fastMs_);
}

void PlaybackController::poll() {
    const QList<EngineEvent> events = engine_->pollEvents();
    for (const EngineEvent& event : events) handle(event);
    const bool quiet = events.isEmpty() && (state_ == PlaybackState::Stopped || state_ == PlaybackState::Paused) &&
                       now() > fastUntilMs_;
    const int wanted = quiet ? idleMs_ : fastMs_;
    if (timer_.interval() != wanted && !shutDown_) timer_.setInterval(wanted);
    if (state_ == PlaybackState::Playing || state_ == PlaybackState::Paused) {
        // Događaji se proveravaju često (brz odziv), a pozicija ~10 puta u sekundi:
        // dovoljno za sat i progress bar, a prozor se ređe iscrtava.
        const qint64 t = now();
        if (t - positionPolledMs_ >= kPositionIntervalMs || !events.isEmpty()) {
            positionPolledMs_ = t;
            setPosition(engine_->positionMs());
        }
    }
}

void PlaybackController::handle(const EngineEvent& event) {
    const EventType kind = event.type;
    if (kind == EventType::StateChanged) {
        setState(static_cast<PlaybackState>(event.value));
        return;
    }
    if (kind == EventType::DeviceChanged) {
        emit deviceChanged(event.text);
        return;
    }
    if (kind == EventType::Error && event.requestId == 0) {
        qCCritical(lcPlayback).noquote() << "audio output error:" << event.text;
        emit errorOccurred(QString(), event.text);
        return;
    }

    const auto live = live_.constFind(event.requestId);
    if (live == live_.cend()) return;   // događaj za zastareli zahtev
    const QString uri = live.value();

    switch (kind) {
    case EventType::TrackStarted: {
        currentId_ = event.requestId;
        auto info = engine_->currentTrack();
        if (!info || info->requestId != event.requestId) {
            info = EngineTrackInfo{};
            info->requestId = event.requestId;
            info->uri = uri;
            info->durationMs = event.value;
        }
        track_ = info;
        setStreamTitle(info->streamTitle);
        emit trackChanged(*info);
        setDuration(info->durationMs);
        setPosition(0);
        break;
    }
    case EventType::DurationKnown:
        if (event.requestId == currentId_) setDuration(event.value);
        break;
    case EventType::Seeked:
        if (event.requestId == currentId_) {
            setPosition(event.value);
            emit seeked(event.value);
        }
        break;
    case EventType::Error:
        qCWarning(lcPlayback).noquote() << "cannot play" << uri + u':' << event.text;
        emit errorOccurred(uri, event.text);
        break;
    case EventType::StreamTitle:
        if (event.requestId == currentId_) setStreamTitle(event.text);
        break;
    case EventType::Reconnecting:
        if (event.requestId == currentId_) {
            if (event.value) {
                qCWarning(lcPlayback).noquote() << "stream" << uri << QStringLiteral("dropped (") + event.text + QStringLiteral(");")
                                                << "reconnect attempt" << event.value;
            } else {
                qCInfo(lcPlayback).noquote() << "stream" << uri << "reconnected";
            }
            emit reconnecting(static_cast<int>(event.value), event.text);
        }
        break;
    case EventType::TrackEnded:
        live_.remove(event.requestId);
        if (event.requestId == currentId_) {
            setPosition(0);
            setStreamTitle(QString());
        }
        emit trackFinished(event.requestId, static_cast<int>(event.value));
        break;
    default:
        break;
    }
}

void PlaybackController::setState(PlaybackState state) {
    if (state != state_) {
        state_ = state;
        if (state == PlaybackState::Stopped) setStreamTitle(QString());
        emit stateChanged(state);
    }
}

void PlaybackController::setPosition(qint64 ms) {
    if (ms != position_) {
        position_ = ms;
        emit positionChanged(ms);
    }
}

void PlaybackController::setStreamTitle(const QString& title) {
    if (title != streamTitle_) {
        streamTitle_ = title;
        emit streamTitleChanged(title);
    }
}

void PlaybackController::setDuration(qint64 ms) {
    if (ms != duration_) {
        duration_ = ms;
        emit durationChanged(ms);
    }
}

}  // namespace aw
