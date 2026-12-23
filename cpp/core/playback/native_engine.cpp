// cpp/core/playback/native_engine.cpp
#include <algorithm>
#include <stdexcept>

#include "playback/audio_engine.h"

namespace aw {

namespace {

std::string utf8(const QString& s) { return s.toStdString(); }
QString qs(const std::string& s) { return QString::fromStdString(s); }

}  // namespace

NativeAudioEngine::NativeAudioEngine(const NativeEngineOptions& options) {
    EngineConfig config;
    config.backend = utf8(options.backend);
    config.device = utf8(options.device);
    config.buffer_ms = options.bufferMs;
    config.output_rate = options.outputRate;
    config.period_ms = options.periodMs;
    config.direct = options.direct;
    config.alsa_hw = utf8(options.alsaHw);
    config.reconnect_attempts = options.reconnectAttempts;
    config.reconnect_delay_ms = options.reconnectDelayMs;
    config.http_retry_max_s = options.httpRetryMaxS;
    try {
        engine_ = std::make_unique<Engine>(config);
    } catch (const std::exception& e) {
        throw EngineUnavailableError(std::string("Audio output cannot be opened: ") + e.what());
    }
}

NativeAudioEngine::~NativeAudioEngine() = default;

void NativeAudioEngine::open(const QString& uri, quint64 requestId, bool autoplay) {
    engine_->open(utf8(uri), requestId, autoplay);
}
void NativeAudioEngine::enqueueNext(const QString& uri, quint64 requestId, bool allowCrossfade) {
    engine_->enqueue_next(utf8(uri), requestId, allowCrossfade);
}
void NativeAudioEngine::clearNext() { engine_->clear_next(); }
void NativeAudioEngine::play() { engine_->play(); }
void NativeAudioEngine::pause() { engine_->pause(); }
void NativeAudioEngine::stop() { engine_->stop(); }
void NativeAudioEngine::seek(qint64 ms) { engine_->seek(ms); }
void NativeAudioEngine::setVolume(double linearGain) { engine_->set_volume(static_cast<float>(linearGain)); }
void NativeAudioEngine::setMuted(bool muted) { engine_->set_muted(muted); }
void NativeAudioEngine::setDevice(const QString& name) { engine_->set_device(utf8(name)); }

void NativeAudioEngine::setEqualizer(bool enabled, double preampDb, const eq::Gains& gainsDb) {
    EqSettings settings;
    settings.enabled = enabled;
    settings.preamp_db = static_cast<float>(preampDb);
    for (int i = 0; i < EqSettings::kBands; ++i) {
        settings.gains_db[static_cast<size_t>(i)] = i < gainsDb.size() ? static_cast<float>(gainsDb[i]) : 0.0f;
    }
    engine_->set_equalizer(settings);
}

void NativeAudioEngine::setReplayGain(const ReplayGainSettings& settings) { engine_->set_replaygain(settings); }
void NativeAudioEngine::setCrossfade(const CrossfadeSettings& settings) { engine_->set_crossfade(settings); }
void NativeAudioEngine::setStereoWidth(double width) { engine_->set_stereo_width(static_cast<float>(width)); }
OutputLevel NativeAudioEngine::outputLevel() { return engine_->output_level(); }

PlaybackState NativeAudioEngine::state() const { return engine_->state(); }
qint64 NativeAudioEngine::positionMs() const { return engine_->position_ms(); }
qint64 NativeAudioEngine::durationMs() const { return engine_->duration_ms(); }
bool NativeAudioEngine::seekable() const { return engine_->seekable(); }

std::optional<EngineTrackInfo> NativeAudioEngine::currentTrack() const {
    const auto info = engine_->current_track();
    if (!info) return std::nullopt;
    const TrackFormat& f = info->format;
    EngineTrackInfo out;
    out.requestId = info->request_id;
    out.uri = qs(info->uri);
    out.durationMs = info->duration_ms;
    out.seekable = info->seekable;
    out.format = StreamFormat{qs(f.codec), f.sample_rate, f.channels, f.bitrate, f.bits_per_sample};
    out.tags = TrackTags{qs(f.title), qs(f.artist), qs(f.album), qs(f.station)};
    out.streamTitle = qs(info->stream_title);
    out.replayGainTags = f.replaygain;
    out.replayGain = AppliedReplayGain{info->replaygain.db, qs(info->replaygain.source)};
    return out;
}

QList<EngineEvent> NativeAudioEngine::pollEvents() {
    QList<EngineEvent> out;
    for (const Event& e : engine_->poll_events()) out.append(EngineEvent{e.type, e.request_id, e.value, qs(e.text)});
    return out;
}

QList<OutputDevice> NativeAudioEngine::devices() const {
    QList<OutputDevice> out;
    for (const DeviceInfo& d : engine_->devices()) out.append(OutputDevice{qs(d.name), d.is_default});
    return out;
}

QString NativeAudioEngine::deviceName() const { return qs(engine_->device_name()); }
QString NativeAudioEngine::backendName() const { return qs(engine_->backend_name()); }
void NativeAudioEngine::shutdown() { engine_->shutdown(); }

}  // namespace aw
