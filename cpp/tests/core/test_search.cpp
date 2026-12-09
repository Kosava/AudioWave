// cpp/tests/core/test_search.cpp
// Pretraga: upit, preslovljavanje, poređenje sa keširanim tekstom, pretraga biblioteke (SQLite).
#include <QElapsedTimer>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "library/library_database.h"
#include "library/library_search.h"
#include "playlist/search.h"
#include "test_support.h"

using namespace aw;
using namespace aw::test;

namespace {

struct Song {
    const char* title;
    const char* artist;
    const char* album;
    const char* genre;
    int year;
};

const Song kSongs[] = {
    {"Bohemian Rhapsody", "Queen", "A Night at the Opera", "Rock", 1975},
    {"Računajte na nas", "Đorđe Balašević", "Pub", "Pop", 1982},
    {"Ćevapi blues", "Bajaga", "Muzika na struju", "Rock", 1993},
    {"Love of My Life", "Queen", "A Night at the Opera", "Rock", 1975},
    {"Teardrop", "Massive Attack", "Mezzanine", "Trip Hop", 1998},
};

PlaylistPtr libraryPlaylist() {
    auto p = Playlist::create(QStringLiteral("Lib"));
    TrackList tracks;
    int i = 1;
    for (const Song& s : kSongs) {
        auto t = Track::fromUri(QStringLiteral("/music/%1/%2 %3.flac")
                                    .arg(QString::fromUtf8(s.artist))
                                    .arg(i, 2, 10, QChar(u'0'))
                                    .arg(QString::fromUtf8(s.title)));
        t->title = QString::fromUtf8(s.title);
        t->artist = QString::fromUtf8(s.artist);
        t->album = QString::fromUtf8(s.album);
        t->genre = QString::fromUtf8(s.genre);
        t->year = s.year;
        t->trackNo = i++;
        tracks.append(t);
    }
    p->addTracks(tracks);
    return p;
}

QStringList found(const Playlist& p, const QString& text) {
    SearchIndex index;
    const SearchQuery query = parseQuery(text);
    QStringList out;
    for (const PlaylistEntry& e : p.entries()) {
        if (index.matches(e.track, query)) out.append(e.track->title);
    }
    return out;
}

TagData tags(const Song& s) {
    TagData d;
    d.ok = true;
    d.title = QString::fromUtf8(s.title);
    d.artist = QString::fromUtf8(s.artist);
    d.album = QString::fromUtf8(s.album);
    d.genre = QString::fromUtf8(s.genre);
    d.year = s.year;
    return d;
}

}  // namespace

class TestSearch : public QObject {
    Q_OBJECT

private slots:
    void foldHandlesCaseAndSerbianLetters() {
        QCOMPARE(fold(QStringLiteral("ĐORĐE Balašević")), QStringLiteral("djordje balasevic"));
        QCOMPARE(fold(QStringLiteral("Ćevapi ČŠŽ")), QStringLiteral("cevapi csz"));
        QCOMPARE(fold(QStringLiteral("Straße Ørsted Æble Łódź")), QStringLiteral("strasse orsted aeble lodz"));
    }

    void queryParsing() {
        const SearchQuery query = parseQuery(QStringLiteral("queen \"night at\" year:1975 bogus:x"));
        QCOMPARE(query.terms, (QStringList{QStringLiteral("queen"), QStringLiteral("night at"), QStringLiteral("bogus:x")}));
        QCOMPARE(query.fielded.size(), 1);
        QCOMPARE(query.fielded[0], std::make_pair(QStringLiteral("year"), QStringLiteral("1975")));
        QCOMPARE(parseQuery(QStringLiteral("\"unbalanced")).terms, QStringList{QStringLiteral("unbalanced")});
        QVERIFY(parseQuery(QStringLiteral("   ")).empty());
        QCOMPARE(parseQuery(QStringLiteral("'single quoted' it\\'s")).terms,
                 (QStringList{QStringLiteral("single quoted"), QStringLiteral("it's")}));
    }

    void matching_data() {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QStringList>("expected");
        QTest::newRow("queen") << QStringLiteral("queen") << QStringList{QStringLiteral("Bohemian Rhapsody"), QStringLiteral("Love of My Life")};
        QTest::newRow("two words") << QStringLiteral("QUEEN life") << QStringList{QStringLiteral("Love of My Life")};
        QTest::newRow("dj") << QStringLiteral("djordje") << QStringList{QStringLiteral("Računajte na nas")};
        QTest::newRow("đ") << QStringLiteral("đorđe") << QStringList{QStringLiteral("Računajte na nas")};
        QTest::newRow("ć") << QStringLiteral("cevapi") << QStringList{QStringLiteral("Ćevapi blues")};
        QTest::newRow("artist:") << QStringLiteral("artist:bajaga") << QStringList{QStringLiteral("Ćevapi blues")};
        QTest::newRow("year:") << QStringLiteral("year:1975 rhapsody") << QStringList{QStringLiteral("Bohemian Rhapsody")};
        QTest::newRow("genre:") << QStringLiteral("genre:hop") << QStringList{QStringLiteral("Teardrop")};
        QTest::newRow("phrase") << QStringLiteral("\"night at the\"")
                                << QStringList{QStringLiteral("Bohemian Rhapsody"), QStringLiteral("Love of My Life")};
        QTest::newRow("path:") << QStringLiteral("path:massive") << QStringList{QStringLiteral("Teardrop")};
        QTest::newRow("track:") << QStringLiteral("track:3") << QStringList{QStringLiteral("Ćevapi blues")};
        QTest::newRow("none") << QStringLiteral("nothing-matches") << QStringList{};
    }
    void matching() {
        QFETCH(QString, text);
        QFETCH(QStringList, expected);
        QCOMPARE(found(*libraryPlaylist(), text), expected);
    }

    void indexInvalidationAfterMetadataChange() {
        auto p = libraryPlaylist();
        SearchIndex index;
        const TrackPtr t = p->at(4).track;
        QVERIFY(!index.matches(t, parseQuery(QStringLiteral("bristol"))));
        t->album = QStringLiteral("Bristol Sessions");
        QVERIFY(!index.matches(t, parseQuery(QStringLiteral("bristol"))));   // još keširano
        index.invalidate({t});
        QVERIFY(index.matches(t, parseQuery(QStringLiteral("bristol"))));
    }

    void cacheIsNotReusedForANewTrackAtTheSameAddress() {
        SearchIndex index;
        auto first = Track::fromUri(QStringLiteral("/m/alpha.flac"));
        QVERIFY(index.matches(first, parseQuery(QStringLiteral("alpha"))));
        first.reset();
        // Nova pesma (moguće na istoj adresi) ne sme da dobije stari tekst.
        for (int i = 0; i < 50; ++i) {
            auto other = Track::fromUri(QStringLiteral("/m/beta.flac"));
            QVERIFY(!index.matches(other, parseQuery(QStringLiteral("alpha"))));
        }
    }

    void filterOn50000TracksIsFast() {
        TrackList tracks;
        for (int i = 0; i < 50'000; ++i) {
            auto t = Track::fromUri(QStringLiteral("/music/Artist %1/%2.flac").arg(i % 500).arg(i, 5, 10, QChar(u'0')));
            t->title = QStringLiteral("Song %1").arg(i);
            t->artist = QStringLiteral("Artist %1").arg(i % 500);
            t->album = QStringLiteral("Album %1").arg(i % 2000);
            tracks.append(t);
        }
        SearchIndex index;
        const auto count = [&](const QString& text) {
            const SearchQuery q = parseQuery(text);
            int n = 0;
            for (const TrackPtr& t : tracks) n += index.matches(t, q);
            return n;
        };
        QElapsedTimer timer;
        timer.start();
        const int first = count(QStringLiteral("artist 42"));     // prvi put gradi keš teksta
        const qint64 firstMs = timer.restart();
        const int second = count(QStringLiteral("artist 42 song 4"));
        const qint64 secondMs = timer.elapsed();
        QVERIFY(first > 0 && second > 0);
        QVERIFY2(firstMs < 1500 && secondMs < 500, qPrintable(QStringLiteral("%1 / %2 ms").arg(firstMs).arg(secondMs)));
        qInfo("50 000 tracks: first query %lld ms, cached %lld ms", static_cast<long long>(firstMs), static_cast<long long>(secondMs));
    }

    // ---- biblioteka ---------------------------------------------------------------
    void libraryDatabaseSearch() {
        QTemporaryDir tmp;
        LibraryDatabase db(tmp.path() + QStringLiteral("/lib.db"));
        QList<std::pair<FileKey, TagData>> rows;
        int i = 0;
        for (const Song& s : kSongs) rows.append({FileKey{QStringLiteral("/music/%1.flac").arg(i++), 1, 1}, tags(s)});
        db.store(rows);
        db.store({{FileKey{QStringLiteral("/music/broken.mp3"), 1, 1}, TagData{}}});
        QList<QString> paths;
        for (const auto& [path, data] : db.search(parseQuery(QStringLiteral("queen")))) paths.append(path);
        QCOMPARE(paths, (QStringList{QStringLiteral("/music/0.flac"), QStringLiteral("/music/3.flac")}));
        const auto dj = db.search(parseQuery(QStringLiteral("djordje")));
        QCOMPARE(dj.size(), 1);
        QCOMPARE(dj[0].second.title, QStringLiteral("Računajte na nas"));
        QCOMPARE(db.search(parseQuery(QStringLiteral("artist:attack year:1998"))).value(0).second.title, QStringLiteral("Teardrop"));
        QVERIFY(db.search(parseQuery(QStringLiteral("broken"))).isEmpty());   // nečitljivi fajlovi se ne nude
        QVERIFY(db.search(parseQuery(QString())).isEmpty());
        QVERIFY(db.search(parseQuery(QStringLiteral("100%"))).isEmpty());     // % i _ se traže doslovno
    }

    void librarySearchIgnoresOutdatedResults() {
        QTemporaryDir tmp;
        const QString path = tmp.path() + QStringLiteral("/lib.db");
        {
            LibraryDatabase db(path);
            TagData alpha;
            alpha.ok = true;
            alpha.title = QStringLiteral("Alpha");
            TagData beta = alpha;
            beta.title = QStringLiteral("Beta");
            db.store({{FileKey{QStringLiteral("/music/a.flac"), 1, 1}, alpha}, {FileKey{QStringLiteral("/music/b.flac"), 1, 1}, beta}});
        }
        LibrarySearch search(path);
        QSignalSpy results(&search, &LibrarySearch::resultsReady);
        search.search(QStringLiteral("alpha"));
        search.search(QStringLiteral("beta"));   // korisnik nastavlja da kuca
        QVERIFY(results.wait(5000) || results.count() > 0);
        QVERIFY(search.wait());
        QCoreApplication::processEvents();
        QCOMPARE(results.count(), 1);
        QCOMPARE(results.at(0).at(0).toString(), QStringLiteral("beta"));
        const auto list = results.at(0).at(1).value<LibraryResults>();
        QCOMPARE(list.size(), 1);
        QCOMPARE(list[0].second.title, QStringLiteral("Beta"));
    }
};

QTEST_GUILESS_MAIN(TestSearch)
#include "test_search.moc"
