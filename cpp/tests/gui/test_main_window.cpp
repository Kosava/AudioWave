// cpp/tests/gui/test_main_window.cpp
// Glavni prozor sa lažnim engine-om: dodavanje, uređivanje, puštanje, čuvanje, sesija, tabovi,
// pretraga, teme i Track Info (prevod tests/test_main_window.py i prozorskih delova
// tests/test_search.py, tests/test_themes.py i tests/test_track_info.py).
#include <algorithm>

#include <QApplication>
#include <QBuffer>
#include <QDropEvent>
#include <QHeaderView>
#include <QMimeData>
#include <QSignalSpy>
#include <QStyle>
#include <QTemporaryDir>
#include <QTest>

#include "dialogs/shortcuts_dialog.h"
#include "dialogs/track_info_dialog.h"
#include "gui_support.h"
#include "library/library_database.h"
#include "library/library_search.h"
#include "library/metadata_service.h"
#include "main_window.h"
#include "playlist/compact_row_delegate.h"
#include "playlist/station_icons.h"
#include "dialogs/preferences_dialog.h"
#include "themes/wm_theme.h"
#include "window/title_bar.h"
#include "playlist/serializers/io.h"
#include "test_support.h"

using namespace aw;
using namespace aw::test;

namespace {

// Vraća naslov iz imena fajla (kao FakeReader u Python testovima).
class FakeReader : public MetadataReader {
public:
    QList<TagData> readBatch(const QStringList& paths) override {
        QList<TagData> out;
        for (const QString& path : paths) {
            const QFileInfo info(path);
            TagData d;
            d.ok = true;
            d.title = QStringLiteral("T:") + info.completeBaseName();
            d.artist = QStringLiteral("Band");
            d.durationMs = 61'000;
            out.append(d);
        }
        return out;
    }
    std::optional<QByteArray> readCover(const QString&) override { return std::nullopt; }
};

QByteArray pngBytes(const QColor& color) {
    QImage image(400, 300, QImage::Format_RGB32);
    image.fill(color);
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return data;
}

QStringList makeFiles(const QString& folder, int count) {
    QStringList paths;
    for (int i = 0; i < count; ++i) {
        paths.append(touch(QStringLiteral("%1/%2 song.mp3").arg(folder).arg(i, 2, 10, QChar(u'0'))));
    }
    return paths;
}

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
    auto playlist = Playlist::create(QStringLiteral("Lib"));
    TrackList tracks;
    int i = 1;
    for (const Song& s : kSongs) {
        TrackPtr t = Track::fromUri(QStringLiteral("/music/%1/%2 %3.flac")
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
    playlist->addTracks(tracks);
    return playlist;
}

QStringList entryTitles(const Playlist& p) {
    QStringList out;
    for (const PlaylistEntry& e : p.entries()) out.append(e.track->title);
    return out;
}

// Prozor sa svim zavisnostima (kao `rig` fixture u Python testovima).
struct Rig {
    explicit Rig(PlaylistPtr first = nullptr, bool withThemes = false, bool withLibrary = false) {
        tmp = std::make_unique<QTemporaryDir>();
        controller = std::make_unique<PlaybackController>(&engine, nullptr, 10'000);
        player = std::make_unique<PlaylistPlayer>(controller.get());
        session = std::make_unique<SessionStore>(tmp->filePath(QStringLiteral("session")));
        manager = std::make_unique<PlaylistManager>(QList<PlaylistPtr>{first ? first : Playlist::create(QStringLiteral("Playlist"))});
        if (withThemes) {
            themes = std::make_unique<ThemeManager>(tmp->filePath(QStringLiteral("assets")), tmp->filePath(QStringLiteral("user")));
            themes->apply(config.appearance.theme);
        }
        if (withLibrary) {
            LibraryDatabase db(tmp->filePath(QStringLiteral("lib.db")));
            QList<std::pair<FileKey, TagData>> rows;
            int i = 0;
            for (const Song& s : kSongs) {
                TagData d;
                d.ok = true;
                d.title = QString::fromUtf8(s.title);
                d.artist = QString::fromUtf8(s.artist);
                d.durationMs = 1000;
                rows.append({FileKey{QStringLiteral("/library/%1.flac").arg(i++), 1, 1}, d});
            }
            db.store(rows);
            db.close();
            library = std::make_unique<LibrarySearch>(tmp->filePath(QStringLiteral("lib.db")));
        }
        MainWindowServices services;
        services.player = player.get();
        services.icons = &icons;
        services.config = &config;
        services.session = session.get();
        services.manager = manager.get();
        services.themes = themes.get();
        services.librarySearch = library.get();
        window = std::make_unique<MainWindow>(services);
        window->show();
        if (!QTest::qWaitForWindowExposed(window.get())) qWarning("window not exposed");
    }
    ~Rig() {
        window->cancelScans();
        window.reset();
        if (library) library->wait();
        controller->shutdown();
        qApp->setStyleSheet({});
        qApp->setPalette(qApp->style()->standardPalette());
    }

    PlaylistPtr fill(const QString& letters = QStringLiteral("abcde")) {
        TrackList tracks;
        for (QChar c : letters) tracks.append(track(QStringLiteral("/music/%1.flac").arg(c), QString(c)));
        window->playlist()->addTracks(tracks);
        return window->playlist();
    }
    QStringList opened() const { return engine.uris(QStringLiteral("open")); }
    QString tmpPath(const QString& name) const { return tmp->filePath(name); }

    std::unique_ptr<QTemporaryDir> tmp;
    FakeAudioEngine engine;
    std::unique_ptr<PlaybackController> controller;
    std::unique_ptr<PlaylistPlayer> player;
    AppConfig config;
    std::unique_ptr<SessionStore> session;
    std::unique_ptr<PlaylistManager> manager;
    std::unique_ptr<ThemeManager> themes;
    std::unique_ptr<LibrarySearch> library;
    IconProvider icons;
    std::unique_ptr<MainWindow> window;
};

// Zaštićen rukovalac, pozvan direktno (kao `window.dropEvent(event)` u Python testu).
struct WindowAccess : MainWindow {
    using MainWindow::dropEvent;
};

void typeSearch(MainWindow& win, const QString& text) {
    PlaylistSearchBar* bar = win.area->searchBar;
    win.actSearch->trigger();
    bar->edit->clear();
    QTest::keyClicks(bar->edit, text);
    bar->flush();
}

QStringList managerNames(const PlaylistManager& m) {
    QStringList names;
    for (const PlaylistPtr& p : m.playlists()) names.append(p->name());
    return names;
}

}  // namespace

class TestMainWindow : public QObject {
    Q_OBJECT

private slots:
    void cleanup() { QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete); }

    // ---- dodavanje ----------------------------------------------------------------------
    void addFolderInBackgroundAsOneUndoStep() {
        Rig rig;
        const QStringList files = makeFiles(rig.tmpPath(QStringLiteral("Album")), 600);
        rig.window->addSources({rig.tmpPath(QStringLiteral("Album"))}, std::nullopt, false);
        QVERIFY(waitUntil([&] { return !rig.window->scanning(); }, 10'000));
        const PlaylistPtr p = rig.window->playlist();
        QStringList uris;
        for (const PlaylistEntry& e : p->entries()) uris.append(e.track->uri);
        QCOMPARE(uris, files);
        QCOMPARE(p->history().size(), 1);
        QCOMPARE(rig.window->actUndo->text(), QStringLiteral("&Undo Add 600 Tracks"));
        rig.window->actUndo->trigger();
        QCOMPARE(p->size(), 0);
    }

    void dropOnWindowAddsAndStartsPlayback() {
        Rig rig;
        const QStringList files = makeFiles(rig.tmpPath(QStringLiteral("Drop")), 3);
        QMimeData mime;
        QList<QUrl> urls;
        for (const QString& f : files) urls.append(QUrl::fromLocalFile(f));
        mime.setUrls(urls);
        QDropEvent event(QPointF(10, 10), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        void (MainWindow::*handler)(QDropEvent*) = &WindowAccess::dropEvent;
        (rig.window.get()->*handler)(&event);
        QVERIFY(waitUntil([&] { return rig.window->playlist()->size() == 3; }));
        QCOMPARE(rig.opened(), QStringList{files.first()});
    }

    void addingWhilePlayingDoesNotInterrupt() {
        Rig rig;
        const PlaylistPtr p = rig.fill(QStringLiteral("ab"));
        rig.player->playEntry(p, p->at(0).entryId);
        const QStringList files = makeFiles(rig.tmpPath(QStringLiteral("More")), 2);
        rig.window->addSources(files, p->at(1).entryId);
        QVERIFY(waitUntil([&] { return p->size() == 4; }));
        QCOMPARE(rig.opened(), QStringList{QStringLiteral("/music/a.flac")});
        QCOMPARE(entryTitles(*p), (QStringList{QStringLiteral("a"), QString(), QString(), QStringLiteral("b")}));
    }

    // ---- uređivanje ------------------------------------------------------------------------
    void removeUndoRedoActions() {
        Rig rig;
        const PlaylistPtr p = rig.fill();
        rig.window->view()->selectEntries(setOf(idsFor(*p, QStringLiteral("bd"))));
        rig.window->actRemove->trigger();
        QCOMPARE(titles(*p), QStringLiteral("ace"));
        QVERIFY(rig.window->actUndo->isEnabled());
        QVERIFY(rig.window->actUndo->text().contains(QStringLiteral("Remove 2 Tracks")));
        rig.window->actUndo->trigger();
        QCOMPARE(titles(*p), QStringLiteral("abcde"));
        QCOMPARE(rig.window->view()->selectedEntryIds(), idsFor(*p, QStringLiteral("bd")));
        rig.window->actRedo->trigger();
        QCOMPARE(titles(*p), QStringLiteral("ace"));
    }

    void moveSelectionWithAltArrows() {
        Rig rig;
        const PlaylistPtr p = rig.fill();
        rig.window->view()->selectEntries(setOf(idsFor(*p, QStringLiteral("bc"))));
        rig.window->actMoveDown->trigger();
        QCOMPARE(titles(*p), QStringLiteral("adbce"));
        rig.window->actMoveUp->trigger();
        rig.window->actMoveUp->trigger();
        QCOMPARE(titles(*p), QStringLiteral("bcade"));
        rig.window->actMoveUp->trigger();   // već na vrhu
        QCOMPARE(titles(*p), QStringLiteral("bcade"));
    }

    void internalDragMovesEntries() {
        Rig rig;
        const PlaylistPtr p = rig.fill();
        emit rig.window->view()->entriesDropped(p->id(), idsFor(*p, QStringLiteral("a")), idOf(*p, u'd'), false);
        QCOMPARE(titles(*p), QStringLiteral("bcade"));
        emit rig.window->view()->entriesDropped(p->id(), idsFor(*p, QStringLiteral("e")), idOf(*p, u'b'), true);
        QCOMPARE(titles(*p), QStringLiteral("ebcade"));
    }

    void headerClickSortsThenReverses() {
        Rig rig;
        rig.config.playlist.layout = QStringLiteral("columns");   // zaglavlje postoji samo u rasporedu u kolonama
        rig.window->applyColumnSettings();
        auto p = Playlist::create(QStringLiteral("x"));
        rig.manager->add(p);
        p->addTracks({track(QStringLiteral("/c"), QStringLiteral("c")), track(QStringLiteral("/a"), QStringLiteral("a")),
                      track(QStringLiteral("/b"), QStringLiteral("b"))});
        QHeaderView* header = rig.window->view()->horizontalHeader();
        const int x = header->sectionViewportPosition(static_cast<int>(Column::Title)) + 5;
        QTest::mouseClick(header->viewport(), Qt::LeftButton, Qt::NoModifier, QPoint(x, header->height() / 2));
        QCOMPARE(titles(*p), QStringLiteral("abc"));
        QTest::mouseClick(header->viewport(), Qt::LeftButton, Qt::NoModifier, QPoint(x, header->height() / 2));
        QCOMPARE(titles(*p), QStringLiteral("cba"));
    }

    void clearAsksForConfirmation() {
        Rig rig;
        const PlaylistPtr p = rig.fill();
        rig.window->dialogs().confirm = [](QWidget*, const QString&, const QString&) { return false; };
        rig.window->actClear->trigger();
        QCOMPARE(p->size(), 5);
        rig.window->dialogs().confirm = [](QWidget*, const QString&, const QString&) { return true; };
        rig.window->actClear->trigger();
        QCOMPARE(p->size(), 0);
    }

    void removeMissingChecksDisk() {
        Rig rig;
        const QString present = touch(rig.tmpPath(QStringLiteral("here.mp3")));
        const PlaylistPtr p = rig.window->playlist();
        p->addTracks({Track::fromUri(present), Track::fromUri(rig.tmpPath(QStringLiteral("gone.mp3")))});
        rig.window->actRemoveMissing->trigger();
        QCOMPARE(p->size(), 1);
        QCOMPARE(p->at(0).track->uri, present);
    }

    // ---- puštanje ---------------------------------------------------------------------------
    void doubleClickPlaysAndMarksEntry() {
        Rig rig;
        const PlaylistPtr p = rig.fill();
        PlaylistView* view = rig.window->view();
        const QRect rect = view->visualRect(view->model()->index(2, static_cast<int>(Column::Title)));
        QTest::mouseDClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, rect.center());
        QCOMPARE(rig.opened(), QStringList{QStringLiteral("/music/c.flac")});
        QCOMPARE(view->playlistModel()->playingEntryId(), std::optional<int>(p->at(2).entryId));
        QVERIFY(rig.window->transport.next->isEnabled());
        QVERIFY(rig.window->transport.previous->isEnabled());
    }

    void spacePlaysSelectedEvenWithViewFocused() {
        Rig rig;
        const PlaylistPtr p = rig.fill();
        PlaylistView* view = rig.window->view();
        view->selectEntries({p->at(3).entryId});
        view->setFocus();
        QTest::keyClick(view, Qt::Key_Space);
        QCOMPARE(rig.opened(), QStringList{QStringLiteral("/music/d.flac")});
    }

    void nextPreviousActions() {
        Rig rig;
        const PlaylistPtr p = rig.fill();
        rig.player->playEntry(p, p->at(0).entryId);
        rig.window->transport.next->trigger();
        rig.window->transport.next->trigger();
        rig.window->transport.previous->trigger();
        QCOMPARE(rig.opened(), (QStringList{QStringLiteral("/music/a.flac"), QStringLiteral("/music/b.flac"),
                                            QStringLiteral("/music/c.flac"), QStringLiteral("/music/b.flac")}));
    }

    void playerBarShowsTrack() {
        Rig rig;
        const quint64 rid = rig.controller->playUri(QStringLiteral("/music/a.flac"));
        rig.engine.startTrack(rid, QStringLiteral("/music/a.flac"), 65'000, true, QStringLiteral("Song"),
                              QStringLiteral("Band"), QStringLiteral("LP"));
        rig.controller->poll();
        PlayerBar* bar = rig.window->playerBar;
        QCOMPARE(bar->titleLabel->fullText(), QStringLiteral("Song"));
        QCOMPARE(bar->subtitleLabel->fullText(), QStringLiteral("Band — LP"));
        QCOMPARE(bar->timeLabel->text(), QStringLiteral("0:00"));
        QCOMPARE(bar->totalLabel->text(), QStringLiteral("1:05"));
        QCOMPARE(rig.controller->state(), PlaybackState::Playing);
        QVERIFY(bar->stopButton->isEnabled());
        QVERIFY(rig.window->windowTitle().contains(QStringLiteral("Song")));
        QCOMPARE(rig.window->transport.playPause->text(), QStringLiteral("Pause"));
    }

    // ---- čuvanje i otvaranje -------------------------------------------------------------------
    void saveAsWritesFileAndNamesPlaylist() {
        Rig rig;
        const PlaylistPtr p = rig.fill(QStringLiteral("ab"));
        const QString target = rig.tmpPath(QStringLiteral("Road Trip.m3u8"));
        rig.window->dialogs().chooseSavePath = [&](QWidget*, const Playlist&, const QString&) {
            return std::optional(std::make_pair(target, PlaylistFormat::M3U8));
        };
        rig.window->actSave->trigger();   // nema fajla → Save As
        QVERIFY(QFile::exists(target));
        QVERIFY(!p->dirty());
        QCOMPARE(p->name(), QStringLiteral("Road Trip"));
        QCOMPARE(p->filePath(), target);
        p->removeEntries(idsFor(*p, QStringLiteral("a")));
        rig.window->actSave->trigger();
        const PlaylistPtr loaded = loadPlaylist(target);
        QCOMPARE(loaded->size(), 1);
        QCOMPARE(loaded->at(0).track->uri, QStringLiteral("/music/b.flac"));
    }

    void openPlaylistUsesNewTabOrReplacesBlank() {
        Rig rig;
        auto source = Playlist::create(QStringLiteral("Other"));
        source->addTracks({track(rig.tmpPath(QStringLiteral("x.mp3")), QStringLiteral("Track X"))});
        const QString path = savePlaylist(*source, rig.tmpPath(QStringLiteral("other.m3u8")));
        rig.window->dialogs().choosePlaylistFile = [path](QWidget*, const QString&) { return path; };
        rig.window->actOpenPlaylist->trigger();   // prazan, nesačuvan tab se zamenjuje
        QCOMPARE(rig.manager->size(), 1);
        QCOMPARE(rig.window->playlist()->name(), QStringLiteral("Other"));
        QCOMPARE(entryTitles(*rig.window->playlist()), QStringList{QStringLiteral("Track X")});
        rig.window->newPlaylist();
        rig.fill(QStringLiteral("ab"));
        rig.window->actOpenPlaylist->trigger();   // već otvorena → samo se aktivira
        QCOMPARE(rig.manager->size(), 2);
        QCOMPARE(rig.window->playlist()->name(), QStringLiteral("Other"));
        QCOMPARE(rig.window->view()->model()->rowCount(), 1);
    }

    void openBrokenPlaylistWarns() {
        Rig rig;
        const QString path = touch(rig.tmpPath(QStringLiteral("broken.awpl")), "{nope");
        QStringList warnings;
        rig.window->dialogs().warning = [&](QWidget*, const QString&, const QString& text) { warnings.append(text); };
        QVERIFY(!rig.window->openPlaylist(path));
        QCOMPARE(warnings.size(), 1);
        QVERIFY(warnings.first().startsWith(QStringLiteral("Cannot open broken.awpl")));
    }

    void playbackContinuesAfterOpeningOtherPlaylist() {
        Rig rig;
        const PlaylistPtr p = rig.fill(QStringLiteral("abc"));
        rig.player->playEntry(p, p->at(0).entryId);
        rig.manager->add(Playlist::create(QStringLiteral("Other")));
        QCOMPARE(rig.player->current()->first, p);
        rig.window->transport.next->trigger();
        QCOMPARE(rig.opened().last(), QStringLiteral("/music/b.flac"));
    }

    void closeSavesSessionAndConfig() {
        Rig rig;
        const PlaylistPtr p = rig.fill(QStringLiteral("ab"));
        rig.player->playEntry(p, p->at(1).entryId);
        rig.controller->setVolume(0.3);
        QSignalSpy closed(rig.window.get(), &MainWindow::closed);
        rig.window->close();
        QCOMPARE(closed.count(), 1);
        QCOMPARE(rig.config.playback.volume, 0.3);
        QVERIFY(!rig.config.window.geometry.isEmpty());
        QCOMPARE(rig.config.playlist.columns,
                 (QStringList{QStringLiteral("artist"), QStringLiteral("title"), QStringLiteral("duration")}));
        const auto state = SessionStore(rig.session->directory()).load();
        QVERIFY(state);
        QCOMPARE(titles(*state->playlists.at(0)), QStringLiteral("ab"));
        QCOMPARE(state->current, std::optional(std::make_pair(0, 1)));
    }

    void columnSettingsComeFromConfig() {
        Rig rig;
        rig.config.playlist.layout = QStringLiteral("columns");
        rig.window->applyColumnSettings();
        rig.window->view()->setColumnVisible(Column::Album, true);
        rig.window->storeColumnSettings();
        QCOMPARE(rig.config.playlist.columns.last(), QStringLiteral("album"));
        rig.config.playlist.columns = {QStringLiteral("number"), QStringLiteral("title"), QStringLiteral("nope")};
        rig.config.playlist.columnWidths = {{QStringLiteral("number"), 77}};
        rig.window->applyColumnSettings();
        QCOMPARE(rig.window->view()->columnLayout().first, (QList<Column>{Column::Number, Column::Title}));
        QCOMPARE(rig.window->view()->horizontalHeader()->sectionSize(static_cast<int>(Column::Number)), 77);
    }

    // ---- tabovi -----------------------------------------------------------------------------
    void newPlaylistAndTabNames() {
        Rig rig;
        rig.window->actNew->trigger();
        rig.window->actNew->trigger();
        QCOMPARE(managerNames(*rig.manager),
                 (QStringList{QStringLiteral("Playlist"), QStringLiteral("Playlist 2"), QStringLiteral("Playlist 3")}));
        PlaylistTabBar* bar = rig.window->area->tabBar;
        QCOMPARE(bar->count(), 3);
        QCOMPARE(bar->currentIndex(), 2);
        rig.window->playlist()->addTracks({track(QStringLiteral("/x"))});
        QCOMPARE(bar->tabText(2), QStringLiteral("Playlist 3 •"));
    }

    void switchingTabsKeepsPlaybackAndViewState() {
        Rig rig;
        const PlaylistPtr rock = rig.fill(QStringLiteral("abcd"));
        rock->rename(QStringLiteral("Rock"));
        rig.player->playEntry(rock, rock->at(1).entryId);
        rig.window->view()->selectEntries(setOf(idsFor(*rock, QStringLiteral("cd"))));
        const PlaylistPtr ambient = rig.window->newPlaylist(QStringLiteral("Ambient"));
        ambient->addTracks({track(QStringLiteral("/music/x.flac"), QStringLiteral("x"))});
        QCOMPARE(rig.window->view()->playlistModel()->playlist(), ambient);
        QCOMPARE(rig.opened(), QStringList{QStringLiteral("/music/b.flac")});   // promena taba ne menja muziku
        rig.manager->setActive(rock);
        QCOMPARE(rig.window->view()->selectedEntryIds(), idsFor(*rock, QStringLiteral("cd")));
        rig.window->transport.next->trigger();
        QCOMPARE(rig.opened().last(), QStringLiteral("/music/c.flac"));   // sledeća iz plejliste koja svira
    }

    void renameTabInline() {
        Rig rig;
        PlaylistTabBar* bar = rig.window->area->tabBar;
        QLineEdit* editor = bar->startRename(0, QStringLiteral("Playlist"));
        editor->setText(QStringLiteral("Road Trip"));
        emit editor->editingFinished();
        QCOMPARE(rig.window->playlist()->name(), QStringLiteral("Road Trip"));
        QVERIFY(bar->tabText(0).startsWith(QStringLiteral("Road Trip")));
    }

    void tabMoveUpdatesManager() {
        Rig rig;
        const PlaylistPtr first = rig.window->playlist();
        const PlaylistPtr second = rig.window->newPlaylist(QStringLiteral("Second"));
        rig.window->area->tabBar->moveTab(1, 0);
        QCOMPARE(rig.manager->playlists(), (QList<PlaylistPtr>{second, first}));
    }

    void closeDirtyPlaylistAsks() {
        Rig rig;
        rig.window->newPlaylist(QStringLiteral("Work"));
        rig.fill(QStringLiteral("ab"));
        rig.window->dialogs().askSaveChanges = [](QWidget*, const Playlist&) { return SaveChoice::Cancel; };
        rig.window->actClose->trigger();
        QCOMPARE(rig.manager->size(), 2);
        rig.window->dialogs().askSaveChanges = [](QWidget*, const Playlist&) { return SaveChoice::Discard; };
        rig.window->actClose->trigger();
        QCOMPARE(managerNames(*rig.manager), QStringList{QStringLiteral("Playlist")});
    }

    void closingLastTabLeavesAnEmptyOne() {
        Rig rig;
        rig.window->actClose->trigger();
        QCOMPARE(rig.manager->size(), 1);
        QCOMPARE(rig.window->playlist()->size(), 0);
    }

    void closeOthersAndCloseAll() {
        Rig rig;
        const PlaylistPtr keep = rig.window->playlist();
        rig.window->newPlaylist(QStringLiteral("B"));
        rig.window->newPlaylist(QStringLiteral("C"));
        rig.window->closeOtherPlaylists(keep);
        QCOMPARE(rig.manager->playlists(), QList<PlaylistPtr>{keep});
        rig.window->newPlaylist(QStringLiteral("D"));
        rig.window->closeAllPlaylists();
        QCOMPARE(rig.manager->size(), 1);
        QVERIFY(rig.window->playlist() != keep);
    }

    void closingPlayingPlaylistKeepsMusic() {
        Rig rig;
        const PlaylistPtr p = rig.fill(QStringLiteral("abc"));
        rig.window->newPlaylist(QStringLiteral("Other"));
        rig.player->playEntry(p, p->at(0).entryId);
        rig.window->closePlaylist(p, false);
        QVERIFY(!rig.manager->contains(p));
        rig.window->transport.next->trigger();
        QCOMPARE(rig.opened().last(), QStringLiteral("/music/b.flac"));
    }

    void dropBetweenPlaylistsCopiesOrMoves() {
        Rig rig;
        const PlaylistPtr rock = rig.fill(QStringLiteral("abc"));
        const PlaylistPtr jazz = rig.window->newPlaylist(QStringLiteral("Jazz"));
        jazz->addTracks({track(QStringLiteral("/music/x.flac"), QStringLiteral("x"))});
        PlaylistArea* area = rig.window->area;
        emit area->entriesDropped(jazz, rock->id(), idsFor(*rock, QStringLiteral("ab")), jazz->at(0).entryId, true);
        QCOMPARE(titles(*jazz), QStringLiteral("abx"));
        QCOMPARE(titles(*rock), QStringLiteral("abc"));
        emit area->entriesDropped(jazz, rock->id(), idsFor(*rock, QStringLiteral("c")), std::nullopt, false);
        QCOMPARE(titles(*jazz), QStringLiteral("abxc"));
        QCOMPARE(titles(*rock), QStringLiteral("ab"));
        rock->undo();
        QCOMPARE(titles(*rock), QStringLiteral("abc"));   // svaka plejlista ima svoju istoriju
    }

    void dropOnTabAddsToThatPlaylist() {
        Rig rig;
        const PlaylistPtr rock = rig.fill(QStringLiteral("ab"));
        const PlaylistPtr jazz = rig.window->newPlaylist(QStringLiteral("Jazz"));
        PlaylistTabBar* bar = rig.window->area->tabBar;
        emit bar->entriesDroppedOnTab(1, rock->id(), idsFor(*rock, QStringLiteral("b")), false);
        QCOMPARE(titles(*jazz), QStringLiteral("b"));
        const QStringList files = makeFiles(rig.tmpPath(QStringLiteral("T")), 2);
        emit bar->sourcesDroppedOnTab(0, files);
        QVERIFY(waitUntil([&] { return rock->size() == 4; }));
    }

    void tracksDroppedKeepTitles() {
        Rig rig;
        const PlaylistPtr p = rig.window->playlist();
        emit rig.window->area->tracksDropped(p, {{QStringLiteral("http://radio/x"), QStringLiteral("Radio X"), {}}},
                                             std::nullopt);
        QCOMPARE(p->size(), 1);
        QCOMPARE(p->at(0).track->title, QStringLiteral("Radio X"));
        QVERIFY(p->at(0).track->isStream());
        QCOMPARE(rig.window->view()->selectedEntryIds(), QList<int>{p->at(0).entryId});
    }

    void addFolderToNewPlaylist() {
        Rig rig;
        rig.fill(QStringLiteral("a"));
        makeFiles(rig.tmpPath(QStringLiteral("Chill Mix")), 3);
        const QString folder = rig.tmpPath(QStringLiteral("Chill Mix"));
        rig.window->dialogs().chooseFolder = [folder](QWidget*, const QString&, bool) { return folder; };
        rig.window->actAddFolderNew->trigger();
        QCOMPARE(rig.window->playlist()->name(), QStringLiteral("Chill Mix"));
        QCOMPARE(rig.manager->size(), 2);
        QVERIFY(waitUntil([&] { return rig.window->playlist()->size() == 3; }));
    }

    void addUrlDialog() {
        Rig rig;
        rig.window->dialogs().askUrl = [](QWidget*) { return std::optional<QString>(QStringLiteral(" https://radio.example/live ")); };
        rig.window->actAddUrl->trigger();
        QVERIFY(waitUntil([&] { return rig.window->playlist()->size() == 1; }));
        QCOMPARE(rig.window->playlist()->at(0).track->uri, QStringLiteral("https://radio.example/live"));
        QStringList warnings;
        rig.window->dialogs().warning = [&](QWidget*, const QString&, const QString& text) { warnings.append(text); };
        rig.window->dialogs().askUrl = [](QWidget*) { return std::optional<QString>(QStringLiteral("ftp://nope/x.mp3")); };
        rig.window->actAddUrl->trigger();
        QCOMPARE(warnings.size(), 1);
    }

    void sessionKeepsAllTabs() {
        Rig rig;
        rig.fill(QStringLiteral("ab"));
        const PlaylistPtr second = rig.window->newPlaylist(QStringLiteral("Second"));
        second->addTracks({track(QStringLiteral("/music/z.flac"), QStringLiteral("z"))});
        rig.window->close();
        const auto state = SessionStore(rig.session->directory()).load();
        QVERIFY(state);
        QStringList names;
        for (const PlaylistPtr& p : state->playlists) names.append(p->name());
        QCOMPARE(names, (QStringList{QStringLiteral("Playlist"), QStringLiteral("Second")}));
        QCOMPARE(state->activeIndex, 1);
    }

    // ---- red reprodukcije, shuffle, repeat ---------------------------------------------------
    void playNextAndQueueActions() {
        Rig rig;
        const PlaylistPtr p = rig.fill(QStringLiteral("abcde"));
        rig.player->playEntry(p, p->at(0).entryId);
        rig.window->view()->selectEntries(setOf(idsFor(*p, QStringLiteral("d"))));
        rig.window->actAddToQueue->trigger();
        rig.window->view()->selectEntries(setOf(idsFor(*p, QStringLiteral("e"))));
        rig.window->actPlayNext->trigger();
        QStringList queued;
        for (const Target& t : rig.player->queue().upNext()) queued.append(t.entry().track->title);
        QCOMPARE(queued, (QStringList{QStringLiteral("e"), QStringLiteral("d")}));
        PlaylistModel* model = rig.window->view()->playlistModel();
        QCOMPARE(model->data(model->index(4, static_cast<int>(Column::Number))).toString(), QStringLiteral("5 [1]"));
        for (int i = 0; i < 3; ++i) rig.window->transport.next->trigger();
        QCOMPARE(rig.opened(), (QStringList{QStringLiteral("/music/a.flac"), QStringLiteral("/music/e.flac"),
                                            QStringLiteral("/music/d.flac"), QStringLiteral("/music/e.flac")}));
    }

    void shuffleAndRepeatButtonsPersist() {
        Rig rig;
        rig.window->transport.shuffle->trigger();
        rig.window->transport.repeat->trigger();
        QVERIFY(rig.player->queue().shuffle());
        QCOMPARE(rig.player->queue().repeat(), RepeatMode::Playlist);
        QVERIFY(rig.config.playback.shuffle);
        QCOMPARE(rig.config.playback.repeat, QStringLiteral("playlist"));
        QVERIFY(rig.window->playerBar->shuffleButton->isChecked());
        rig.window->transport.repeat->trigger();
        QCOMPARE(rig.player->queue().repeat(), RepeatMode::Track);
        QVERIFY(rig.window->repeatActions.value(RepeatMode::Track)->isChecked());
        rig.window->transport.repeat->trigger();
        QCOMPARE(rig.player->queue().repeat(), RepeatMode::Off);
        QVERIFY(!rig.window->playerBar->repeatButton->isChecked());
    }

    void upNextPanelListsQueue() {
        Rig rig;
        const PlaylistPtr p = rig.fill(QStringLiteral("abcd"));
        rig.player->playEntry(p, p->at(0).entryId);
        rig.window->actUpNext->trigger();
        UpNextPanel* panel = rig.window->upNext;
        QVERIFY(panel->isVisible());
        rig.player->addToQueue(p, idsFor(*p, QStringLiteral("d")));
        QStringList texts;
        for (int i = 0; i < panel->list->count(); ++i) texts.append(panel->list->item(i)->text());
        QCOMPARE(texts.at(0), QStringLiteral("Queue"));
        QCOMPARE(texts.at(1), QStringLiteral("1. d"));
        QVERIFY(texts.at(2).startsWith(QStringLiteral("Then from")));
        QCOMPARE(texts.mid(3), (QStringList{QStringLiteral("b"), QStringLiteral("c"), QStringLiteral("d")}));
        panel->list->setCurrentRow(1);
        QVERIFY(panel->removeButton->isEnabled());
        panel->removeSelected();
        QVERIFY(rig.player->queue().upNext().isEmpty());
        panel->playItem(panel->list->item(2));   // „c“ iz nastavka plejliste
        QCOMPARE(rig.opened().last(), QStringLiteral("/music/c.flac"));
    }

    void showPlayingActivatesTab() {
        Rig rig;
        const PlaylistPtr p = rig.fill(QStringLiteral("abc"));
        rig.player->playEntry(p, p->at(2).entryId);
        rig.window->newPlaylist(QStringLiteral("Other"));
        rig.window->actShowPlaying->trigger();
        QCOMPARE(rig.window->playlist(), p);
        QCOMPARE(rig.window->view()->selectedEntryIds(), QList<int>{p->at(2).entryId});
    }

    void remoteCommands() {
        Rig rig;
        const PlaylistPtr p = rig.fill(QStringLiteral("abc"));
        rig.window->runRemoteCommand(QStringLiteral("play"));
        QCOMPARE(rig.opened(), QStringList{QStringLiteral("/music/a.flac")});
        rig.window->runRemoteCommand(QStringLiteral("next"));
        QCOMPARE(rig.opened().last(), QStringLiteral("/music/b.flac"));
        rig.window->openFromOtherInstance({touch(rig.tmpPath(QStringLiteral("z.mp3")))});
        QVERIFY(waitUntil([&] { return p->size() == 4; }));
    }

    // ---- metapodaci i omot ------------------------------------------------------------------
    void metadataFillsColumnsAndCoverShows() {
        QTemporaryDir tmp;
        FakeAudioEngine engine;
        PlaybackController controller(&engine, nullptr, 10'000);
        PlaylistPlayer player(&controller);
        FakeReader reader;
        MetadataService service(&reader, tmp.filePath(QStringLiteral("lib.db")), 2);
        CoverLoader covers([](const QString&) { return pngBytes(QColor(QStringLiteral("#884422"))); }, 128);
        PlaylistManager manager({Playlist::create(QStringLiteral("Playlist"))});
        AppConfig config;
        SessionStore session(tmp.filePath(QStringLiteral("s")));
        IconProvider icons;
        MainWindowServices services;
        services.player = &player;
        services.icons = &icons;
        services.config = &config;
        services.session = &session;
        services.manager = &manager;
        services.metadata = &service;
        services.covers = &covers;
        {
            MainWindow window(services);
            window.show();
            const QStringList files = makeFiles(tmp.filePath(QStringLiteral("Album")), 12);
            window.addSources({tmp.filePath(QStringLiteral("Album"))}, std::nullopt, false);
            QVERIFY(waitUntil([&] { return window.playlist()->size() == 12 && !service.busy(); }, 10'000));
            QTest::qWait(250);   // osvežavanje prikaza je grupisano (150 ms)
            PlaylistModel* model = window.view()->playlistModel();
            auto cell = [model](int row, Column c) { return model->data(model->index(row, static_cast<int>(c))).toString(); };
            QCOMPARE(cell(0, Column::Title), QStringLiteral("T:") + QFileInfo(files.first()).completeBaseName());
            QCOMPARE(cell(0, Column::Artist), QStringLiteral("Band"));
            QCOMPARE(cell(0, Column::Duration), QStringLiteral("1:01"));
            QVERIFY2(window.summaryText().contains(QStringLiteral("12:12")), qUtf8Printable(window.summaryText()));

            emit window.view()->entryActivated(window.playlist()->at(0).entryId);
            const auto call = engine.lastCall(QStringLiteral("open"));
            QVERIFY(call);
            engine.startTrack(call->args.at(1).toULongLong(), call->args.at(0).toString());
            controller.poll();
            QVERIFY(waitUntil([&] { return window.playerBar->coverLabel->isVisible(); }));
            QVERIFY(!window.playerBar->coverLabel->pixmap().isNull());
            window.cancelScans();
        }
        service.shutdown();
        covers.wait();
        controller.shutdown();
    }

    // ---- pretraga (iz tests/test_search.py) -------------------------------------------------
    void typingInSearchFiltersAndDoesNotTriggerShortcuts() {
        Rig rig(libraryPlaylist(), false, true);
        typeSearch(*rig.window, QStringLiteral("queen b"));   // „b“ je i prečica za Next, a razmak za Play
        QCOMPARE(rig.window->view()->rowsModel()->rowCount(), 1);
        QVERIFY(!rig.engine.lastCall(QStringLiteral("open")));
        QCOMPARE(rig.window->area->searchBar->countLabel->text(), QStringLiteral("1 of 5"));
    }

    void filterIsRememberedPerTab() {
        Rig rig(libraryPlaylist(), false, true);
        const PlaylistPtr first = rig.window->playlist();
        typeSearch(*rig.window, QStringLiteral("queen"));
        const PlaylistPtr second = rig.window->newPlaylist(QStringLiteral("Other"));
        second->addTracks({track(QStringLiteral("/x/1.flac"), QStringLiteral("One"))});
        QCOMPARE(rig.window->area->searchBar->text(), QString());
        QCOMPARE(rig.window->view()->rowsModel()->rowCount(), 1);
        rig.manager->setActive(first);
        QCOMPARE(rig.window->area->searchBar->text(), QStringLiteral("queen"));
        QCOMPARE(rig.window->view()->rowsModel()->rowCount(), 2);
    }

    void escapeClearsSearchAndEnterSelectsFirst() {
        Rig rig(libraryPlaylist(), false, true);
        typeSearch(*rig.window, QStringLiteral("massive"));
        QTest::keyClick(rig.window->area->searchBar->edit, Qt::Key_Return);
        QCOMPARE(rig.window->view()->selectedEntryIds(), QList<int>{rig.window->playlist()->at(4).entryId});
        rig.window->actSearch->trigger();
        QTest::keyClick(rig.window->area->searchBar->edit, Qt::Key_Escape);
        rig.window->area->searchBar->flush();
        QCOMPARE(rig.window->area->searchBar->text(), QString());
        QCOMPARE(rig.window->view()->rowsModel()->rowCount(), 5);
    }

    void altDownInFilteredView() {
        Rig rig(libraryPlaylist(), false, true);
        const PlaylistPtr p = rig.window->playlist();
        typeSearch(*rig.window, QStringLiteral("rock"));
        rig.window->view()->selectEntries({p->at(0).entryId});
        rig.window->actMoveDown->trigger();   // Bohemian ide ispod sledeće vidljive (Ćevapi), ne ispod skrivene
        QCOMPARE(entryTitles(*p).mid(0, 3), (QStringList{QStringLiteral("Računajte na nas"), QStringLiteral("Ćevapi blues"),
                                                         QStringLiteral("Bohemian Rhapsody")}));
    }

    void showPlayingClearsFilterThatHidesIt() {
        Rig rig(libraryPlaylist(), false, true);
        const PlaylistPtr p = rig.window->playlist();
        rig.player->playEntry(p, p->at(4).entryId);
        typeSearch(*rig.window, QStringLiteral("queen"));
        rig.window->actShowPlaying->trigger();
        QCOMPARE(rig.window->area->searchBar->text(), QString());
        QCOMPARE(rig.window->view()->selectedEntryIds(), QList<int>{p->at(4).entryId});
    }

    void libraryScopeFillsTransientTab() {
        Rig rig(libraryPlaylist(), false, true);
        PlaylistSearchBar* bar = rig.window->area->searchBar;
        bar->scope->setCurrentIndex(bar->scope->findData(kScopeLibrary));
        typeSearch(*rig.window, QStringLiteral("queen"));
        QVERIFY(waitUntil([&] {
            return rig.window->playlist()->name() == u"Library Search" && rig.window->playlist()->size() == 2;
        }));
        const PlaylistPtr results = rig.window->playlist();
        QVERIFY(results->transient());
        QVERIFY(!results->dirty());
        QCOMPARE(entryTitles(*results), (QStringList{QStringLiteral("Bohemian Rhapsody"), QStringLiteral("Love of My Life")}));
        typeSearch(*rig.window, QStringLiteral("teardrop"));
        QVERIFY(waitUntil([&] { return results->size() == 1; }));
        QCOMPARE(rig.manager->size(), 2);   // isti tab se ponovo koristi
        QVERIFY(rig.window->closePlaylist(results));   // zatvara se bez pitanja
        rig.window->saveSession();
        const auto state = SessionStore(rig.session->directory()).load();
        QCOMPARE(state->playlists.size(), 1);
        QCOMPARE(state->playlists.at(0)->name(), QStringLiteral("Lib"));
    }

    // ---- plejlista u jednom redu (kao u PyQt6 verziji) ----------------------------------------
    void playlistInOneLine() {
        Rig rig;
        PlaylistView* view = rig.window->view();
        QVERIFY(view->compact());   // podrazumevano
        QVERIFY(view->horizontalHeader()->isHidden());
        for (Column c : allColumns()) {
            QCOMPARE(view->isColumnHidden(static_cast<int>(c)), c != Column::Title);
        }
        const PlaylistPtr p = rig.window->playlist();
        TrackPtr song = track(QStringLiteral("/music/who.flac"), QStringLiteral("Who I Am"));
        song->artist = QStringLiteral("Alan Walker");
        song->durationMs = 211'000;
        TrackPtr bare = track(QStringLiteral("/music/x.flac"), QStringLiteral("Untitled"));
        p->addTracks({song, bare});
        const QModelIndex first = view->model()->index(0, static_cast<int>(Column::Title));
        QCOMPARE(CompactRowDelegate::rowText(first), QStringLiteral("Alan Walker - Who I Am"));
        QCOMPARE(CompactRowDelegate::rowText(view->model()->index(1, static_cast<int>(Column::Title))), QStringLiteral("Untitled"));
        // Red je preko cele širine; vreme se crta uz desnu ivicu (iza naslova).
        QCOMPARE(view->visualRect(first).width(), view->viewport()->width());
        const QImage image = view->viewport()->grab(view->visualRect(first)).toImage();
        int lastInk = 0;
        const QColor background = image.pixelColor(image.width() - 2, 1);
        for (int x = 0; x < image.width(); ++x) {
            for (int y = 0; y < image.height(); ++y) {
                if (image.pixelColor(x, y) != background) lastInk = std::max(lastInk, x);
            }
        }
        QVERIFY2(lastInk > image.width() - 30, qPrintable(QString::number(lastInk)));   // „3:31“ uz desnu ivicu
        // Dvoklik i prevlačenje rade kao i u kolonama.
        QTest::mouseDClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, view->visualRect(first).center());
        QCOMPARE(rig.opened(), QStringList{QStringLiteral("/music/who.flac")});

        // Raspored u kolonama se vraća sa sačuvanim kolonama.
        rig.config.playlist.layout = QStringLiteral("columns");
        rig.window->applyColumnSettings();
        QVERIFY(!view->compact());
        QVERIFY(!view->horizontalHeader()->isHidden());
        QCOMPARE(view->columnLayout().first, (QList<Column>{Column::Artist, Column::Title, Column::Duration}));
        QVERIFY(!view->isColumnHidden(static_cast<int>(Column::Artist)));
        rig.config.playlist.layout = QStringLiteral("compact");
        rig.window->applyColumnSettings();
        QVERIFY(view->isColumnHidden(static_cast<int>(Column::Artist)));
        QCOMPARE(view->columnLayout().first, (QList<Column>{Column::Artist, Column::Title, Column::Duration}));
    }

    // ---- radio tab (faza 5) -------------------------------------------------------------------

    // Plejlista samo sa stanicama ima radio tab; red stanice ima logotip, ime, trenutnu pesmu i LIVE.
    void radioPlaylistTab() {
        Rig rig;
        PlaylistArea* area = rig.window->area;
        const PlaylistPtr p = rig.window->playlist();
        QVERIFY(!area->tabBar->isRadioTab(0));   // prazna plejlista nije radio
        const QString stream = QStringLiteral("http://radio.example/stream.mp3");
        TrackPtr station = Track::fromUri(stream);
        QVERIFY(station->isStream());
        station->title = QStringLiteral("Naxi Radio");
        p->addTracks({station});
        QVERIFY(area->tabBar->isRadioTab(0));
        QVERIFY(!area->tabBar->tabIcon(0).isNull());

        // Logotip stiže kasnije: red se osvežava sam.
        PlaylistModel* model = area->modelFor(p);
        QVERIFY(!model->data(model->index(0, 1), kStationIconRole).isValid());
        QImage logo(64, 32, QImage::Format_ARGB32);
        logo.fill(Qt::red);
        QSignalSpy changed(model, &QAbstractItemModel::dataChanged);
        rig.window->stationIcons()->setImage(stream, logo);
        QVERIFY(!changed.isEmpty());
        const QIcon icon = model->data(model->index(0, 1), kStationIconRole).value<QIcon>();
        QVERIFY(!icon.isNull());
        QCOMPARE(icon.pixmap(StationIcons::kIconPx).toImage().pixelColor(StationIcons::kIconPx / 2, StationIcons::kIconPx / 2),
                 QColor(Qt::red));

        // Trenutna pesma samo u redu koji svira.
        area->setNowPlayingText(QStringLiteral("Artist - Song"));
        QCOMPARE(model->data(model->index(0, 1), kNowPlayingRole).toString(), QString());
        area->setPlaying(p, p->at(0).entryId);
        QCOMPARE(model->data(model->index(0, 1), kNowPlayingRole).toString(), QStringLiteral("Artist - Song"));
        QVERIFY(model->data(model->index(0, 1), kPlayingRole).toBool());

        // Desno u redu je oznaka LIVE u boji radija.
        PlaylistView* view = rig.window->view();
        const QRect row = view->visualRect(view->model()->index(0, static_cast<int>(Column::Title)));
        const QImage image = view->viewport()->grab(row).toImage();
        const QColor radio = view->compactDelegate()->radioColor();
        bool live = false;
        for (int x = image.width() - 60; x < image.width() && !live; ++x) {
            for (int y = 0; y < image.height() && !live; ++y) {
                const QColor c = image.pixelColor(x, y);
                live = std::abs(c.red() - radio.red()) < 24 && std::abs(c.green() - radio.green()) < 24 &&
                       std::abs(c.blue() - radio.blue()) < 24;
            }
        }
        QVERIFY(live);

        // Pesma među stanicama: tab više nije radio.
        p->addTracks({track(QStringLiteral("/music/a.flac"), QStringLiteral("A"))});
        QVERIFY(!area->tabBar->isRadioTab(0));
        QVERIFY(area->tabBar->tabIcon(0).isNull());
    }

    // Logotipi: učitavanje sa adrese, keš na disku i lista stanica posle restarta.
    void stationIconsAreLoadedAndRemembered() {
        QTemporaryDir dir;
        QImage logo(30, 30, QImage::Format_ARGB32);
        logo.fill(Qt::blue);
        const QString png = dir.filePath(QStringLiteral("logo.png"));
        QVERIFY(logo.save(png));
        const QString list = dir.filePath(QStringLiteral("data/station-icons.json"));
        const QString cache = dir.filePath(QStringLiteral("cache"));
        const QString stream = QStringLiteral("https://radio.example/live");
        {
            StationIcons icons(list, cache);
            QSignalSpy ready(&icons, &StationIcons::iconReady);
            icons.setIconUrl(stream, QUrl::fromLocalFile(png).toString());
            QVERIFY(ready.wait(5000));
            QCOMPARE(ready.first().first().toString(), stream);
            QVERIFY(!icons.icon(stream).isNull());
            icons.setIconUrl(QStringLiteral("https://radio.example/bad"), QStringLiteral("not a url"));
            QVERIFY(icons.icon(QStringLiteral("https://radio.example/bad")).isNull());
        }
        QVERIFY(QFile::exists(list));
        QFile::remove(png);   // posle restarta logotip dolazi iz keša, bez mreže
        StationIcons again(list, cache);
        QCOMPARE(again.iconUrl(stream), QUrl::fromLocalFile(png).toString());
        const QIcon icon = again.icon(stream);
        QVERIFY(!icon.isNull());
        QCOMPARE(icon.pixmap(StationIcons::kIconPx).toImage().pixelColor(20, 20), QColor(Qt::blue));
    }

    // ---- About (faza 6) -------------------------------------------------------------------------

    // Help → About: autor, licenca, linkovi i zaglavlje u bojama teme.
    void aboutDialogShowsAuthorAndLinks() {
        Rig rig(nullptr, true);
        QString title;
        QStringList opened;
        QColor from, to;
        rig.window->dialogs().exec = [&](QDialog* dialog) {
            auto* about = qobject_cast<AboutDialog*>(dialog);
            QVERIFY(about != nullptr);
            title = about->windowTitle();
            QCOMPARE(about->authorValue->text(), QStringLiteral("Košava (Alen)"));
            QCOMPARE(about->licenseValue->text(), QStringLiteral("MIT License"));
            QVERIFY(about->copyrightValue->text().contains(QStringLiteral("Košava")));
            QVERIFY(about->techLabel->text().contains(QStringLiteral("Qt")));
            QCOMPARE(about->githubButton->property("url").toString(), QStringLiteral("https://github.com/Kosava"));
            QCOMPARE(about->projectButton->property("url").toString(), QStringLiteral("https://github.com/Kosava/AudioWave"));
            QCOMPARE(about->coffeeButton->property("url").toString(), QStringLiteral("https://buymeacoffee.com/kosava"));
            from = about->header->from();
            to = about->header->to();
        };
        rig.window->actAbout->trigger();
        QCOMPARE(title, QStringLiteral("About AudioWave"));
        QCOMPARE(from, rig.themes->color(QStringLiteral("accent_alt")));
        QCOMPARE(to, rig.themes->color(QStringLiteral("accent")));

        // Dugmad otvaraju linkove (ovde lažni „pregledač“).
        AboutDialog dialog(rig.window->aboutInfo(), rig.window.get(), [&opened](const QUrl& url) { opened.append(url.toString()); });
        dialog.githubButton->click();
        dialog.coffeeButton->click();
        QCOMPARE(opened, (QStringList{QStringLiteral("https://github.com/Kosava"), QStringLiteral("https://buymeacoffee.com/kosava")}));
        QSignalSpy accepted(&dialog, &QDialog::accepted);
        dialog.show();
        dialog.closeButton->click();
        QCOMPARE(accepted.size(), 1);
        // Zaglavlje se crta u boji teme (gornji levi ugao = početak gradijenta).
        const QImage image = dialog.header->grab().toImage();
        const QColor corner = image.pixelColor(1, 1);
        QVERIFY2(std::abs(corner.red() - from.red()) < 8 && std::abs(corner.green() - from.green()) < 8 &&
                     std::abs(corner.blue() - from.blue()) < 8,
                 qPrintable(corner.name() + QStringLiteral(" vs ") + from.name()));
    }

    // ---- teme (iz tests/test_themes.py) --------------------------------------------------------
    void themeMenuSwitchesThemeLive() {
        Rig rig(nullptr, true);
        rig.window->populateThemeMenu();
        QStringList names, checked;
        QList<QAction*> actions;
        for (QAction* a : rig.window->themeMenu->actions()) {
            if (!a->isCheckable()) continue;
            actions.append(a);
            names.append(a->text());
            if (a->isChecked()) checked.append(a->text());
        }
        QCOMPARE(names.size(), builtinThemeIds().size());
        QCOMPARE(names.first(), QStringLiteral("Midnight"));
        QCOMPARE(checked, QStringList{QStringLiteral("Midnight")});
        for (QAction* a : actions) {
            if (a->text() == u"Solarized Light") a->trigger();
        }
        QCOMPARE(rig.themes->current()->id, QStringLiteral("solarized-light"));
        QCOMPARE(rig.config.appearance.theme, QStringLiteral("solarized-light"));
        rig.window->populateThemeMenu();
        checked.clear();
        for (QAction* a : rig.window->themeMenu->actions()) {
            if (a->isCheckable() && a->isChecked()) checked.append(a->text());
        }
        QCOMPARE(checked, QStringList{QStringLiteral("Solarized Light")});
    }

    // Gornji deo u bojama teme: tekst i ikone plejera su player_text, play dugme on_accent.
    void playerUsesThemeColors() {
        Rig rig(nullptr, true);
        rig.themes->apply(QStringLiteral("hot-pink-blast"));
        const ThemePtr theme = rig.themes->current();
        PlayerBar* bar = rig.window->playerBar;
        QCOMPARE(bar->iconColor().name(), theme->hex(QStringLiteral("player_text")));
        // Ista akcija: u meniju Playback u boji teksta, na plejeru u boji plejera.
        QCOMPARE(iconColor(rig.window->transport.stop->icon()).name(), theme->hex(QStringLiteral("text")));
        QCOMPARE(iconColor(bar->stopButton->icon()).name(), theme->hex(QStringLiteral("player_text")));
        QVERIFY(theme->hex(QStringLiteral("text")) != theme->hex(QStringLiteral("player_text")));
        QCOMPARE(iconColor(bar->playButton->icon()).name(), theme->hex(QStringLiteral("on_accent")));
        QCOMPARE(bar->seekSlider->colors().knob.name(), theme->hex(QStringLiteral("player_text")));
        QVERIFY(qApp->styleSheet().contains(theme->hex(QStringLiteral("player_top"))));
        // Play dugme prati akciju (omogućeno, opis), iako nije vezano za nju kao ostala dugmad.
        rig.window->transport.playPause->setEnabled(false);
        QVERIFY(!bar->playButton->isEnabled());
        rig.window->transport.playPause->setEnabled(true);
        QVERIFY(bar->playButton->isEnabled());
        QCOMPARE(bar->playButton->toolTip(), rig.window->transport.playPause->toolTip());
    }

    // Sopstvena naslovna traka (podrazumevano) ili okvir radne površine sa trakom menija.
    void titleBarCanBeTurnedOff() {
        Rig rig(nullptr, true);
        MainWindow* w = rig.window.get();
        QVERIFY(w->customTitleBar());
        QVERIFY(w->windowFlags().testFlag(Qt::FramelessWindowHint));
        QVERIFY(w->titleBar->isVisible());
        QVERIFY(!w->menuBar()->isVisible());
        QCOMPARE(w->titleBar->menuBar->actions(), w->menuBar()->actions());   // isti meniji
        QCOMPARE(w->titleBar->title->fullText(), w->windowTitle());
        w->setWindowTitle(QStringLiteral("Song — AudioWave"));
        QCOMPARE(w->titleBar->title->fullText(), QStringLiteral("Song — AudioWave"));
        QVERIFY(!w->titleBar->logo->pixmap().isNull());
        // Meni koji se kasnije doda u traku menija (npr. iz plugina) pojavi se i u naslovnoj traci.
        QMenu* extra = w->menuBar()->addMenu(QStringLiteral("&Extra"));
        QVERIFY(w->titleBar->menuBar->actions().contains(extra->menuAction()));

        rig.config.window.customTitleBar = false;
        w->applyTitleBar();
        QVERIFY(!w->customTitleBar());
        QVERIFY(!w->windowFlags().testFlag(Qt::FramelessWindowHint));
        QVERIFY(w->menuBar()->isVisible());
        QVERIFY(!w->titleBar->isVisible());
        rig.config.window.customTitleBar = true;
        w->applyTitleBar();
        QVERIFY(w->customTitleBar());
        QVERIFY(w->isVisible());
    }

    // Naslovna traka: classic („kao Linux WM“, podrazumevano) ili modern (meniji pored naslova).
    void titleBarStyles() {
        Rig rig(nullptr, true);
        MainWindow* w = rig.window.get();
        rig.themes->apply(QStringLiteral("blood-moon"));
        TitleBar* bar = w->titleBar;
        QCOMPARE(bar->style(), TitleBar::Style::Classic);
        // Classic: meniji u svom redu ispod naslova, naslov u sredini, tekst u boji plejera.
        QVERIFY(bar->menuBar->parentWidget() != bar->caption);
        QVERIFY(bar->menuBar->isVisible());
        QCOMPARE(bar->caption->height(), TitleBar::kCaptionHeight);
        QVERIFY(bar->menuBar->mapTo(bar, QPoint(0, 0)).y() >= TitleBar::kCaptionHeight);
        const int middle = bar->title->mapTo(bar, bar->title->rect().center()).x();
        QVERIFY2(std::abs(middle - bar->width() / 2) <= 2, qPrintable(QStringLiteral("%1 vs %2").arg(middle).arg(bar->width() / 2)));
        QVERIFY(bar->caption->property("classic").toBool());
        if (bar->active()) QCOMPARE(bar->captionColor(), rig.themes->color(QStringLiteral("player_text")));
        // Aktivan prozor: traka u gradijentu teme (levo = player_top).
        QApplication::setActiveWindow(w);
        QTest::qWait(50);
        if (bar->active()) {
            const QColor left = bar->caption->grab().toImage().pixelColor(2, 2);
            const QColor top = rig.themes->color(QStringLiteral("player_top"));
            QVERIFY2(std::abs(left.red() - top.red()) < 12 && std::abs(left.green() - top.green()) < 12 &&
                         std::abs(left.blue() - top.blue()) < 12,
                     qPrintable(left.name() + QStringLiteral(" vs ") + top.name()));
        }

        // Modern: sve u jednom redu, meniji pored logotipa.
        rig.config.window.titleBarStyle = QStringLiteral("modern");
        w->applyTitleBar();
        QCOMPARE(bar->style(), TitleBar::Style::Modern);
        QCOMPARE(bar->menuBar->parentWidget(), bar->caption);
        QVERIFY(bar->menuBar->isVisible());
        QCOMPARE(bar->captionColor(), w->palette().color(QPalette::WindowText));
        QCOMPARE(bar->menuBar->actions(), w->menuBar()->actions());
        rig.config.window.titleBarStyle = QStringLiteral("classic");
        w->applyTitleBar();
        QVERIFY(bar->menuBar->parentWidget() != bar->caption);
        QCOMPARE(bar->menuBar->actions(), w->menuBar()->actions());

        // Preferences → Appearance → Window: izbor stila (samo uz AudioWave naslovnu traku).
        PreferencesDialog* prefs = w->showPreferences(QStringLiteral("appearance"));
        QVERIFY(prefs->titleBarStyle->isEnabled());
        prefs->titleBarStyle->setCurrentIndex(prefs->titleBarStyle->findData(QStringLiteral("modern")));
        emit prefs->titleBarStyle->activated(prefs->titleBarStyle->currentIndex());
        QCOMPARE(rig.config.window.titleBarStyle, QStringLiteral("modern"));
        QCOMPARE(bar->style(), TitleBar::Style::Modern);
        QVERIFY(!prefs->showMenuBar->isEnabled());   // modern: meniji su već u traci
        QVERIFY(!prefs->menuButton->isEnabled());
        prefs->titleBarStyle->setCurrentIndex(prefs->titleBarStyle->findData(QStringLiteral("classic")));
        emit prefs->titleBarStyle->activated(prefs->titleBarStyle->currentIndex());
        QVERIFY(prefs->showMenuBar->isEnabled());
        QVERIFY(prefs->menuButton->isEnabled());
        QVERIFY(prefs->menuButton->isChecked());   // podrazumevano: ☰ postoji
        prefs->menuButton->setChecked(false);
        QVERIFY(!rig.config.window.menuButton);
        QVERIFY(!bar->menuButton->isVisible());
        prefs->menuButton->setChecked(true);
        QVERIFY(bar->menuButton->isVisible());
        prefs->showMenuBar->setChecked(true);
        QVERIFY(w->actMenuBar->isChecked());
        QVERIFY(bar->menuRowShown());
        w->actMenuBar->setChecked(false);
        QVERIFY(!prefs->showMenuBar->isChecked());
        prefs->titleBarStyle->setCurrentIndex(prefs->titleBarStyle->findData(QStringLiteral("modern")));
        emit prefs->titleBarStyle->activated(prefs->titleBarStyle->currentIndex());
        prefs->customTitleBar->setChecked(false);
        QVERIFY(!prefs->titleBarStyle->isEnabled());
        prefs->customTitleBar->setChecked(true);
        QVERIFY(prefs->titleBarStyle->isEnabled());
        prefs->close();
    }

    // Classic traka: meniji u ☰, na ikonici i desnom kliku; Alt privremeno pokazuje red sa menijima.
    void titleBarMenusAreHiddenButReachable() {
        Rig rig(nullptr, true);
        MainWindow* w = rig.window.get();
        TitleBar* bar = w->titleBar;
        QApplication::setActiveWindow(w);
        QVERIFY(QTest::qWaitForWindowActive(w));
        QCOMPARE(bar->style(), TitleBar::Style::Classic);
        QVERIFY(!bar->menuRowShown());
        QCOMPARE(bar->menuRow->height(), 0);
        QVERIFY(bar->menuBar->isVisible());   // visina 0, ali „vidljiva“: prečice iz menija rade
        QVERIFY(bar->menuButton->isVisible());
        QVERIFY(w->actMenuBar->isVisible());

        // Prečica iz menija koji nije u prozoru (kao kod plugina) radi i dok se red ne vidi.
        QMenu* extra = w->menuBar()->addMenu(QStringLiteral("E&xtra"));
        QAction* hello = extra->addAction(QStringLiteral("Hello"));
        hello->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+J")));
        QSignalSpy triggered(hello, &QAction::triggered);
        QTest::keyClick(w, Qt::Key_J, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(triggered.size(), 1);

        // ☰: glavni meni sa svim menijima programa.
        bar->menuButton->click();
        QVERIFY(waitUntil([&] { return bar->mainMenu()->isVisible(); }, 2000));
        QVERIFY(bar->mainMenu()->actions().contains(extra->menuAction()));
        QCOMPARE(bar->mainMenu()->actions().size(), w->menuBar()->actions().size());
        bar->mainMenu()->close();
        QVERIFY(!bar->menuRowShown());   // ☰ ne pokazuje red
        // Klik na ikonicu programa: isti meni.
        QTest::mouseClick(bar->logo, Qt::LeftButton);
        QVERIFY(waitUntil([&] { return bar->mainMenu()->isVisible(); }, 2000));
        bar->mainMenu()->close();
        // Desni klik na traku: isti meni.
        const QPoint inside(bar->caption->width() / 3, bar->caption->height() / 2);
        QContextMenuEvent context(QContextMenuEvent::Mouse, inside, bar->caption->mapToGlobal(inside));
        QApplication::sendEvent(bar->caption, &context);
        QVERIFY(waitUntil([&] { return bar->mainMenu()->isVisible(); }, 2000));
        bar->mainMenu()->close();

        // Kratak Alt: red se pokaže; još jedan Alt (ili Esc, ili klik negde drugde) ga sakrije.
        const auto tapAlt = [w] {
            QTest::keyPress(w, Qt::Key_Alt);
            QTest::keyRelease(w, Qt::Key_Alt, Qt::AltModifier);
        };
        tapAlt();
        QVERIFY(bar->menuRowShown());
        QVERIFY(waitUntil([&] { return bar->menuRow->height() > 10; }, 2000));
        tapAlt();
        QVERIFY(!bar->menuRowShown());
        tapAlt();
        QVERIFY(bar->menuRowShown());
        QTest::keyClick(w, Qt::Key_Escape);
        QVERIFY(!bar->menuRowShown());
        tapAlt();
        QVERIFY(bar->menuRowShown());
        QTest::mouseClick(w->view()->viewport(), Qt::LeftButton, {}, QPoint(20, 20));
        QVERIFY(!bar->menuRowShown());

        // Alt + slovo menija: red se pokaže i meni se otvori; kad se meni zatvori, red se sakrije.
        QTest::keyClick(w, Qt::Key_F, Qt::AltModifier);
        QVERIFY(bar->menuRowShown());
        QVERIFY(waitUntil([] { return QApplication::activePopupWidget() != nullptr; }, 2000));
        auto* popup = qobject_cast<QMenu*>(QApplication::activePopupWidget());
        QVERIFY(popup != nullptr);
        QCOMPARE(popup->title(), QStringLiteral("&File"));
        // Meni iskače ispod svog naslova u redu, ne ispod trake.
        const int below = bar->menuBar->mapToGlobal(QPoint(0, bar->menuBar->height())).y();
        QVERIFY2(std::abs(popup->geometry().top() - below) <= 4,
                 qPrintable(QStringLiteral("%1 vs %2").arg(popup->geometry().top()).arg(below)));
        popup->close();
        QVERIFY(waitUntil([&] { return !bar->menuRowShown(); }, 2000));
        QCOMPARE(bar->menuRow->maximumHeight(), 0);

        // View → Always Show Menu Bar: red stalno, Alt ga ne sakriva.
        w->actMenuBar->setChecked(true);
        QVERIFY(rig.config.window.showMenuBar);
        QVERIFY(bar->menuRowShown());
        QVERIFY(waitUntil([&] { return bar->menuRow->height() > 10; }, 2000));
        tapAlt();
        QVERIFY(bar->menuRowShown());
        w->actMenuBar->setChecked(false);
        QVERIFY(!bar->menuRowShown());

        // ☰ isključen u podešavanjima: nema dugmeta, naslov ostaje u sredini, klik na ikonicu i dalje otvara meni.
        rig.config.window.menuButton = false;
        w->applyTitleBar();
        QVERIFY(!bar->menuButtonVisible());
        QVERIFY(!bar->menuButton->isVisible());
        QApplication::processEvents();
        const int middle = bar->title->mapTo(bar, bar->title->rect().center()).x();
        QVERIFY2(std::abs(middle - bar->width() / 2) <= 2, qPrintable(QStringLiteral("%1 vs %2").arg(middle).arg(bar->width() / 2)));
        QVERIFY(bar->logo->mapTo(bar, QPoint(0, 0)).x() < 12);   // ikonica na mestu dugmeta
        QTest::mouseClick(bar->logo, Qt::LeftButton);
        QVERIFY(waitUntil([&] { return bar->mainMenu()->isVisible(); }, 2000));
        bar->mainMenu()->close();
        rig.config.window.menuButton = true;
        w->applyTitleBar();
        QVERIFY(bar->menuButton->isVisible());
        QApplication::processEvents();
        const int middle2 = bar->title->mapTo(bar, bar->title->rect().center()).x();
        QVERIFY2(std::abs(middle2 - bar->width() / 2) <= 2, qPrintable(QStringLiteral("%1 vs %2").arg(middle2).arg(bar->width() / 2)));

        // Modern: meniji su u traci, bez ☰ i bez opcije za red.
        rig.config.window.titleBarStyle = QStringLiteral("modern");
        w->applyTitleBar();
        QVERIFY(!bar->menuButton->isVisible());
        QVERIFY(!w->actMenuBar->isVisible());
        QVERIFY(bar->menuBar->height() > 10);
        tapAlt();
        QVERIFY(!bar->menuRow->isVisible());
    }

    // Tema „AudioWave“ za labwc/Openbox u bojama AudioWave teme; prati promenu teme kad je uključeno.
    void windowManagerThemeFollowsTheTheme() {
        Rig rig(nullptr, true);
        QTemporaryDir dir;
        MainWindow* w = rig.window.get();
        w->setWmThemesDir(dir.path());
        rig.themes->apply(QStringLiteral("midnight"));
        const QString path = wmtheme::themercPath(dir.path());
        QVERIFY(!QFile::exists(path));   // samo kad je uključeno ili na zahtev
        QString error;
        QCOMPARE(w->writeWmTheme(&error), path);
        auto read = [&path] {
            QFile file(path);
            return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
        };
        const auto hex = [&rig](const char* token) { return rig.themes->color(QString::fromLatin1(token)).name(); };
        QString text = read();
        QVERIFY(text.contains(QStringLiteral("window.active.title.bg.color: ") + hex("player_top")));
        QVERIFY(text.contains(QStringLiteral("window.active.title.bg.colorTo: ") + hex("player_bottom")));
        QVERIFY(text.contains(QStringLiteral("window.active.label.text.color: ") + hex("player_text")));
        QVERIFY(text.contains(QStringLiteral("window.inactive.title.bg.color: ") + hex("surface")));
        QVERIFY(text.contains(QStringLiteral("menu.items.active.bg.color: ") + hex("accent")));
        QVERIFY(text.contains(QStringLiteral("window.label.text.justify: center")));
        QVERIFY(path.endsWith(QStringLiteral("/AudioWave/openbox-3/themerc")));

        rig.themes->apply(QStringLiteral("blood-moon"));
        QVERIFY(read().contains(QStringLiteral("„Midnight“")));   // isključeno: ne menja se sa temom
        rig.config.window.wmThemeSync = true;
        rig.themes->apply(QStringLiteral("arctic-light"));
        text = read();
        QVERIFY(text.contains(QStringLiteral("window.active.title.bg.color: ") + hex("player_top")));
        QVERIFY(wmtheme::labwcSnippet().contains(QStringLiteral("<name>AudioWave</name>")));

        // Preferences: dugme upisuje temu i kaže gde.
        QFile::remove(path);
        PreferencesDialog* prefs = w->showPreferences(QStringLiteral("appearance"));
        prefs->wmThemeWrite->click();
        QVERIFY(QFile::exists(path));
        QVERIFY(prefs->wmThemeStatus->text().contains(path));
        QVERIFY(prefs->wmThemeSync->isChecked());
        prefs->wmThemeSync->setChecked(false);
        QVERIFY(!rig.config.window.wmThemeSync);
        prefs->close();
    }

    // Ikonica aplikacije menja boje sa temom (prozor, naslovna traka, dijalozi).
    void appIconFollowsTheTheme() {
        Rig rig(nullptr, true);
        rig.themes->apply(QStringLiteral("blood-moon"));
        const QImage red = rig.window->windowIcon().pixmap(32, 32).toImage();
        rig.themes->apply(QStringLiteral("mint-fresh"));
        const QImage green = rig.window->windowIcon().pixmap(32, 32).toImage();
        QVERIFY(!red.isNull() && !green.isNull());
        QVERIFY(red != green);
        const QColor corner = green.pixelColor(10, 10);
        QVERIFY2(corner.green() > corner.red(), qPrintable(corner.name()));
        QCOMPARE(QApplication::windowIcon().pixmap(32, 32).toImage(), green);
    }

    void iconsAreRecoloredOnThemeChange() {
        Rig rig(nullptr, true);
        for (const char* id : {"amoled-black", "arctic-light"}) {
            rig.themes->apply(QString::fromLatin1(id));
            const QString text = rig.themes->current()->hex(QStringLiteral("text"));
            QCOMPARE(iconColor(rig.window->actSave->icon()).name(), text);
            QCOMPARE(iconColor(rig.window->transport.stop->icon()).name(), text);
            QCOMPARE(iconColor(rig.window->area->newButton->icon()).name(), text);
        }
    }

    void playingRowUsesThemeColor() {
        Rig rig(nullptr, true);
        const PlaylistPtr p = rig.fill(QStringLiteral("abc"));
        rig.player->setCurrent(p, p->at(1).entryId);
        PlaylistModel* model = rig.window->area->modelFor(p);
        const QModelIndex index = model->index(1, static_cast<int>(Column::Title));
        QCOMPARE(model->data(index, Qt::ForegroundRole).value<QColor>(), QColor(rig.themes->current()->hex(QStringLiteral("playing"))));
        QVERIFY(!model->data(model->index(0, static_cast<int>(Column::Title)), Qt::ForegroundRole).isValid());
        rig.themes->apply(QStringLiteral("dracula"));
        const QString playing = rig.themes->current()->hex(QStringLiteral("playing"));
        QCOMPARE(model->data(index, Qt::ForegroundRole).value<QColor>(), QColor(playing));
        QCOMPARE(iconColor(model->data(index, Qt::DecorationRole).value<QIcon>()).name(), playing);
    }

    // ---- Track Info i prečice --------------------------------------------------------------------
    void windowOpensTrackInfo() {
        auto p = Playlist::create(QStringLiteral("P"));
        p->addTracks({track(QStringLiteral("/music/a.flac"), QStringLiteral("A")),
                      track(QStringLiteral("http://radio.example.com/x"), QStringLiteral("FM"))});
        Rig rig(p);
        QList<std::pair<QString, QList<InfoRow>>> shown;
        rig.window->dialogs().exec = [&shown](QDialog* dialog) {
            if (auto* info = qobject_cast<TrackInfoDialog*>(dialog)) shown.append({info->windowTitle(), info->rows()});
        };
        rig.window->view()->selectEntries({p->at(1).entryId});
        rig.player->playEntry(p, p->at(1).entryId);
        const auto call = rig.engine.lastCall(QStringLiteral("open"));
        rig.engine.startTrack(call->args.at(1).toULongLong(), QStringLiteral("http://radio.example.com/x"), -1);
        rig.controller->poll();
        rig.window->actTrackInfo->trigger();
        QCOMPARE(shown.size(), 1);
        QCOMPARE(shown.at(0).first, QStringLiteral("Station Info"));
        auto hasDecoded = [](const QList<InfoRow>& rows) {
            return std::any_of(rows.cbegin(), rows.cend(), [](const InfoRow& r) {
                return r.section == u"Playing now" && r.label == u"Decoded as";
            });
        };
        QVERIFY(hasDecoded(shown.at(0).second));
        rig.window->view()->selectEntries({p->at(0).entryId});
        rig.window->showTrackInfo();
        QCOMPARE(shown.at(1).first, QStringLiteral("Track Info"));
        QVERIFY(!hasDecoded(shown.at(1).second));
    }

    void shortcutsDialogListsMenus() {
        Rig rig;
        QList<ShortcutRow> rows;
        rig.window->dialogs().exec = [&rows](QDialog* dialog) {
            if (auto* d = qobject_cast<ShortcutsDialog*>(dialog)) rows = d->visibleRows();
        };
        rig.window->actShortcuts->trigger();
        auto has = [&rows](const char* menu, const char* action) {
            return std::any_of(rows.cbegin(), rows.cend(), [&](const ShortcutRow& r) {
                return r.menu == QLatin1StringView(menu) && r.action == QLatin1StringView(action);
            });
        };
        QVERIFY(has("File", "Add Files"));
        QVERIFY(has("Playback", "Stop After Current"));
        QVERIFY(has("Edit", "Undo"));
    }

    // ---- snimak ekrana (za ručnu proveru izgleda: AW_SCREENSHOT_DIR=/putanja) -----------------------
    void screenshots() {
        const QString dir = qEnvironmentVariable("AW_SCREENSHOT_DIR");
        if (dir.isEmpty()) QSKIP("AW_SCREENSHOT_DIR not set");
        Rig rig(libraryPlaylist(), true);
        rig.window->resize(1000, 620);
        rig.window->actUpNext->trigger();
        const PlaylistPtr p = rig.window->playlist();
        rig.player->playEntry(p, p->at(1).entryId);
        const auto call = rig.engine.lastCall(QStringLiteral("open"));
        rig.engine.startTrack(call->args.at(1).toULongLong(), call->args.at(0).toString(), 245'000, true,
                              QStringLiteral("Računajte na nas"), QStringLiteral("Đorđe Balašević"), QStringLiteral("Pub"));
        rig.controller->poll();
        rig.player->addToQueue(p, {p->at(4).entryId});
        rig.window->view()->selectEntries({p->at(3).entryId});
        rig.window->newPlaylist(QStringLiteral("Road Trip"));
        rig.manager->setActive(p);
        for (const char* id : {"midnight", "arctic-light", "nord", "solarized-light"}) {
            rig.themes->apply(QString::fromLatin1(id));
            QTest::qWait(50);
            QVERIFY(rig.window->grab().save(QStringLiteral("%1/window-%2.png").arg(dir, QString::fromLatin1(id))));
        }
    }
};

QTEST_MAIN(TestMainWindow)
#include "test_main_window.moc"
