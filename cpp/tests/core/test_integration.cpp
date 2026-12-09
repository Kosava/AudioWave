// cpp/tests/core/test_integration.cpp
// Pravi engine (tihi „null“ izlaz) sa kontrolerom i plejerom, i jedna instanca između dva procesa.
#include <QLocalServer>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <cstdio>
#include <cstring>

#ifndef _WIN32
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

#include "app/single_instance.h"
#include "playback/controller.h"
#include "playback/playlist_player.h"
#include "test_support.h"

using namespace aw;
using namespace aw::test;

namespace {

NativeEngineOptions silent() {
    NativeEngineOptions o;
    o.backend = QStringLiteral("null");
    o.bufferMs = 200;
    return o;
}

QList<EngineEvent> waitFor(AudioEngine& engine, const std::function<bool(const EngineEvent&)>& predicate, int timeoutMs = 5000) {
    QList<EngineEvent> seen;
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeoutMs) {
        seen.append(engine.pollEvents());
        for (const EngineEvent& e : seen) {
            if (predicate(e)) return seen;
        }
        QTest::qWait(5);
    }
    return {};
}

}  // namespace

class TestIntegration : public QObject {
    Q_OBJECT

private slots:
    // ---- engine -------------------------------------------------------------
    void playsWavToTheEnd() {
        QTemporaryDir tmp;
        const QString wav = writeWav(tmp.path() + QStringLiteral("/short.wav"), 0.4);
        NativeAudioEngine engine(silent());
        engine.open(wav, 1);
        const auto events = waitFor(engine, [](const EngineEvent& e) { return e.type == EventType::TrackEnded; });
        QVERIFY(!events.isEmpty());
        for (const EngineEvent& e : events) {
            if (e.type == EventType::TrackEnded) {
                QCOMPARE(e.requestId, 1u);
                QCOMPARE(e.value, static_cast<qint64>(EndReason::Finished));
            }
            if (e.type == EventType::TrackStarted) QVERIFY(e.value >= 390 && e.value <= 410);
        }
        engine.shutdown();
    }

    void trackInfoAndSeek() {
        QTemporaryDir tmp;
        const QString wav = writeWav(tmp.path() + QStringLiteral("/long.wav"), 3.0);
        NativeAudioEngine engine(silent());
        engine.open(wav, 2, false);
        QVERIFY(!waitFor(engine, [](const EngineEvent& e) {
                     return e.type == EventType::StateChanged && e.value == static_cast<qint64>(PlaybackState::Paused);
                 }).isEmpty());
        const auto info = engine.currentTrack();
        QVERIFY(info && info->seekable);
        QCOMPARE(info->format.sampleRate, 44100);
        QCOMPARE(info->format.channels, 2);
        QVERIFY(info->format.codec.startsWith(QStringLiteral("pcm")));
        QCOMPARE(info->uri, wav);
        engine.seek(2000);
        QVERIFY(!waitFor(engine, [](const EngineEvent& e) { return e.type == EventType::Seeked; }).isEmpty());
        QCOMPARE(engine.positionMs(), 2000);
        engine.shutdown();
    }

    void missingFileReportsError() {
        QTemporaryDir tmp;
        NativeAudioEngine engine(silent());
        engine.open(tmp.path() + QStringLiteral("/nothing.ogg"), 3);
        const auto events = waitFor(engine, [](const EngineEvent& e) { return e.type == EventType::TrackEnded; });
        bool error = false;
        for (const EngineEvent& e : events) error |= e.type == EventType::Error && e.requestId == 3 && !e.text.isEmpty();
        QVERIFY(error);
        engine.shutdown();
    }

    void unicodePathsReachTheEngine() {
        QTemporaryDir tmp;
        const QString wav = writeWav(tmp.path() + QStringLiteral("/Đorđe — Čađ ž.wav"), 0.2);
        NativeAudioEngine engine(silent());
        engine.open(wav, 4);
        const auto events = waitFor(engine, [](const EngineEvent& e) { return e.type == EventType::TrackEnded; });
        bool finished = false;
        for (const EngineEvent& e : events) {
            finished |= e.type == EventType::TrackEnded && e.value == static_cast<qint64>(EndReason::Finished);
        }
        QVERIFY(finished);
        engine.shutdown();
    }

    void controllerWithRealEngine() {
        QTemporaryDir tmp;
        const QString wav = writeWav(tmp.path() + QStringLiteral("/ctrl.wav"), 0.5);
        NativeAudioEngine engine(silent());
        PlaybackController controller(&engine, nullptr, 10);
        QSignalSpy track(&controller, &PlaybackController::trackChanged);
        QSignalSpy finished(&controller, &PlaybackController::trackFinished);
        controller.playUri(wav);
        QVERIFY(track.wait(5000));
        QCOMPARE(track.at(0).at(0).value<EngineTrackInfo>().uri, wav);
        QVERIFY(finished.wait(5000));
        QCOMPARE(finished.at(0).at(1).toInt(), static_cast<int>(EndReason::Finished));
        QVERIFY(waitUntil([&] { return controller.state() == PlaybackState::Stopped; }, 2000));
    }

    void gaplessTransitionWithPlaylistPlayer() {
        // Pravi engine: dve pesme jedna za drugom, bez ponovnog otvaranja i bez stanja Stopped između.
        QTemporaryDir tmp;
        const QString first = writeWav(tmp.path() + QStringLiteral("/first.wav"), 0.6);
        const QString second = writeWav(tmp.path() + QStringLiteral("/second.wav"), 0.6, 44100, 660.0);
        NativeAudioEngine engine(silent());
        PlaybackController controller(&engine, nullptr, 10);
        PlaylistPlayer player(&controller);
        auto playlist = Playlist::create(QStringLiteral("Gapless"));
        playlist->addTracks({Track::fromUri(first), Track::fromUri(second)});
        QList<PlaybackState> states;
        connect(&controller, &PlaybackController::stateChanged, this, [&](PlaybackState s) { states.append(s); });
        QStringList current;
        connect(&player, &PlaylistPlayer::currentEntryChanged, this,
                [&](const PlaylistPtr& p, int id) { current.append(p->entry(id).track->uri); });
        player.playEntry(playlist, playlist->at(0).entryId);
        QVERIFY(waitUntil([&] { return current.size() == 2; }, 5000));
        QCOMPARE(current, (QStringList{first, second}));
        QVERIFY(waitUntil([&] { return controller.state() == PlaybackState::Stopped; }, 5000));
        const qsizetype playing = states.indexOf(PlaybackState::Playing);
        QVERIFY(playing >= 0);
        QVERIFY(!states.mid(playing, states.size() - playing - 1).contains(PlaybackState::Stopped));   // bez zaustavljanja između pesama
    }

    // ---- jedna instanca (drugi proces = ovaj isti program u režimu „pošiljaoca“) -------------
    void secondStartHandsOverFiles() {
        QTemporaryDir tmp;
        const QString path = tmp.path() + QStringLiteral("/aw.sock");
        SingleInstance first(path);
        QVERIFY(first.listen());
        QList<QStringList> received;
        connect(&first, &SingleInstance::sourcesReceived, this, [&](const QStringList& s) { received.append(s); });
        QVERIFY(runSender(path, {QStringLiteral("/music/a.flac"), QStringLiteral("http://radio.example.com/live")}));
        QCOMPARE(received, (QList<QStringList>{{QStringLiteral("/music/a.flac"), QStringLiteral("http://radio.example.com/live")}}));
        QVERIFY(runSender(path, {}));   // bez fajlova: samo podigni prozor
        QCOMPARE(received.last(), QStringList());
        first.close();
    }

    void nobodyListeningAndStaleSocket() {
        QTemporaryDir tmp;
        const QString path = tmp.path() + QStringLiteral("/aw.sock");
        QVERIFY(!runSender(path, {QStringLiteral("/music/a.flac")}));
#ifndef _WIN32   // Windows: named pipe nestaje sa procesom, mrtvog soketa nema
        // Ostatak srušene instance: soket fajl postoji, a niko ne sluša.
        const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
        sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        const QByteArray native = QFile::encodeName(path);
        std::memcpy(addr.sun_path, native.constData(), static_cast<size_t>(native.size()));
        QCOMPARE(::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof addr), 0);
        ::close(fd);
#endif
        QVERIFY(!runSender(path, {}));
        SingleInstance instance(path);
        QVERIFY(instance.listen());   // mrtav soket se uklanja
        instance.close();
    }

    void remoteCommands() {
        QTemporaryDir tmp;
        const QString path = tmp.path() + QStringLiteral("/aw.sock");
        SingleInstance first(path);
        QVERIFY(first.listen());
        QStringList commands;
        QList<QStringList> sources;
        connect(&first, &SingleInstance::commandReceived, this, [&](const QString& c) { commands.append(c); });
        connect(&first, &SingleInstance::sourcesReceived, this, [&](const QStringList& s) { sources.append(s); });
        QVERIFY(runSender(path, {}, QStringLiteral("next")));
        QVERIFY(runSender(path, {}, QStringLiteral("bogus")));   // nepoznata komanda: samo podigni prozor
        QCOMPARE(commands, QStringList{QStringLiteral("next")});
        QCOMPARE(sources, QList<QStringList>{QStringList()});
        first.close();
    }

private:
    // Pokreće ovaj test program kao drugi proces koji šalje poruku (vidi main ispod).
    bool runSender(const QString& socket, const QStringList& sources, const QString& command = {}) {
        QProcess process;
        QStringList args{QStringLiteral("--send"), socket, command};
        args.append(sources);
        process.start(QCoreApplication::applicationFilePath(), args);
        if (!process.waitForStarted(5000)) return false;
        // Prva instanca mora da obrađuje događaje dok drugi proces čeka odgovor.
        if (!waitUntil([&] { return process.state() == QProcess::NotRunning; }, 10'000)) return false;
        return process.readAllStandardOutput().trimmed() == "true";
    }
};

// Isti program služi i kao „drugo pokretanje“: `--send <soket> <komanda> [izvori…]`.
int main(int argc, char** argv) {
    if (argc >= 4 && qstrcmp(argv[1], "--send") == 0) {
        QCoreApplication app(argc, argv);
        const QStringList args = QCoreApplication::arguments();
        SingleInstance sender(args.at(2));
        const bool ok = sender.sendToRunning(args.mid(4), args.at(3));
        std::fputs(ok ? "true\n" : "false\n", stdout);
        return 0;
    }
    QCoreApplication app(argc, argv);
    TestIntegration test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_integration.moc"
