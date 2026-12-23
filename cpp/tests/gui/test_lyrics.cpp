// cpp/tests/gui/test_lyrics.cpp
// Lyrics plugin: LRC format, izbor rezultata LRCLIB-a, fajlovi pored pesme i keš, i ceo plugin u
// prozoru naspram lažnog LRCLIB servera (praćenje reda, premotavanje klikom, radio, greške).
// Prevod tests/test_lyrics.py i tests/fake_lrclib.py.
#include <QDockWidget>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include "gui_support.h"
#include "http_support.h"
#include "lyrics/lyrics_plugin.h"
#include "main_window.h"
#include "plugins/plugin_manager.h"
#include "test_support.h"

using namespace aw;
using namespace aw::builtin;
using namespace aw::test;

namespace {

const QString kSynced = QStringLiteral(
    "[00:01.00]First line\n[00:05.50]Second line\n[00:10.00]Third line\n[00:15.00]\n[00:20.00]Last line");

QJsonObject record(int id, const QString& track, const QString& artist, const QString& album, double duration,
                   const QJsonValue& synced = QJsonValue::Null, const QJsonValue& plain = QJsonValue::Null,
                   bool instrumental = false) {
    return {{QStringLiteral("id"), id},
            {QStringLiteral("trackName"), track},
            {QStringLiteral("artistName"), artist},
            {QStringLiteral("albumName"), album},
            {QStringLiteral("duration"), duration},
            {QStringLiteral("instrumental"), instrumental},
            {QStringLiteral("plainLyrics"), plain},
            {QStringLiteral("syncedLyrics"), synced}};
}

QList<QJsonObject> defaultRecords() {
    return {
        record(1, QStringLiteral("Harbor Lights"), QStringLiteral("The Night Shift"), QStringLiteral("Night Songs"), 180,
               kSynced, QStringLiteral("First line\nSecond line\nThird line\n\nLast line")),
        record(2, QStringLiteral("Harbor Lights"), QStringLiteral("The Night Shift"), QStringLiteral("Live"), 245,
               QJsonValue::Null, QStringLiteral("Live version words")),
        record(3, QStringLiteral("Paper Moon"), QStringLiteral("Ana Kovač"), QStringLiteral("Singles"), 200, QJsonValue::Null,
               QStringLiteral("Plain words only\nSecond verse")),
        record(4, QStringLiteral("So What"), QStringLiteral("Miles Davis"), QStringLiteral("Kind of Blue"), 562,
               QJsonValue::Null, QJsonValue::Null, true),
        record(5, QStringLiteral("Đurđevdan"), QStringLiteral("Bijelo Dugme"), QStringLiteral("Pljuni i zapjevaj"), 260,
               QStringLiteral("[00:02.00]Proljeće"), QStringLiteral("Proljeće")),
    };
}

// Lažni LRCLIB (isti JSON kao lrclib.net/api).
struct FakeLrclib {
    FakeLrclib()
        : records(defaultRecords()), http([this](const HttpRequest& r) { return respond(r); }) {}

    HttpResponse respond(const HttpRequest& request) const {
        auto json = [](int status, const QJsonValue& body) {
            return HttpResponse{status,
                                body.isArray() ? QJsonDocument(body.toArray()).toJson(QJsonDocument::Compact)
                                               : QJsonDocument(body.toObject()).toJson(QJsonDocument::Compact),
                                "application/json",
                                {}};
        };
        const auto& q = request.query;
        if (request.path == u"/api/get") {
            for (const QJsonObject& r : records) {
                if (r.value(u"trackName").toString().toLower() == q.value(QStringLiteral("track_name")).toLower() &&
                    r.value(u"artistName").toString().toLower() == q.value(QStringLiteral("artist_name")).toLower() &&
                    r.value(u"albumName").toString().toLower() == q.value(QStringLiteral("album_name")).toLower() &&
                    std::abs(r.value(u"duration").toDouble() - q.value(QStringLiteral("duration")).toDouble()) <= 2) {
                    return json(200, r);
                }
            }
            return json(404, QJsonObject{{QStringLiteral("code"), 404}, {QStringLiteral("name"), QStringLiteral("TrackNotFound")}});
        }
        if (request.path == u"/api/search") {
            const QString title = q.value(QStringLiteral("track_name")).toLower();
            const QString artist = q.value(QStringLiteral("artist_name")).toLower();
            QJsonArray found;
            for (const QJsonObject& r : records) {
                if (r.value(u"trackName").toString().toLower().contains(title) &&
                    (artist.isEmpty() || r.value(u"artistName").toString().toLower().contains(artist))) {
                    found.append(r);
                }
            }
            return json(200, found);
        }
        return json(404, QJsonObject{{QStringLiteral("code"), 404}});
    }

    QList<QJsonObject> records;
    FakeHttpServer http;
};

struct Rig {
    Rig(FakeLrclib& server, QJsonObject settings = {}) : server(server) {
        if (!settings.contains(u"server")) settings.insert(QStringLiteral("server"), server.http.url());
        touch(tmp.filePath(QStringLiteral("plugin-settings/lyrics.json")), QJsonDocument(settings).toJson());
        controller = std::make_unique<PlaybackController>(&engine, nullptr, 20);
        player = std::make_unique<PlaylistPlayer>(controller.get());
        session = std::make_unique<SessionStore>(tmp.filePath(QStringLiteral("session")));
        manager = std::make_unique<PlaylistManager>(QList<PlaylistPtr>{Playlist::create(QStringLiteral("My Music"))});
        MainWindowServices services;
        services.player = player.get();
        services.icons = &icons;
        services.config = &config;
        services.session = session.get();
        services.manager = manager.get();
        services.bus = BusConnection(QStringLiteral("aw-no-bus"));
        window = std::make_unique<MainWindow>(services);
        isolatePluginsFromHost(tmp.filePath(QStringLiteral("plugin-settings")));
        plugins = std::make_unique<PluginManager>(
            PluginHost{window.get(), nullptr, tmp.filePath(QStringLiteral("plugin-data")),
                       tmp.filePath(QStringLiteral("plugin-settings"))},
            &config.plugins, QString());
        window->attachPlugins(plugins.get());
        window->show();
        if (!QTest::qWaitForWindowExposed(window.get())) qWarning("window not exposed");
        plugins->start();
    }
    ~Rig() {
        plugins.reset();
        window.reset();
        controller->shutdown();
    }
    LyricsPlugin* plugin() const { return dynamic_cast<LyricsPlugin*>(plugins->instance(QStringLiteral("lyrics"))); }
    LyricsPanel* panel() const { return plugin()->panel(); }
    QStringList lines() const {
        QStringList out;
        for (int i = 0; i < panel()->lines->count(); ++i) out.append(panel()->lines->item(i)->text());
        return out;
    }
    void play(TrackPtr track, qint64 duration = 180'000) {
        PlaylistPtr playlist = window->playlist();
        playlist->addTracks({track});
        player->playEntry(playlist, playlist->at(playlist->size() - 1).entryId);
        engine.startTrack(engine.lastCall(QStringLiteral("open"))->args.at(1).toULongLong(), track->uri, duration, true,
                          track->title, track->artist, track->album);
        controller->poll();
    }
    void openPanel() {
        QAction* action = nullptr;
        for (QAction* a : window->pluginsMenu->actions()) {
            if (a->text() == u"Lyrics") action = a;
        }
        QVERIFY(action != nullptr);
        QCOMPARE(action->shortcut().toString(), QStringLiteral("Ctrl+Shift+L"));
        action->trigger();
        QVERIFY(plugin()->dock()->isVisible());
    }
    TrackPtr harbor() {
        const QString path = touch(tmp.filePath(QStringLiteral("music/Harbor Lights.flac")));
        TrackPtr t = track(path, QStringLiteral("Harbor Lights"));
        t->artist = QStringLiteral("The Night Shift");
        t->album = QStringLiteral("Night Songs");
        t->durationMs = 180'400;
        return t;
    }

    FakeLrclib& server;
    QTemporaryDir tmp;
    FakeAudioEngine engine;
    std::unique_ptr<PlaybackController> controller;
    std::unique_ptr<PlaylistPlayer> player;
    AppConfig config;
    std::unique_ptr<SessionStore> session;
    std::unique_ptr<PlaylistManager> manager;
    IconProvider icons;
    std::unique_ptr<MainWindow> window;
    std::unique_ptr<PluginManager> plugins;
};

TrackPtr tagged(const QString& path, const QString& title, const QString& artist, const QString& album = {},
                std::optional<qint64> duration = std::nullopt) {
    TrackPtr t = track(path, title);
    t->artist = artist;
    t->album = album;
    t->durationMs = duration;
    return t;
}

}  // namespace

class TestLyrics : public QObject {
    Q_OBJECT

private slots:
    void cleanup() { QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete); }

    // ---- format i izbor ------------------------------------------------------------------------
    void lrcParsing() {
        const QString text = QStringLiteral(
            "﻿[ar:Someone]\n[ti:Song]\n[offset:+500]\n"
            "[00:12.50][01:02.00]Chorus\n[00:05.1]Intro line\n[00:20]\n[1:30.123]Late\r\nnot timed\n");
        const Lyrics lyrics = parseLrc(text, QStringLiteral("x.lrc"));
        QVERIFY(lyrics.synced() && lyrics.source == u"x.lrc");
        QCOMPARE(lyrics.lines, (QStringList{QStringLiteral("Intro line"), QStringLiteral("Chorus"), QString(),
                                            QStringLiteral("Chorus"), QStringLiteral("Late")}));
        QCOMPARE(lyrics.times, (QList<qint64>{4600, 12000, 19500, 61500, 89623}));   // offset +500 = tekst ranije
        QCOMPARE(lyrics.lineAt(0), -1);
        QCOMPARE(lyrics.lineAt(4600), 0);
        QCOMPARE(lyrics.lineAt(15000), 1);
        QCOMPARE(lyrics.lineAt(10'000'000), 4);
        const Lyrics again = parseLrc(lyrics.toLrc());
        QCOMPARE(again.lines, lyrics.lines);
        QList<qint64> rounded;
        for (qint64 t : lyrics.times) rounded.append(t / 10 * 10);
        QCOMPARE(again.times, rounded);

        const Lyrics plain = parseLrc(QStringLiteral("\n\nFirst\n\nSecond\n[length: 3:20]\n\n"));
        QVERIFY(!plain.synced());
        QCOMPARE(plain.lines, (QStringList{QStringLiteral("First"), QString(), QStringLiteral("Second")}));
        QCOMPARE(plain.lineAt(5000), -1);
        QVERIFY(parseLrc(QString()).lines.isEmpty());
    }

    void queriesAndBestMatch() {
        QCOMPARE(queryFromStreamTitle(QStringLiteral("Miles Davis - So What")),
                 (LyricsQuery{QStringLiteral("So What"), QStringLiteral("Miles Davis"), {}, {}}));
        QCOMPARE(queryFromStreamTitle(QStringLiteral("'Ana – Moon (Radio Edit)'")),
                 (LyricsQuery{QStringLiteral("Moon (Radio Edit)"), QStringLiteral("Ana"), {}, {}}));
        QVERIFY(!queryFromStreamTitle(QStringLiteral("Jingle FM")));
        QVERIFY(!queryFromStreamTitle(QStringLiteral(" - ")));
        QCOMPARE(parseQueryText(QStringLiteral("Only Title")), (LyricsQuery{QStringLiteral("Only Title"), {}, {}, {}}));
        QVERIFY(!parseQueryText(QStringLiteral("  ")));
        QCOMPARE(normalizeTitle(QStringLiteral("Đurđevdan (2011 Remaster)")), normalizeTitle(QStringLiteral("đurđevdan")));
        QCOMPARE(normalizeTitle(QStringLiteral("Café Del Mar!")), QStringLiteral("cafe del mar"));
        QCOMPARE((LyricsQuery{QStringLiteral("Song"), QStringLiteral("Artist"), QStringLiteral("A"), 100}).key(),
                 (LyricsQuery{QStringLiteral("song!"), QStringLiteral("ARTIST"), QStringLiteral("B"), 100}).key());
        QCOMPARE((LyricsQuery{QStringLiteral("Harbor Lights"), QStringLiteral("The Night Shift"), {}, 180}).key(),
                 QStringLiteral("the night shift|harbor lights|180"));   // isti ključ kao u Python verziji

        auto r = [](const QString& title, const QString& artist, double duration, const char* field, const QString& text) {
            return QJsonObject{{QStringLiteral("trackName"), title},
                               {QStringLiteral("artistName"), artist},
                               {QStringLiteral("duration"), duration},
                               {QString::fromLatin1(field), text}};
        };
        const QJsonArray records{
            r(QStringLiteral("Song"), QStringLiteral("Band"), 300, "plainLyrics", QStringLiteral("far off")),
            r(QStringLiteral("Song"), QStringLiteral("Band"), 181, "plainLyrics", QStringLiteral("plain near")),
            r(QStringLiteral("Song"), QStringLiteral("Band"), 183, "syncedLyrics", QStringLiteral("[00:01.00]synced")),
            r(QStringLiteral("Song"), QStringLiteral("Other"), 180, "plainLyrics", QStringLiteral("other artist")),
            r(QStringLiteral("Different"), QStringLiteral("Band"), 180, "plainLyrics", QStringLiteral("other song")),
            QStringLiteral("garbage"),
            QJsonObject{{QStringLiteral("trackName"), QStringLiteral("Song")},
                        {QStringLiteral("artistName"), QStringLiteral("Band")},
                        {QStringLiteral("duration"), 180}},
        };
        const std::optional<Lyrics> best = bestMatch(records, {QStringLiteral("Song"), QStringLiteral("Band"), {}, 180});
        QVERIFY(best && best->lines == QStringList{QStringLiteral("synced")});   // sinhronizovan ima prednost
        QVERIFY(bestMatch(QJsonArray{records.at(0), records.at(1)}, {QStringLiteral("Song"), QStringLiteral("Band"), {}, {}}));
        QVERIFY(!bestMatch(records, {QStringLiteral("Nope"), QStringLiteral("Band"), {}, {}}));
        QVERIFY(!bestMatch(QJsonObject{{QStringLiteral("not"), QStringLiteral("a list")}}, {QStringLiteral("Song"), {}, {}, {}}));
        const std::optional<Lyrics> instrumental =
            recordLyrics(QJsonObject{{QStringLiteral("instrumental"), true}, {QStringLiteral("plainLyrics"), QJsonValue::Null}});
        QVERIFY(instrumental && instrumental->instrumental);
    }

    void sidecarAndCache() {
        QTemporaryDir tmp;
        const QString song = touch(tmp.filePath(QStringLiteral("Song.flac")));
        QVERIFY(!readSidecar(song));
        const QByteArray cp1250("\xC8uvaj se\n\x9Aume");   // „Čuvaj se\nšume“ u Windows-1250
        touch(tmp.filePath(QStringLiteral("Song.txt")), cp1250);
        QCOMPARE(readSidecar(song)->lines, (QStringList{QStringLiteral("Čuvaj se"), QStringLiteral("šume")}));
        touch(tmp.filePath(QStringLiteral("Song.lrc")), "[00:01.00]Prvi red");
        QVERIFY(readSidecar(song)->synced());   // .lrc ima prednost nad .txt
        try {
            writeSidecar(song, parseLrc(QStringLiteral("x")));
            QFAIL("exists");
        } catch (const std::runtime_error& error) {
            QVERIFY(QString::fromUtf8(error.what()).contains(QStringLiteral("already exists")));
        }
        const QString existing = touch(tmp.filePath(QStringLiteral(".Other.lrc.tmp")), "keep");
        const QString written = writeSidecar(tmp.filePath(QStringLiteral("Other.mp3")), parseLrc(QStringLiteral("[00:02.00]Hello")));
        QCOMPARE(readText(existing), QStringLiteral("keep"));
        QCOMPARE(QFileInfo(written).fileName(), QStringLiteral("Other.lrc"));
        QCOMPARE(readText(written), QStringLiteral("[00:02.00]Hello\n"));
        QCOMPARE(localSongPath(QStringLiteral("file:///music/a%20b.flac")), QStringLiteral("/music/a b.flac"));
        QCOMPARE(localSongPath(QStringLiteral("http://radio/x")), QString());
        QCOMPARE(sidecarPath(QStringLiteral("/m/a.b.flac")), QStringLiteral("/m/a.b.lrc"));

        LyricsCache cache(tmp.filePath(QStringLiteral("cache")));
        QVERIFY(std::holds_alternative<CacheMiss>(cache.get(QStringLiteral("k"))));
        cache.put(QStringLiteral("k"), parseLrc(QStringLiteral("[00:01.00]A\n[00:02.00]B"), QStringLiteral("lrclib.net")));
        const CacheResult hit = cache.get(QStringLiteral("k"));
        const Lyrics* lyrics = std::get_if<Lyrics>(&hit);
        QVERIFY(lyrics && lyrics->lines == (QStringList{QStringLiteral("A"), QStringLiteral("B")}) && lyrics->synced() &&
                lyrics->source == u"lrclib.net");
        // Ime fajla kao u Python verziji: sha1(ključ).json
        QVERIFY(QFileInfo::exists(tmp.filePath(QStringLiteral("cache/13fbd79c3d390e5d6585a21e11ff5ec1970cff0c.json"))));
        cache.put(QStringLiteral("missing"), std::nullopt);
        QVERIFY(std::holds_alternative<KnownMissing>(cache.get(QStringLiteral("missing"))));   // poznato da nema
        const double future = cache.now() + kLyricsMissTtlS + 10;
        cache.now = [future] { return future; };
        QVERIFY(std::holds_alternative<CacheMiss>(cache.get(QStringLiteral("missing"))));   // posle 7 dana opet pita mrežu
        touch(tmp.filePath(QStringLiteral("cache/broken.json")), "{");
        cache.forget(QStringLiteral("k"));
        QVERIFY(std::holds_alternative<CacheMiss>(cache.get(QStringLiteral("k"))));
        // Keš koji je napisala Python verzija.
        touch(cache.fileFor(QStringLiteral("py")),
              R"({"key": "py", "time": 1.5, "found": true, "lrc": "[00:03.00]Iz Pythona\n", "source": "lrclib.net", "instrumental": false})");
        const CacheResult old = cache.get(QStringLiteral("py"));
        QCOMPARE(std::get<Lyrics>(old).lines, QStringList{QStringLiteral("Iz Pythona")});
    }

    // ---- plugin u prozoru ----------------------------------------------------------------------
    void syncedLyricsFollowSeekCacheAndSave() {
        FakeLrclib server;
        Rig rig(server);
        QCOMPARE(rig.plugins->record(QStringLiteral("lyrics"))->status, PluginStatus::Active);
        TrackPtr song = rig.harbor();
        rig.play(song);
        QVERIFY(server.http.requests.isEmpty());   // panel zatvoren: bez mreže
        QVERIFY(!rig.plugin()->timer()->isActive());
        rig.openPanel();
        QVERIFY(waitUntil([&] { return rig.panel()->lyrics().has_value(); }, 5000));
        QCOMPARE(server.http.paths(), QStringList{QStringLiteral("/api/get")});   // tačan pogodak
        QVERIFY2(server.http.requests.at(0).target.contains(QStringLiteral("duration=180")),
                 qUtf8Printable(server.http.requests.at(0).target));
        QVERIFY(server.http.requests.at(0).target.contains(QStringLiteral("album_name=Night+Songs")));
        QVERIFY(server.http.requests.at(0).headers.value(QStringLiteral("user-agent")).startsWith(QStringLiteral("AudioWaveNext/")));
        QCOMPARE(rig.lines(), (QStringList{QStringLiteral("First line"), QStringLiteral("Second line"), QStringLiteral("Third line"),
                                          QStringLiteral("♪"), QStringLiteral("Last line")}));
        QCOMPARE(rig.panel()->heading->text(), QStringLiteral("The Night Shift – Harbor Lights"));
        QVERIFY(rig.panel()->status->text().contains(QStringLiteral("lrclib.net")));
        QVERIFY(rig.plugin()->timer()->isActive());

        rig.engine.position = 6000;
        rig.controller->poll();
        QVERIFY(waitUntil([&] { return rig.panel()->currentLine() == 1; }, 2000));
        QVERIFY(rig.panel()->lines->item(1)->font().bold() && !rig.panel()->lines->item(0)->font().bold());

        emit rig.panel()->lines->itemClicked(rig.panel()->lines->item(4));   // klik na red premotava
        QCOMPARE(rig.engine.lastCall(QStringLiteral("seek"))->args.at(0).toLongLong(), 20000LL);
        QCOMPARE(rig.panel()->currentLine(), 4);

        rig.engine.setState(PlaybackState::Paused);
        rig.controller->poll();
        QVERIFY(waitUntil([&] { return !rig.plugin()->timer()->isActive(); }, 1000));

        QVERIFY(rig.panel()->saveButton->isEnabled());
        const QString saved = rig.plugin()->saveSidecar();
        QCOMPARE(saved, sidecarPath(song->uri));
        QVERIFY(readText(saved).startsWith(QStringLiteral("[00:01.00]First line\n")));
        QVERIFY(!rig.panel()->saveButton->isEnabled());

        // isti tekst drugi put: iz fajla pored pesme, bez mreže
        rig.plugin()->refresh(true);
        QCOMPARE(server.http.requests.size(), 1);
        QVERIFY(rig.panel()->status->text().startsWith(QStringLiteral("From Harbor Lights.lrc")));
        QVERIFY(!rig.panel()->againButton->isEnabled());
    }

    void cacheSearchFallbackAndMissing() {
        FakeLrclib server;
        Rig rig(server);
        rig.openPanel();
        // bez albuma → odmah /api/search; trajanje bira pravu verziju
        rig.play(tagged(rig.tmp.filePath(QStringLiteral("live.flac")), QStringLiteral("Harbor Lights"),
                        QStringLiteral("The Night Shift"), {}, 245'000),
                 245'000);
        QVERIFY(waitUntil([&] { return rig.panel()->lyrics().has_value(); }, 5000));
        QCOMPARE(server.http.paths(), QStringList{QStringLiteral("/api/search")});
        QCOMPARE(rig.lines(), QStringList{QStringLiteral("Live version words")});
        QVERIFY(!rig.panel()->lyrics()->synced() && !rig.plugin()->timer()->isActive());

        // pogrešan album → /api/get 404 → /api/search
        rig.play(tagged(rig.tmp.filePath(QStringLiteral("moon.flac")), QStringLiteral("Paper Moon"), QStringLiteral("Ana Kovač"),
                        QStringLiteral("Wrong"), 200'000),
                 200'000);
        const QStringList moon{QStringLiteral("Plain words only"), QStringLiteral("Second verse")};
        QVERIFY(waitUntil([&] { return rig.lines() == moon; }, 5000));
        QCOMPARE(server.http.paths().mid(1), (QStringList{QStringLiteral("/api/get"), QStringLiteral("/api/search")}));

        // nepoznata pesma: poruka, a „nema“ se pamti
        rig.play(tagged(rig.tmp.filePath(QStringLiteral("x.flac")), QStringLiteral("Nobody Knows"), QStringLiteral("Nobody"), {},
                        100'000),
                 100'000);
        QVERIFY(waitUntil([&] { return rig.panel()->status->text().contains(QStringLiteral("No lyrics found")); }, 5000));
        const qsizetype count = server.http.requests.size();
        QVERIFY(rig.panel()->againButton->isEnabled());
        rig.plugin()->forgetShown();
        rig.plugin()->refresh();
        QCOMPARE(server.http.requests.size(), count);
        QVERIFY(rig.panel()->status->text().contains(QStringLiteral("No lyrics found")));

        // ručna pretraga iz panela
        rig.panel()->query->setText(QStringLiteral("Ana Kovač - Paper Moon"));
        rig.panel()->searchButton->click();
        QVERIFY(waitUntil([&] { return rig.lines() == moon; }, 5000));

        // Search Again preskače keš
        rig.panel()->againButton->setEnabled(true);
        rig.panel()->againButton->click();
        QVERIFY(waitUntil([&] { return server.http.requests.size() > count + 1; }, 5000));

        // instrumental
        rig.play(tagged(rig.tmp.filePath(QStringLiteral("sw.flac")), QStringLiteral("So What"), QStringLiteral("Miles Davis"),
                        QStringLiteral("Kind of Blue"), 562'000),
                 562'000);
        QVERIFY(waitUntil([&] { return rig.lines() == QStringList{QStringLiteral("♪ Instrumental ♪")}; }, 5000));
        QVERIFY(!rig.panel()->saveButton->isEnabled());

        // posle restarta plugina tekst dolazi iz keša
        const qsizetype before = server.http.requests.size();
        rig.plugins->setEnabled(QStringLiteral("lyrics"), false);
        rig.plugins->setEnabled(QStringLiteral("lyrics"), true);
        rig.plugin()->dock()->show();
        QVERIFY(waitUntil([&] { return rig.panel()->lyrics().has_value(); }, 2000));
        QCOMPARE(rig.lines(), QStringList{QStringLiteral("♪ Instrumental ♪")});
        QCOMPARE(server.http.requests.size(), before);
    }

    void radioStreamTitle() {
        FakeLrclib server;
        Rig rig(server);
        rig.openPanel();
        rig.play(track(QStringLiteral("http://radio.example.com/live"), QStringLiteral("Jazz FM")), -1);
        QVERIFY(rig.panel()->status->text().contains(QStringLiteral("doesn't say which song")));
        const quint64 request = rig.engine.lastCall(QStringLiteral("open"))->args.at(1).toULongLong();
        rig.engine.push(EventType::StreamTitle, request, 0, QStringLiteral("Bijelo Dugme - Đurđevdan"));
        rig.controller->poll();
        QVERIFY(waitUntil([&] { return rig.lines() == QStringList{QStringLiteral("Proljeće")}; }, 5000));
        QCOMPARE(server.http.paths(), QStringList{QStringLiteral("/api/search")});
        QCOMPARE(rig.panel()->heading->text(), QStringLiteral("Bijelo Dugme – Đurđevdan"));
        QVERIFY(!rig.panel()->saveButton->isEnabled());   // radio nema fajl
        rig.engine.push(EventType::StreamTitle, request, 0, QStringLiteral("Station jingle"));
        rig.controller->poll();
        QVERIFY(waitUntil([&] { return rig.panel()->status->text().contains(QStringLiteral("doesn't look like Artist - Title")); },
                          2000));
        QCOMPARE(rig.panel()->query->text(), QStringLiteral("Station jingle"));
    }

    void untaggedOfflineAndErrors() {
        FakeLrclib server;
        Rig rig(server, {{QStringLiteral("online"), false}, {QStringLiteral("panel_visible"), true}});
        QVERIFY(rig.plugin()->dock()->isVisible());
        rig.play(track(rig.tmp.filePath(QStringLiteral("track01.mp3"))));
        QVERIFY(rig.panel()->status->text().contains(QStringLiteral("no artist or title tags")));
        QCOMPARE(rig.panel()->query->text(), QStringLiteral("track01"));
        rig.play(rig.harbor());
        QVERIFY(rig.panel()->status->text().contains(QStringLiteral("turned off")));
        QVERIFY(server.http.requests.isEmpty());

        rig.plugins->record(QStringLiteral("lyrics"))->context->settings().setValue(QStringLiteral("online"), true);
        server.http.fail = 5;
        rig.plugin()->refresh(true);
        QVERIFY(waitUntil([&] { return rig.panel()->status->text().contains(QStringLiteral("failed")); }, 5000));
        QVERIFY2(rig.panel()->status->text().contains(QStringLiteral("error 503")), qUtf8Printable(rig.panel()->status->text()));
        QVERIFY(rig.panel()->againButton->isEnabled());
        server.http.fail = 0;
        rig.panel()->againButton->click();
        QVERIFY(waitUntil([&] { return rig.panel()->lyrics().has_value(); }, 5000));

        // gašenje plugina usred zahteva ne sme da sruši ništa
        server.http.delayMs = 100;
        rig.plugin()->refresh(true);
        rig.plugins->setEnabled(QStringLiteral("lyrics"), false);
        QTest::qWait(300);
        QCOMPARE(rig.plugins->record(QStringLiteral("lyrics"))->status, PluginStatus::Disabled);
        QVERIFY(QFileInfo(rig.tmp.filePath(QStringLiteral("plugin-data/lyrics"))).isDir());
    }

    void settingsWidget() {
        FakeLrclib server;
        Rig rig(server);
        std::unique_ptr<QWidget> widget(rig.plugin()->createSettingsWidget(nullptr));
        auto* online = widget->findChild<QCheckBox*>(QStringLiteral("online"));
        online->setChecked(false);
        auto* address = widget->findChild<QLineEdit*>(QStringLiteral("server"));
        address->setText(QStringLiteral("lyrics.example.org/"));
        emit address->editingFinished();
        plugin::Settings& settings = rig.plugins->record(QStringLiteral("lyrics"))->context->settings();
        QCOMPARE(settings.boolValue(QStringLiteral("online"), true), false);
        QCOMPARE(settings.stringValue(QStringLiteral("server")), QStringLiteral("https://lyrics.example.org/"));
        QCOMPARE(rig.plugin()->client()->server(), QStringLiteral("https://lyrics.example.org"));
    }
};

QTEST_MAIN(TestLyrics)
#include "test_lyrics.moc"
