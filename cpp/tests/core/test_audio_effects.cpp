#include "decoder.h"
#include "dsp.h"
#include <QtEndian>
// cpp/tests/core/test_audio_effects.cpp
// ReplayGain, crossfade i ExtraStereo u jezgru (izbori korisnika → engine, pravila za album),
// podešavanja u config.json i talas pesme za progress bar (analiza, keš, servis).
#include <cmath>

#include <QDataStream>
#include <QDir>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "playback/audio_effects.h"
#include "playback/controller.h"
#include "playback/playlist_player.h"
#include "playback/waveform.h"
#include "settings/config.h"
#include "test_support.h"

using namespace aw;
using namespace aw::test;

namespace {

struct Rig {
    FakeAudioEngine engine;
    PlaybackController controller{&engine, nullptr, 10'000};
    PlaylistPlayer player{&controller, 0u};

    quint64 start() {
        const Call call = *engine.lastCall(QStringLiteral("open"));
        const quint64 id = call.args.at(1).toULongLong();
        engine.startTrack(id, call.args.at(0).toString());
        controller.poll();
        return id;
    }
    std::optional<Call> lastQueued() const { return engine.lastCall(QStringLiteral("enqueue_next")); }
};

TrackPtr albumTrack(const QString& path, const QString& album, const QString& albumArtist = {}) {
    TrackPtr t = Track::fromUri(path);
    t->title = QFileInfo(path).baseName();
    t->album = album;
    t->albumArtist = albumArtist;
    return t;
}

// WAV čiji je prvi deo glasan (amplituda `loud`), a drugi tih (`quiet`).
QString writeTwoLevelWav(const QString& path, double seconds, double loud, double quiet) {
    const int rate = 22050;
    const quint32 frames = static_cast<quint32>(seconds * rate);
    QByteArray bytes;
    QDataStream s(&bytes, QIODevice::WriteOnly);
    s.setByteOrder(QDataStream::LittleEndian);
    s.writeRawData("RIFF", 4);
    s << quint32(36 + frames * 4);
    s.writeRawData("WAVEfmt ", 8);
    s << quint32(16) << quint16(1) << quint16(2) << quint32(rate) << quint32(rate * 4) << quint16(4) << quint16(16);
    s.writeRawData("data", 4);
    s << quint32(frames * 4);
    for (quint32 i = 0; i < frames; ++i) {
        const double amp = i < frames / 2 ? loud : quiet;
        const auto v = static_cast<qint16>(std::sin(2.0 * M_PI * 330.0 * i / rate) * amp * 32767.0);
        s << v << v;
    }
    return touch(path, bytes);
}

double meanPeak(const Waveform& w, int from, int to) {
    double sum = 0.0;
    for (int i = from; i < to; ++i) sum += w.peakAt(i);
    return sum / (to - from);
}

}  // namespace

class TestAudioEffects : public QObject {
    Q_OBJECT

private slots:
    void directPcmAndParametricResponse() {
        for (int i = -32768; i <= 32767; ++i) QCOMPARE(int(pcm16_sample(i / 32768.f)), i);
        QTemporaryDir tmp;
        QString path = writeTwoLevelWav(tmp.filePath(QStringLiteral("sample.wav")), 1, .9, .2);
        Decoder decoder(22050, 2);
        decoder.require_pcm16(true);
        QVERIFY(decoder.open(path.toStdString(), {}, 1000, 1000).empty());
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto bytes = file.readAll();
        float data[1024];
        int offset = 44;
        while (auto count = decoder.read(data, 512)) {
            QVERIFY(count > 0 && offset + count * 4 <= bytes.size());
            for (int i = 0; i < count * 2; ++i, offset += 2)
                QCOMPARE(pcm16_sample(data[i]), qFromLittleEndian<qint16>(bytes.constData() + offset));
        }
        QCOMPARE(offset, bytes.size());
        Decoder mismatch(48000, 2);
        mismatch.require_pcm16(true);
        QVERIFY(!mismatch.open(path.toStdString(), {}, 1000, 1000).empty());
        EqSettings eq;
        eq.enabled = true;
        eq.frequencies[0] = 1500;
        eq.gains_db[0] = 6;
        QVERIFY(std::abs(Equalizer::response_db(eq, 1500, 48000) - 6) < .01);
        float wide = Equalizer::response_db(eq, 1200, 48000);
        eq.quality[0] = 9;
        QVERIFY(Equalizer::response_db(eq, 1200, 48000) < wide);
        AppConfig cfg, restored;
        cfg.playback.direct = true;
        cfg.playback.outputRate = 96000;
        cfg.playback.periodMs = 12;
        cfg.playback.bufferMs = 900;
        restored.merge(cfg.toJson());
        QVERIFY(restored.playback == cfg.playback);
    }

    // ---- pravila ------------------------------------------------------------------------
    void replayGainOptionsBecomeEngineSettings() {
        ReplayGainOptions o;
        QCOMPARE(toEngineSettings(o, false).mode, ReplayGainMode::Off);
        o.mode = QStringLiteral("track");
        QCOMPARE(toEngineSettings(o, false).mode, ReplayGainMode::Track);
        o.mode = QStringLiteral("album");
        QCOMPARE(toEngineSettings(o, true).mode, ReplayGainMode::Album);
        o.mode = QStringLiteral("auto");   // album dok se sluša redom, pesma u shuffle-u
        QCOMPARE(toEngineSettings(o, false).mode, ReplayGainMode::Album);
        QCOMPARE(toEngineSettings(o, true).mode, ReplayGainMode::Track);
        o.preampDb = 99.0;
        o.untaggedDb = std::nan("");
        const ReplayGainSettings s = toEngineSettings(o, false);
        QCOMPARE(s.preamp_db, 15.0f);
        QCOMPARE(s.untagged_db, 0.0f);
    }

    void crossfadeOptionsBecomeEngineSettings() {
        CrossfadeOptions o;
        o.seconds = 3.5;
        QCOMPARE(toEngineSettings(o).auto_ms, 0);   // isključen → gapless
        o.enabled = true;
        QCOMPARE(toEngineSettings(o).auto_ms, 3500);
        o.seconds = 40.0;
        QCOMPARE(toEngineSettings(o).auto_ms, 12000);
        o.manualMs = 9000;
        QCOMPARE(toEngineSettings(o).manual_ms, kMaxManualFadeMs);
    }

    void sameAlbumUsesAlbumArtistOrFolder() {
        const TrackPtr a = albumTrack(QStringLiteral("/m/Kind of Blue/01.flac"), QStringLiteral("Kind of Blue"));
        const TrackPtr b = albumTrack(QStringLiteral("/m/Kind of Blue/02.flac"), QStringLiteral("kind of blue "));
        const TrackPtr other = albumTrack(QStringLiteral("/m/Best of/01.flac"), QStringLiteral("Kind of Blue"));
        const TrackPtr none = albumTrack(QStringLiteral("/m/Kind of Blue/03.flac"), QString());
        QVERIFY(sameAlbum(*a, *b));
        QVERIFY(!sameAlbum(*a, *other));   // isto ime, drugi folder
        QVERIFY(!sameAlbum(*none, *a));    // bez albuma nikad
        const TrackPtr x = albumTrack(QStringLiteral("/a/1.flac"), QStringLiteral("Hits"), QStringLiteral("Various"));
        const TrackPtr y = albumTrack(QStringLiteral("/b/2.flac"), QStringLiteral("Hits"), QStringLiteral("Various"));
        const TrackPtr z = albumTrack(QStringLiteral("/a/3.flac"), QStringLiteral("Hits"), QStringLiteral("Someone"));
        QVERIFY(sameAlbum(*x, *y));        // isti izvođač albuma, bilo koji folder
        QVERIFY(!sameAlbum(*x, *z));
    }

    void crossfadeIsSkippedInsideAnAlbumAndForRadio() {
        CrossfadeOptions o;
        o.enabled = true;
        const TrackPtr a = albumTrack(QStringLiteral("/m/A/01.flac"), QStringLiteral("A"));
        const TrackPtr b = albumTrack(QStringLiteral("/m/A/02.flac"), QStringLiteral("A"));
        const TrackPtr c = albumTrack(QStringLiteral("/m/C/01.flac"), QStringLiteral("C"));
        const TrackPtr radio = Track::fromUri(QStringLiteral("http://radio.example.com/live"));
        QVERIFY(!crossfadeAllowed(o, a.get(), *b));
        QVERIFY(crossfadeAllowed(o, a.get(), *c));
        QVERIFY(crossfadeAllowed(o, nullptr, *b));
        QVERIFY(!crossfadeAllowed(o, a.get(), *radio));
        o.sameAlbum = true;
        QVERIFY(crossfadeAllowed(o, a.get(), *b));
        o.enabled = false;
        QVERIFY(!crossfadeAllowed(o, a.get(), *c));
    }

    // ---- kontroler i plejer ---------------------------------------------------------------
    void controllerSendsEffectsToTheEngine() {
        Rig rig;
        QSignalSpy changed(&rig.controller, &PlaybackController::audioEffectsChanged);
        rig.controller.setReplayGain(ReplayGainOptions{QStringLiteral("auto"), 3.0, -2.0, false});
        QCOMPARE(rig.engine.replayGain.mode, ReplayGainMode::Album);
        QCOMPARE(rig.engine.replayGain.preamp_db, 3.0f);
        QCOMPARE(rig.engine.replayGain.untagged_db, -2.0f);
        QVERIFY(!rig.engine.replayGain.prevent_clipping);
        rig.player.setShuffle(true);   // „auto“ prelazi na vrednost pesme
        QCOMPARE(rig.engine.replayGain.mode, ReplayGainMode::Track);
        rig.player.setShuffle(false);
        QCOMPARE(rig.engine.replayGain.mode, ReplayGainMode::Album);
        rig.controller.setReplayGain(ReplayGainOptions{QStringLiteral("loudest"), 0, 0, true});
        QCOMPARE(rig.controller.replayGain().mode, QStringLiteral("off"));   // nepoznat režim
        rig.controller.setCrossfade(CrossfadeOptions{true, 5.0, 300, false});
        QCOMPARE(rig.engine.crossfade.auto_ms, 5000);
        QCOMPARE(rig.engine.crossfade.manual_ms, 300);
        rig.controller.setStereoWidth(1.6);
        QCOMPARE(rig.engine.stereoWidth, 1.6);
        rig.controller.setStereoWidth(9.0);
        QCOMPARE(rig.controller.stereoWidth(), 3.0);
        QVERIFY(changed.count() >= 5);
        rig.engine.level = OutputLevel{0.3f, 0.5f};
        QCOMPARE(rig.controller.outputLevel().right, 0.5f);
        QCOMPARE(rig.controller.outputLevel().right, 0.5f);   // drugi čitalac odmah posle dobija isto
        rig.controller.expireLevelWindow();
        QCOMPARE(rig.controller.outputLevel().right, 0.0f);   // engine je vrh predao jednom
    }

    void playerAsksForCrossfadeOnlyBetweenAlbums() {
        Rig rig;
        rig.controller.setCrossfade(CrossfadeOptions{true, 4.0, 0, false});
        PlaylistPtr p = Playlist::fromTracks(
            QStringLiteral("P"), {albumTrack(QStringLiteral("/m/A/01.flac"), QStringLiteral("A")),
                                  albumTrack(QStringLiteral("/m/A/02.flac"), QStringLiteral("A")),
                                  albumTrack(QStringLiteral("/m/B/01.flac"), QStringLiteral("B"))});
        rig.player.playEntry(p, p->at(0).entryId);
        rig.start();
        QCOMPARE(rig.lastQueued()->args.at(0).toString(), QStringLiteral("/m/A/02.flac"));
        QCOMPARE(rig.lastQueued()->args.at(2).toBool(), false);   // isti album: bez preklapanja

        // Uključeno i „istog albuma“: ista sledeća pesma se ponovo prijavljuje, sada sa crossfade-om.
        rig.controller.setCrossfade(CrossfadeOptions{true, 4.0, 0, true});
        QCOMPARE(rig.lastQueued()->args.at(0).toString(), QStringLiteral("/m/A/02.flac"));
        QCOMPARE(rig.lastQueued()->args.at(2).toBool(), true);
        const int queuedBefore = rig.engine.count(QStringLiteral("enqueue_next"));
        rig.controller.setCrossfade(CrossfadeOptions{true, 6.0, 0, true});   // samo dužina: bez nove prijave
        QCOMPARE(rig.engine.count(QStringLiteral("enqueue_next")), queuedBefore);

        rig.controller.setCrossfade(CrossfadeOptions{true, 4.0, 0, false});
        rig.player.playEntry(p, p->at(1).entryId);
        rig.start();
        QCOMPARE(rig.lastQueued()->args.at(0).toString(), QStringLiteral("/m/B/01.flac"));
        QCOMPARE(rig.lastQueued()->args.at(2).toBool(), true);    // drugi album: preklapanje
    }

    // ---- podešavanja ----------------------------------------------------------------------
    void configKeepsAudioAndSeekBarSettings() {
        AppConfig config;
        config.audio.replayGainMode = QStringLiteral("album");
        config.audio.replayGainPreampDb = 4.04;
        config.audio.crossfade = true;
        config.audio.crossfadeSeconds = 6.0;
        config.audio.crossfadeManualMs = 400;
        config.audio.crossfadeSameAlbum = true;
        config.equalizer.stereoWidth = 1.5;
        config.appearance.seekBar = QStringLiteral("waveform");
        config.appearance.waveformStyle = QStringLiteral("bars");
        config.appearance.seekBarPulse = true;
        config.normalize();
        const QJsonObject json = config.toJson();
        QCOMPARE(json.value(QStringLiteral("audio")).toObject().value(QStringLiteral("replaygain_mode")).toString(),
                 QStringLiteral("album"));
        AppConfig back;
        back.merge(json);
        back.normalize();
        QCOMPARE(back.audio, config.audio);
        QCOMPARE(back.equalizer.stereoWidth, 1.5);
        QCOMPARE(back.appearance, config.appearance);
        QCOMPARE(back.audio.replayGainPreampDb, 4.0);   // zaokruženo na 0,1 dB

        AppConfig bad;
        bad.audio.replayGainMode = QStringLiteral("loud");
        bad.audio.crossfadeSeconds = 99;
        bad.audio.crossfadeManualMs = -4;
        bad.equalizer.stereoWidth = 12;
        bad.appearance.seekBar = QStringLiteral("rainbow");
        bad.appearance.waveformStyle = QStringLiteral("spiral");
        bad.normalize();
        QCOMPARE(bad.audio.replayGainMode, QStringLiteral("off"));
        QCOMPARE(bad.audio.crossfadeSeconds, 12.0);
        QCOMPARE(bad.audio.crossfadeManualMs, 0);
        QCOMPARE(bad.equalizer.stereoWidth, 3.0);
        QCOMPARE(bad.appearance.seekBar, QStringLiteral("classic"));
        QCOMPARE(bad.appearance.waveformStyle, QStringLiteral("mirror"));

        AppConfig old;   // config.json bez novih ključeva (starija verzija): podrazumevano isključeno
        old.merge(QJsonObject{{QStringLiteral("playback"), QJsonObject{{QStringLiteral("volume"), 0.5}}}});
        QCOMPARE(old.audio, AudioSettings{});
        QCOMPARE(old.appearance.seekBar, QStringLiteral("classic"));
    }

    // ---- talas pesme ----------------------------------------------------------------------
    void waveformFollowsTheLoudness() {
        QTemporaryDir tmp;
        const QString wav = writeTwoLevelWav(tmp.filePath(QStringLiteral("two.wav")), 2.0, 0.8, 0.1);
        int partials = 0;
        const auto w = analyzeWaveform(wav, {}, [&partials](const Waveform& p) {
            ++partials;
            QVERIFY(p.progress > 0.0 && p.progress < 1.0);
        });
        QVERIFY(w.has_value());
        QVERIFY(w->valid());
        QCOMPARE(w->durationMs, 2000);
        QCOMPARE(w->progress, 1.0);
        QVERIFY(partials >= 3);   // talas se iscrtava dok analiza traje
        const double loud = meanPeak(*w, 20, 480);
        const double quiet = meanPeak(*w, 540, 1000);
        QVERIFY2(loud > 0.7 && loud < 0.85, qPrintable(QString::number(loud)));
        QVERIFY2(quiet > 0.05 && quiet < 0.15, qPrintable(QString::number(quiet)));
        QVERIFY(w->rmsAt(100) < w->peakAt(100));   // RMS sinusa je ~0,71 vrha
        QVERIFY(w->rmsAt(100) > w->peakAt(100) * 0.6);
    }

    // Crtanje talasa: glasnoća (RMS u dB) prilagođena pesmi, pa i glasno izmasterisana pesma
    // (vrhovi stalno do vrha) pokazuje uvod, strofu i refren, a obris vrhova ima mesta iznad.
    void waveformShapeShowsTheDynamicsOfLoudTracks() {
        const auto make = [](int divide) {
            Waveform w;
            w.uri = QStringLiteral("song.flac");
            w.durationMs = 200000;
            w.peaks = QByteArray(kWaveformBuckets, static_cast<char>(250 / divide));
            w.rms = QByteArray(kWaveformBuckets, '\0');
            for (int i = 0; i < kWaveformBuckets; ++i) {
                const int rms = i < 100 ? 20 : i < 600 ? 50 : 100;   // uvod, strofa, refren
                w.rms[i] = static_cast<char>(rms / divide);
            }
            return w;
        };
        const Waveform loud = make(1);
        const WaveformShape shape = waveformShape(loud);
        QCOMPARE(static_cast<int>(shape.body.size()), kWaveformBuckets);
        QCOMPARE(static_cast<int>(shape.peak.size()), kWaveformBuckets);
        const double intro = shape.body[50];
        const double verse = shape.body[300];
        const double chorus = shape.body[800];
        QVERIFY2(std::abs(chorus - WaveformShape::kBodyTop) < 0.02, qPrintable(QString::number(chorus)));
        QVERIFY2(chorus - verse > 0.2, qPrintable(QStringLiteral("%1 %2").arg(chorus).arg(verse)));   // refren se vidi
        QVERIFY2(verse - intro > 0.2, qPrintable(QStringLiteral("%1 %2").arg(verse).arg(intro)));
        for (int i = 0; i < kWaveformBuckets; ++i) {
            QVERIFY(shape.peak[i] >= shape.body[i]);
            QVERIFY(shape.peak[i] <= 1.0f);
        }
        QVERIFY2(shape.peak[800] < 0.97, qPrintable(QString::number(shape.peak[800])));   // nije „skroz gore“
        QVERIFY(shape.peak[800] > chorus + 0.03);   // obris udaraca iznad tela

        // Ista pesma 20 dB tiše izgleda isto: talas je prilagođen pesmi, ne apsolutnoj jačini.
        const WaveformShape quiet = waveformShape(make(10));
        for (int i : {50, 300, 800}) {
            QVERIFY2(std::abs(quiet.body[i] - shape.body[i]) < 0.02,
                     qPrintable(QStringLiteral("%1: %2 vs %3").arg(i).arg(quiet.body[i]).arg(shape.body[i])));
        }

        // Tišina je tanka linija; dok analiza traje, neanaliziran deo je prazan.
        Waveform silent = loud;
        silent.peaks.fill('\0');
        silent.rms.fill('\0');
        const WaveformShape none = waveformShape(silent);
        QCOMPARE(none.body[500], static_cast<float>(WaveformShape::kMin));
        QCOMPARE(none.peak[500], static_cast<float>(WaveformShape::kMin));
        Waveform partial = loud;
        partial.progress = 0.5;
        const WaveformShape half = waveformShape(partial);
        QVERIFY(half.body[300] > WaveformShape::kMin);
        QCOMPARE(half.body[900], static_cast<float>(WaveformShape::kMin));
        QVERIFY(waveformShape(Waveform()).body.empty());
    }

    void waveformIsNotMadeForStreamsOrBrokenFiles() {
        QVERIFY(!analyzeWaveform(QStringLiteral("http://radio.example.com/live")).has_value());
        QTemporaryDir tmp;
        QVERIFY(!analyzeWaveform(touch(tmp.filePath(QStringLiteral("x.mp3")), "not audio")).has_value());
        QVERIFY(!analyzeWaveform(tmp.filePath(QStringLiteral("missing.flac"))).has_value());
        const QString wav = writeWav(tmp.filePath(QStringLiteral("c.wav")), 1.0);
        QVERIFY(!analyzeWaveform(wav, [] { return true; }).has_value());   // prekinuto
    }

    void waveformSerializationRoundTrips() {
        Waveform w;
        w.uri = QStringLiteral("/m/a.flac");
        w.durationMs = 12345;
        w.peaks = QByteArray(kWaveformBuckets, '\x40');
        w.rms = QByteArray(kWaveformBuckets, '\x20');
        const auto back = deserializeWaveform(serializeWaveform(w), w.uri);
        QVERIFY(back.has_value());
        QCOMPARE(back->durationMs, 12345);
        QCOMPARE(back->peaks, w.peaks);
        QCOMPARE(back->rms, w.rms);
        QVERIFY(!deserializeWaveform(QByteArray("garbage"), w.uri).has_value());
        QByteArray truncated = serializeWaveform(w);
        truncated.chop(100);
        QVERIFY(!deserializeWaveform(truncated, w.uri).has_value());
    }

    void serviceAnalyzesInTheBackgroundAndCaches() {
        QTemporaryDir tmp;
        const QString cache = tmp.filePath(QStringLiteral("cache"));
        const QString wav = writeTwoLevelWav(tmp.filePath(QStringLiteral("song.wav")), 1.5, 0.6, 0.2);
        {
            WaveformService service(cache);
            QSignalSpy ready(&service, &WaveformService::waveformReady);
            service.request(wav);
            QVERIFY(service.waitForIdle());
            QVERIFY(waitUntil([&] { return ready.count() == 1; }));
            const Waveform w = ready.at(0).at(0).value<Waveform>();
            QCOMPARE(w.uri, wav);
            QVERIFY(w.valid());
            QCOMPARE(QDir(cache).entryList(QDir::Files).size(), 1);
            service.request(wav);   // iz memorije, odmah
            QCOMPARE(ready.count(), 2);
        }
        WaveformService fresh(cache);   // novo pokretanje: iz keša na disku, bez analize
        QSignalSpy ready(&fresh, &WaveformService::waveformReady);
        fresh.request(wav);
        QCOMPARE(ready.count(), 1);
        QVERIFY(!fresh.busy());

        // Izmenjen fajl dobija nov talas.
        QTest::qWait(20);
        writeTwoLevelWav(wav, 1.0, 0.3, 0.3);
        fresh.request(wav);   // memorija još ima stari talas za isti uri
        QCOMPARE(ready.count(), 2);
        WaveformService third(cache);
        QSignalSpy thirdReady(&third, &WaveformService::waveformReady);
        third.request(wav);
        QVERIFY(third.waitForIdle());
        QVERIFY(waitUntil([&] { return thirdReady.count() == 1; }));
        QCOMPARE(thirdReady.at(0).at(0).value<Waveform>().durationMs, 1000);
        QCOMPARE(QDir(cache).entryList(QDir::Files).size(), 2);
    }

    void newRequestCancelsTheOldOne() {
        QTemporaryDir tmp;
        const QString a = writeWav(tmp.filePath(QStringLiteral("a.wav")), 20.0);
        const QString b = writeTwoLevelWav(tmp.filePath(QStringLiteral("b.wav")), 0.5, 0.5, 0.5);
        WaveformService service{QString()};
        QSignalSpy ready(&service, &WaveformService::waveformReady);
        service.request(a);
        service.request(b);
        QVERIFY(service.waitForIdle());
        QVERIFY(waitUntil([&] { return ready.count() >= 1; }));
        QTest::qWait(50);
        QCOMPARE(ready.count(), 1);
        QCOMPARE(ready.at(0).at(0).value<Waveform>().uri, b);
        service.request(QStringLiteral("http://radio.example.com/live"));   // stream: ništa
        QVERIFY(service.waitForIdle());
        QCOMPARE(ready.count(), 1);
    }
};

QTEST_GUILESS_MAIN(TestAudioEffects)

#include "test_audio_effects.moc"
