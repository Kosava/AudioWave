// cpp/tests/gui/test_playlist_view.cpp
// PlaylistModel i PlaylistView: inkrementalne promene, prikaz, selekcija, prevlačenje i tastatura
// (prevod tests/test_playlist_view.py).
#include <algorithm>
#include <random>

#include <QApplication>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QHeaderView>
#include <QMenu>
#include <QMimeData>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "gui_support.h"
#include "playlist/playlist_filter.h"
#include "playlist/playlist_mime.h"
#include "playlist/playlist_model.h"
#include "playlist/playlist_tab_bar.h"
#include "playlist/playlist_view.h"
#include "test_support.h"

using namespace aw;
using namespace aw::test;

namespace {

QString modelTitles(const QAbstractItemModel& model) {
    QString out;
    for (int r = 0; r < model.rowCount(); ++r) out += model.data(model.index(r, static_cast<int>(Column::Title))).toString();
    return out;
}

// Prikaz uvek radi nad filterom (kao u PlaylistArea).
struct Rows {
    explicit Rows(PlaylistPtr p) : playlist(std::move(p)), model(playlist), rows(&model, &index) {}
    PlaylistPtr playlist;
    PlaylistModel model;
    SearchIndex index;
    PlaylistFilterModel rows;
};

QList<Column> visibleColumns(QHeaderView* header) {
    QList<Column> visible;
    for (Column c : allColumns()) {
        if (!header->isSectionHidden(static_cast<int>(c))) visible.append(c);
    }
    std::sort(visible.begin(), visible.end(), [header](Column a, Column b) {
        return header->visualIndex(static_cast<int>(a)) < header->visualIndex(static_cast<int>(b));
    });
    return visible;
}

// Zaštićeni rukovaoci događajima, pozvani direktno (kao `widget.dropEvent(event)` u Python testu).
struct ViewAccess : PlaylistView {
    using PlaylistView::dropEvent;
};
struct TabAccess : PlaylistTabBar {
    using PlaylistTabBar::dragMoveEvent;
};
void drop(PlaylistView& view, QDropEvent* event) {
    void (PlaylistView::*handler)(QDropEvent*) = &ViewAccess::dropEvent;
    (view.*handler)(event);
}

int sectionSize(QHeaderView* header, Column c) { return header->sectionSize(static_cast<int>(c)); }

}  // namespace

class TestPlaylistView : public QObject {
    Q_OBJECT

    std::unique_ptr<PlaylistView> widget_;
    std::unique_ptr<Rows> rows_;

    PlaylistView& view() {
        if (!widget_) {
            rows_ = std::make_unique<Rows>(makePlaylist(QStringLiteral("abcdefgh")));
            widget_ = std::make_unique<PlaylistView>();
            widget_->resize(500, 400);
            widget_->setModel(&rows_->rows);
            widget_->show();
            if (!QTest::qWaitForWindowExposed(widget_.get())) qWarning("window not exposed");
        }
        return *widget_;
    }
    Playlist& playlist() { return *rows_->playlist; }

    QPointF rowPoint(int row, double fraction) {
        const QRect rect = view().visualRect(view().model()->index(row, static_cast<int>(Column::Title)));
        return QPointF(rect.center().x(), rect.top() + rect.height() * fraction);
    }

private slots:
    void cleanup() {
        widget_.reset();
        rows_.reset();
    }

    // ---- model ---------------------------------------------------------------------
    void modelShowsColumns() {
        auto list = Playlist::create();
        auto song = Track::fromUri(QStringLiteral("/m/Song.flac"));
        song->title = QStringLiteral("Song");
        song->artist = QStringLiteral("Band");
        song->album = QStringLiteral("LP");
        song->durationMs = 125'000;
        song->albumArtist = QStringLiteral("Various");
        song->genre = QStringLiteral("Rock");
        song->year = 1999;
        song->trackNo = 3;
        song->discNo = 2;
        song->sampleRate = 44100;
        auto untitled = Track::fromUri(QStringLiteral("/m/untitled.mp3"));
        untitled->available = false;
        untitled->bitrate = 320;
        list->addTracks({song, untitled});
        PlaylistModel model(list);
        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(model.columnCount(), kColumnCount);
        QStringList row;
        for (Column c : allColumns()) row.append(model.data(model.index(0, static_cast<int>(c))).toString());
        QCOMPARE(row, (QStringList{QStringLiteral("1"), QStringLiteral("Song"), QStringLiteral("Band"),
                                   QStringLiteral("LP"), QStringLiteral("2:05"), QStringLiteral("Various"),
                                   QStringLiteral("Rock"), QStringLiteral("1999"), QStringLiteral("2.03"),
                                   QStringLiteral("FLAC · 44.1 kHz"), QStringLiteral("Song.flac"), QStringLiteral("/m"),
                                   QStringLiteral("☆☆☆☆☆"), QStringLiteral("0"), QString()}));
        auto at = [&model](int r, Column c, int role = Qt::DisplayRole) {
            return model.data(model.index(r, static_cast<int>(c)), role);
        };
        QCOMPARE(at(1, Column::Format).toString(), QStringLiteral("MP3 · 320 kbps"));
        QVERIFY(!at(0, Column::Number, Qt::TextAlignmentRole).isValid());   // # levo
        QCOMPARE(at(1, Column::Title).toString(), QStringLiteral("untitled"));
        QCOMPARE(at(1, Column::Duration).toString(), QString());
        QVERIFY(at(1, Column::Title, Qt::ToolTipRole).toString().contains(QStringLiteral("File not found")));
        QVERIFY(at(1, Column::Title, Qt::ForegroundRole).isValid());
        QCOMPARE(at(0, Column::Number, kEntryIdRole).toInt(), list->at(0).entryId);
        QCOMPARE(model.headerData(static_cast<int>(Column::Title), Qt::Horizontal).toString(), QStringLiteral("Title"));
    }

    void formatTextVariants() {
        auto t = Track::fromUri(QStringLiteral("/m/a.ogg"));
        t->codec = QStringLiteral("vorbis");
        t->bitrate = 192'500;
        QCOMPARE(formatText(*t), QStringLiteral("VORBIS · 192 kbps"));   // 192.5 → 192 (na paran broj)
        t->bitrate.reset();
        t->sampleRate = 48000;
        QCOMPARE(formatText(*t), QStringLiteral("VORBIS · 48 kHz"));
        t->sampleRate.reset();
        QCOMPARE(formatText(*t), QStringLiteral("VORBIS"));
        QCOMPARE(formatText(*Track::fromUri(QStringLiteral("http://radio/x"))), QStringLiteral("Stream"));
        QCOMPARE(trackFolder(*Track::fromUri(QStringLiteral("song.mp3"))), QStringLiteral("."));
        QCOMPARE(trackFolder(*Track::fromUri(QStringLiteral("/song.mp3"))), QStringLiteral("/"));
        QCOMPARE(columnKey(Column::AlbumArtist), QStringLiteral("album_artist"));
        QCOMPARE(*columnFromKey(QStringLiteral("track_number")), Column::TrackNumber);
        QVERIFY(!columnFromKey(QStringLiteral("nope")));
    }

    void modelUpdatesIncrementally() {
        auto list = makePlaylist(QStringLiteral("abcdef"));
        PlaylistModel model(list);
        QSignalSpy inserted(&model, &QAbstractItemModel::rowsInserted);
        QSignalSpy removed(&model, &QAbstractItemModel::rowsRemoved);
        QSignalSpy reset(&model, &QAbstractItemModel::modelReset);
        list->removeEntries(idsFor(*list, QStringLiteral("be")));
        QCOMPARE(modelTitles(model), QStringLiteral("acdf"));
        QCOMPARE(removed.count(), 2);
        list->moveEntries(idsFor(*list, QStringLiteral("a")), std::nullopt);
        QCOMPARE(modelTitles(model), QStringLiteral("cdfa"));
        list->undo();
        list->undo();
        QCOMPARE(modelTitles(model), QStringLiteral("abcdef"));
        QVERIFY(inserted.count() >= 2);
        QCOMPARE(reset.count(), 0);   // nijedna promena nije resetovala ceo prikaz
    }

    void modelLayoutChangeOnSort() {
        auto list = makePlaylist(QStringLiteral("cab"));
        PlaylistModel model(list);
        QSignalSpy layout(&model, &QAbstractItemModel::layoutChanged);
        list->sort(SortField::Title);
        QCOMPARE(modelTitles(model), QStringLiteral("abc"));
        QCOMPARE(layout.count(), 1);
    }

    void modelStaysInSyncUnderRandomEdits_data() {
        QTest::addColumn<int>("seed");
        for (int s = 0; s < 5; ++s) QTest::newRow(qUtf8Printable(QString::number(s))) << s;
    }
    void modelStaysInSyncUnderRandomEdits() {
        QFETCH(int, seed);
        std::mt19937 rng(static_cast<unsigned>(seed));
        auto random = [&rng](int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(rng); };
        auto list = makePlaylist(QStringLiteral("abcdefghij"));
        PlaylistModel model(list);
        SearchIndex index;
        PlaylistFilterModel rows(&model, &index);
        rows.setQuery(QStringLiteral("n"));   // i filter mora da prati izmene
        QSignalSpy reset(&model, &QAbstractItemModel::modelReset);
        for (int step = 0; step < 200; ++step) {
            QList<int> ids;
            for (const PlaylistEntry& e : list->entries()) ids.append(e.entryId);
            auto sample = [&](int count) {
                QList<int> pool = ids;
                std::shuffle(pool.begin(), pool.end(), rng);
                return pool.mid(0, count);
            };
            const double choice = std::uniform_real_distribution<double>(0, 1)(rng);
            if (choice < 0.25) {
                list->addTracks({track(QStringLiteral("/n%1").arg(step), QStringLiteral("n"))},
                                random(0, static_cast<int>(ids.size())));
            } else if (choice < 0.45 && !ids.isEmpty()) {
                list->removeEntries(sample(random(1, std::min(3, static_cast<int>(ids.size())))));
            } else if (choice < 0.7 && !ids.isEmpty()) {
                const int pick = random(0, static_cast<int>(ids.size()));
                list->moveEntries(sample(random(1, std::min(3, static_cast<int>(ids.size())))),
                                  pick == ids.size() ? std::nullopt : std::optional<int>(ids.at(pick)));
            } else if (choice < 0.85) {
                list->undo();
            } else {
                list->redo();
            }
            QCOMPARE(model.rowCount(), list->size());
            for (int r = 0; r < model.rowCount(); ++r) QCOMPARE(model.entryAt(r)->entryId, list->at(r).entryId);
            int matching = 0;
            for (const PlaylistEntry& e : list->entries()) matching += e.track->title == u"n";
            QCOMPARE(rows.rowCount(), matching);
        }
        QCOMPARE(reset.count(), 0);
    }

    void playingEntryIsBoldWithIcon() {
        auto list = makePlaylist(QStringLiteral("ab"));
        PlaylistModel model(list, [] {
            QPixmap pixmap(8, 8);
            pixmap.fill(Qt::red);
            return QIcon(pixmap);
        });
        QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
        model.setPlaying(list->at(1).entryId);
        QCOMPARE(changed.count(), 1);
        const int title = static_cast<int>(Column::Title);
        QVERIFY(model.data(model.index(1, title), Qt::FontRole).value<QFont>().bold());
        QVERIFY(model.data(model.index(1, title), Qt::DecorationRole).isValid());
        QVERIFY(!model.data(model.index(0, title), Qt::FontRole).isValid());
    }

    void queuePositionsAreShown() {
        auto list = makePlaylist(QStringLiteral("abc"));
        PlaylistModel model(list);
        QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
        model.setQueuePositions({{list->at(2).entryId, 1}});
        QCOMPARE(model.data(model.index(2, 0)).toString(), QStringLiteral("3 [1]"));
        QVERIFY(model.data(model.index(2, 0), Qt::ToolTipRole).toString().contains(QStringLiteral("Queued: #1")));
        QCOMPARE(changed.count(), 1);
        model.setQueuePositions({});
        QCOMPARE(model.data(model.index(2, 0)).toString(), QStringLiteral("3"));
    }

    void detachStopsUpdates() {
        auto list = makePlaylist(QStringLiteral("ab"));
        PlaylistModel model(list);
        model.detach();
        list->addTracks({track(QStringLiteral("/c"), QStringLiteral("c"))});
        QCOMPARE(model.rowCount(), 2);
    }

    void mimeRoundtrip() {
        auto list = makePlaylist(QStringLiteral("ab"));
        std::unique_ptr<QMimeData> mime(encodeEntries(list->id(), {2, 1}));
        const auto decoded = decodeEntries(mime.get());
        QVERIFY(decoded);
        QCOMPARE(decoded->playlistId, list->id());
        QCOMPARE(decoded->entryIds, (QList<int>{2, 1}));
        QMimeData empty;
        QVERIFY(!decodeEntries(&empty));
        // Isti JSON kao u Python verziji.
        QMimeData python;
        python.setData(kEntriesMime, R"({"playlist": "6c1a3f52-2d6c-4f43-9c4a-1c5d1f3b2a10", "entries": [3, 4]})");
        QCOMPARE(decodeEntries(&python)->entryIds, (QList<int>{3, 4}));

        std::unique_ptr<QMimeData> tracks(encodeTracks({{QStringLiteral(" http://radio/x "), QStringLiteral("Radio"), {}}}));
        QCOMPARE(tracks->text(), QStringLiteral(" http://radio/x "));
        const auto back = decodeTracks(tracks.get());
        QCOMPARE(back->size(), 1);
        QCOMPARE(back->at(0).uri, QStringLiteral("http://radio/x"));
        QCOMPARE(back->at(0).title, QStringLiteral("Radio"));
    }

    // ---- view ------------------------------------------------------------------------
    void dropTargetFollowsUpperAndLowerHalf() {
        view();
        QCOMPARE(view().dropTarget(rowPoint(2, 0.2)), BeforeId(playlist().at(2).entryId));
        QCOMPARE(view().dropTarget(rowPoint(2, 0.8)), BeforeId(playlist().at(3).entryId));
        QCOMPARE(view().dropTarget(rowPoint(7, 0.9)), BeforeId());
        QCOMPARE(view().dropTarget(QPointF(10, view().viewport()->height() - 2)), BeforeId());
    }

    void dropTargetInFilteredView() {
        view();
        rows_->rows.setQuery(QStringLiteral("title:c"));
        QCOMPARE(rows_->rows.rowCount(), 1);
        // Ispod poslednjeg vidljivog: odmah posle njega u plejlisti (ispred „d“), ne na kraj.
        QCOMPARE(view().dropTarget(QPointF(10, view().viewport()->height() - 2)), BeforeId(idOf(playlist(), u'd')));
    }

    void internalDropEmitsMove() {
        view();
        std::unique_ptr<QMimeData> mime(encodeEntries(playlist().id(), idsFor(playlist(), QStringLiteral("ab"))));
        QDropEvent event(rowPoint(5, 0.25), Qt::MoveAction, mime.get(), Qt::LeftButton, Qt::NoModifier);
        QSignalSpy spy(&view(), &PlaylistView::entriesDropped);
        drop(view(), &event);
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toUuid(), playlist().id());
        QCOMPARE(spy.at(0).at(1).value<QList<int>>(), idsFor(playlist(), QStringLiteral("ab")));
        QCOMPARE(spy.at(0).at(2).value<BeforeId>(), BeforeId(idOf(playlist(), u'f')));
        QCOMPARE(spy.at(0).at(3).toBool(), false);
    }

    void ctrlDropIsCopy() {
        view();
        std::unique_ptr<QMimeData> mime(encodeEntries(playlist().id(), idsFor(playlist(), QStringLiteral("a"))));
        QDropEvent event(rowPoint(1, 0.25), Qt::CopyAction, mime.get(), Qt::LeftButton, Qt::ControlModifier);
        QSignalSpy spy(&view(), &PlaylistView::entriesDropped);
        drop(view(), &event);
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(3).toBool(), true);
    }

    void fileDropEmitsSources() {
        view();
        QTemporaryDir tmp;
        QMimeData mime;
        mime.setUrls({QUrl::fromLocalFile(tmp.filePath(QStringLiteral("x.mp3"))), QUrl(QStringLiteral("ftp://nope/y.mp3")),
                      QUrl(QStringLiteral("https://radio.example/live"))});
        QDropEvent event(rowPoint(0, 0.1), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QSignalSpy spy(&view(), &PlaylistView::sourcesDropped);
        drop(view(), &event);
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toStringList(),
                 (QStringList{tmp.filePath(QStringLiteral("x.mp3")), QStringLiteral("https://radio.example/live")}));
        QCOMPARE(spy.at(0).at(1).value<BeforeId>(), BeforeId(playlist().at(0).entryId));
    }

    void selectionHelpersAndRestore() {
        view().selectEntries(setOf(idsFor(playlist(), QStringLiteral("ceg"))));
        QCOMPARE(view().selectedEntryIds(), idsFor(playlist(), QStringLiteral("ceg")));
        QList<PlaylistChange> changes;
        connect(&playlist(), &Playlist::contentChanged, this, [&changes](const PlaylistChange& c) { changes.append(c); });
        view().rememberRemovalRow();
        playlist().removeEntries(idsFor(playlist(), QStringLiteral("ce")));
        view().restoreSelection(changes.last());
        QCOMPARE(titles(playlist()), QStringLiteral("abdfgh"));
        QCOMPARE(view().selectedEntryIds(), idsFor(playlist(), QStringLiteral("d")));   // red koji je zauzeo mesto
    }

    void keysEmitIntents() {
        view().selectEntries({playlist().at(2).entryId});
        QSignalSpy remove(&view(), &PlaylistView::removeRequested);
        QTest::keyClick(&view(), Qt::Key_Delete);
        QCOMPARE(remove.count(), 1);
        QSignalSpy move(&view(), &PlaylistView::moveRequested);
        QTest::keyClick(&view(), Qt::Key_Down, Qt::AltModifier);
        QCOMPARE(move.count(), 1);
        QCOMPARE(move.at(0).at(0).toInt(), 1);
        QSignalSpy activated(&view(), &PlaylistView::entryActivated);
        QTest::keyClick(&view(), Qt::Key_Return);
        QCOMPARE(activated.count(), 1);
        QCOMPARE(activated.at(0).at(0).toInt(), playlist().at(2).entryId);
    }

    void doubleClickActivates() {
        const QRect rect = view().visualRect(view().model()->index(4, static_cast<int>(Column::Title)));
        QSignalSpy spy(&view(), &PlaylistView::entryActivated);
        QTest::mouseDClick(view().viewport(), Qt::LeftButton, Qt::NoModifier, rect.center());
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toInt(), playlist().at(4).entryId);
    }

    void tabBarHoverActivatesTab() {
        PlaylistTabBar bar;
        for (const char* name : {"One", "Two", "Three"}) bar.addTab(QString::fromLatin1(name));
        bar.show();
        QVERIFY(QTest::qWaitForWindowExposed(&bar));
        auto list = makePlaylist(QStringLiteral("a"));
        std::unique_ptr<QMimeData> mime(encodeEntries(list->id(), {1}));
        QDragMoveEvent event(bar.tabRect(2).center(), Qt::CopyAction, mime.get(), Qt::LeftButton, Qt::NoModifier);
        void (PlaylistTabBar::*handler)(QDragMoveEvent*) = &TabAccess::dragMoveEvent;
        (bar.*handler)(&event);
        QVERIFY(event.isAccepted());
        QTRY_COMPARE_WITH_TIMEOUT(bar.currentIndex(), 2, 2000);
    }

    void tabRenameEditor() {
        PlaylistTabBar bar;
        bar.addTab(QStringLiteral("One"));
        bar.show();
        QVERIFY(QTest::qWaitForWindowExposed(&bar));
        QSignalSpy renamed(&bar, &PlaylistTabBar::renameRequested);
        QLineEdit* editor = bar.startRename(0, QStringLiteral("One"));
        QVERIFY(editor != nullptr);
        editor->setText(QStringLiteral("  Rock "));
        QTest::keyClick(editor, Qt::Key_Return);
        QCOMPARE(renamed.count(), 1);
        QCOMPARE(renamed.at(0).at(1).toString(), QStringLiteral("Rock"));
        editor = bar.startRename(0, QStringLiteral("Rock"));
        QTest::keyClick(editor, Qt::Key_Escape);
        QCOMPARE(renamed.count(), 1);
        QVERIFY(bar.renameEditor() == nullptr);
    }

    void addingDoesNotStealSelection() {
        view().selectEntries({playlist().at(1).entryId});
        QList<PlaylistChange> changes;
        connect(&playlist(), &Playlist::contentChanged, this, [&changes](const PlaylistChange& c) { changes.append(c); });
        playlist().addTracks({track(QStringLiteral("/new"), QStringLiteral("n"))});
        view().restoreSelection(changes.last());
        QCOMPARE(view().selectedEntryIds(), QList<int>{playlist().at(1).entryId});
        playlist().undo();
        playlist().redo();
        view().restoreSelection(changes.last());
        QCOMPARE(view().selectedEntryIds(), QList<int>{playlist().at(playlist().size() - 1).entryId});
    }

    void selectionFollowsSort() {
        view().selectEntries(setOf(idsFor(playlist(), QStringLiteral("b"))));
        playlist().sort(SortField::Title, true);
        QCOMPARE(view().selectedEntryIds(), idsFor(playlist(), QStringLiteral("b")));
    }

    void columnsResizeHideAndSurviveTabSwitch() {
        PlaylistView widget;
        QList<QList<Column>> changes;
        connect(&widget, &PlaylistView::columnsChanged, this, [&] { changes.append(widget.columnLayout().first); });
        Rows first(makePlaylist(QStringLiteral("abc")));
        Rows second(makePlaylist(QStringLiteral("de")));
        widget.setModel(&first.rows);
        QHeaderView* header = widget.horizontalHeader();
        for (Column c : allColumns()) QCOMPARE(header->sectionResizeMode(static_cast<int>(c)), QHeaderView::Interactive);
        QCOMPARE(visibleColumns(header), defaultColumns());
        QCOMPARE(defaultColumns(), (QList<Column>{Column::Artist, Column::Title, Column::Duration}));
        QCOMPARE(header->visualIndex(static_cast<int>(Column::Artist)), 0);
        header->resizeSection(static_cast<int>(Column::Title), 333);
        QTRY_VERIFY_WITH_TIMEOUT(!changes.isEmpty(), 2000);   // širina se pamti posle kratke pauze
        widget.setColumnVisible(Column::Album, true);
        widget.setColumnVisible(Column::Artist, false);
        widget.setColumnVisible(Column::Title, false);   // naslov se ne može sakriti
        QCOMPARE(visibleColumns(header), (QList<Column>{Column::Title, Column::Duration, Column::Album}));
        header->moveSection(header->visualIndex(static_cast<int>(Column::Album)), 0);
        QCOMPARE(changes.last(), (QList<Column>{Column::Album, Column::Title, Column::Duration}));
        widget.setModel(&second.rows);   // drugi tab: isti raspored
        QCOMPARE(visibleColumns(header), (QList<Column>{Column::Album, Column::Title, Column::Duration}));
        QCOMPARE(sectionSize(header, Column::Title), 333);
        const auto [columns, widths] = widget.columnLayout();
        PlaylistView other;   // posle restarta (iz podešavanja)
        Rows third(makePlaylist(QStringLiteral("x")));
        other.setModel(&third.rows);
        other.setColumnLayout(columns, widths);
        QCOMPARE(visibleColumns(other.horizontalHeader()), columns);
        QCOMPARE(sectionSize(other.horizontalHeader(), Column::Title), 333);
        other.setColumnLayout({Column::Artist, Column::Artist});   // bez naslova i sa duplikatom
        QCOMPARE(other.columnLayout().first, (QList<Column>{Column::Title, Column::Artist}));
        widget.resetColumns();
        QCOMPARE(visibleColumns(header), defaultColumns());
    }

    void headerMenuListsColumns() {
        std::unique_ptr<QMenu> menu(view().buildHeaderMenu());
        QStringList checked;
        for (QAction* a : menu->actions()) {
            if (a->isCheckable() && a->isChecked()) checked.append(a->text());
        }
        QCOMPARE(checked, (QStringList{QStringLiteral("Title"), QStringLiteral("Artist"), QStringLiteral("Duration")}));
        for (QAction* a : menu->actions()) {
            if (a->text() == u"Genre") a->trigger();
        }
        QCOMPARE(visibleColumns(view().horizontalHeader()).last(), Column::Genre);
    }

    void titleFillsFreeSpaceUntilUserSetsWidths() {
        PlaylistView widget;
        Rows rows(makePlaylist(QStringLiteral("abc")));
        widget.setModel(&rows.rows);
        widget.resize(900, 300);
        widget.show();
        QVERIFY(QTest::qWaitForWindowExposed(&widget));
        QHeaderView* header = widget.horizontalHeader();
        const int used = sectionSize(header, Column::Artist) + sectionSize(header, Column::Title) +
                         widget.defaultWidth(Column::Duration);
        QVERIFY2(std::abs(used - widget.viewport()->width()) <= 2,
                 qUtf8Printable(QStringLiteral("%1 vs %2").arg(used).arg(widget.viewport()->width())));
        widget.resize(1200, 300);
        QTRY_VERIFY_WITH_TIMEOUT(sectionSize(header, Column::Title) > 600, 2000);
        header->resizeSection(static_cast<int>(Column::Artist), 200);
        const int title = sectionSize(header, Column::Title);
        widget.resize(1000, 300);
        QTest::qWait(50);
        QCOMPARE(sectionSize(header, Column::Title), title);
        const auto [columns, widths] = widget.columnLayout();
        QCOMPARE(widths.value(Column::Artist), 200);
        QCOMPARE(widths.value(Column::Title), title);
    }

    void emptyPlaylistShowsHint() {
        PlaylistView widget;
        Rows rows(Playlist::create());
        widget.setModel(&rows.rows);
        widget.resize(400, 300);
        widget.show();
        QVERIFY(QTest::qWaitForWindowExposed(&widget));
        const QImage image = widget.grab().toImage();
        QVERIFY(!image.isNull());   // crtanje poruke ne sme da padne; sadržaj se proverava na snimku ekrana
    }
};

QTEST_MAIN(TestPlaylistView)
#include "test_playlist_view.moc"
