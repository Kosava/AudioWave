// cpp/tests/core/test_playlist.cpp
// Undo/Redo komande, istorija, sortiranje, PlaylistManager i randomizovan test naspram referentnog modela.
#include <algorithm>
#include <random>
#include <stdexcept>

#include <QElapsedTimer>
#include <QSignalSpy>
#include <QTest>

#include "playlist/manager.h"
#include "playlist/playlist.h"
#include "test_support.h"

using namespace aw;
using namespace aw::test;

namespace {

// Beleži sve promene sadržaja plejliste.
struct Changes {
    explicit Changes(Playlist& p) {
        QObject::connect(&p, &Playlist::contentChanged, &p, [this](const PlaylistChange& c) { list.append(c); });
    }
    QList<PlaylistChange> list;
    const PlaylistChange& last() const { return list.last(); }
};

QStringList trackTitles(const Playlist& p) {
    QStringList out;
    for (const PlaylistEntry& e : p.entries()) out.append(e.track->title);
    return out;
}

TrackPtr t(const QString& uri, const QString& title = {}) { return track(uri, title); }

QList<int> snapshot(const Playlist& p) {
    QList<int> ids;
    for (const PlaylistEntry& e : p.entries()) ids.append(e.entryId);
    return ids;
}

// Lista ID-jeva koja se menja samo na osnovu emitovanih promena, kao što bi radio Qt model.
class Mirror {
public:
    explicit Mirror(Playlist& playlist) : playlist_(playlist), rows_(snapshot(playlist)) {
        QObject::connect(&playlist, &Playlist::contentChanged, &playlist, [this](const PlaylistChange& c) { apply(c); });
    }
    const QList<int>& rows() const { return rows_; }
    bool ok = true;
    QString problem;

private:
    void fail(const QString& why) {
        if (ok) problem = why;
        ok = false;
    }
    void apply(const PlaylistChange& change) {
        constexpr int kPlaceholder = -1;
        const QList<int> final = snapshot(playlist_);
        QList<int> rows = rows_;
        for (const ChangeOp& op : change.ops) {
            if (const auto* r = std::get_if<RowsRemoved>(&op)) {
                if (r->start < 0 || r->start + r->count > rows.size()) return fail(QStringLiteral("bad RowsRemoved"));
                rows.remove(r->start, r->count);
            } else if (const auto* i = std::get_if<RowsInserted>(&op)) {
                if (i->start < 0 || i->start > rows.size()) return fail(QStringLiteral("bad RowsInserted"));
                for (int k = 0; k < i->count; ++k) rows.insert(i->start, kPlaceholder);
            } else {
                rows = final;
            }
        }
        if (rows.size() != final.size()) return fail(QStringLiteral("row count differs"));
        for (int k = 0; k < rows.size(); ++k) {
            if (rows[k] != kPlaceholder && rows[k] != final[k]) return fail(QStringLiteral("positions do not match"));
        }
        for (int id : change.selection) {
            if (!final.contains(id)) return fail(QStringLiteral("selection outside playlist"));
        }
        rows_ = final;
    }

    Playlist& playlist_;
    QList<int> rows_;
};

template <class T>
QList<T> sample(std::mt19937& rng, const QList<T>& from, int count) {
    QList<T> copy = from;
    std::shuffle(copy.begin(), copy.end(), rng);
    return copy.mid(0, count);
}

int randint(std::mt19937& rng, int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(rng); }

}  // namespace

class TestPlaylist : public QObject {
    Q_OBJECT

private slots:
    // ---- dodavanje ----------------------------------------------------------
    void addAtIndexAndUndoRedo() {
        auto p = makePlaylist(QStringLiteral("abc"));
        p->addTracks({t(QStringLiteral("/x"), QStringLiteral("x")), t(QStringLiteral("/y"), QStringLiteral("y"))}, 1);
        QCOMPARE(titles(*p), QStringLiteral("axybc"));
        QCOMPARE(p->history().undoLabel(), QStringLiteral("Add 2 Tracks"));
        p->undo();
        QCOMPARE(titles(*p), QStringLiteral("abc"));
        p->redo();
        QCOMPARE(titles(*p), QStringLiteral("axybc"));
    }

    void addIndexIsClamped() {
        auto p = makePlaylist(QStringLiteral("ab"));
        p->addTracks({t(QStringLiteral("/z"), QStringLiteral("z"))}, 99);
        QCOMPARE(titles(*p), QStringLiteral("abz"));
    }

    void addNothingIsNotRecorded() {
        auto p = makePlaylist(QStringLiteral("ab"));
        QVERIFY(p->addTracks({}).isEmpty());
        QVERIFY(!p->canUndo());
    }

    void batchedImportMergesIntoOneStep() {
        auto p = makePlaylist(QStringLiteral("a"));
        for (const char* n : {"1", "2", "3"}) {
            p->addTracks({t(u'/' + QLatin1String(n), QLatin1String(n))}, std::nullopt, QStringLiteral("scan-1"));
        }
        QCOMPARE(titles(*p), QStringLiteral("a123"));
        QCOMPARE(p->history().size(), 1);
        QCOMPARE(p->history().undoLabel(), QStringLiteral("Add 3 Tracks"));
        p->undo();
        QCOMPARE(titles(*p), QStringLiteral("a"));
    }

    void mergeRequiresSameKeyAndContiguity() {
        auto p = makePlaylist(QStringLiteral("a"));
        p->addTracks({t(QStringLiteral("/1"), QStringLiteral("1"))}, std::nullopt, QStringLiteral("k"));
        p->addTracks({t(QStringLiteral("/2"), QStringLiteral("2"))}, std::nullopt, QStringLiteral("other"));
        p->addTracks({t(QStringLiteral("/3"), QStringLiteral("3"))}, 0, QStringLiteral("other"));
        QCOMPARE(p->history().size(), 3);
    }

    void mergeDoesNotCrossSavedState() {
        auto p = makePlaylist(QStringLiteral("a"));
        p->addTracks({t(QStringLiteral("/1"), QStringLiteral("1"))}, std::nullopt, QStringLiteral("k"));
        p->markSaved();
        p->addTracks({t(QStringLiteral("/2"), QStringLiteral("2"))}, std::nullopt, QStringLiteral("k"));
        QCOMPARE(p->history().size(), 2);
        p->undo();
        QVERIFY(!p->dirty());
    }

    // ---- uklanjanje ---------------------------------------------------------
    void removeScatteredAndUndoRestoresExactPositions() {
        auto p = makePlaylist(QStringLiteral("abcdefg"));
        Changes changes(*p);
        const QList<int> victims = idsFor(*p, QStringLiteral("bcf"));
        QCOMPARE(p->removeEntries(victims), 3);
        QCOMPARE(titles(*p), QStringLiteral("adeg"));
        QCOMPARE(changes.last().ops, (ChangeOps{RowsRemoved{5, 1}, RowsRemoved{1, 2}}));
        p->undo();
        QCOMPARE(titles(*p), QStringLiteral("abcdefg"));
        QCOMPARE(changes.last().ops, (ChangeOps{RowsInserted{1, 2}, RowsInserted{5, 1}}));
        QCOMPARE(changes.last().selection, setOf(victims));
        p->redo();
        QCOMPARE(titles(*p), QStringLiteral("adeg"));
    }

    void removeUnknownIdsIsNoop() {
        auto p = makePlaylist(QStringLiteral("ab"));
        QCOMPARE(p->removeEntries({12345}), 0);
        QVERIFY(!p->canUndo());
    }

    void removeIgnoresDuplicateIds() {
        auto p = makePlaylist(QStringLiteral("abc"));
        const int b = idOf(*p, u'b');
        QCOMPARE(p->removeEntries({b, b}), 1);
        QCOMPARE(titles(*p), QStringLiteral("ac"));
    }

    // ---- premeštanje --------------------------------------------------------
    void moveCases_data() {
        QTest::addColumn<QString>("moved");
        QTest::addColumn<QString>("before");
        QTest::addColumn<QString>("expected");
        QTest::newRow("one forward") << QStringLiteral("a") << QStringLiteral("d") << QStringLiteral("bcadef");
        QTest::newRow("one back") << QStringLiteral("e") << QStringLiteral("b") << QStringLiteral("aebcdf");
        QTest::newRow("many forward, order kept") << QStringLiteral("ac") << QStringLiteral("f") << QStringLiteral("bdeacf");
        QTest::newRow("many back") << QStringLiteral("df") << QStringLiteral("b") << QStringLiteral("adfbce");
        QTest::newRow("call order irrelevant") << QStringLiteral("ca") << QStringLiteral("e") << QStringLiteral("bdacef");
        QTest::newRow("to end") << QStringLiteral("bd") << QStringLiteral("") << QStringLiteral("acefbd");
        QTest::newRow("to start") << QStringLiteral("be") << QStringLiteral("a") << QStringLiteral("beacdf");
        QTest::newRow("target among moved") << QStringLiteral("bcd") << QStringLiteral("c") << QStringLiteral("abcdef");
        QTest::newRow("adjacent over one") << QStringLiteral("bc") << QStringLiteral("e") << QStringLiteral("adbcef");
    }
    void moveCases() {
        QFETCH(QString, moved);
        QFETCH(QString, before);
        QFETCH(QString, expected);
        auto p = makePlaylist(QStringLiteral("abcdef"));
        const std::optional<int> beforeId = before.isEmpty() ? std::nullopt : std::optional<int>(idOf(*p, before[0]));
        p->moveEntries(idsFor(*p, moved), beforeId);
        QCOMPARE(titles(*p), expected);
        if (expected != u"abcdef") {
            p->undo();
            QCOMPARE(titles(*p), QStringLiteral("abcdef"));
            p->redo();
            QCOMPARE(titles(*p), expected);
        }
    }

    void moveToSamePlaceIsNotRecorded() {
        auto p = makePlaylist(QStringLiteral("abcdef"));
        QVERIFY(!p->moveEntries(idsFor(*p, QStringLiteral("bc")), idOf(*p, u'd')));
        QVERIFY(!p->moveEntries(idsFor(*p, QStringLiteral("ef")), std::nullopt));
        QVERIFY(!p->canUndo());
    }

    void moveSelectsMovedEntries() {
        auto p = makePlaylist(QStringLiteral("abcdef"));
        Changes changes(*p);
        const QList<int> moved = idsFor(*p, QStringLiteral("ab"));
        p->moveEntries(moved, std::nullopt, setOf(moved));
        QCOMPARE(changes.last().selection, setOf(moved));
        p->undo();
        QCOMPARE(changes.last().selection, setOf(moved));
    }

    void moveWithDuplicateTracks() {
        auto p = Playlist::create();
        const TrackPtr same = t(QStringLiteral("/same"), QStringLiteral("s"));
        const EntryList e = p->addTracks({same, same, t(QStringLiteral("/o"), QStringLiteral("o"))});
        p->moveEntries({e[1].entryId}, e[0].entryId);
        QCOMPARE(snapshot(*p), (QList<int>{e[1].entryId, e[0].entryId, e[2].entryId}));
    }

    // ---- sortiranje, okretanje, mešanje ----------------------------------------
    void sortByTitleNaturalAndUndo() {
        auto p = Playlist::create();
        p->addTracks({t(QStringLiteral("/a"), QStringLiteral("Track 10")), t(QStringLiteral("/b"), QStringLiteral("track 2")),
                      t(QStringLiteral("/c"), QStringLiteral("Track 1"))});
        Changes changes(*p);
        p->sort(SortField::Title);
        QCOMPARE(trackTitles(*p), (QStringList{QStringLiteral("Track 1"), QStringLiteral("track 2"), QStringLiteral("Track 10")}));
        QCOMPARE(changes.last().ops, ChangeOps{LayoutChanged{}});
        p->sort(SortField::Title, true);
        QCOMPARE(trackTitles(*p), (QStringList{QStringLiteral("Track 10"), QStringLiteral("track 2"), QStringLiteral("Track 1")}));
        QCOMPARE(p->history().undoLabel(), QStringLiteral("Sort by Title (Descending)"));
        p->undo();
        p->undo();
        QCOMPARE(trackTitles(*p), (QStringList{QStringLiteral("Track 10"), QStringLiteral("track 2"), QStringLiteral("Track 1")}));
    }

    void sortPutsMissingValuesLastInBothDirections() {
        auto p = Playlist::create();
        auto n = t(QStringLiteral("/n"), QStringLiteral("n"));
        n->artist = QStringLiteral("Zed");
        auto m = t(QStringLiteral("/m"), QStringLiteral("m"));
        m->artist = QStringLiteral("Abba");
        p->addTracks({t(QStringLiteral("/a"), QStringLiteral("a")), n, m, t(QStringLiteral("/b"), QStringLiteral("b"))});
        p->sort(SortField::Artist);
        QCOMPARE(titles(*p), QStringLiteral("mnab"));
        p->sort(SortField::Artist, true);
        QCOMPARE(titles(*p), QStringLiteral("nmab"));
    }

    void sortByAlbumUsesDiscAndTrackNumbers() {
        auto p = Playlist::create();
        const auto make = [](const char* uri, const char* title, int disc, int no) {
            auto x = t(QLatin1String(uri), QLatin1String(title));
            x->album = QStringLiteral("X");
            x->discNo = disc;
            x->trackNo = no;
            return x;
        };
        p->addTracks({make("/3", "3", 2, 1), make("/2", "2", 1, 10), make("/1", "1", 1, 2)});
        p->sort(SortField::Album);
        QCOMPARE(titles(*p), QStringLiteral("123"));
    }

    void everySortFieldHandlesMixedSources() {
        for (SortField field : kAllSortFields) {
            auto p = Playlist::create();
            auto a = t(QStringLiteral("/music/a.flac"), QStringLiteral("a"));
            a->durationMs = 5;
            a->year = 1999;
            a->trackNo = 1;
            a->artist = QStringLiteral("A");
            a->album = QStringLiteral("B");
            a->genre = QStringLiteral("Rock");
            p->addTracks({a, Track::fromUri(QStringLiteral("http://radio/live")), t(QStringLiteral("/music/b.flac"))});
            p->sort(field);
            p->sort(field, true);
            QCOMPARE(p->size(), 3);
            QCOMPARE(sortFieldFromName(sortFieldName(field)), std::optional<SortField>(field));
        }
    }

    void sortAlreadySortedIsNotRecorded() {
        auto p = makePlaylist(QStringLiteral("abc"));
        QVERIFY(!p->sort(SortField::Title));
    }

    void reverseAndShuffleAreUndoable() {
        auto p = makePlaylist(QStringLiteral("abcdefgh"));
        p->reverse();
        QCOMPARE(titles(*p), QStringLiteral("hgfedcba"));
        std::mt19937 rng(7);
        p->shuffle(&rng);
        const QString shuffled = titles(*p);
        QString sorted = shuffled;
        std::sort(sorted.begin(), sorted.end());
        QCOMPARE(sorted, QStringLiteral("abcdefgh"));
        p->undo();
        QCOMPARE(titles(*p), QStringLiteral("hgfedcba"));
        p->redo();
        QCOMPARE(titles(*p), shuffled);
    }

    void reorderRejectsForeignIds() {
        auto p = makePlaylist(QStringLiteral("ab"));
        QVERIFY_THROWS_EXCEPTION(std::invalid_argument,
                                 p->execute(std::make_unique<ReorderEntries>(p->id(), QList<int>{1, 999}, QStringLiteral("bad"))));
    }

    // ---- čišćenje, istorija -------------------------------------------------
    void clearAndUndo() {
        auto p = makePlaylist(QStringLiteral("abc"));
        Changes changes(*p);
        QVERIFY(p->clear());
        QCOMPARE(p->size(), 0);
        QCOMPARE(changes.last().ops, (ChangeOps{RowsRemoved{0, 3}}));
        p->undo();
        QCOMPARE(titles(*p), QStringLiteral("abc"));
        QCOMPARE(changes.last().ops, (ChangeOps{RowsInserted{0, 3}}));
    }

    void commandForOtherPlaylistIsRejected() {
        auto first = makePlaylist(QStringLiteral("ab"));
        auto second = makePlaylist(QStringLiteral("cd"));
        QVERIFY_THROWS_EXCEPTION(std::invalid_argument,
                                 first->execute(std::make_unique<RemoveEntries>(second->id(), idsFor(*second, QStringLiteral("c")))));
    }

    void historiesAreIndependent() {
        auto rock = makePlaylist(QStringLiteral("abc"), QStringLiteral("Rock"));
        auto ambient = makePlaylist(QStringLiteral("xyz"), QStringLiteral("Ambient"));
        rock->removeEntries(idsFor(*rock, QStringLiteral("a")));
        ambient->moveEntries(idsFor(*ambient, QStringLiteral("x")), std::nullopt);
        rock->undo();
        QCOMPARE(titles(*rock), QStringLiteral("abc"));
        QCOMPARE(titles(*ambient), QStringLiteral("yzx"));
        QVERIFY(!rock->canUndo() && ambient->canUndo());
    }

    void newCommandClearsRedo() {
        auto p = makePlaylist(QStringLiteral("abc"));
        p->removeEntries(idsFor(*p, QStringLiteral("a")));
        p->undo();
        QVERIFY(p->canRedo());
        p->removeEntries(idsFor(*p, QStringLiteral("b")));
        QVERIFY(!p->canRedo());
    }

    void historyLimitDropsOldest() {
        auto p = Playlist::create(kDefaultPlaylistName, PlaylistOptions{{}, {}, 3, {}, false});
        for (int i = 0; i < 5; ++i) p->addTracks({t(QStringLiteral("/%1").arg(i), QString::number(i))});
        QCOMPARE(p->history().size(), 3);
        while (p->undo()) {}
        QCOMPARE(titles(*p), QStringLiteral("01"));
    }

    void savedStateLostAfterBranching() {
        auto p = makePlaylist(QStringLiteral("abc"));
        p->removeEntries(idsFor(*p, QStringLiteral("a")));
        p->markSaved();
        p->undo();
        p->removeEntries(idsFor(*p, QStringLiteral("c")));   // nova grana: sačuvano stanje više nije dostižno
        QVERIFY(p->dirty());
        p->undo();
        QVERIFY(p->dirty());
    }

    void savedStateLostWhenTrimmed() {
        auto p = Playlist::create(kDefaultPlaylistName, PlaylistOptions{{}, {}, 2, {}, false});
        p->markSaved();
        for (int i = 0; i < 3; ++i) p->addTracks({t(QStringLiteral("/%1").arg(i))});
        while (p->undo()) {}
        QVERIFY(p->dirty());   // najstariji korak je odsečen, prazno stanje se ne može vratiti
    }

    void historyLimitMustBePositive() { QVERIFY_THROWS_EXCEPTION(std::invalid_argument, PlaylistHistory(0)); }

    void lowLevelCommandsThroughExecute() {
        auto p = makePlaylist(QStringLiteral("abc"));
        const EntryList entries = p->makeEntries({t(QStringLiteral("/x"), QStringLiteral("x"))});
        QVERIFY(p->execute(std::make_unique<InsertEntries>(p->id(), entries, 0)));
        QVERIFY(p->execute(std::make_unique<MoveEntries>(p->id(), QList<int>{entries[0].entryId}, std::nullopt)));
        QCOMPARE(titles(*p), QStringLiteral("abcx"));
    }

    void duplicatesAndUnavailableAndStats() {
        auto p = makePlaylist(QStringLiteral("abc"));
        p->addTracks({p->at(0).track, p->at(2).track});
        QCOMPARE(p->removeDuplicates(), 2);
        QCOMPARE(titles(*p), QStringLiteral("abc"));
        p->at(1).track->available = false;
        QCOMPARE(p->removeUnavailable(), 1);
        QCOMPARE(titles(*p), QStringLiteral("ac"));
        p->at(0).track->durationMs = 1000;
        const PlaylistStats s = p->stats();
        QCOMPARE(s.trackCount, 2);
        QCOMPARE(s.durationMs, 1000);
        QCOMPARE(s.unknownDurations, 1);
        auto copy = p->duplicate();
        QCOMPARE(copy->name(), QStringLiteral("Test (copy)"));
        QVERIFY(copy->dirty() && !copy->canUndo());
        QVERIFY(copy->at(0).track == p->at(0).track);   // ista pesma, novi unosi
    }

    void renameAndState() {
        auto p = makePlaylist(QStringLiteral("a"));
        QSignalSpy state(p.get(), &Playlist::stateChanged);
        QVERIFY(!p->rename(QStringLiteral("  ")));
        QVERIFY(p->rename(QStringLiteral(" Novo ")));
        QCOMPARE(p->name(), QStringLiteral("Novo"));
        QVERIFY(p->dirty());
        QCOMPARE(state.count(), 1);
        p->markSaved(QStringLiteral("/tmp/x.m3u8"), QStringLiteral("m3u8"));
        QVERIFY(!p->dirty());
        QCOMPARE(p->filePath(), QStringLiteral("/tmp/x.m3u8"));
        auto transient = Playlist::create(QStringLiteral("Search"), PlaylistOptions{{}, {}, 500, {}, true});
        transient->addTracks({t(QStringLiteral("/a"))});
        QVERIFY(!transient->dirty());
    }

    // ---- PlaylistManager ------------------------------------------------------
    void managerAddRemoveAndActiveNeighbor() {
        PlaylistManager manager;
        QStringList events;
        connect(&manager, &PlaylistManager::activeChanged, this,
                [&events](const PlaylistPtr& p) { events.append(p ? p->name() : QStringLiteral("<none>")); });
        auto a = manager.add(Playlist::create(QStringLiteral("A")));
        auto b = manager.add(Playlist::create(QStringLiteral("B")));
        auto c = manager.add(Playlist::create(QStringLiteral("C")), 1);
        QStringList names;
        for (const auto& p : manager.playlists()) names.append(p->name());
        QCOMPARE(names, (QStringList{QStringLiteral("A"), QStringLiteral("C"), QStringLiteral("B")}));
        manager.setActive(c);
        manager.remove(c);
        QVERIFY(manager.active() == b);   // sused desno preuzima
        manager.remove(b);
        QVERIFY(manager.active() == a);
        manager.remove(a);
        QVERIFY(!manager.active());
        QCOMPARE(events.last(), QStringLiteral("<none>"));
    }

    void managerAddWithoutActivationAndDuplicatesRejected() {
        PlaylistManager manager({Playlist::create(QStringLiteral("A"))});
        auto b = manager.add(Playlist::create(QStringLiteral("B")), std::nullopt, false);
        QCOMPARE(manager.active()->name(), QStringLiteral("A"));
        QVERIFY_THROWS_EXCEPTION(std::invalid_argument, manager.add(b));
        QVERIFY_THROWS_EXCEPTION(std::invalid_argument, manager.setActive(Playlist::create(QStringLiteral("not open"))));
    }

    void managerMoveAndFind() {
        auto a = Playlist::create(QStringLiteral("A"), PlaylistOptions{QStringLiteral("/tmp/a.m3u8"), {}, 500, {}, false});
        auto b = Playlist::create(QStringLiteral("B"));
        auto c = Playlist::create(QStringLiteral("C"));
        PlaylistManager manager({a, b, c});
        QSignalSpy moved(&manager, &PlaylistManager::moved);
        manager.move(0, 2);
        QStringList names;
        for (const auto& p : manager.playlists()) names.append(p->name());
        QCOMPARE(names, (QStringList{QStringLiteral("B"), QStringLiteral("C"), QStringLiteral("A")}));
        QCOMPARE(moved.count(), 1);
        QCOMPARE(moved.at(0).at(0).toInt(), 0);
        QCOMPARE(moved.at(0).at(1).toInt(), 2);
        QVERIFY(manager.find(c->id()) == c);
        QVERIFY(!manager.find(QUuid::createUuid()));
        QVERIFY(manager.findByPath(QStringLiteral("/tmp/../tmp/a.m3u8")) == a);
    }

    void managerUniqueNamesAndNewPlaylistPosition() {
        PlaylistManager manager({Playlist::create(QStringLiteral("Playlist")), Playlist::create(QStringLiteral("Other"))});
        auto first = manager.newPlaylist();
        QCOMPARE(first->name(), QStringLiteral("Playlist 2"));
        QCOMPARE(manager.indexOf(first), 1);   // odmah posle aktivne
        QCOMPARE(manager.newPlaylist(QStringLiteral("Other"))->name(), QStringLiteral("Other 2"));
    }

    // ---- randomizovano naspram referentnog modela --------------------------------
    void randomOperationsMatchReference_data() {
        QTest::addColumn<int>("seed");
        for (int seed = 0; seed < 25; ++seed) QTest::newRow(qPrintable(QString::number(seed))) << seed;
    }
    void randomOperationsMatchReference() {
        QFETCH(int, seed);
        std::mt19937 rng(static_cast<unsigned>(seed));
        auto playlist = Playlist::create(kDefaultPlaylistName, PlaylistOptions{{}, {}, 10'000, {}, false});
        Mirror mirror(*playlist);
        QList<QList<int>> states{snapshot(*playlist)};
        int position = 0;
        int counter = 0;
        const auto record = [&] {
            states.resize(position + 1);
            states.append(snapshot(*playlist));
            ++position;
        };
        const QStringList actions{QStringLiteral("add"), QStringLiteral("add"), QStringLiteral("remove"), QStringLiteral("move"),
                                  QStringLiteral("move"), QStringLiteral("sort"), QStringLiteral("shuffle"), QStringLiteral("reverse"),
                                  QStringLiteral("clear"), QStringLiteral("undo"), QStringLiteral("undo"), QStringLiteral("redo")};
        for (int step = 0; step < 300; ++step) {
            const QList<int> ids = snapshot(*playlist);
            const QString action = actions.at(randint(rng, 0, static_cast<int>(actions.size()) - 1));
            if (action == u"add") {
                TrackList tracks;
                for (int k = randint(rng, 1, 5); k > 0; --k) {
                    auto x = t(QStringLiteral("/m/%1").arg(++counter), QStringLiteral("t%1").arg(randint(rng, 0, 20)));
                    if (randint(rng, 0, 1)) x->durationMs = randint(rng, 1, 500);
                    tracks.append(x);
                }
                const int index = randint(rng, 0, static_cast<int>(ids.size()));
                const EntryList added = playlist->addTracks(tracks, index);
                QList<int> expected = ids.mid(0, index);
                for (const auto& e : added) expected.append(e.entryId);
                expected.append(ids.mid(index));
                QCOMPARE(snapshot(*playlist), expected);
                record();
            } else if (action == u"remove" && !ids.isEmpty()) {
                const QList<int> victims = sample(rng, ids, randint(rng, 1, std::min<int>(4, static_cast<int>(ids.size()))));
                playlist->removeEntries(victims);
                QList<int> expected;
                for (int id : ids) {
                    if (!victims.contains(id)) expected.append(id);
                }
                QCOMPARE(snapshot(*playlist), expected);
                record();
            } else if (action == u"move" && !ids.isEmpty()) {
                const QList<int> moved = sample(rng, ids, randint(rng, 1, std::min<int>(4, static_cast<int>(ids.size()))));
                const int pick = randint(rng, 0, static_cast<int>(ids.size()));
                const std::optional<int> before = pick == ids.size() ? std::nullopt : std::optional<int>(ids[pick]);
                const QSet<int> movedSet = setOf(moved);
                std::optional<int> anchor = before;
                if (anchor && movedSet.contains(*anchor)) {
                    anchor.reset();
                    for (qsizetype k = ids.indexOf(*before); k < ids.size(); ++k) {
                        if (!movedSet.contains(ids[k])) {
                            anchor = ids[k];
                            break;
                        }
                    }
                }
                QList<int> rest;
                QList<int> block;
                for (int id : ids) (movedSet.contains(id) ? block : rest).append(id);
                const qsizetype target = anchor ? rest.indexOf(*anchor) : rest.size();
                QList<int> expected = rest.mid(0, target) + block + rest.mid(target);
                const bool changed = playlist->moveEntries(moved, before);
                QCOMPARE(snapshot(*playlist), expected);
                QCOMPARE(changed, expected != ids);
                if (changed) record();
            } else if (action == u"sort" && !ids.isEmpty()) {
                const SortField field = kAllSortFields[randint(rng, 0, 9)];
                if (playlist->sort(field, randint(rng, 0, 1))) record();
                QList<int> a = snapshot(*playlist), b = ids;
                std::sort(a.begin(), a.end());
                std::sort(b.begin(), b.end());
                QCOMPARE(a, b);
            } else if (action == u"shuffle" && !ids.isEmpty()) {
                if (playlist->shuffle(&rng)) record();
                QList<int> a = snapshot(*playlist), b = ids;
                std::sort(a.begin(), a.end());
                std::sort(b.begin(), b.end());
                QCOMPARE(a, b);
            } else if (action == u"reverse" && ids.size() > 1) {
                playlist->reverse();
                QList<int> reversed(ids.crbegin(), ids.crend());
                QCOMPARE(snapshot(*playlist), reversed);
                if (ids != reversed) record();
            } else if (action == u"clear" && !ids.isEmpty()) {
                playlist->clear();
                QVERIFY(playlist->isEmpty());
                record();
            } else if (action == u"undo") {
                if (playlist->undo()) --position;
                QCOMPARE(snapshot(*playlist), states[position]);
            } else if (action == u"redo") {
                if (playlist->redo()) ++position;
                QCOMPARE(snapshot(*playlist), states[position]);
            }
            QVERIFY2(mirror.ok, qPrintable(mirror.problem));
            QCOMPARE(mirror.rows(), snapshot(*playlist));
            QCOMPARE(playlist->canUndo(), position > 0);
            QCOMPARE(playlist->canRedo(), position < states.size() - 1);
        }
        while (playlist->undo()) {
            --position;
            QCOMPARE(snapshot(*playlist), states[position]);
        }
        QVERIFY(playlist->isEmpty());
        while (playlist->redo()) {
            ++position;
            QCOMPARE(snapshot(*playlist), states[position]);
        }
        QCOMPARE(position, states.size() - 1);
    }

    void largePlaylistOperationsAreFast() {
        // 50 000 unosa: dodavanje, premeštanje, uklanjanje, sort i undo moraju ostati brzi.
        auto p = Playlist::create();
        TrackList tracks;
        for (int i = 0; i < 50'000; ++i) {
            tracks.append(t(QStringLiteral("/music/%1.flac").arg(i, 5, 10, QChar(u'0')), QStringLiteral("Song %1").arg(i)));
        }
        QElapsedTimer timer;
        timer.start();
        const EntryList entries = p->addTracks(tracks);
        QList<int> every100;
        for (int i = 0; i < entries.size(); i += 100) every100.append(entries[i].entryId);
        p->moveEntries(every100, entries[25'000].entryId);
        QList<int> every7;
        for (int i = 1; i < entries.size(); i += 7) every7.append(entries[i].entryId);
        p->removeEntries(every7);
        p->sort(SortField::Title);
        for (int i = 0; i < 4; ++i) p->undo();
        QVERIFY(p->isEmpty());
        QVERIFY2(timer.elapsed() < 3000, qPrintable(QStringLiteral("took %1 ms").arg(timer.elapsed())));
        qInfo("50 000 tracks: %lld ms", static_cast<long long>(timer.elapsed()));
    }
};

QTEST_GUILESS_MAIN(TestPlaylist)
#include "test_playlist.moc"
