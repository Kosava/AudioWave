// cpp/tests/gui/test_radio_stream.cpp
// Internet radio sa pravim engine-om i lokalnim ICY serverom: ime stanice, naslovi pesama (i u
// Windows-1252 kodiranju), ponovno povezivanje posle prekida, odustajanje kad stanica ne radi i
// ceo put od Radio Finder-a do zvuka. Prevod tests/test_radio_stream.py i poslednjeg testa iz
// tests/test_radio_finder.py.
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QStandardItemModel>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>

#include "gui_support.h"
#include "http_support.h"
#include "icy_support.h"
#include "main_window.h"
#include "player/player_bar.h"
#include "player/radio_recorder.h"
#include <QtEndian>
#include "playback/audio_engine.h"
#include "plugins/plugin_manager.h"
#include "radio-finder/radio_finder_plugin.h"
#include "test_support.h"
#include "widgets/elided_label.h"

using namespace aw;
using namespace aw::test;

namespace {

NativeEngineOptions radioOptions() {
    NativeEngineOptions options;
    options.backend = QStringLiteral("null");
    options.bufferMs = 300;
    options.reconnectAttempts = 3;
    options.reconnectDelayMs = 100;
    options.httpRetryMaxS = 0;
    return options;
}

// Čeka događaj engine-a; skupljeni događaji ostaju u `seen` (kao wait_for u Python testu).
template <typename Predicate>
bool waitForEvent(AudioEngine& engine, QList<EngineEvent>& seen, Predicate predicate, int timeoutMs = 8000) {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeoutMs) {
        seen += engine.pollEvents();
        if (std::any_of(seen.begin(), seen.end(), predicate)) return true;
        QThread::msleep(10);
    }
    return false;
}

QStringList titlesOf(const QList<EngineEvent>& events) {
    QStringList out;
    for (const EngineEvent& e : events) {
        if (e.type == EventType::StreamTitle) out.append(e.text);
    }
    return out;
}

}  // namespace

class TestRadioStream : public QObject {
    Q_OBJECT

    QTemporaryDir tmp_;
    QByteArray mp3_;

    bool haveMp3() {
        if (mp3_.isEmpty()) mp3_ = makeMp3(tmp_.filePath(QStringLiteral("sine.mp3")));
        return !mp3_.isEmpty();
    }

private slots:
    void cleanup() { QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete); }

    void captureAndSplit() {
        if (!haveMp3()) QSKIP("ffmpeg is required");
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        IcyRadio radio(mp3_);
        NativeAudioEngine engine(radioOptions());
        PlaybackController controller(&engine);
        RadioRecorder recorder(&controller, nullptr);
        QSignalSpy errors(&recorder, &RadioRecorder::error);
        radio.setTitle("Artist - First");
        controller.playUri(radio.url());
        QTRY_COMPARE_WITH_TIMEOUT(controller.streamTitle(), QStringLiteral("Artist - First"), 8000);
        controller.setMuted(true);
        QVERIFY(recorder.start(dir.path(), true));
        QTest::qWait(450);
        radio.setTitle("Artist / Second");
        QTRY_COMPARE_WITH_TIMEOUT(controller.streamTitle(), QStringLiteral("Artist / Second"), 8000);
        QTest::qWait(450);
        recorder.stop();
        QCOMPARE(errors.size(), 0);
        const auto files = QDir(dir.path()).entryList({QStringLiteral("*.wav")});
        QCOMPARE(files.size(), 2);
        for (const auto& name : files) {
            QFile f(dir.filePath(name));
            QVERIFY(f.open(QIODevice::ReadOnly));
            const auto bytes = f.readAll();
            QVERIFY(bytes.size() > 8000);
            QCOMPARE(bytes.left(4), QByteArray("RIFF"));
            QCOMPARE(qFromLittleEndian<quint32>(bytes.constData() + 40), quint32(bytes.size() - 44));
            QVERIFY(bytes.mid(44).count(char(0)) < bytes.size() / 2);
        }
    }

    void stationNameAndTitles() {
        if (!haveMp3()) QSKIP("ffmpeg with libmp3lame is needed to make a test stream");
        IcyRadio radio(mp3_);
        NativeAudioEngine engine(radioOptions());
        radio.setTitle("Artist A - Song 1");
        engine.open(radio.url(), 1, true);
        QList<EngineEvent> events;
        QVERIFY(waitForEvent(engine, events, [](const EngineEvent& e) { return e.type == EventType::StreamTitle; }));
        const std::optional<EngineTrackInfo> info = engine.currentTrack();
        QVERIFY(info);
        QCOMPARE(info->tags.station, QStringLiteral("Test FM"));
        QCOMPARE(info->durationMs, -1LL);
        QVERIFY(!info->seekable);
        QCOMPARE(titlesOf(events), QStringList{QStringLiteral("Artist A - Song 1")});
        QCOMPARE(info->streamTitle, QStringLiteral("Artist A - Song 1"));

        radio.setTitle(QByteArray("Caf\xe9 del Mar - \xc9t\xe9"));   // Windows-1252: mnoge stanice ne šalju UTF-8
        events.clear();
        QVERIFY(waitForEvent(engine, events, [](const EngineEvent& e) { return e.type == EventType::StreamTitle; }));
        QCOMPARE(titlesOf(events), QStringList{QStringLiteral("Café del Mar - Été")});
        radio.setTitle(QStringLiteral("Đorđe Balašević - Ćaletova pesma").toUtf8());   // a neke šalju
        events.clear();
        QVERIFY(waitForEvent(engine, events, [](const EngineEvent& e) { return e.type == EventType::StreamTitle; }));
        QCOMPARE(titlesOf(events), QStringList{QStringLiteral("Đorđe Balašević - Ćaletova pesma")});
        engine.shutdown();
    }

    void droppedStreamReconnectsAndKeepsPlaying() {
        if (!haveMp3()) QSKIP("ffmpeg with libmp3lame is needed to make a test stream");
        IcyRadio radio(mp3_);
        NativeAudioEngine engine(radioOptions());
        radio.setTitle("Before");
        engine.open(radio.url(), 1, true);
        QList<EngineEvent> events;
        QVERIFY(waitForEvent(engine, events, [](const EngineEvent& e) { return e.type == EventType::StreamTitle; }));
        radio.refuse = true;   // stanica je kratko nedostupna
        radio.drop();
        QVERIFY(waitForEvent(engine, events, [](const EngineEvent& e) { return e.type == EventType::Reconnecting && e.value >= 1; }));
        QCOMPARE(engine.state(), PlaybackState::Playing);
        radio.refuse = false;
        radio.setTitle("After");
        QVERIFY(waitForEvent(engine, events, [](const EngineEvent& e) { return e.type == EventType::StreamTitle && e.text == u"After"; },
                             10000));
        QList<qint64> reconnecting;
        for (const EngineEvent& e : events) {
            if (e.type == EventType::Reconnecting) reconnecting.append(e.value);
            QVERIFY(e.type != EventType::TrackEnded);
        }
        QCOMPARE(reconnecting.first(), 1);
        QCOMPARE(reconnecting.last(), 0);   // 0 = ponovo povezan
        QCOMPARE(engine.currentTrack()->requestId, 1ULL);   // ista „pesma“, bez novog open-a
        engine.shutdown();
    }

    void givesUpWhenStationStaysDown() {
        if (!haveMp3()) QSKIP("ffmpeg with libmp3lame is needed to make a test stream");
        IcyRadio radio(mp3_);
        NativeAudioEngine engine(radioOptions());
        engine.open(radio.url(), 1, true);
        QList<EngineEvent> events;
        QVERIFY(waitForEvent(engine, events, [](const EngineEvent& e) { return e.type == EventType::TrackStarted; }));
        radio.refuse = true;
        radio.drop();
        QVERIFY(waitForEvent(engine, events, [](const EngineEvent& e) { return e.type == EventType::TrackEnded; }, 10000));
        QList<qint64> attempts;
        QStringList errors;
        qint64 ended = -1;
        for (const EngineEvent& e : events) {
            if (e.type == EventType::Reconnecting) attempts.append(e.value);
            if (e.type == EventType::Error) errors.append(e.text);
            if (e.type == EventType::TrackEnded && ended < 0) ended = e.value;
        }
        QCOMPARE(attempts, (QList<qint64>{1, 2, 3}));
        QCOMPARE(ended, static_cast<qint64>(EndReason::Error));
        QVERIFY(!errors.isEmpty() && errors.first().startsWith(QStringLiteral("connection lost:")));
        QCOMPARE(engine.state(), PlaybackState::Stopped);
        engine.shutdown();
    }

    void stopDuringReconnectIsImmediate() {
        if (!haveMp3()) QSKIP("ffmpeg with libmp3lame is needed to make a test stream");
        IcyRadio radio(mp3_);
        NativeAudioEngine engine(radioOptions());
        engine.open(radio.url(), 1, true);
        QList<EngineEvent> events;
        QVERIFY(waitForEvent(engine, events, [](const EngineEvent& e) { return e.type == EventType::TrackStarted; }));
        radio.refuse = true;
        radio.drop();
        QVERIFY(waitForEvent(engine, events, [](const EngineEvent& e) { return e.type == EventType::Reconnecting; }));
        QElapsedTimer timer;
        timer.start();
        engine.stop();
        events.clear();
        QVERIFY(waitForEvent(engine, events, [](const EngineEvent& e) {
            return e.type == EventType::StateChanged && e.value == static_cast<qint64>(PlaybackState::Stopped);
        }));
        QVERIFY(timer.elapsed() < 1000);
        QThread::msleep(500);
        for (const EngineEvent& e : engine.pollEvents()) QVERIFY(e.type != EventType::Reconnecting);
        engine.shutdown();
    }

    void controllerReportsStreamTitleAndReconnects() {
        if (!haveMp3()) QSKIP("ffmpeg with libmp3lame is needed to make a test stream");
        IcyRadio radio(mp3_);
        NativeAudioEngine engine(radioOptions());
        PlaybackController controller(&engine, nullptr, 20);
        radio.setTitle("Night Drive - Neon");
        QSignalSpy titles(&controller, &PlaybackController::streamTitleChanged);
        QSignalSpy reconnecting(&controller, &PlaybackController::reconnecting);
        controller.playUri(radio.url());
        QVERIFY(titles.wait(8000));
        QCOMPARE(titles.first().at(0).toString(), QStringLiteral("Night Drive - Neon"));
        QCOMPARE(controller.streamTitle(), QStringLiteral("Night Drive - Neon"));
        QCOMPARE(controller.track()->tags.station, QStringLiteral("Test FM"));
        radio.refuse = true;
        radio.drop();
        QVERIFY(reconnecting.wait(8000));
        QCOMPARE(reconnecting.first().at(0).toInt(), 1);
        radio.refuse = false;
        QVERIFY(waitUntil([&] {
            return std::any_of(reconnecting.begin(), reconnecting.end(), [](const QList<QVariant>& args) { return args.at(0).toInt() == 0; });
        }, 8000));
        titles.clear();
        controller.stop();
        QVERIFY(waitUntil([&] { return !titles.isEmpty(); }, 5000));
        QCOMPARE(titles.last().at(0).toString(), QString());
        QVERIFY(waitUntil([&] { return controller.state() == PlaybackState::Stopped; }, 5000));
        controller.shutdown();
    }

    // ---- od pretrage do zvuka: Radio Finder, pravi engine i lokalna ICY stanica ----------------
    void endToEndRadioWithRealEngine() {
        if (!haveMp3()) QSKIP("ffmpeg with libmp3lame is needed to make a test stream");
        IcyRadio radio(mp3_);
        radio.setTitle("Miles Davis - So What");
        const QJsonObject station{{QStringLiteral("stationuuid"), QStringLiteral("uuid-live")},
                                  {QStringLiteral("name"), QStringLiteral("Test FM Jazz")},
                                  {QStringLiteral("url"), radio.url()},
                                  {QStringLiteral("url_resolved"), radio.url()},
                                  {QStringLiteral("tags"), QStringLiteral("jazz")},
                                  {QStringLiteral("codec"), QStringLiteral("MP3")},
                                  {QStringLiteral("bitrate"), 128},
                                  {QStringLiteral("lastcheckok"), 1}};
        QStringList clicks;
        FakeHttpServer directory([&](const HttpRequest& r) -> HttpResponse {
            if (r.path == u"/json/stations/search") return {200, QJsonDocument(QJsonArray{station}).toJson(), "application/json", {}};
            if (r.path.startsWith(QStringLiteral("/json/url/"))) {
                clicks.append(r.path.section(u'/', -1));
                return {200, "{\"ok\": true}", "application/json", {}};
            }
            return {200, "[]", "application/json", {}};
        });
        QTemporaryDir tmp;
        touch(tmp.filePath(QStringLiteral("plugin-settings/radio-finder.json")),
              QJsonDocument(QJsonObject{{QStringLiteral("server"), directory.url()}, {QStringLiteral("panel_visible"), true}}).toJson());
        NativeAudioEngine engine(radioOptions());
        PlaybackController controller(&engine, nullptr, 20);
        PlaylistPlayer player(&controller);
        AppConfig config;
        SessionStore session(tmp.filePath(QStringLiteral("session")));
        PlaylistManager manager({Playlist::create(QStringLiteral("My Music"))});
        IconProvider icons;
        MainWindowServices services;
        services.player = &player;
        services.icons = &icons;
        services.config = &config;
        services.session = &session;
        services.manager = &manager;
        services.bus = BusConnection(QStringLiteral("aw-no-bus"));
        auto window = std::make_unique<MainWindow>(services);
        isolatePluginsFromHost(tmp.filePath(QStringLiteral("plugin-settings")));
        auto plugins = std::make_unique<PluginManager>(
            PluginHost{window.get(), nullptr, tmp.filePath(QStringLiteral("plugin-data")), tmp.filePath(QStringLiteral("plugin-settings"))},
            &config.plugins, QString());
        window->attachPlugins(plugins.get());
        window->show();
        plugins->start();
        auto* finder = dynamic_cast<builtin::RadioFinderPlugin*>(plugins->instance(QStringLiteral("radio-finder")));
        QVERIFY(finder != nullptr);
        builtin::RadioFinderPanel* panel = finder->panel();
        QVERIFY(waitUntil([&] { return panel->model->rowCount() == 1; }, 5000));
        panel->view->setCurrentIndex(panel->model->index(0, 0));
        panel->playButton->click();
        QVERIFY(waitUntil([&] { return controller.state() == PlaybackState::Playing; }, 8000));
        QVERIFY(waitUntil([&] { return controller.streamTitle() == u"Miles Davis - So What"; }, 8000));
        PlayerBar* bar = window->playerBar;
        QVERIFY(waitUntil([&] { return bar->titleLabel->fullText() == u"Miles Davis - So What"; }, 2000));
        QCOMPARE(bar->subtitleLabel->fullText(), QStringLiteral("Test FM Jazz"));   // ime iz Radio Finder-a
        QVERIFY2(window->windowTitle().startsWith(QStringLiteral("Miles Davis - So What — ")), qUtf8Printable(window->windowTitle()));
        QVERIFY(waitUntil([&] { return clicks == QStringList{QStringLiteral("uuid-live")}; }, 3000));
        plugins.reset();
        window.reset();
        controller.shutdown();
    }
};

QTEST_MAIN(TestRadioStream)
#include "test_radio_stream.moc"
