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
#include "dialogs/tag_editor.h"
#include <QDialogButtonBox>
#include <QMessageBox>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>
#include "gui_support.h"
#include "http_support.h"
#include "main_window.h"
#include "library/home_view.h"
#include "player/music_services.h"
#include <QCheckBox>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTabBar>
#include <QListWidget>
#include <QLineEdit>
#include <QTreeWidget>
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
    void serviceConsentAndRequests() {
        Rig rig;
        FakeHttpServer server([](const HttpRequest& r) {
            HttpResponse response;
            if (r.path == u"/listen") response.body = R"({"status":"ok"})";
            else if (r.path == u"/search") response.body = R"({"recordings":[{"releases":[{"id":"cafefeed-0000-1234-0123-123456789abc","title":"Record"}]}]})";
            else if (r.path.startsWith(QStringLiteral("/art/"))) {
                response.contentType = "image/png";
                response.body = QByteArray::fromBase64("iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8AAQUBAScY42YAAAAASUVORK5CYII=");
            } else if (r.query.value(QStringLiteral("method")) == u"auth.getToken") response.body = R"({"token":"temporary"})";
            else if (r.query.value(QStringLiteral("method")) == u"auth.getSession") response.body = R"({"session":{"key":"session"}})";
            else response.body = R"({"scrobbles":{"@attr":{"accepted":"1"}}})";
            return response;
        });
        QVERIFY(!server.url().endsWith(QStringLiteral(":0")));
        const auto base = server.url();
        MusicServices services(rig.player.get(), rig.window->playerBar, rig.window.get(),
            {base + QStringLiteral("/last"), base + QStringLiteral("/listen"), base + QStringLiteral("/search"), base + QStringLiteral("/art/")});
        Listen listen{QStringLiteral("A & B"), QStringLiteral("Život"), QStringLiteral("Record"), 1700000000, 120000, false};
        QVERIFY(!listen.eligible(59999));
        QVERIFY(listen.eligible(60000));
        listen.duration = 30000;
        QVERIFY(!listen.eligible(30000));
        listen.duration = 600000;
        QVERIFY(listen.eligible(240000));
        services.submit(listen);
        QTest::qWait(30);
        QVERIFY(server.requests.isEmpty());
        services.findChild<QLineEdit*>(QStringLiteral("listenToken"))->setText(QStringLiteral("test-token"));
        services.findChild<QCheckBox*>(QStringLiteral("listenEnabled"))->setChecked(true);
        services.findChild<QLineEdit*>(QStringLiteral("lastApiKey"))->setText(QStringLiteral("key"));
        services.findChild<QLineEdit*>(QStringLiteral("lastSecret"))->setText(QStringLiteral("private-secret"));
        QSignalSpy authorization(&services, &MusicServices::authorizationRequested);
        services.findChild<QPushButton*>(QStringLiteral("lastAuthorize"))->click();
        QTRY_COMPARE(authorization.size(), 1);
        services.findChild<QPushButton*>(QStringLiteral("lastComplete"))->click();
        QTRY_VERIFY(services.findChild<QCheckBox*>(QStringLiteral("lastEnabled"))->isChecked());
        services.submit(listen);
        QTRY_COMPARE(server.requests.size(), 4);
        for (const auto& r : server.requests) {
            QVERIFY(!r.target.contains(QStringLiteral("private-secret")));
            QVERIFY(!r.body.contains("private-secret"));
            if (r.path == u"/listen") {
                QCOMPARE(r.headers.value(QStringLiteral("authorization")), QStringLiteral("Token test-token"));
                const auto record = QJsonDocument::fromJson(r.body).object().value(u"payload").toArray().first().toObject();
                QCOMPARE(record.value(u"track_metadata").toObject().value(u"track_name").toString(), listen.title);
            } else if (r.method == u"POST") {
                QVERIFY(r.body.contains("method=track.scrobble"));
                QVERIFY(r.body.contains("artist=A%20%26%20B"));
                QVERIFY(r.body.contains("api_sig="));
                QVERIFY(!r.headers.contains(QStringLiteral("authorization")));
            }
        }
        services.findChild<QCheckBox*>(QStringLiteral("onlineArtwork"))->setChecked(true);
        const auto uri = QStringLiteral("/music/test.flac");
        auto id = rig.controller->playUri(uri);
        rig.engine.startTrack(id, uri, 120000, true, listen.title, listen.artist, listen.album);
        rig.controller->poll();
        QTRY_COMPARE(server.requests.size(), 6);
        QTRY_VERIFY(!rig.window->playerBar->coverLabel->isHidden());
        QVERIFY(!server.requests[4].target.contains(QStringLiteral("test.flac")));
    }

    void musicBrainzRecordingChoices() {
        const auto options = musicBrainzResults(R"({"recordings":[{"title":"Live","artist-credit":[
            {"name":"A","joinphrase":" & "},{"name":"B"}],"releases":[
            {"title":"Concert","date":"2002-01-07"},{"title":"Reissue","date":"2017"}]}]})");
        QCOMPARE(options.size(), 2);
        QCOMPARE(options[0].artist, QStringLiteral("A & B"));
        QCOMPARE(options[0].year.value_or(0), 2002);
        QCOMPARE(options[1].album, QStringLiteral("Reissue"));
        QVERIFY(musicBrainzResults("invalid").isEmpty());
    }

    void musicBrainzLookupDialog() {
        FakeHttpServer server([](const HttpRequest&) {
            return HttpResponse{200, R"({"recordings":[{"title":"Match","artist-credit":[{"name":"Artist"}],
                "releases":[{"title":"Album","date":"2003"}]}]})", "application/json", {}};
        });
        QVERIFY(!server.url().endsWith(QStringLiteral(":0")));
        QTemporaryDir tmp;
        const auto path = writeWav(tmp.filePath(QStringLiteral("private.wav")), 1.0);
        QString album;
        QTimer::singleShot(0, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            QTimer::singleShot(4000, dialog, &QDialog::reject);
            auto* combo = dialog->findChild<QComboBox*>(QStringLiteral("musicBrainzResults"));
            dialog->findChild<QLineEdit*>(QStringLiteral("TITLE"))->setText(QStringLiteral("Song"));
            auto* poll = new QTimer(dialog);
            connect(poll, &QTimer::timeout, dialog, [&, dialog, combo] {
                if (combo->count() < 2) return;
                emit combo->activated(1);
                album = dialog->findChild<QLineEdit*>(QStringLiteral("ALBUM"))->text();
                dialog->reject();
            });
            poll->start(20);
            dialog->findChild<QPushButton*>(QStringLiteral("musicBrainzSearch"))->click();
        });
        QVERIFY(editAudioFiles(nullptr, {path}, server.url()).isEmpty());
        QCOMPARE(album, QStringLiteral("Album"));
        QCOMPARE(server.requests.size(), 1);
        QCOMPARE(server.requests.first().path, QStringLiteral("/ws/2/recording/"));
        QVERIFY(!server.requests.first().target.contains(QStringLiteral("private.wav")));
    }

    void batchTagDialog() {
        const auto ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
        if (ffmpeg.isEmpty()) QSKIP("ffmpeg CLI not installed");
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto first = tmp.filePath(QStringLiteral("a.flac"));
        const auto second = tmp.filePath(QStringLiteral("b.flac"));
        QCOMPARE(QProcess::execute(ffmpeg, {QStringLiteral("-loglevel"), QStringLiteral("error"),
            QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"), QStringLiteral("sine=duration=0.25"),
            QStringLiteral("-metadata"), QStringLiteral("title=Original"), first}), 0);
        QVERIFY(QFile::copy(first, second));
        QTimer::singleShot(0, [] {
            auto* dialog = QApplication::activeModalWidget();
            if (!dialog) return;
            dialog->findChild<QLineEdit*>(QStringLiteral("ARTIST"))->setText(QStringLiteral("New artist"));
            QTimer::singleShot(0, [] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
                    box->button(QMessageBox::Yes)->click();
            });
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        });
        const auto changes = editAudioFiles(nullptr, {first, second});
        QCOMPARE(changes.size(), 2);
        for (const auto& tags : changes) {
            QCOMPARE(tags.artist, QStringLiteral("New artist"));
            QCOMPARE(tags.title, QStringLiteral("Original"));
        }
    }

    void listeningDataSurvivesRestart() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto path = tmp.filePath(QStringLiteral("listening.json"));
        Listening log(path);
        auto first = Track::fromUri(QStringLiteral("/music/first.flac"));
        first->album = QStringLiteral("Album");
        auto second = Track::fromUri(QStringLiteral("/music/second.flac"));
        second->album = first->album;
        auto radio = Track::fromUri(QStringLiteral("https://example.org/radio"));
        QVERIFY(log.record(*first));
        QVERIFY(log.record(*second));
        QVERIFY(log.record(*first));
        QVERIFY(log.record(*radio));
        QVERIFY(log.mark(*first, true, 5));
        QVERIFY(log.mark(*second, false, 3));
        QVERIFY(!log.mark(*second, true, 6));
        Listening reopened(path);
        QCOMPARE(reopened.items(Listening::History).size(), 4);
        QCOMPARE(reopened.items(Listening::Home).size(), 2);
        QCOMPARE(reopened.items(Listening::Radio).size(), 1);
        QCOMPARE(reopened.items(Listening::MostPlayed).first().plays, 2);
        QCOMPARE(reopened.items(Listening::TopRated).size(), 1);
        QVERIFY(reopened.clearHistory());
        Listening cleared(path);
        QVERIFY(cleared.items(Listening::History).isEmpty());
        QCOMPARE(cleared.items(Listening::Favorites).first().rating, 5);
        QVERIFY(cleared.mark(*first, false, 0));
        QVERIFY(cleared.items(Listening::Favorites).isEmpty());
        touch(path, "broken");
        Listening broken(path);
        QVERIFY(!broken.record(*radio));
        QCOMPARE(readText(path), QStringLiteral("broken"));
    }

    void savedRulesAndHistoryEdits() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto path = tmp.filePath(QStringLiteral("listening.json"));
        Listening log(path);
        auto track = Track::fromUri(QStringLiteral("/music/solo.flac"));
        track->artist = QStringLiteral("Luna");
        auto station = Track::fromUri(QStringLiteral("https://example.org/live"));
        station->title = QStringLiteral("Luna FM");
        QVERIFY(log.record(*track));
        QVERIFY(log.record(*station));
        QVERIFY(log.record(*track));
        QVERIFY(log.mark(*track, true, 4));
        QVERIFY(log.mark(*station, true, 5));
        SmartRule rule{QStringLiteral("Local picks"), QStringLiteral("lUnA"), 4, 2, true, 1};
        QVERIFY(log.setRule(0, rule));
        Listening saved(path);
        QCOMPARE(saved.rules().size(), 1);
        QCOMPARE(saved.items(Listening::Custom, saved.rules().first()).size(), 1);
        QCOMPARE(saved.stats(track->uri).plays, 2);
        QVERIFY(saved.stats(track->uri).last > 0);
        QVERIFY(saved.removeEvent(2));
        QVERIFY(!saved.removeEvent(2));
        QCOMPARE(saved.stats(track->uri).plays, 1);
        QVERIFY(saved.items(Listening::Custom, saved.rules().first()).isEmpty());
        rule.source = 2;
        rule.plays = 1;
        QVERIFY(saved.setRule(0, rule));
        const auto matches = saved.items(Listening::Custom, saved.rules().first());
        QCOMPARE(matches.size(), 1);
        QCOMPARE(matches.first().track->uri, station->uri);
        QVERIFY(saved.removeRule(0));
        QVERIFY(Listening(path).rules().isEmpty());
    }

    void filteredHistoryRemoval() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        HomeView home(tmp.filePath(QStringLiteral("log.json")), nullptr);
        home.record(*Track::fromUri(QStringLiteral("/music/one.mp3")));
        home.record(*Track::fromUri(QStringLiteral("/music/two.mp3")));
        home.openHistory();
        home.show();
        auto* search = home.findChild<QLineEdit*>(QStringLiteral("historySearch"));
        QVERIFY(search);
        search->setText(QStringLiteral("ONE"));
        auto* table = home.findChild<QTreeWidget*>();
        QCOMPARE(table->topLevelItemCount(), 1);
        auto* remove = home.findChild<QPushButton*>(QStringLiteral("removeHistoryEvent"));
        QVERIFY(remove);
        remove->click();
        QCOMPARE(table->topLevelItemCount(), 0);
        search->clear();
        QCOMPARE(table->topLevelItemCount(), 1);
        QCOMPARE(table->topLevelItem(0)->text(0), QStringLiteral("two"));
        home.hide();
        QCOMPARE(table->topLevelItemCount(), 0);
    }

    void homeFollowsPlayback() {
        Rig rig;
        auto* home = rig.window->findChild<HomeView*>();
        QVERIFY(home);
        const auto list = rig.manager->playlists().first();
        const auto uri = rig.music + QStringLiteral("/Queen/Opera/01.flac");
        list->addTracks({Track::fromUri(uri)});
        rig.player->playEntry(list, list->at(0).entryId);
        QTest::keyClick(rig.window.get(), Qt::Key_H, Qt::ControlModifier);
        QTRY_VERIFY(home->isVisible());
        auto* table = home->findChild<QTreeWidget*>();
        QVERIFY(table);
        QCOMPARE(table->topLevelItemCount(), 0);
        rig.engine.startTrack(rig.engine.lastCall(QStringLiteral("open"))->args.at(1).toULongLong(), uri);
        rig.controller->poll();
        QCOMPARE(table->topLevelItemCount(), 1);
        auto* heart = rig.window->playerBar->favoriteButton;
        QVERIFY(heart->isEnabled());
        heart->click();
        QVERIFY(home->data()->stats(uri).favorite);
        home->openHome();
        auto* cards = home->findChild<QListWidget*>();
        QVERIFY(cards);
        QCOMPARE(cards->count(), 1);
        emit cards->itemActivated(cards->item(0));
        const auto album = rig.playlistNamed(QStringLiteral("Library"));
        QVERIFY(album);
        QCOMPARE(album->size(), 3);
        emit home->backRequested();
        QVERIFY(!home->isVisible());
        QCOMPARE(cards->count(), 0);
        rig.manager->setActive(list);
        auto* view = rig.window->view();
        view->setCompact(false);
        view->setColumnLayout({Column::Title, Column::Rating, Column::Plays, Column::LastPlayed});
        const auto index = view->model()->index(0, static_cast<int>(Column::Rating));
        const auto cell = view->visualRect(index);
        QVERIFY(!cell.isEmpty());
        QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier,
                          QPoint(cell.left() + 4 + 3 * view->fontMetrics().horizontalAdvance(QStringLiteral("★")), cell.center().y()));
        QCOMPARE(home->data()->stats(uri).rating, 4);
        QCOMPARE(index.data().toString(), QStringLiteral("★★★★☆"));
        QCOMPARE(index.siblingAtColumn(static_cast<int>(Column::Plays)).data().toString(), QStringLiteral("1"));
        QVERIFY(!index.siblingAtColumn(static_cast<int>(Column::LastPlayed)).data().toString().isEmpty());
    }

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
            auto* home = rig.window->findChild<HomeView*>();
            for (const auto& song : kSongs) {
                auto track = Track::fromUri(rig.music + u'/' + QString::fromUtf8(song.file));
                track->artist = QString::fromUtf8(song.artist);
                track->album = QString::fromUtf8(song.album);
                home->record(*track);
            }
            QTest::keyClick(rig.window.get(), Qt::Key_Home, Qt::AltModifier);
            QTRY_VERIFY(home->isVisible());
            rig.covers->wait();
            QTest::qWait(200);
            QVERIFY(rig.window->grab().save(QStringLiteral("%1/home-%2.png").arg(dir, QString::fromLatin1(themeId))));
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
