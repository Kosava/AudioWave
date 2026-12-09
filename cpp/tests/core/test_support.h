// cpp/tests/core/test_support.h
// Pomoćni alati za testove jezgra: lažni engine, plejliste od slova, WAV fajlovi, privremeni folderi.
#pragma once

#include <cmath>

#include <QCoreApplication>
#include <QDataStream>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <QTest>
#include <QVariant>

#include "playback/audio_engine.h"
#include "playlist/playlist.h"

namespace aw::test {

// ---- lažni engine ------------------------------------------------------------------

struct Call {
    QString name;
    QVariantList args;
};

// Beleži pozive i dozvoljava testu da ubaci događaje engine-a (kao tests/fakes.py).
class FakeAudioEngine : public AudioEngine {
public:
    QList<Call> calls;
    QList<EngineEvent> events;
    qint64 position = 0;
    std::optional<EngineTrackInfo> track;
    bool shutDown = false;
    ReplayGainSettings replayGain;
    CrossfadeSettings crossfade;
    double stereoWidth = 1.0;
    OutputLevel level;   // sledeći outputLevel() vraća ovo (pa se briše, kao pravi engine)

    void push(EventType type, quint64 requestId = 0, qint64 value = 0, const QString& text = {}) {
        events.append(EngineEvent{type, requestId, value, text});
    }
    // Simulira uspešno otvaranje: TrackStarted + StateChanged(Playing).
    void startTrack(quint64 requestId, const QString& uri, qint64 duration = 180'000, bool seekable_ = true,
                    const QString& title = {}, const QString& artist = {}, const QString& album = {}) {
        track = EngineTrackInfo{requestId, uri, duration, seekable_, StreamFormat{QStringLiteral("flac"), 44100, 2, 900'000, 16},
                                TrackTags{title, artist, album, {}}, {}, {}, {}};
        push(EventType::TrackStarted, requestId, duration);
        setState(PlaybackState::Playing, requestId);
    }
    void finishTrack(quint64 requestId, EndReason reason = EndReason::Finished) {
        push(EventType::TrackEnded, requestId, static_cast<qint64>(reason));
        track.reset();
        setState(PlaybackState::Stopped, requestId);
    }
    void setState(PlaybackState state, quint64 requestId = 0) {
        state_ = state;
        push(EventType::StateChanged, requestId, static_cast<qint64>(state));
    }
    std::optional<Call> lastCall(const QString& name) const {
        for (auto it = calls.crbegin(); it != calls.crend(); ++it) {
            if (it->name == name) return *it;
        }
        return std::nullopt;
    }
    QStringList uris(const QString& name) const {
        QStringList out;
        for (const Call& c : calls) {
            if (c.name == name) out.append(c.args.at(0).toString());
        }
        return out;
    }
    int count(const QString& name) const {
        int n = 0;
        for (const Call& c : calls) n += c.name == name;
        return n;
    }

    void open(const QString& uri, quint64 requestId, bool autoplay) override {
        calls.append({QStringLiteral("open"), {uri, requestId, autoplay}});
    }
    void enqueueNext(const QString& uri, quint64 requestId, bool allowCrossfade) override {
        calls.append({QStringLiteral("enqueue_next"), {uri, requestId, allowCrossfade}});
    }
    void clearNext() override { calls.append({QStringLiteral("clear_next"), {}}); }
    void play() override { calls.append({QStringLiteral("play"), {}}); }
    void pause() override { calls.append({QStringLiteral("pause"), {}}); }
    void stop() override { calls.append({QStringLiteral("stop"), {}}); }
    void seek(qint64 ms) override {
        calls.append({QStringLiteral("seek"), {ms}});
        position = ms;   // kao pravi engine: pozicija odmah prati premotavanje
    }
    void setVolume(double gain) override { calls.append({QStringLiteral("set_volume"), {gain}}); }
    void setMuted(bool muted) override { calls.append({QStringLiteral("set_muted"), {muted}}); }
    void setDevice(const QString& name) override { calls.append({QStringLiteral("set_device"), {name}}); }
    void setEqualizer(bool enabled, double preamp, const eq::Gains& gains) override {
        QVariantList g;
        for (double v : gains) g.append(std::round(v * 100.0) / 100.0);
        calls.append({QStringLiteral("set_equalizer"), {enabled, std::round(preamp * 100.0) / 100.0, g}});
    }
    void setReplayGain(const ReplayGainSettings& settings) override {
        replayGain = settings;
        calls.append({QStringLiteral("set_replaygain"), {static_cast<int>(settings.mode), settings.preamp_db}});
    }
    void setCrossfade(const CrossfadeSettings& settings) override {
        crossfade = settings;
        calls.append({QStringLiteral("set_crossfade"), {settings.auto_ms, settings.manual_ms}});
    }
    void setStereoWidth(double width) override {
        stereoWidth = width;
        calls.append({QStringLiteral("set_stereo_width"), {width}});
    }
    OutputLevel outputLevel() override {
        const OutputLevel out = level;
        level = {};
        return out;
    }
    PlaybackState state() const override { return state_; }
    qint64 positionMs() const override { return position; }
    qint64 durationMs() const override { return track ? track->durationMs : -1; }
    bool seekable() const override { return track && track->seekable; }
    std::optional<EngineTrackInfo> currentTrack() const override { return track; }
    QList<EngineEvent> pollEvents() override {
        QList<EngineEvent> out;
        out.swap(events);
        return out;
    }
    QList<OutputDevice> devices() const override { return {OutputDevice{QStringLiteral("Fake Output"), true}}; }
    QString deviceName() const override { return QStringLiteral("Fake Output"); }
    QString backendName() const override { return QStringLiteral("fake"); }
    void shutdown() override {
        calls.append({QStringLiteral("shutdown"), {}});
        shutDown = true;
    }

private:
    PlaybackState state_ = PlaybackState::Stopped;
};

// ---- plejliste ---------------------------------------------------------------------

inline TrackPtr track(const QString& uri, const QString& title = {}) {
    TrackPtr t = Track::fromUri(uri);
    t->title = title;
    return t;
}

// Plejlista sa po jednom pesmom za svako slovo; naslov pesme je to slovo.
inline PlaylistPtr makePlaylist(const QString& letters = QStringLiteral("abcdef"), const QString& name = QStringLiteral("Test")) {
    TrackList tracks;
    for (QChar c : letters) tracks.append(track(QStringLiteral("/music/%1.flac").arg(c), QString(c)));
    return Playlist::fromTracks(name, tracks);
}

inline QString titles(const Playlist& playlist) {
    QString out;
    for (const PlaylistEntry& e : playlist.entries()) out += e.track->title.isEmpty() ? QStringLiteral("?") : e.track->title;
    return out;
}

inline QList<int> idsFor(const Playlist& playlist, const QString& letters) {
    QHash<QString, int> byTitle;
    for (const PlaylistEntry& e : playlist.entries()) byTitle.insert(e.track->title, e.entryId);
    QList<int> ids;
    for (QChar c : letters) ids.append(byTitle.value(QString(c)));
    return ids;
}

inline int idOf(const Playlist& playlist, QChar letter) { return idsFor(playlist, QString(letter)).first(); }

inline QSet<int> setOf(const QList<int>& ids) { return QSet<int>(ids.begin(), ids.end()); }

// ---- fajlovi -----------------------------------------------------------------------

inline QString touch(const QString& path, const QByteArray& content = {}) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) qFatal("cannot create test file");
    f.write(content);
    return path;
}

inline QString readText(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QString::fromUtf8(f.readAll());
}

// 16-bitni stereo sinusni WAV.
inline QString writeWav(const QString& path, double seconds, int rate = 44100, double freq = 440.0) {
    const quint32 frames = static_cast<quint32>(seconds * rate);
    const quint32 dataBytes = frames * 4;
    QByteArray bytes;
    QDataStream s(&bytes, QIODevice::WriteOnly);
    s.setByteOrder(QDataStream::LittleEndian);
    s.writeRawData("RIFF", 4);
    s << quint32(36 + dataBytes);
    s.writeRawData("WAVEfmt ", 8);
    s << quint32(16) << quint16(1) << quint16(2) << quint32(rate) << quint32(rate * 4) << quint16(4) << quint16(16);
    s.writeRawData("data", 4);
    s << dataBytes;
    for (quint32 i = 0; i < frames; ++i) {
        const auto v = static_cast<qint16>(std::sin(2.0 * M_PI * freq * i / rate) * 12000.0);
        s << v << v;
    }
    return touch(path, bytes);
}

// Čeka uslov uz obradu događaja (QTRY_VERIFY bez makroa, za lambde).
template <class Predicate>
bool waitUntil(Predicate predicate, int timeoutMs = 5000) {
    QElapsedTimer timer;
    timer.start();
    while (!predicate()) {
        if (timer.elapsed() > timeoutMs) return false;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QTest::qWait(2);
    }
    return true;
}

}  // namespace aw::test
