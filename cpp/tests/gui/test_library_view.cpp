// cpp/tests/gui/test_library_view.cpp
// Biblioteka u prozoru: View → Library (Ctrl+B), prazno stanje i dodavanje foldera, albumi,
// izvođači i žanrovi, filter i redosled, stranica albuma, puštanje i dodavanje u plejliste,
// prevlačenje i Preferences → Library.
#include <QApplication>
#include <QImage>
#include <QMimeData>
#include <QPainter>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "dialogs/preferences_dialog.h"
#include "gui_support.h"
#include "main_window.h"
#include "test_support.h"
#include "themes/theme_manager.h"

using namespace aw;
using namespace aw::test;

namespace {

struct Song {
    const char* file;
    const char* title;
    const char* artist;
    const char* album;
    const char* genre;
    int year;
    int track;
};

const Song kSongs[] = {
    {"Queen/Opera/01.flac", "Death on Two Legs", "Queen", "A Night at the Opera", "Rock", 1975, 1},
    {"Queen/Opera/02.flac", "Lazing on a Sunday Afternoon", "Queen", "A Night at the Opera", "Rock", 1975, 2},
    {"Queen/Opera/11.flac", "Bohemian Rhapsody", "Queen", "A Night at the Opera", "Rock", 1975, 11},
    {"Queen/Jazz/01.flac", "Mustapha", "Queen", "Jazz", "Rock", 1978, 1},
    {"Massive Attack/Mezzanine/01.flac", "Angel", "Massive Attack", "Mezzanine", "Trip Hop", 1998, 1},
    {"Massive Attack/Mezzanine/03.flac", "Teardrop", "Massive Attack", "Mezzanine", "Trip Hop", 1998, 3},
    {"Balasevic/Pub/01.mp3", "Računajte na nas", "Đorđe Balašević", "Pub", "Pop", 1982, 1},
};

// Tagovi iz tabele po relativnoj putanji (kao FakeReader u ostalim testovima).
class SongReader : public MetadataReader {
public:
    QString root;
    QList<TagData> readBatch(const QStringList& paths) override {
        QList<TagData> out;
        for (const QString& p : paths) {
            TagData d;
            d.ok = true;
            for (const Song& s : kSongs) {
                if (p == root + u'/' + QString::fromUtf8(s.file)) {
                    d.title = QString::fromUtf8(s.title);
                    d.artist = QString::fromUtf8(s.artist);
                    d.album = QString::fromUtf8(s.album);
                    d.genre = QString::fromUtf8(s.genre);
                    d.year = s.year;
                    d.trackNo = s.track;
                    d.durationMs = 180'000;
                }
            }
            out.append(d);
        }
        return out;
    }
    std::optional<QByteArray> readCover(const QString&) override { return std::nullopt; }
};

struct Rig {
    explicit Rig(bool withFolder = true, ThemeManager* themes = nullptr) {
        music = tmp.filePath(QStringLiteral("Music"));
        for (const Song& s : kSongs) touch(music + u'/' + QString::fromUtf8(s.file));
        reader.root = music;
        if (withFolder) config.library.folders = {music};
        controller = std::make_unique<PlaybackController>(&engine, nullptr, 10'000);
        player = std::make_unique<PlaylistPlayer>(controller.get());
        session = std::make_unique<SessionStore>(tmp.filePath(QStringLiteral("session")));
        manager = std::make_unique<PlaylistManager>(QList<PlaylistPtr>{Playlist::create(QStringLiteral("My List"))});
        library = std::make_unique<LibraryService>(&reader, tmp.filePath(QStringLiteral("library.db")));
        covers = std::make_unique<CoverLoader>([](const QString&) { return std::optional<QByteArray>(); }, 320, nullptr, 600);
        MainWindowServices services;
        services.player = player.get();
        services.icons = &icons;
        services.config = &config;
        services.session = session.get();
        services.manager = manager.get();
        services.library = library.get();
        services.libraryCovers = covers.get();
        services.themes = themes;
        services.bus = BusConnection(QStringLiteral("aw-no-bus"));
        window = std::make_unique<MainWindow>(services);
        window->resize(1100, 700);
        window->show();
        if (!QTest::qWaitForWindowExposed(window.get())) qWarning("window not exposed");
        library->setFolders(config.library.folders, true);
        if (!library->waitForIdle()) qWarning("library scan did not finish");
        QApplication::processEvents();
    }
    ~Rig() {
        window.reset();
        controller->shutdown();
    }
    LibraryView* view() const { return window->libraryView; }
    PlaylistPtr playlistNamed(const QString& name) const {
        for (const PlaylistPtr& p : manager->playlists()) {
            if (p->name() == name) return p;
        }
        return nullptr;
    }
    int albumIndex(const QString& title) const {
        const CatalogPtr c = library->catalog();
        for (int i = 0; i < c->albums().size(); ++i) {
            if (c->albums().at(i).title == title) return i;
        }
        return -1;
    }
    QStringList gridTitles(AlbumGrid* grid) const {
        QStringList out;
        const CatalogPtr c = library->catalog();
        for (int a : grid->albumModel()->albums()) out.append(c->albums().at(a).title);
        return out;
    }

    QTemporaryDir tmp;
    QString music;
    SongReader reader;
    FakeAudioEngine engine;
    AppConfig config;
    std::unique_ptr<PlaybackController> controller;
    std::unique_ptr<PlaylistPlayer> player;
    std::unique_ptr<SessionStore> session;
    std::unique_ptr<PlaylistManager> manager;
    std::unique_ptr<LibraryService> library;
    std::unique_ptr<CoverLoader> covers;
    IconProvider icons;
    std::unique_ptr<MainWindow> window;
};

}  // namespace

class TestLibraryView : public QObject {
    Q_OBJECT

private slots:
    void libraryActionSwitchesTheView() {
        Rig rig;
        QVERIFY(rig.window->actLibrary != nullptr);
        QCOMPARE(rig.window->actLibrary->shortcut().toString(), QStringLiteral("Ctrl+B"));
        QVERIFY(!rig.window->libraryShown());
        rig.window->actLibrary->trigger();
        QVERIFY(rig.window->libraryShown());
        QCOMPARE(rig.window->centralStack->currentWidget(), rig.view());
        rig.window->actLibrary->trigger();
        QVERIFY(!rig.window->libraryShown());
        QCOMPARE(rig.window->centralStack->currentWidget(), rig.window->area);
    }

    void emptyLibraryOffersToAddAFolder() {
        Rig rig(false);
        rig.window->showLibrary(true);
        QCOMPARE(rig.view()->pages->currentWidget(), rig.view()->emptyPage);
        QVERIFY(rig.view()->emptyText->text().contains(QStringLiteral("empty")));
        QVERIFY(!rig.view()->rescanButton->isEnabled());
        rig.window->dialogs().chooseFolder = [&rig](QWidget*, const QString&, bool) { return rig.music; };
        QTest::mouseClick(rig.view()->addFolderButton, Qt::LeftButton);
        QCOMPARE(rig.config.library.folders, QStringList{rig.music});
        QVERIFY(rig.library->waitForIdle());
        QCOMPARE(rig.view()->pages->currentWidget(), rig.view()->grid);
        QCOMPARE(rig.view()->grid->albumModel()->rowCount(), 4);
        QCOMPARE(rig.view()->summary->text(), QStringLiteral("4 albums · 7 tracks · 21 min"));
    }

    void albumsArtistsAndGenres() {
        Rig rig;
        LibraryView* v = rig.view();
        QCOMPARE(v->mode(), QStringLiteral("albums"));
        // Po izvođaču (Đ kao Dj), pa po godini.
        QCOMPARE(rig.gridTitles(v->grid), (QStringList{QStringLiteral("Pub"), QStringLiteral("Mezzanine"),
                                                       QStringLiteral("A Night at the Opera"), QStringLiteral("Jazz")}));
        QTest::mouseClick(v->artistsButton, Qt::LeftButton);
        QCOMPARE(v->mode(), QStringLiteral("artists"));
        QCOMPARE(rig.config.library.view, QStringLiteral("artists"));
        QCOMPARE(v->groupList->model()->rowCount(), 3);
        v->selectGroup(QStringLiteral("Queen"));
        QCOMPARE(rig.gridTitles(v->groupGrid), (QStringList{QStringLiteral("A Night at the Opera"), QStringLiteral("Jazz")}));
        QCOMPARE(v->groupList->currentIndex().data().toString(), QStringLiteral("Queen"));
        QCOMPARE(v->groupList->currentIndex().data(Qt::UserRole + 1).toString(), QStringLiteral("2 albums · 4 tracks"));
        QVERIFY(!v->sort->isVisible());   // izvođači: albumi uvek po godini
        QTest::mouseClick(v->genresButton, Qt::LeftButton);
        QCOMPARE(v->groupList->model()->rowCount(), 3);
        v->selectGroup(QStringLiteral("Trip Hop"));
        QCOMPARE(rig.gridTitles(v->groupGrid), QStringList{QStringLiteral("Mezzanine")});
        v->selectGroup(QStringLiteral("Rock"));
        QCOMPARE(v->groupGrid->albumModel()->rowCount(), 2);
    }

    void filterAndSortOrder() {
        Rig rig;
        LibraryView* v = rig.view();
        v->filter->setText(QStringLiteral("djordje"));   // đ = dj
        QCOMPARE(rig.gridTitles(v->grid), QStringList{QStringLiteral("Pub")});
        v->filter->setText(QStringLiteral("teardrop"));   // naziv pesme
        QCOMPARE(rig.gridTitles(v->grid), QStringList{QStringLiteral("Mezzanine")});
        v->filter->clear();
        v->sort->setCurrentIndex(v->sort->findData(QStringLiteral("year")));
        emit v->sort->activated(v->sort->currentIndex());
        QCOMPARE(rig.config.library.albumSort, QStringLiteral("year"));
        QCOMPARE(rig.gridTitles(v->grid).first(), QStringLiteral("Mezzanine"));   // 1998
        QCOMPARE(rig.gridTitles(v->grid).last(), QStringLiteral("A Night at the Opera"));   // 1975
        // Filter i u prikazu izvođača: ostaju samo izvođači sa takvim albumom.
        v->showMode(QStringLiteral("artists"));
        v->filter->setText(QStringLiteral("jazz"));
        QCOMPARE(v->groupList->model()->rowCount(), 1);
        QCOMPARE(rig.gridTitles(v->groupGrid), QStringList{QStringLiteral("Jazz")});
    }

    void albumPagePlaysFromTheLibraryPlaylist() {
        Rig rig;
        LibraryView* v = rig.view();
        rig.window->showLibrary(true);
        const int opera = rig.albumIndex(QStringLiteral("A Night at the Opera"));
        emit v->grid->albumActivated(opera);
        QCOMPARE(v->pages->currentWidget(), v->albumPage);
        QCOMPARE(v->albumTitle->text(), QStringLiteral("A Night at the Opera"));
        QCOMPARE(v->albumArtist->text(), QStringLiteral("Queen"));
        QVERIFY(v->albumMeta->text().contains(QStringLiteral("1975 · Rock · 3 tracks · 9:00")));
        QCOMPARE(v->trackList->topLevelItemCount(), 3);
        QCOMPARE(v->trackList->topLevelItem(2)->text(1), QStringLiteral("Bohemian Rhapsody"));
        QCOMPARE(v->trackList->topLevelItem(2)->text(0), QStringLiteral("11"));
        QVERIFY(v->trackList->isColumnHidden(2));   // nije kompilacija: bez kolone izvođača

        QTest::mouseClick(v->playButton, Qt::LeftButton);
        const PlaylistPtr library = rig.playlistNamed(QStringLiteral("Library"));
        QVERIFY(library != nullptr);
        QCOMPARE(library->size(), 3);
        QCOMPARE(library->at(0).track->title, QStringLiteral("Death on Two Legs"));   // tagovi iz biblioteke
        QCOMPARE(rig.engine.lastCall(QStringLiteral("open"))->args.at(0).toString(), rig.music + QStringLiteral("/Queen/Opera/01.flac"));
        QVERIFY(rig.window->libraryShown());   // biblioteka ostaje otvorena

        // Dvoklik na pesmu: album od te pesme; ista plejlista se puni ponovo (ne pravi se nova).
        emit v->trackList->itemActivated(v->trackList->topLevelItem(2), 1);
        QCOMPARE(rig.engine.lastCall(QStringLiteral("open"))->args.at(0).toString(), rig.music + QStringLiteral("/Queen/Opera/11.flac"));
        int libraries = 0;
        for (const PlaylistPtr& p : rig.manager->playlists()) libraries += p->name() == u"Library";
        QCOMPARE(libraries, 1);
        QVERIFY(library->canUndo());   // zamena sadržaja se može poništiti

        QTest::keyClick(v, Qt::Key_Escape);
        QCOMPARE(v->pages->currentWidget(), v->grid);
    }

    void playNextAddAndNewPlaylist() {
        Rig rig;
        LibraryView* v = rig.view();
        const PlaylistPtr mine = rig.manager->playlists().first();
        mine->addTracks({Track::fromUri(QStringLiteral("/other/a.flac")), Track::fromUri(QStringLiteral("/other/b.flac"))});
        rig.player->playEntry(mine, mine->at(0).entryId);
        rig.engine.startTrack(rig.engine.lastCall(QStringLiteral("open"))->args.at(1).toULongLong(), QStringLiteral("/other/a.flac"));
        rig.controller->poll();

        const int mezzanine = rig.albumIndex(QStringLiteral("Mezzanine"));
        emit v->playNextRequested(v->tracksOf({mezzanine}));
        QCOMPARE(mine->size(), 4);
        QCOMPARE(mine->at(1).track->title, QStringLiteral("Angel"));   // odmah iza pesme koja svira
        QCOMPARE(rig.player->queue().queuePositions().size(), 2);      // i u redu (Up Next)

        rig.manager->setActive(mine);
        emit v->addRequested(v->tracksOf({rig.albumIndex(QStringLiteral("Pub"))}));
        QCOMPARE(mine->size(), 5);
        QCOMPARE(mine->at(4).track->artist, QStringLiteral("Đorđe Balašević"));

        rig.window->showLibrary(true);
        emit v->newPlaylistRequested(QStringLiteral("Jazz"), v->tracksOf({rig.albumIndex(QStringLiteral("Jazz"))}));
        const PlaylistPtr jazz = rig.playlistNamed(QStringLiteral("Jazz"));
        QVERIFY(jazz != nullptr);
        QCOMPARE(jazz->size(), 1);
        QVERIFY(!rig.window->libraryShown());   // nova plejlista se prikazuje
        QCOMPARE(rig.window->playlist(), jazz);
    }

    void albumsAndTracksDragAsFiles() {
        Rig rig;
        LibraryView* v = rig.view();
        const int opera = rig.albumIndex(QStringLiteral("A Night at the Opera"));
        int row = static_cast<int>(v->grid->albumModel()->albums().indexOf(opera));
        std::unique_ptr<QMimeData> mime(v->grid->albumModel()->mimeData({v->grid->albumModel()->index(row)}));
        QCOMPARE(mime->urls().size(), 3);
        QCOMPARE(mime->urls().first().toLocalFile(), rig.music + QStringLiteral("/Queen/Opera/01.flac"));
        QVERIFY(v->grid->albumModel()->flags(v->grid->albumModel()->index(row)).testFlag(Qt::ItemIsDragEnabled));
    }

    void playButtonOnTheCoverPlaysTheAlbum() {
        Rig rig;
        rig.window->showLibrary(true);
        AlbumGrid* grid = rig.view()->grid;
        QApplication::processEvents();
        const QRect rect = grid->visualRect(grid->albumModel()->index(0));
        QVERIFY(rect.isValid());
        const QPoint at = AlbumDelegate::playButtonRect(rect).center().toPoint();
        QTest::mouseClick(grid->viewport(), Qt::LeftButton, {}, at);
        QVERIFY(rig.engine.lastCall(QStringLiteral("open")).has_value());
        QCOMPARE(rig.playlistNamed(QStringLiteral("Library"))->size(), 1);   // Pub (prvi po izvođaču)
        QCOMPARE(rig.view()->pages->currentWidget(), rig.view()->grid);       // stranica albuma se ne otvara
        // Klik van dugmeta otvara album.
        QTest::mouseClick(grid->viewport(), Qt::LeftButton, {}, rect.topLeft() + QPoint(30, 30));
        QCOMPARE(rig.view()->pages->currentWidget(), rig.view()->albumPage);
    }

    void preferencesManageTheFolders() {
        Rig rig;
        PreferencesDialog* prefs = rig.window->showPreferences(QStringLiteral("library"));
        QCOMPARE(prefs->currentPage(), QStringLiteral("library"));
        QCOMPARE(prefs->libraryFolders->count(), 1);
        QVERIFY(prefs->libraryStatus->text().contains(QStringLiteral("7 tracks in 4 albums")));
        const QString more = rig.tmp.filePath(QStringLiteral("More"));
        touch(more + QStringLiteral("/x/1.ogg"));
        rig.window->dialogs().chooseFolder = [&more](QWidget*, const QString&, bool) { return more; };
        QTest::mouseClick(prefs->libraryAdd, Qt::LeftButton);
        QCOMPARE(prefs->libraryFolders->count(), 2);
        QVERIFY(rig.library->waitForIdle());
        QCOMPARE(rig.library->catalog()->tracks().size(), 8);
        prefs->libraryFolders->setCurrentRow(0);
        QVERIFY(prefs->libraryRemove->isEnabled());
        QTest::mouseClick(prefs->libraryRemove, Qt::LeftButton);
        QCOMPARE(rig.config.library.folders, QStringList{more});
        QVERIFY(rig.library->waitForIdle());
        QCOMPARE(rig.library->catalog()->tracks().size(), 1);
        prefs->libraryScanOnStartup->setChecked(false);
        QVERIFY(!rig.config.library.scanOnStartup);
        // „Folders…“ u biblioteci otvara ovu stranicu.
        prefs->showPage(QStringLiteral("general"));
        QTest::mouseClick(rig.view()->foldersButton, Qt::LeftButton);
        QCOMPARE(prefs->currentPage(), QStringLiteral("library"));
    }

    void withoutALibraryServiceTheViewIsHidden() {
        AppConfig config;
        FakeAudioEngine engine;
        PlaybackController controller(&engine, nullptr, 10'000);
        PlaylistPlayer player(&controller);
        QTemporaryDir tmp;
        SessionStore session(tmp.filePath(QStringLiteral("s")));
        PlaylistManager manager(QList<PlaylistPtr>{Playlist::create(QStringLiteral("P"))});
        IconProvider icons;
        MainWindowServices services;
        services.player = &player;
        services.icons = &icons;
        services.config = &config;
        services.session = &session;
        services.manager = &manager;
        services.bus = BusConnection(QStringLiteral("aw-no-bus"));
        MainWindow window(services);
        QVERIFY(window.libraryView == nullptr);
        QVERIFY(window.actLibrary == nullptr);
        window.showLibrary(true);   // bez biblioteke: ništa
        QVERIFY(!window.libraryShown());
        controller.shutdown();
    }

    // Snimci za ručnu proveru izgleda (AW_SCREENSHOT_DIR=/putanja).
    void screenshots() {
        const QString dir = qEnvironmentVariable("AW_SCREENSHOT_DIR");
        if (dir.isEmpty()) QSKIP("AW_SCREENSHOT_DIR not set");
        QTemporaryDir assets;
        for (const char* themeId : {"midnight", "arctic-light"}) {
            ThemeManager themes(assets.filePath(QStringLiteral("a")), assets.filePath(QStringLiteral("t")));
            themes.apply(QString::fromLatin1(themeId));
            Rig rig(true, &themes);
            // Omot za dva albuma (slika u folderu), ostali dobijaju zamenu.
            const QColor colors[] = {QColor(0x2d, 0x5b, 0xc4), QColor(0xc4, 0x6a, 0x2d)};
            const char* folders[] = {"Queen/Opera", "Massive Attack/Mezzanine"};
            for (int i = 0; i < 2; ++i) {
                QImage img(400, 400, QImage::Format_RGB32);
                img.fill(colors[i]);
                QPainter p(&img);
                p.setPen(Qt::NoPen);
                p.setBrush(colors[i].lighter(160));
                p.drawEllipse(QPoint(260, 140), 120, 120);
                p.setBrush(colors[i].darker(170));
                p.drawRect(0, 300, 400, 100);
                p.end();
                img.save(rig.music + u'/' + QString::fromLatin1(folders[i]) + QStringLiteral("/cover.jpg"));
            }
            rig.window->showLibrary(true);
            QApplication::processEvents();
            QTest::qWait(100);
            rig.covers->wait();
            QTest::qWait(100);
            QVERIFY(rig.window->grab().save(QStringLiteral("%1/library-%2-albums.png").arg(dir, QString::fromLatin1(themeId))));
            rig.view()->showMode(QStringLiteral("artists"));
            rig.view()->selectGroup(QStringLiteral("Queen"));
            QTest::qWait(100);
            QVERIFY(rig.window->grab().save(QStringLiteral("%1/library-%2-artists.png").arg(dir, QString::fromLatin1(themeId))));
            rig.view()->showAlbum(rig.albumIndex(QStringLiteral("A Night at the Opera")));
            rig.covers->wait();
            QTest::qWait(100);
            QVERIFY(rig.window->grab().save(QStringLiteral("%1/library-%2-album.png").arg(dir, QString::fromLatin1(themeId))));
        }
    }
};

QTEST_MAIN(TestLibraryView)

#include "test_library_view.moc"
