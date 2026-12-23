// cpp/core/playback/controller.h
// PlaybackController: jedina tačka preko koje GUI upravlja reprodukcijom.
//
// Prevodi korisničke namere u komande engine-a, prazni red događaja engine-a QTimer-om i
// ponovo ih emituje kao Qt signale. Svaki `open` dobija jedinstven requestId; događaji za
// zastarele zahteve (npr. kasni TRACK_ENDED posle brzog klika na drugu pesmu) se ignorišu.
#pragma once

#include <memory>
#include <optional>

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QString>
#include <QTimer>

#include "playback/audio_effects.h"
#include "playback/audio_engine.h"
#include "playback/equalizer_curve.h"

namespace aw {

// Pozicija klizača (0..1) → linearno pojačanje; kubna kriva prati percepciju glasnoće.
double perceivedToGain(double volume);

class PlaybackController : public QObject {
    Q_OBJECT

public:
    static constexpr int kPollIntervalMs = 33;
    static constexpr int kIdlePollIntervalMs = 250;
    static constexpr qint64 kPositionIntervalMs = 100;
    static constexpr qint64 kSeekStepMs = 5000;

    // Kontroler ne preuzima vlasništvo nad engine-om (vidi `ownEngine`).
    explicit PlaybackController(AudioEngine* engine, QObject* parent = nullptr, int pollIntervalMs = kPollIntervalMs);
    ~PlaybackController() override;
    // Kontroler briše engine u destruktoru (posle shutdown()).
    void ownEngine(std::unique_ptr<AudioEngine> engine);

    // ---- stanje --------------------------------------------------------
    Engine* captureEngine() const { return engine_->captureEngine(); }
    PlaybackState state() const { return state_; }
    qint64 position() const { return position_; }
    qint64 duration() const { return duration_; }
    const std::optional<EngineTrackInfo>& track() const { return track_; }
    QString streamTitle() const { return streamTitle_; }   // „sada svira“ sa internet radija ("" ako ga nema)
    double volume() const { return volume_; }
    bool muted() const { return muted_; }
    bool seekable() const;
    QString lastUri() const { return lastUri_; }
    std::optional<quint64> currentRequestId() const { return currentId_; }
    const eq::EqState& equalizer() const { return equalizer_; }
    // Ekvilajzer u engine-u; menja se odmah (u sledećem audio periodu, bez pucketanja).
    void setEqualizer(const eq::EqState& state);
    // ReplayGain, crossfade i ExtraStereo (vidi audio_effects.h).
    const ReplayGainOptions& replayGain() const { return replayGain_; }
    void setReplayGain(const ReplayGainOptions& options);
    // Shuffle menja „auto“ ReplayGain (album ↔ pesma); PlaylistPlayer ga javlja.
    void setShuffleHint(bool shuffle);
    const CrossfadeOptions& crossfade() const { return crossfade_; }
    void setCrossfade(const CrossfadeOptions& options);
    double stereoWidth() const { return stereoWidth_; }
    void setStereoWidth(double width);   // 1 = bez promene, 0 = mono, do 3
    // Vršni nivo izlaza (za „puls“ progress bara i mini plejera). Više čitalaca koji pitaju
    // ~30 puta u sekundi dobija isti uzorak: engine se pita najviše jednom u kLevelWindowMs.
    OutputLevel outputLevel();
    static constexpr qint64 kLevelWindowMs = 25;
    QString backendName() const { return engine_->backendName(); }
    QString deviceName() const { return engine_->deviceName(); }
    QList<OutputDevice> devices() const { return engine_->devices(); }

    // ---- komande -------------------------------------------------------
    // Pušta fajl ili URL od početka. Vraća requestId zahteva.
    quint64 playUri(const QString& uri);
    // Priprema sledeću pesmu za prelaz bez pauze (gapless) ili preklapanjem (crossfade, ako je
    // uključen i `allowCrossfade`). Vraća njen requestId.
    quint64 enqueueNext(const QString& uri, bool allowCrossfade = true);
    void clearNext(std::optional<quint64> requestId = std::nullopt);
    void play();
    void pause();
    void togglePlayPause();
    void stop();
    void seek(qint64 ms);
    void seekRelative(qint64 deltaMs);
    void setVolume(double volume);
    void setMuted(bool muted);
    void toggleMute();
    void setOutputDevice(const QString& name);
    void shutdown();   // idempotentno

    // Prazni red događaja engine-a (QTimer ga poziva sam; testovi ručno).
    void poll();

    // ---- za testove --------------------------------------------------------
    int pollInterval() const { return timer_.interval(); }
    void expireFastPolling() { fastUntilMs_ = -1; }
    void expirePositionThrottle() { positionPolledMs_ = -kPositionIntervalMs; }
    void expireLevelWindow() { levelAtMs_ = -1'000; }

signals:
    void stateChanged(aw::PlaybackState state);
    void positionChanged(qint64 ms);
    void durationChanged(qint64 ms);                // -1 = nepoznato (npr. radio)
    void trackChanged(const aw::EngineTrackInfo& info);
    void trackFinished(quint64 requestId, int reason);   // EndReason
    void volumeChanged(double volume);              // 0..1 (perceptivno)
    void mutedChanged(bool muted);
    void errorOccurred(const QString& uri, const QString& message);   // uri "" = greška izlaza
    void deviceChanged(const QString& name);
    void streamTitleChanged(const QString& title);  // "" = nepoznato
    void reconnecting(int attempt, const QString& reason);   // pokušaj (0 = ponovo povezan)
    void seeked(qint64 ms);
    void equalizerChanged();
    void audioEffectsChanged();   // ReplayGain, crossfade ili ExtraStereo

private:
    void wake();
    void handle(const EngineEvent& event);
    void setState(PlaybackState state);
    void setPosition(qint64 ms);
    void setStreamTitle(const QString& title);
    void setDuration(qint64 ms);
    qint64 now() const { return clock_.elapsed(); }

    AudioEngine* engine_;
    std::unique_ptr<AudioEngine> owned_;
    quint64 nextId_ = 1;
    QHash<quint64, QString> live_;   // requestId → uri, za zahteve koji nisu zastareli
    std::optional<quint64> currentId_;
    QString lastUri_;
    PlaybackState state_ = PlaybackState::Stopped;
    std::optional<EngineTrackInfo> track_;
    qint64 position_ = 0;
    qint64 duration_ = -1;
    QString streamTitle_;
    double volume_ = 1.0;
    bool muted_ = false;
    bool shutDown_ = false;
    eq::EqState equalizer_;
    ReplayGainOptions replayGain_;
    CrossfadeOptions crossfade_;
    double stereoWidth_ = 1.0;
    bool shuffle_ = false;
    OutputLevel level_;
    qint64 levelAtMs_ = -1'000;

    QElapsedTimer clock_;
    int fastMs_;
    int idleMs_;
    qint64 fastUntilMs_ = -1;
    qint64 positionPolledMs_ = -kPositionIntervalMs;
    QTimer timer_;
};

}  // namespace aw
