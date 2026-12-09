// cpp/tests/core/test_formats.cpp
// M3U8/M3U, PLS i interni .awpl format: čitanje, pisanje, putanje, kodiranje i povratno čuvanje.
#include <QJsonArray>

#include <system_error>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include "playlist/serializers/formats.h"
#include "playlist/serializers/io.h"
#include "test_support.h"

using namespace aw;
using namespace aw::test;

namespace {

const QString kBase = QStringLiteral("/home/alen/Music");

QStringList uris(const QList<ParsedItem>& items) {
    QStringList out;
    for (const ParsedItem& i : items) out.append(i.uri);
    return out;
}

QStringList entryUris(const Playlist& p) {
    QStringList out;
    for (const PlaylistEntry& e : p.entries()) out.append(e.track->uri);
    return out;
}

QStringList entryTitles(const Playlist& p) {
    QStringList out;
    for (const PlaylistEntry& e : p.entries()) out.append(e.track->title.isEmpty() ? QStringLiteral("<none>") : e.track->title);
    return out;
}

// cp1250 bajtovi za tekst (samo znakovi koji se koriste u testu).
QByteArray cp1250(const QString& text) {
    QByteArray out;
    for (QChar c : text) {
        switch (c.unicode()) {
        case 0x0110: out.append('\xD0'); break;   // Đ
        case 0x0111: out.append('\xF0'); break;   // đ
        case 0x0161: out.append('\x9A'); break;   // š
        case 0x010D: out.append('\xE8'); break;   // č
        case 0x0107: out.append('\xE6'); break;   // ć
        default: out.append(static_cast<char>(c.unicode()));
        }
    }
    return out;
}

}  // namespace

class TestFormats : public QObject {
    Q_OBJECT

private slots:
    // ---- pomoćne funkcije --------------------------------------------------
    void resolveLocationVariants() {
        QCOMPARE(resolveLocation(QStringLiteral("Rock/01 a.mp3"), kBase), std::optional<QString>(QStringLiteral("/home/alen/Music/Rock/01 a.mp3")));
        QCOMPARE(resolveLocation(QStringLiteral("../Other/b.flac"), kBase), std::optional<QString>(QStringLiteral("/home/alen/Other/b.flac")));
        QCOMPARE(resolveLocation(QStringLiteral("/abs/c.ogg"), kBase), std::optional<QString>(QStringLiteral("/abs/c.ogg")));
        QCOMPARE(resolveLocation(QStringLiteral("file:///abs/A%20B.mp3"), kBase), std::optional<QString>(QStringLiteral("/abs/A B.mp3")));
        QCOMPARE(resolveLocation(QStringLiteral("http://radio.example:8000/live"), kBase),
                 std::optional<QString>(QStringLiteral("http://radio.example:8000/live")));
        QCOMPARE(resolveLocation(QStringLiteral("Rock\\02 b.mp3"), kBase), std::optional<QString>(QStringLiteral("/home/alen/Music/Rock/02 b.mp3")));
        QCOMPARE(resolveLocation(QStringLiteral("C:\\Music\\x.mp3"), kBase), std::optional<QString>(QStringLiteral("C:\\Music\\x.mp3")));
        QCOMPARE(resolveLocation(QStringLiteral("   "), kBase), std::nullopt);
        QCOMPARE(resolveLocation(QStringLiteral("/a/./b//c/../d.mp3"), kBase), std::optional<QString>(QStringLiteral("/a/b/d.mp3")));
    }

    void formatLocationRelativeOnlyInsideBase() {
        const TrackPtr inside = Track::fromUri(QStringLiteral("/home/alen/Music/Rock/a.mp3"));
        const TrackPtr outside = Track::fromUri(QStringLiteral("/mnt/usb/b.mp3"));
        const TrackPtr stream = Track::fromUri(QStringLiteral("https://radio/live"));
        QCOMPARE(formatLocation(*inside, kBase, true), QStringLiteral("Rock/a.mp3"));
        QCOMPARE(formatLocation(*inside, kBase, false), QStringLiteral("/home/alen/Music/Rock/a.mp3"));
        QCOMPARE(formatLocation(*outside, kBase, true), QStringLiteral("/mnt/usb/b.mp3"));
        QCOMPARE(formatLocation(*stream, kBase, true), QStringLiteral("https://radio/live"));
        // "/home/alen/MusicX" nije ispod "/home/alen/Music" (poređenje po delovima putanje).
        QCOMPARE(formatLocation(*Track::fromUri(QStringLiteral("/home/alen/MusicX/a.mp3")), kBase, true),
                 QStringLiteral("/home/alen/MusicX/a.mp3"));
    }

    void splitDisplayCases() {
        QCOMPARE(splitDisplay(QStringLiteral("Artist - Title - Remix")), std::make_pair(QStringLiteral("Artist"), QStringLiteral("Title - Remix")));
        QCOMPARE(splitDisplay(QStringLiteral("Just a title")), std::make_pair(QString(), QStringLiteral("Just a title")));
        QCOMPARE(splitDisplay(QStringLiteral(" - weird")), std::make_pair(QString(), QStringLiteral("- weird")));
        QCOMPARE(splitDisplay(QString()), std::make_pair(QString(), QString()));
    }

    void sniffFormatCases() {
        QCOMPARE(sniffFormat(QStringLiteral("\uFEFF#EXTM3U\n")), std::optional<PlaylistFormat>(PlaylistFormat::M3U8));
        QCOMPARE(sniffFormat(QStringLiteral("[playlist]\nFile1=a")), std::optional<PlaylistFormat>(PlaylistFormat::PLS));
        QCOMPARE(sniffFormat(QStringLiteral("  {\"format\": 1}")), std::optional<PlaylistFormat>(PlaylistFormat::AWPL));
        QCOMPARE(sniffFormat(QStringLiteral("just text")), std::nullopt);
    }

    void decodeAndSplitLines() {
        QCOMPARE(decodeText(QByteArray("\xEF\xBB\xBFok")), QStringLiteral("ok"));
        QCOMPARE(decodeText(cp1250(QStringLiteral("Đorđe"))), QStringLiteral("Đorđe"));
        QCOMPARE(decodeText(QByteArray("\x81\xFF")), QString::fromLatin1("\x81\xFF"));   // nije ni UTF-8 ni cp1250 → Latin-1
        QCOMPARE(splitLines(QStringLiteral("a\r\nb\rc\nd\u2028e")),
                 (QStringList{QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c"), QStringLiteral("d"), QStringLiteral("e")}));
        QCOMPARE(normPath(QStringLiteral("a/../../b")), QStringLiteral("../b"));
        QCOMPARE(normPath(QStringLiteral("/../x/")), QStringLiteral("/x"));
    }

    // ---- M3U8 -------------------------------------------------------------
    void parseExtendedM3u() {
        const QString text = QStringLiteral(
            "\uFEFF#EXTM3U\n"
            "#PLAYLIST:Road Trip\n"
            "#EXTINF:215,Daft Punk - Digital Love\n"
            "Daft Punk/Digital Love.flac\n"
            "\n"
            "# a comment\n"
            "#EXTINF:-1 tvg-name=\"News, 24h\" tvg-logo=\"x.png\",Radio News\n"
            "http://radio.example/news\n"
            "#EXTINF:12.6,\n"
            "/abs/no title.mp3\n"
            "#EXTVLCOPT:network-caching=1000\n"
            "file:///abs/plain%20file.ogg\n");
        const ParsedPlaylist parsed = parseM3u(text, kBase);
        QCOMPARE(parsed.name, QStringLiteral("Road Trip"));
        QCOMPARE(uris(parsed.items), (QStringList{QStringLiteral("/home/alen/Music/Daft Punk/Digital Love.flac"),
                                                  QStringLiteral("http://radio.example/news"), QStringLiteral("/abs/no title.mp3"),
                                                  QStringLiteral("/abs/plain file.ogg")}));
        const auto& first = parsed.items[0];
        QCOMPARE(first.artist, QStringLiteral("Daft Punk"));
        QCOMPARE(first.title, QStringLiteral("Digital Love"));
        QCOMPARE(first.durationMs, std::optional<qint64>(215'000));
        QCOMPARE(parsed.items[1].title, QStringLiteral("Radio News"));
        QCOMPARE(parsed.items[1].durationMs, std::nullopt);
        QCOMPARE(parsed.items[2].title, QString());
        QCOMPARE(parsed.items[2].durationMs, std::optional<qint64>(12'600));
        QCOMPARE(parsed.items[3].title, QString());               // EXTINF se ne prenosi na sledeću stavku
        QCOMPARE(parsed.items[3].durationMs, std::nullopt);
    }

    void plainM3uWithoutHeader() {
        QCOMPARE(uris(parseM3u(QStringLiteral("a.mp3\nb.mp3\n"), kBase).items),
                 (QStringList{QStringLiteral("/home/alen/Music/a.mp3"), QStringLiteral("/home/alen/Music/b.mp3")}));
    }

    void m3u8RoundtripWithRelativePaths() {
        QTemporaryDir tmp;
        const QString music = tmp.path() + QStringLiteral("/Music");
        auto playlist = Playlist::create(QStringLiteral("Mix"));
        auto a = track(music + QStringLiteral("/Rock/a.flac"), QStringLiteral("Song A"));
        a->artist = QStringLiteral("Band");
        a->durationMs = 61'400;
        auto c = track(tmp.path() + QStringLiteral("/elsewhere/c.ogg"));
        c->durationMs = 5'000;
        auto radio = track(QStringLiteral("http://radio.example/live"), QStringLiteral("Live Radio"));
        playlist->addTracks({a, track(music + QStringLiteral("/b.mp3")), c, radio});
        const QString target = savePlaylist(*playlist, music + QStringLiteral("/mix.m3u8"));
        QCOMPARE(readText(target).split(u'\n', Qt::SkipEmptyParts),
                 (QStringList{QStringLiteral("#EXTM3U"), QStringLiteral("#PLAYLIST:Mix"), QStringLiteral("#EXTINF:61,Band - Song A"),
                              QStringLiteral("Rock/a.flac"), QStringLiteral("b.mp3"), QStringLiteral("#EXTINF:5,c"),
                              tmp.path() + QStringLiteral("/elsewhere/c.ogg"), QStringLiteral("#EXTINF:-1,Live Radio"),
                              QStringLiteral("http://radio.example/live")}));
        auto loaded = loadPlaylist(target);
        QCOMPARE(loaded->name(), QStringLiteral("Mix"));
        QCOMPARE(loaded->fileFormat(), QStringLiteral("m3u8"));
        QVERIFY(!loaded->dirty());
        QCOMPARE(entryUris(*loaded), entryUris(*playlist));
        QCOMPARE(entryTitles(*loaded), (QStringList{QStringLiteral("Song A"), QStringLiteral("<none>"), QStringLiteral("<none>"),
                                                     QStringLiteral("Live Radio")}));
        QCOMPARE(loaded->at(0).track->artist, QStringLiteral("Band"));
        QCOMPARE(loaded->at(0).track->durationMs, std::optional<qint64>(61'000));   // M3U čuva cele sekunde
    }

    void legacyM3uInCp1250() {
        QTemporaryDir tmp;
        const QString path = touch(tmp.path() + QStringLiteral("/stara.m3u"),
                                   cp1250(QStringLiteral("#EXTM3U\n#EXTINF:100,Đorđe Balašević - Računajte na nas\nmuzika/č.mp3\n")));
        const ParsedPlaylist parsed = readPlaylist(path);
        QCOMPARE(parsed.format, PlaylistFormat::M3U);
        QCOMPARE(parsed.items[0].artist, QStringLiteral("Đorđe Balašević"));
        QCOMPARE(parsed.items[0].uri, tmp.path() + QStringLiteral("/muzika/č.mp3"));
    }

    // ---- PLS ---------------------------------------------------------------
    void parsePlsOutOfOrderAndCaseInsensitive() {
        const QString text = QStringLiteral(
            "[Playlist]\nNumberOfEntries=3\nFile2=http://radio.example/2\nTitle2=Second Radio\nLength2=-1\n"
            "file1=Albums/one.flac\nTITLE1=Artist - One\nlength1=93\nFile3=three.mp3\nVersion=2\n");
        const ParsedPlaylist parsed = parsePls(text, kBase);
        QCOMPARE(uris(parsed.items), (QStringList{QStringLiteral("/home/alen/Music/Albums/one.flac"), QStringLiteral("http://radio.example/2"),
                                                  QStringLiteral("/home/alen/Music/three.mp3")}));
        QCOMPARE(parsed.items[0].artist, QStringLiteral("Artist"));
        QCOMPARE(parsed.items[0].title, QStringLiteral("One"));
        QCOMPARE(parsed.items[0].durationMs, std::optional<qint64>(93'000));
        QCOMPARE(parsed.items[1].title, QStringLiteral("Second Radio"));
        QCOMPARE(parsed.items[1].durationMs, std::nullopt);
        QCOMPARE(parsed.items[2].title, QString());
    }

    void plsRequiresHeader() {
        QVERIFY_THROWS_EXCEPTION(PlaylistFormatError, parsePls(QStringLiteral("File1=a.mp3\n"), kBase));
    }

    void plsRoundtrip() {
        QTemporaryDir tmp;
        auto playlist = Playlist::create(QStringLiteral("Radio"));
        auto a = track(tmp.path() + QStringLiteral("/a.mp3"), QStringLiteral("A"));
        a->durationMs = 10'000;
        playlist->addTracks({a, track(QStringLiteral("https://radio.example/x"), QStringLiteral("X FM"))});
        const QString target = savePlaylist(*playlist, tmp.path() + QStringLiteral("/radio.pls"));
        const QStringList lines = readText(target).split(u'\n');
        QCOMPARE(lines.first(), QStringLiteral("[playlist]"));
        for (const char* expected : {"NumberOfEntries=2", "Version=2", "File1=a.mp3", "Length2=-1"}) {
            QVERIFY2(lines.contains(QLatin1String(expected)), expected);
        }
        auto loaded = loadPlaylist(target);
        QCOMPARE(loaded->name(), QStringLiteral("radio"));   // PLS ne čuva ime; koristi se ime fajla
        QCOMPARE(entryTitles(*loaded), (QStringList{QStringLiteral("A"), QStringLiteral("X FM")}));
        QVERIFY(loaded->at(1).track->isStream());
    }

    // ---- interni .awpl -----------------------------------------------------
    void awplRoundtripKeepsFullMetadata() {
        QTemporaryDir tmp;
        auto playlist = Playlist::create(QStringLiteral("Lossless"));
        auto x = track(tmp.path() + QStringLiteral("/x.flac"), QStringLiteral("X"));
        x->artist = QStringLiteral("A");
        x->album = QStringLiteral("B");
        x->albumArtist = QStringLiteral("AA");
        x->genre = QStringLiteral("Jazz");
        x->trackNo = 3;
        x->discNo = 1;
        x->year = 1959;
        x->durationMs = 123'456;
        playlist->addTracks({x});
        const QString target = savePlaylist(*playlist, tmp.path() + QStringLiteral("/lossless.awpl"));
        const QJsonObject document = QJsonDocument::fromJson(readText(target).toUtf8()).object();
        QCOMPARE(document.value(QStringLiteral("format")).toString(), QStringLiteral("audiowave-playlist"));
        QCOMPARE(document.value(QStringLiteral("schema")).toInt(), 1);
        auto loaded = loadPlaylist(target);
        const Track& t = *loaded->at(0).track;
        QCOMPARE(loaded->name(), QStringLiteral("Lossless"));
        QCOMPARE(t.title, QStringLiteral("X"));
        QCOMPARE(t.artist, QStringLiteral("A"));
        QCOMPARE(t.album, QStringLiteral("B"));
        QCOMPARE(t.albumArtist, QStringLiteral("AA"));
        QCOMPARE(t.genre, QStringLiteral("Jazz"));
        QCOMPARE(t.trackNo, std::optional<int>(3));
        QCOMPARE(t.discNo, std::optional<int>(1));
        QCOMPARE(t.year, std::optional<int>(1959));
        QCOMPARE(t.durationMs, std::optional<qint64>(123'456));
    }

    void awplRejectsNewerSchemaAndForeignJson() {
        try {
            parseAwpl(QStringLiteral(R"({"format": "audiowave-playlist", "schema": 99, "entries": []})"), kBase);
            QFAIL("expected PlaylistFormatError");
        } catch (const PlaylistFormatError& e) {
            QVERIFY(QString::fromUtf8(e.what()).contains(QStringLiteral("newer")));
        }
        QVERIFY_THROWS_EXCEPTION(PlaylistFormatError, parseAwpl(QStringLiteral(R"({"something": "else"})"), kBase));
        QVERIFY_THROWS_EXCEPTION(PlaylistFormatError, parseAwpl(QStringLiteral("{broken"), kBase));
    }

    void awplSkipsMalformedEntries() {
        const QString text = QStringLiteral(
            R"({"format": "audiowave-playlist", "schema": 1, "name": "N", "entries": [{"uri": "/ok.mp3", "duration_ms": "long", "track_no": true}, {"title": "no uri"}, "garbage"]})");
        const ParsedPlaylist parsed = parseAwpl(text, kBase);
        QCOMPARE(uris(parsed.items), QStringList{QStringLiteral("/ok.mp3")});
        QCOMPARE(parsed.items[0].durationMs, std::nullopt);
        QCOMPARE(parsed.items[0].trackNo, std::nullopt);
    }

    void readsAwplWrittenByPythonVersion() {
        // Tačan izlaz Python json.dumps(..., ensure_ascii=False, indent=1) iz sesije.
        const QString text = QStringLiteral(
            "{\n \"format\": \"audiowave-playlist\",\n \"schema\": 1,\n \"name\": \"Domaće\",\n \"entries\": [\n  {\n"
            "   \"uri\": \"/home/alen/Muzika/Balašević/01 Računajte na nas.flac\",\n   \"title\": \"Računajte na nas\",\n"
            "   \"artist\": \"Đorđe Balašević\",\n   \"track_no\": 1,\n   \"year\": 1982,\n   \"duration_ms\": 254000\n  },\n"
            "  {\n   \"uri\": \"http://stream.example/live\"\n  }\n ]\n}\n");
        const ParsedPlaylist parsed = parseAwpl(text, kBase);
        QCOMPARE(parsed.name, QStringLiteral("Domaće"));
        QCOMPARE(parsed.items.size(), 2);
        QCOMPARE(parsed.items[0].artist, QStringLiteral("Đorđe Balašević"));
        QCOMPARE(parsed.items[0].year, std::optional<int>(1982));
        QCOMPARE(parsed.items[0].durationMs, std::optional<qint64>(254'000));
    }

    // ---- otvaranje i čuvanje --------------------------------------------------
    void emptyPlaylistRoundtripInEveryFormat() {
        QTemporaryDir tmp;
        for (PlaylistFormat f : kAllPlaylistFormats) {
            auto empty = Playlist::create(QStringLiteral("Empty"));
            const QString target = savePlaylist(*empty, tmp.path() + QStringLiteral("/empty") + formatExtension(f));
            QCOMPARE(loadPlaylist(target)->size(), 0);
        }
    }

    void saveAddsExtensionAndMarksClean() {
        QTemporaryDir tmp;
        auto playlist = Playlist::create(QStringLiteral("New"));
        playlist->addTracks({track(tmp.path() + QStringLiteral("/a.mp3"))});
        QVERIFY(playlist->dirty());
        const QString target = savePlaylist(*playlist, tmp.path() + QStringLiteral("/no_extension"));
        QVERIFY(target.endsWith(QStringLiteral("/no_extension.m3u8")));
        QCOMPARE(playlist->filePath(), target);
        QCOMPARE(playlist->fileFormat(), QStringLiteral("m3u8"));
        QVERIFY(!playlist->dirty());
    }

    void saveWithoutPathUsesLinkedFile() {
        QTemporaryDir tmp;
        auto playlist = Playlist::create(QStringLiteral("P"));
        QVERIFY_THROWS_EXCEPTION(std::invalid_argument, savePlaylist(*playlist));
        const QString first = savePlaylist(*playlist, tmp.path() + QStringLiteral("/p.pls"));
        playlist->addTracks({track(tmp.path() + QStringLiteral("/x.mp3"))});
        QCOMPARE(savePlaylist(*playlist), first);
        QCOMPARE(loadPlaylist(first)->at(0).track->uri, tmp.path() + QStringLiteral("/x.mp3"));
    }

    void loadMarksMissingFilesUnavailable() {
        QTemporaryDir tmp;
        touch(tmp.path() + QStringLiteral("/here.mp3"), "x");
        const QString path = touch(tmp.path() + QStringLiteral("/list.m3u8"), "#EXTM3U\nhere.mp3\ngone.mp3\nhttp://radio/x\n");
        auto loaded = loadPlaylist(path);
        QCOMPARE(loaded->at(0).track->available, true);
        QCOMPARE(loaded->at(1).track->available, false);
        QCOMPARE(loaded->at(2).track->available, true);
    }

    void unknownExtensionIsSniffed() {
        QTemporaryDir tmp;
        const QString path = touch(tmp.path() + QStringLiteral("/list.txt"), "[playlist]\nFile1=a.mp3\n");
        QCOMPARE(readPlaylist(path).format, PlaylistFormat::PLS);
        const QString junk = touch(tmp.path() + QStringLiteral("/notes.txt"), "hello");
        QVERIFY_THROWS_EXCEPTION(PlaylistFormatError, readPlaylist(junk));
    }

    void failedSaveKeepsOldFileAndDirtyFlag() {
        QTemporaryDir tmp;
        auto playlist = Playlist::create(QStringLiteral("P"));
        playlist->addTracks({track(tmp.path() + QStringLiteral("/a.mp3"))});
        // Cilj je folder: upis ne može da uspe, plejlista ostaje označena kao izmenjena.
        QDir().mkpath(tmp.path() + QStringLiteral("/p.m3u8/x"));
        QVERIFY_THROWS_EXCEPTION(std::system_error, savePlaylist(*playlist, tmp.path() + QStringLiteral("/p.m3u8")));
        QVERIFY(playlist->dirty());
        QVERIFY(playlist->filePath().isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestFormats)
#include "test_formats.moc"
