// cpp/core/playback/audio_engine.h
// Interfejs audio engine-a koji koristi PlaybackController, i tipovi podataka koje engine vraća.
//
// Pravi engine je aw::Engine (cpp/engine/engine.h, miniaudio + FFmpeg), preko NativeAudioEngine;
// testovi koriste lažni engine koji beleži pozive i ubacuje događaje.
// Enumeracije (PlaybackState, EventType, EndReason) su iste kao u engine.h.
#pragma once

#include <memory>
#include <optional>
#include <stdexcept>

#include <QList>
#include <QMetaType>
#include <QString>

#include "engine.h"
#include "playback/equalizer_curve.h"

namespace aw {

struct EngineEvent {
    EventType type = EventType::StateChanged;
    quint64 requestId = 0;   // 0 = događaj samog engine-a
    qint64 value = 0;
    QString text;
};

struct StreamFormat {
    QString codec;
    int sampleRate = 0;
    int channels = 0;
    qint64 bitrate = 0;      // bitova u sekundi
    int bitsPerSample = 0;
};

struct TrackTags {
    QString title;
    QString artist;
    QString album;
    QString station;         // internet radio: ime stanice (icy-name)
};

// ReplayGain koji engine primenjuje na pesmu.
struct AppliedReplayGain {
    double db = 0.0;
    QString source;          // "track", "album", "untagged" ili "" (ReplayGain isključen)
    bool operator==(const AppliedReplayGain&) const = default;
};

struct EngineTrackInfo {
    quint64 requestId = 0;
    QString uri;
    qint64 durationMs = -1;
    bool seekable = false;
    StreamFormat format;
    TrackTags tags;
    QString streamTitle;     // poslednji naslov sa radija
    ReplayGainInfo replayGainTags;   // vrednosti iz tagova fajla
    AppliedReplayGain replayGain;
};

struct OutputDevice {
    QString name;
    bool isDefault = false;
};

// Kontrolne metode samo zakazuju komandu i odmah se vraćaju; rezultat stiže kao događaj iz pollEvents().
class AudioEngine {
public:
    virtual ~AudioEngine() = default;

    virtual void open(const QString& uri, quint64 requestId, bool autoplay = true) = 0;
    // `allowCrossfade`: sme li se preći preklapanjem (kad je crossfade uključen) ili samo bez pauze.
    virtual void enqueueNext(const QString& uri, quint64 requestId, bool allowCrossfade) = 0;
    virtual void clearNext() = 0;
    virtual void play() = 0;
    virtual void pause() = 0;
    virtual void stop() = 0;
    virtual void seek(qint64 ms) = 0;
    virtual void setVolume(double linearGain) = 0;
    virtual void setMuted(bool muted) = 0;
    virtual void setDevice(const QString& name) = 0;
    virtual void setEqualizer(bool enabled, double preampDb, const eq::Gains& gainsDb) = 0;
    virtual void setReplayGain(const ReplayGainSettings& settings) = 0;
    virtual void setCrossfade(const CrossfadeSettings& settings) = 0;
    virtual void setStereoWidth(double width) = 0;   // 1 = bez promene, 0 = mono, do 3
    // Vršni nivo (0..1, pre jačine zvuka) onoga što je otišlo na izlaz od prethodnog poziva.
    virtual OutputLevel outputLevel() = 0;
    virtual PlaybackState state() const = 0;
    virtual qint64 positionMs() const = 0;
    virtual qint64 durationMs() const = 0;
    virtual bool seekable() const = 0;
    virtual std::optional<EngineTrackInfo> currentTrack() const = 0;
    virtual QList<EngineEvent> pollEvents() = 0;
    virtual QList<OutputDevice> devices() const = 0;
    virtual QString deviceName() const = 0;
    virtual QString backendName() const = 0;
    virtual Engine* captureEngine() { return nullptr; }
    virtual void shutdown() = 0;
};

class EngineUnavailableError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct NativeEngineOptions {
    QString backend = QStringLiteral("auto");   // "auto" ili "null" (bez zvuka, za testove)
    QString device;                             // prazno = podrazumevani uređaj sistema
    int bufferMs = 500;
    int outputRate = 0;
    int periodMs = 0;
    bool direct = false;
    QString alsaHw = QStringLiteral("hw:0,0");
    int reconnectAttempts = 5;
    int reconnectDelayMs = 1000;
    int httpRetryMaxS = 5;
};

// aw::Engine iza AudioEngine interfejsa (std::string ↔ QString, UTF-8).
class NativeAudioEngine : public AudioEngine {
public:
    // Baca EngineUnavailableError ako audio izlaz ne može da se otvori.
    explicit NativeAudioEngine(const NativeEngineOptions& options = {});
    ~NativeAudioEngine() override;
    Engine* captureEngine() override { return engine_.get(); }

    void open(const QString& uri, quint64 requestId, bool autoplay = true) override;
    void enqueueNext(const QString& uri, quint64 requestId, bool allowCrossfade) override;
    void clearNext() override;
    void play() override;
    void pause() override;
    void stop() override;
    void seek(qint64 ms) override;
    void setVolume(double linearGain) override;
    void setMuted(bool muted) override;
    void setDevice(const QString& name) override;
    void setEqualizer(bool enabled, double preampDb, const eq::Gains& gainsDb) override;
    void setReplayGain(const ReplayGainSettings& settings) override;
    void setCrossfade(const CrossfadeSettings& settings) override;
    void setStereoWidth(double width) override;
    OutputLevel outputLevel() override;
    PlaybackState state() const override;
    qint64 positionMs() const override;
    qint64 durationMs() const override;
    bool seekable() const override;
    std::optional<EngineTrackInfo> currentTrack() const override;
    QList<EngineEvent> pollEvents() override;
    QList<OutputDevice> devices() const override;
    QString deviceName() const override;
    QString backendName() const override;
    void shutdown() override;

private:
    std::unique_ptr<Engine> engine_;
};

}  // namespace aw

Q_DECLARE_METATYPE(aw::PlaybackState)
Q_DECLARE_METATYPE(aw::EngineTrackInfo)
