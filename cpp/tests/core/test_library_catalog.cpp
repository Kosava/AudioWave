// cpp/tests/core/test_library_catalog.cpp
// Biblioteka: katalog (albumi, izvođači, žanrovi, kompilacije, filter, sortiranje), skeniranje
// muzičkih foldera (inkrementalno, nestali fajlovi, nedostupan folder) i podešavanja.
#include <QDir>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "library/library_catalog.h"
#include "library/library_service.h"
#include "settings/config.h"
#include "test_support.h"

using namespace aw;
using namespace aw::test;

namespace {

TagData tags(const QString& title, const QString& artist, const QString& album, int trackNo = 0, int year = 0,
             const QString& genre = {}, const QString& albumArtist = {}, int disc = 0) {
    TagData d;
    d.ok = true;
    d.title = title;
    d.artist = artist;
    d.album = album;
    d.albumArtist = albumArtist;
    d.genre = genre;
    if (year) d.year = year;
    if (trackNo) d.trackNo = trackNo;
    if (disc) d.discNo = disc;
    d.durationMs = 200'000;
    return d;
}

LibraryRow row(const QString& path, const TagData& d, double added = 1.0) { return LibraryRow{path, d, added}; }

int findAlbum(const LibraryCatalog& c, const QString& title) {
    for (int i = 0; i < c.albums().size(); ++i) {
        if (c.albums().at(i).title == title) return i;
    }
    return -1;
}

QStringList albumTitles(const LibraryCatalog& c, const QList<int>& albums) {
    QStringList out;
    for (int a : albums) out.append(c.albums().at(a).title);
    return out;
}

const LibraryGroup* group(const QList<LibraryGroup>& groups, const QString& name) {
    for (const LibraryGroup& g : groups) {
        if (g.name == name) return &g;
    }
    return nullptr;
}

// Čita „tagove“ iz tabele (ključ: ime fajla); broji pročitane fajlove.
class TableReader : public MetadataReader {
public:
    QHash<QString, TagData> table;
    std::atomic<int> reads{0};
    QList<TagData> readBatch(const QStringList& paths) override {
        QList<TagData> out;
        for (const QString& p : paths) {
            ++reads;
            const QString name = QFileInfo(p).fileName();
            out.append(table.contains(name) ? table.value(name) : tags(QFileInfo(p).completeBaseName(), {}, {}));
        }
        return out;
    }
    std::optional<QByteArray> readCover(const QString&) override { return std::nullopt; }
};

}  // namespace

class TestLibraryCatalog : public QObject {
    Q_OBJECT

private slots:
    void albumsGroupAndSortTracks() {
        const auto c = LibraryCatalog::build({
            row(QStringLiteral("/m/Queen/Opera/02.flac"), tags(QStringLiteral("You're My Best Friend"), QStringLiteral("Queen"), QStringLiteral("A Night at the Opera"), 4, 1975, QStringLiteral("Rock"))),
            row(QStringLiteral("/m/Queen/Opera/01.flac"), tags(QStringLiteral("Death on Two Legs"), QStringLiteral("Queen"), QStringLiteral("A Night at the Opera"), 1, 1975, QStringLiteral("Rock"))),
            row(QStringLiteral("/m/Queen/Opera/11.flac"), tags(QStringLiteral("Bohemian Rhapsody"), QStringLiteral("queen"), QStringLiteral("a night at the opera"), 11, 1975, QStringLiteral("Rock"))),
            row(QStringLiteral("/m/Queen/Jazz/01.flac"), tags(QStringLiteral("Mustapha"), QStringLiteral("Queen"), QStringLiteral("Jazz"), 1, 1978, QStringLiteral("Rock"))),
        });
        QCOMPARE(c->tracks().size(), 4);
        QCOMPARE(c->albums().size(), 2);   // velika slova ne prave novi album
        const LibraryAlbum& opera = c->albums().at(findAlbum(*c, QStringLiteral("A Night at the Opera")));
        QCOMPARE(opera.artist, QStringLiteral("Queen"));
        QCOMPARE(opera.year, 1975);
        QCOMPARE(opera.genre, QStringLiteral("Rock"));
        QCOMPARE(opera.durationMs, 600'000);
        QStringList order;
        for (int t : opera.tracks) order.append(c->tracks().at(t).title());
        QCOMPARE(order, (QStringList{QStringLiteral("Death on Two Legs"), QStringLiteral("You're My Best Friend"),
                                     QStringLiteral("Bohemian Rhapsody")}));
        QCOMPARE(opera.coverPath, QStringLiteral("/m/Queen/Opera/01.flac"));
        QCOMPARE(c->artists().size(), 1);
        QCOMPARE(c->artists().first().albums.size(), 2);
        QCOMPARE(c->artists().first().trackCount, 4);
        QCOMPARE(c->albumOf(QStringLiteral("/m/Queen/Jazz/01.flac")), findAlbum(*c, QStringLiteral("Jazz")));
        QCOMPARE(c->albumOf(QStringLiteral("/elsewhere.flac")), -1);
        QCOMPARE(c->totalDurationMs(), 800'000);
    }

    void discFoldersAndMissingAlbumNames() {
        const auto c = LibraryCatalog::build({
            row(QStringLiteral("/m/Wall/CD2/01.flac"), tags(QStringLiteral("Hey You"), QStringLiteral("Pink Floyd"), QStringLiteral("The Wall"), 1, 1979, {}, {}, 2)),
            row(QStringLiteral("/m/Wall/CD1/01.flac"), tags(QStringLiteral("In the Flesh?"), QStringLiteral("Pink Floyd"), QStringLiteral("The Wall"), 1, 1979, {}, {}, 1)),
            row(QStringLiteral("/m/Loose Songs/a.mp3"), tags(QStringLiteral("A"), QStringLiteral("X"), {})),
            row(QStringLiteral("/m/Loose Songs/b.mp3"), tags({}, QStringLiteral("X"), {})),
        });
        QCOMPARE(c->albums().size(), 2);
        const LibraryAlbum& wall = c->albums().at(findAlbum(*c, QStringLiteral("The Wall")));
        QCOMPARE(wall.tracks.size(), 2);   // CD1 i CD2 su jedan album
        QCOMPARE(c->tracks().at(wall.tracks.first()).title(), QStringLiteral("In the Flesh?"));   // disk 1 prvi
        QCOMPARE(wall.folder, QStringLiteral("/m/Wall"));
        const int loose = findAlbum(*c, QStringLiteral("Loose Songs"));   // bez naziva albuma: ime foldera
        QVERIFY(loose >= 0);
        QCOMPARE(c->tracks().at(c->albums().at(loose).tracks.at(1)).title(), QStringLiteral("b"));   // ime fajla
    }

    void compilationsAndAlbumArtists() {
        const auto c = LibraryCatalog::build({
            row(QStringLiteral("/m/Hits/01.mp3"), tags(QStringLiteral("One"), QStringLiteral("ABBA"), QStringLiteral("Hits 1980"), 1)),
            row(QStringLiteral("/m/Hits/02.mp3"), tags(QStringLiteral("Two"), QStringLiteral("Queen"), QStringLiteral("Hits 1980"), 2)),
            row(QStringLiteral("/m/Hits/03.mp3"), tags(QStringLiteral("Three"), QStringLiteral("Abba"), QStringLiteral("Hits 1980"), 3)),
            // Isti naziv, drugi folder, bez izvođača albuma: drugi album.
            row(QStringLiteral("/m/Other/01.mp3"), tags(QStringLiteral("Four"), QStringLiteral("ABBA"), QStringLiteral("Hits 1980"), 1)),
            // Izvođač albuma spaja foldere.
            row(QStringLiteral("/m/Gold A/01.mp3"), tags(QStringLiteral("Five"), QStringLiteral("ABBA"), QStringLiteral("Gold"), 1, 1992, {}, QStringLiteral("ABBA"))),
            row(QStringLiteral("/m/Gold B/02.mp3"), tags(QStringLiteral("Six"), QStringLiteral("ABBA feat. X"), QStringLiteral("Gold"), 2, 1992, {}, QStringLiteral("ABBA"))),
        });
        QCOMPARE(c->albums().size(), 3 + 0);   // Hits (komp.), Hits (Other), Gold
        int compilation = -1;
        for (int i = 0; i < c->albums().size(); ++i) {
            if (c->albums().at(i).compilation) compilation = i;
        }
        QVERIFY(compilation >= 0);
        QCOMPARE(c->albums().at(compilation).artist, kVariousArtists);
        const LibraryGroup* abba = group(c->artists(), QStringLiteral("ABBA"));
        QVERIFY(abba != nullptr);
        QVERIFY(abba->albums.contains(compilation));   // kompilacija se vidi i kod izvođača pesme
        QCOMPARE(abba->albums.size(), 3);
        QVERIFY(group(c->artists(), QStringLiteral("Queen"))->albums.contains(compilation));
        QVERIFY(group(c->artists(), kVariousArtists) != nullptr);
        const LibraryAlbum& gold = c->albums().at(findAlbum(*c, QStringLiteral("Gold")));
        QCOMPARE(gold.tracks.size(), 2);
        QCOMPARE(gold.artist, QStringLiteral("ABBA"));
        QVERIFY(!gold.compilation);
    }

    void genresAndUnknownsGoLast() {
        const auto c = LibraryCatalog::build({
            row(QStringLiteral("/m/a/1.mp3"), tags(QStringLiteral("a"), QStringLiteral("Zed"), QStringLiteral("Z"), 1, 0, QStringLiteral("Jazz"))),
            row(QStringLiteral("/m/b/1.mp3"), tags(QStringLiteral("b"), QStringLiteral("The Beatles"), QStringLiteral("B"), 1, 0, QStringLiteral("rock"))),
            row(QStringLiteral("/m/c/1.mp3"), tags(QStringLiteral("c"), {}, QStringLiteral("C"))),
            row(QStringLiteral("/m/d/1.mp3"), tags(QStringLiteral("d"), QStringLiteral("Abba"), QStringLiteral("D"), 1, 0, QStringLiteral("Rock"))),
        });
        QStringList artists;
        for (const LibraryGroup& g : c->artists()) artists.append(g.name);
        QCOMPARE(artists, (QStringList{QStringLiteral("Abba"), QStringLiteral("The Beatles"), QStringLiteral("Zed"), kUnknownArtist}));
        QStringList genres;
        for (const LibraryGroup& g : c->genres()) genres.append(g.name);
        QCOMPARE(genres, (QStringList{QStringLiteral("Jazz"), QStringLiteral("rock"), kUnknownGenre}));   // Rock = rock
        QCOMPARE(group(c->genres(), QStringLiteral("rock"))->albums.size(), 2);
    }

    void filterAndSort() {
        const auto c = LibraryCatalog::build({
            row(QStringLiteral("/m/1/1.mp3"), tags(QStringLiteral("Računajte na nas"), QStringLiteral("Đorđe Balašević"), QStringLiteral("Pub"), 1, 1982, QStringLiteral("Pop")), 10.0),
            row(QStringLiteral("/m/2/1.mp3"), tags(QStringLiteral("Teardrop"), QStringLiteral("Massive Attack"), QStringLiteral("Mezzanine"), 1, 1998, QStringLiteral("Trip Hop")), 30.0),
            row(QStringLiteral("/m/3/1.mp3"), tags(QStringLiteral("Bad"), QStringLiteral("Bajaga"), QStringLiteral("Muzika na struju"), 1, 1993, QStringLiteral("Rock")), 20.0),
        });
        const QList<int> all = c->allAlbums();
        QCOMPARE(albumTitles(*c, c->filterAlbums(all, QStringLiteral("djordje"))), QStringList{QStringLiteral("Pub")});   // đ = dj
        QCOMPARE(albumTitles(*c, c->filterAlbums(all, QStringLiteral("racunajte"))), QStringList{QStringLiteral("Pub")});   // naslov pesme
        QCOMPARE(albumTitles(*c, c->filterAlbums(all, QStringLiteral("1998"))), QStringList{QStringLiteral("Mezzanine")});
        QCOMPARE(c->filterAlbums(all, QStringLiteral("trip   hop")).size(), 1);
        QCOMPARE(c->filterAlbums(all, QString()).size(), 3);
        QCOMPARE(albumTitles(*c, c->sortAlbums(all, QStringLiteral("artist"))),
                 (QStringList{QStringLiteral("Muzika na struju"), QStringLiteral("Pub"), QStringLiteral("Mezzanine")}));
        QCOMPARE(albumTitles(*c, c->sortAlbums(all, QStringLiteral("title"))),
                 (QStringList{QStringLiteral("Mezzanine"), QStringLiteral("Muzika na struju"), QStringLiteral("Pub")}));
        QCOMPARE(albumTitles(*c, c->sortAlbums(all, QStringLiteral("year"))),
                 (QStringList{QStringLiteral("Mezzanine"), QStringLiteral("Muzika na struju"), QStringLiteral("Pub")}));
        QCOMPARE(albumTitles(*c, c->sortAlbums(all, QStringLiteral("added"))),
                 (QStringList{QStringLiteral("Mezzanine"), QStringLiteral("Muzika na struju"), QStringLiteral("Pub")}));
        QCOMPARE(c->filterGroups(c->genres(), QStringLiteral("bajaga")).size(), 1);   // žanr sa tim albumom
        QCOMPARE(c->trackPaths({0, 1}).size(), 2);
    }

    void brokenFilesAreLeftOut() {
        TagData bad;
        bad.ok = false;
        const auto c = LibraryCatalog::build({row(QStringLiteral("/m/x.mp3"), bad)});
        QVERIFY(c->empty());
        QVERIFY(c->albums().isEmpty());
    }

    // ---- skeniranje --------------------------------------------------------------------
    void scanFindsReadsAndForgets() {
        QTemporaryDir tmp;
        const QString music = tmp.filePath(QStringLiteral("Music"));
        touch(music + QStringLiteral("/Queen/Opera/01.flac"));
        touch(music + QStringLiteral("/Queen/Opera/02.flac"));
        touch(music + QStringLiteral("/Queen/Opera/cover.jpg"));
        touch(music + QStringLiteral("/Bajaga/01.mp3"));
        touch(tmp.filePath(QStringLiteral("Elsewhere/03.mp3")));
        TableReader reader;
        reader.table.insert(QStringLiteral("01.flac"), tags(QStringLiteral("One"), QStringLiteral("Queen"), QStringLiteral("Opera"), 1));
        reader.table.insert(QStringLiteral("02.flac"), tags(QStringLiteral("Two"), QStringLiteral("Queen"), QStringLiteral("Opera"), 2));
        reader.table.insert(QStringLiteral("01.mp3"), tags(QStringLiteral("Bad"), QStringLiteral("Bajaga"), QStringLiteral("Struja"), 1));
        const QString db = tmp.filePath(QStringLiteral("library.db"));
        {   // fajl van foldera biblioteke je u kešu (npr. iz plejliste), ali ne i u biblioteci
            LibraryDatabase cache(db);
            FileKey k;
            QVERIFY(fileKey(tmp.filePath(QStringLiteral("Elsewhere/03.mp3")), k));
            cache.store({{k, tags(QStringLiteral("Outside"), QStringLiteral("X"), QStringLiteral("Y"))}});
        }
        LibraryService service(&reader, db);
        QSignalSpy finished(&service, &LibraryService::scanFinished);
        QSignalSpy changed(&service, &LibraryService::catalogChanged);
        service.setFolders({music});
        QVERIFY(service.scanning());
        QVERIFY(service.waitForIdle());
        QCOMPARE(finished.count(), 1);
        LibraryScanStats stats = finished.at(0).at(0).value<LibraryScanStats>();
        QCOMPARE(stats.files, 3);
        QCOMPARE(stats.read, 3);
        QVERIFY(!service.scanning());
        QVERIFY(changed.count() >= 1);
        QCOMPARE(service.catalog()->tracks().size(), 3);
        QCOMPARE(service.catalog()->albums().size(), 2);

        // Ponovo: ništa se ne čita (sve je u kešu).
        reader.reads = 0;
        service.rescan();
        QVERIFY(service.waitForIdle());
        QCOMPARE(reader.reads.load(), 0);
        QCOMPARE(finished.last().at(0).value<LibraryScanStats>().read, 0);

        // Nov, izmenjen i obrisan fajl.
        QTest::qWait(20);
        touch(music + QStringLiteral("/Queen/Opera/02.flac"), "changed");
        touch(music + QStringLiteral("/New/05.ogg"));
        QFile::remove(music + QStringLiteral("/Bajaga/01.mp3"));
        service.rescan();
        QVERIFY(service.waitForIdle());
        stats = finished.last().at(0).value<LibraryScanStats>();
        QCOMPARE(stats.read, 2);
        QCOMPARE(stats.removed, 1);
        QCOMPARE(service.catalog()->tracks().size(), 3);
        QCOMPARE(service.catalog()->albumOf(music + QStringLiteral("/Bajaga/01.mp3")), -1);
        QVERIFY(service.catalog()->albumOf(music + QStringLiteral("/New/05.ogg")) >= 0);
        // Fajl van biblioteke ostaje u kešu.
        LibraryDatabase cache(db);
        QCOMPARE(cache.rowsUnder(tmp.filePath(QStringLiteral("Elsewhere"))).size(), 1);
    }

    void unreachableFolderDoesNotEmptyTheLibrary() {
        QTemporaryDir tmp;
        const QString music = tmp.filePath(QStringLiteral("USB"));
        touch(music + QStringLiteral("/a.mp3"));
        TableReader reader;
        const QString db = tmp.filePath(QStringLiteral("library.db"));
        LibraryService service(&reader, db);
        service.setFolders({music});
        QVERIFY(service.waitForIdle());
        QCOMPARE(service.catalog()->tracks().size(), 1);
        QVERIFY(QDir(music).removeRecursively());   // disk nije priključen
        service.rescan();
        QVERIFY(service.waitForIdle());
        LibraryDatabase cache(db);
        QCOMPARE(cache.rowsUnder(music).size(), 1);   // keš nije obrisan
    }

    void nestedFoldersAreCountedOnceAndFoldersCanBeRemoved() {
        QTemporaryDir tmp;
        const QString music = tmp.filePath(QStringLiteral("Music"));
        touch(music + QStringLiteral("/Rock/a.mp3"));
        touch(music + QStringLiteral("/Jazz/b.mp3"));
        TableReader reader;
        LibraryService service(&reader, tmp.filePath(QStringLiteral("library.db")));
        service.setFolders({music, music + QStringLiteral("/Rock"), music + QStringLiteral("/Rock/")});
        QCOMPARE(service.folders().size(), 2);
        QVERIFY(service.waitForIdle());
        QCOMPARE(service.catalog()->tracks().size(), 2);
        QCOMPARE(reader.reads.load(), 2);
        service.setFolders({music + QStringLiteral("/Jazz")}, false);
        QVERIFY(service.waitForIdle());
        QCOMPARE(service.catalog()->tracks().size(), 1);
        service.setFolders({});
        QVERIFY(service.waitForIdle());
        QVERIFY(service.catalog()->empty());
    }

    void newScanCancelsTheOldOne() {
        QTemporaryDir tmp;
        const QString music = tmp.filePath(QStringLiteral("Music"));
        for (int i = 0; i < 300; ++i) touch(music + QStringLiteral("/%1.mp3").arg(i, 3, 10, QChar(u'0')));
        TableReader reader;
        LibraryService service(&reader, tmp.filePath(QStringLiteral("library.db")));
        QSignalSpy finished(&service, &LibraryService::scanFinished);
        service.setFolders({music});
        service.rescan();
        QVERIFY(service.waitForIdle());
        QCOMPARE(finished.count(), 1);   // samo poslednje skeniranje javlja rezultat
        QCOMPARE(service.catalog()->tracks().size(), 300);
    }

    void configKeepsLibrarySettings() {
        AppConfig config;
        config.library.folders = {QStringLiteral("/home/alen/Music/"), QStringLiteral("relative/path"),
                                  QStringLiteral("/home/alen/Music"), QStringLiteral("/mnt/usb")};
        config.library.view = QStringLiteral("genres");
        config.library.albumSort = QStringLiteral("added");
        config.library.scanOnStartup = false;
        config.normalize();
        QCOMPARE(config.library.folders, (QStringList{QStringLiteral("/home/alen/Music"), QStringLiteral("/mnt/usb")}));
        AppConfig back;
        back.merge(config.toJson());
        back.normalize();
        QCOMPARE(back.library, config.library);
        AppConfig bad;
        bad.library.view = QStringLiteral("covers");
        bad.library.albumSort = QStringLiteral("random");
        bad.normalize();
        QCOMPARE(bad.library.view, QStringLiteral("albums"));
        QCOMPARE(bad.library.albumSort, QStringLiteral("artist"));
    }
};

QTEST_GUILESS_MAIN(TestLibraryCatalog)

#include "test_library_catalog.moc"
