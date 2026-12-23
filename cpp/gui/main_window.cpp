#include "dialogs/audio_studio.h"
// cpp/gui/main_window.cpp
#include "main_window.h"

#include <algorithm>
#include <system_error>
#include <utility>

#include <QApplication>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QFileInfo>
#include <QHeaderView>
#include <QGraphicsOpacityEffect>
#include <QPropertyAnimation>
#include <QStyle>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QLoggingCategory>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QStatusBar>
#include <QUrl>
#include <QVBoxLayout>
#include <QWindow>
#include <QPainter>
#include <QMouseEvent>

#include "dialogs/plugin_manager_dialog.h"
#include "dialogs/preferences_dialog.h"
#include "dialogs/shortcuts_dialog.h"
#include "dialogs/track_info_dialog.h"
#include "dialogs/tag_editor.h"
#include "library/tag_data.h"
#include "library/home_view.h"
#include "player/track_text.h"
#include "player/radio_tools.h"
#include "player/music_services.h"
#include "playlist/availability.h"
#include "playlist/serializers/io.h"
#include "settings/paths.h"
#include "themes/wm_theme.h"
#include "util/time_format.h"

namespace aw {

Q_LOGGING_CATEGORY(lcWindow, "audiowave.gui.main_window")

namespace {

const QString kAppTitle = QString::fromLatin1(aw::kAppName);

struct SortMenuItem {
    const char* label;
    SortField field;
};

constexpr SortMenuItem kSortMenu[] = {
    {"Title", SortField::Title},       {"Artist", SortField::Artist},           {"Album", SortField::Album},
    {"Album Artist", SortField::AlbumArtist}, {"Track Number", SortField::TrackNumber}, {"Year", SortField::Year},
    {"Genre", SortField::Genre},       {"Duration", SortField::Duration},       {"File Name", SortField::FileName},
    {"Path", SortField::Path},
};

QList<QKeySequence> keys(std::initializer_list<const char*> list) {
    QList<QKeySequence> out;
    for (const char* key : list) out.append(QKeySequence(QString::fromLatin1(key)));
    return out;
}

QList<QKeySequence> keys(QKeySequence::StandardKey key) { return QKeySequence::keyBindings(key); }

QString plural(int count, const char* word) {
    return QStringLiteral("%1 %2%3").arg(count).arg(QString::fromLatin1(word)).arg(count != 1 ? QStringLiteral("s") : QString());
}

}  // namespace

QString stateText(PlaybackState state) {
    switch (state) {
        case PlaybackState::Stopped: return QStringLiteral("Stopped");
        case PlaybackState::Opening: return QStringLiteral("Opening…");
        case PlaybackState::Playing: return QStringLiteral("Playing");
        case PlaybackState::Paused: return QStringLiteral("Paused");
    }
    return {};
}

MainWindow::MainWindow(const MainWindowServices& services, QWidget* parent)
    : QMainWindow(parent),
      player_(services.player),
      controller_(services.player->controller()),
      icons_(services.icons),
      config_(services.config),
      session_(services.session),
      manager_(services.manager),
      metadata_(services.metadata),
      covers_(services.covers),
      librarySearch_(services.librarySearch),
      themes_(services.themes),
      waveforms_(services.waveforms ? services.waveforms : new WaveformService(QString(), this)),
      stationIcons_(services.stationIcons ? services.stationIcons : new StationIcons(QString(), QString(), this)),
      library_(services.library),
      bus_(services.bus.value_or(sessionBus())) {
    if (manager_->size() == 0) manager_->newPlaylist();
    lastDir_ = config_->window.lastDirectory.isEmpty() ? QDir::homePath() : config_->window.lastDirectory;
    dialogs_.askUrl = [](QWidget* parent) -> std::optional<QString> {
        bool ok = false;
        const QString text =
            QInputDialog::getText(parent, QStringLiteral("Add URL"), QStringLiteral("Stream or file URL:"), QLineEdit::Normal, {}, &ok);
        if (!ok) return std::nullopt;
        return text;
    };
    dialogs_.warning = [](QWidget* parent, const QString& title, const QString& text) {
        QMessageBox::warning(parent, title, text);
    };

    setWindowTitle(kAppTitle);
    setAcceptDrops(true);
    setMinimumSize(560, 400);
    resize(980, 640);
    setDockOptions(QMainWindow::AnimatedDocks);

    autosave_.setSingleShot(true);
    autosave_.setInterval(kAutosaveDelayMs);
    connect(&autosave_, &QTimer::timeout, this, &MainWindow::saveSession);
    refreshTimer_.setSingleShot(true);
    refreshTimer_.setInterval(150);
    connect(&refreshTimer_, &QTimer::timeout, this, &MainWindow::refreshAfterMetadata);

    buildActions();
    playerBar = new PlayerBar(controller_, icons_, transport, this, covers_,
                              [this](const QString& uri) { return playingName(uri); });
    area = new PlaylistArea(manager_, [this] { return playingIcon(); }, icon(QStringLiteral("plus")), this,
                            [this] { return playingColor(); });
    // Radio: logotipi stanica u redovima i pesma koju stanica trenutno javlja.
    area->setStationIcons(stationIcons_);
    area->setNowPlayingText(controller_->streamTitle());
    connect(controller_, &PlaybackController::streamTitleChanged, area, &PlaylistArea::setNowPlayingText);

    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(playerBar);
    // Plejliste ili biblioteka (View → Library) u istom delu prozora.
    centralStack = new QStackedWidget(central);
    centralStack->addWidget(area);
    if (library_ != nullptr) {
        libraryView = new LibraryView(library_, services.libraryCovers, &config_->library, centralStack);
        centralStack->addWidget(libraryView);
        libraryCovers_ = services.libraryCovers;
        connect(libraryView, &LibraryView::editTagsRequested, this, &MainWindow::editSelectedTags);
        const auto dataDir = QFileInfo(session_->directory()).absoluteDir();
        home_ = new HomeView(dataDir.filePath(QStringLiteral("listening.json")), centralStack, services.libraryCovers);
        centralStack->addWidget(home_);
        connect(libraryView, &LibraryView::playRequested, this, &MainWindow::playFromLibrary);
        connect(libraryView, &LibraryView::playNextRequested, this, &MainWindow::playNextFromLibrary);
        connect(libraryView, &LibraryView::addRequested, this, &MainWindow::addFromLibrary);
        connect(libraryView, &LibraryView::newPlaylistRequested, this, &MainWindow::newPlaylistFromLibrary);
        connect(libraryView, &LibraryView::showInFolderRequested, this, [](const QString& path) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
        });
        connect(libraryView, &LibraryView::addFolderRequested, this, &MainWindow::addLibraryFolder);
        connect(libraryView, &LibraryView::foldersRequested, this, [this] { showPreferences(QStringLiteral("library")); });
    }
    layout->addWidget(centralStack, 1);
    connect(centralStack, &QStackedWidget::currentChanged, this, [this] {
        if (!isVisible() || !style()->styleHint(QStyle::SH_Widget_Animate)) return;
        auto* fade = new QGraphicsOpacityEffect(centralStack);
        centralStack->setGraphicsEffect(fade);
        auto* animation = new QPropertyAnimation(fade, "opacity", fade);
        animation->setDuration(145);
        animation->setStartValue(0.56);
        animation->setEndValue(1.0);
        connect(animation, &QPropertyAnimation::finished, fade, &QObject::deleteLater);
        animation->start();
    });
    setCentralWidget(central);

    upNext = new UpNextPanel(player_, this);
    addDockWidget(Qt::RightDockWidgetArea, upNext);
    upNext->setVisible(config_->window.upNextVisible);
    actUpNext = upNext->toggleViewAction();
    actUpNext->setText(QStringLiteral("&Up Next"));
    actUpNext->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+U")));
    addAction(actUpNext);

    // Ekvilajzer iz podešavanja važi odmah (kontroler ga šalje engine-u pri pravljenju).
    config_->equalizer.gainsDb = eq::clampGains(config_->equalizer.gainsDb);
    equalizer_ = new EqualizerController(&config_->equalizer, controller_, this);
    applyAudioSettings();
    applySeekBarSettings();

    buildStatusBar();
    buildMenus();
    buildTitleBar();
    connectSignals();
    applySavedModes();
    onActivePlaylist(playlist());
    startMetadata();
    onState(controller_->state());
    updateDeviceLabel();
    restoreGeometryFromConfig();
    if (themes_ != nullptr && themes_->current()) {
        playerBar->applyTheme(themes_->current().get());
        applyThemedIcon(themes_->current());
    }
    applyRadioStyle();
    setupTray();
    applyTitleBar();
    if (themes_ != nullptr) connect(themes_, &ThemeManager::themeChanged, this, &MainWindow::onThemeChanged);
    playerApi_ = new PlayerApi(player_, manager_, this);   // pluginovi (MPRIS, obaveštenja…) rade preko njega
}

MainWindow::~MainWindow() {
    cancelScans();
    for (const auto& c : contentSubscriptions_) disconnect(c);
    disconnect(unwatch_);
}

// ======================================================================
// izgradnja
// ======================================================================

QIcon MainWindow::icon(const QString& name) const { return icons_->icon(name, palette().color(QPalette::WindowText)); }

QColor MainWindow::playingColor() const {
    if (themes_ != nullptr) return themes_->color(QStringLiteral("playing"));
    return palette().color(QPalette::Highlight);
}

QIcon MainWindow::playingIcon() const {
    return icons_->icon(QStringLiteral("now-playing"), playingColor(), {}, palette().color(QPalette::HighlightedText));
}

QAction* MainWindow::makeAction(const QString& text, std::function<void()> slot, const QList<QKeySequence>& shortcuts,
                                const QString& iconName) {
    auto* action = new QAction(text, this);
    if (!shortcuts.isEmpty()) action->setShortcuts(shortcuts);
    action->setShortcutContext(Qt::WindowShortcut);
    if (!iconName.isEmpty()) {
        action->setIcon(icon(iconName));
        actionIcons_.append({action, iconName});
    }
    connect(action, &QAction::triggered, this, [slot = std::move(slot)] { slot(); });
    addAction(action);
    return action;
}

void MainWindow::buildActions() {
    PlaybackController* c = controller_;
    auto s = [](const char* text) { return QString::fromUtf8(text); };
    // File
    actNew = makeAction(s("&New Playlist"), [this] { newPlaylist(); }, keys(QKeySequence::AddTab), s("plus"));
    actAddFiles = makeAction(s("Add &Files…"), [this] { addFilesDialog(); }, keys({"Ctrl+O"}), s("file-add"));
    actAddFolder = makeAction(s("Add Fo&lder…"), [this] { addFolderDialog(false); });
    actAddFolderRecursive = makeAction(s("Add Folder &Recursively…"), [this] { addFolderDialog(true); },
                                       keys({"Ctrl+Shift+O"}), s("folder-add"));
    actAddUrl = makeAction(s("Add &URL…"), [this] { addUrlDialog(); }, keys({"Ctrl+U"}), s("link"));
    actAddFilesNew = makeAction(s("Add Files to New Playlist…"), [this] { addFilesDialog(true); });
    actAddFolderNew = makeAction(s("Add Folder to New Playlist…"), [this] { addFolderDialog(true, true); });
    actOpenPlaylist = makeAction(s("&Open Playlist…"), [this] { openPlaylistDialog(); }, keys({"Ctrl+L"}), s("folder-open"));
    actSave = makeAction(s("&Save Playlist"), [this] { savePlaylist(playlist()); }, keys(QKeySequence::Save), s("save"));
    actSaveAs = makeAction(s("Save Playlist &As…"), [this] { savePlaylistAs(playlist()); }, keys({"Ctrl+Shift+S"}));
    actClose = makeAction(s("&Close Playlist"), [this] { closePlaylist(playlist()); }, keys({"Ctrl+W"}));
    actQuit = makeAction(s("&Quit"), [this] { quitApp(); }, keys(QKeySequence::Quit));
    // Edit
    actUndo = makeAction(s("&Undo"), [this] { playlist()->undo(); }, keys(QKeySequence::Undo));
    actRedo = makeAction(s("&Redo"), [this] { playlist()->redo(); }, keys({"Ctrl+Shift+Z", "Ctrl+Y"}));
    actRemove = makeAction(s("&Remove Selected"), [this] { removeSelected(); }, keys({"Delete"}));
    actSelectAll = makeAction(s("Select &All"), [this] { view()->selectAll(); }, keys({"Ctrl+A"}));
    actMoveUp = makeAction(s("Move &Up"), [this] { moveSelection(-1); }, keys({"Alt+Up"}));
    actMoveDown = makeAction(s("Move &Down"), [this] { moveSelection(1); }, keys({"Alt+Down"}));
    actReverse = makeAction(s("Re&verse Order"), [this] {
        const QList<int> ids = view()->selectedEntryIds();
        playlist()->reverse(QSet<int>(ids.cbegin(), ids.cend()));
    });
    actShuffleOrder = makeAction(s("S&huffle Order"), [this] {
        const QList<int> ids = view()->selectedEntryIds();
        playlist()->shuffle(nullptr, QSet<int>(ids.cbegin(), ids.cend()));
    });
    actRemoveDuplicates = makeAction(s("Remove &Duplicates"), [this] { removeDuplicates(); });
    actRemoveMissing = makeAction(s("Remove &Missing Files"), [this] { removeMissing(); });
    actClear = makeAction(s("&Clear Playlist…"), [this] { clearPlaylist(playlist()); });
    actRename = makeAction(s("Re&name Playlist"), [this] { area->startRename(playlist()); }, keys({"F2"}));
    actPlaySelected = makeAction(s("&Play"), [this] { playSelected(); });
    actPlayNext = makeAction(s("Play &Next"), [this] { playNextSelected(); }, keys({"Shift+Q"}), s("queue-list"));
    actAddToQueue = makeAction(s("Add to &Queue"), [this] { queueSelected(); }, keys({"Q"}));
    actShowInFolder = makeAction(s("Show in File &Manager"), [this] { showInFileManager(); });
    actTrackInfo = makeAction(s("Track &Info…"), [this] { showTrackInfo(); }, keys({"Alt+Return"}));
    // Playback
    transport.playPause = makeAction(s("&Play"), [this] { playPause(); }, keys({"Space", "Media Play", "Toggle Media Play/Pause"}));
    transport.stop = makeAction(s("&Stop"), [this] { player_->stop(); }, keys({"V", "Media Stop"}));
    transport.previous = makeAction(s("Pre&vious"), [this] { player_->previous(); }, keys({"Z", "Media Previous"}));
    transport.next = makeAction(s("&Next"), [this] { player_->next(); }, keys({"B", "Media Next"}));
    transport.shuffle = makeAction(s("S&huffle"), [this] { setShuffle(!player_->queue().shuffle()); }, keys({"S"}));
    transport.shuffle->setCheckable(true);
    transport.repeat = makeAction(s("&Repeat"), [this] { setRepeat(cycled(player_->queue().repeat())); }, keys({"R"}));
    transport.repeat->setCheckable(true);
    actForward = makeAction(s("Seek &Forward"), [this, c] { c->seekRelative(seekStepMs()); }, keys({"Right"}));
    actBack = makeAction(s("Seek &Back"), [this, c] { c->seekRelative(-seekStepMs()); }, keys({"Left"}));
    actVolUp = makeAction(s("Volume &Up"), [this, c] { c->setVolume(c->volume() + volumeStep()); }, keys({"Ctrl+Up"}));
    actVolDown = makeAction(s("Volume &Down"), [this, c] { c->setVolume(c->volume() - volumeStep()); }, keys({"Ctrl+Down"}));
    actMute = makeAction(s("&Mute"), [c] { c->toggleMute(); }, keys({"M"}));
    actMute->setCheckable(true);
    actMute->setChecked(c->muted());
    actStopAfter = makeAction(s("Stop &After Current"),
                              [this] { player_->setStopAfterCurrent(!player_->stopAfterCurrent()); }, keys({"Shift+V"}));
    actStopAfter->setCheckable(true);
    actShowPlaying = makeAction(s("Show &Playing Track"), [this] { showPlaying(); }, keys({"Ctrl+J"}));
    actSearch = makeAction(s("&Find…"), [this] { area->focusSearch(); }, keys(QKeySequence::Find));
    actCancelScan = makeAction(s("Cancel Adding"), [this] { cancelScans(); }, keys({"Escape"}));
    actCancelScan->setEnabled(false);
    actAbout = makeAction(QStringLiteral("&About %1").arg(kAppTitle), [this] { showAbout(); });
    actShortcuts = makeAction(s("&Keyboard Shortcuts"), [this] { showShortcuts(); }, keys(QKeySequence::HelpContents));
    // Ekvilajzer i Preferences dolaze u fazi 3 (podešavanja ekvilajzera se već primenjuju).
    actEqualizer = makeAction(s("&Equalizer…"), [this] { showEqualizer(); }, keys({"Ctrl+E"}));
    actPreferences = makeAction(s("&Preferences…"), [this] { showPreferences(); }, keys({"Ctrl+,"}));
    actPreferences->setMenuRole(QAction::PreferencesRole);
    actChooseColumns = new QAction(s("Choose Columns…"), this);
    connect(actChooseColumns, &QAction::triggered, this, [this] { showPreferences(QStringLiteral("playlist")); });
}

void MainWindow::buildMenus() {
    QMenuBar* bar = menuBar();
    QMenu* file = bar->addMenu(QStringLiteral("&File"));
    file->addAction(actNew);
    file->addSeparator();
    for (QAction* a : {actAddFiles, actAddFolder, actAddFolderRecursive, actAddUrl}) file->addAction(a);
    file->addSeparator();
    file->addAction(actAddFilesNew);
    file->addAction(actAddFolderNew);
    file->addSeparator();
    for (QAction* a : {actOpenPlaylist, actSave, actSaveAs}) file->addAction(a);
    file->addSeparator();
    file->addAction(actClose);
    file->addAction(actQuit);

    QMenu* edit = bar->addMenu(QStringLiteral("&Edit"));
    edit->addAction(actUndo);
    edit->addAction(actRedo);
    edit->addSeparator();
    for (QAction* a : {actRemove, actSelectAll, actMoveUp, actMoveDown}) edit->addAction(a);
    edit->addSeparator();
    QMenu* sortMenu = edit->addMenu(QStringLiteral("S&ort By"));
    for (const SortMenuItem& item : kSortMenu) {
        const SortField field = item.field;
        connect(sortMenu->addAction(QString::fromLatin1(item.label)), &QAction::triggered, this,
                [this, field] { sort(field, false); });
    }
    sortMenu->addSeparator();
    QMenu* descending = sortMenu->addMenu(QStringLiteral("Descending"));
    for (const SortMenuItem& item : kSortMenu) {
        const SortField field = item.field;
        connect(descending->addAction(QString::fromLatin1(item.label)), &QAction::triggered, this,
                [this, field] { sort(field, true); });
    }
    edit->addAction(actReverse);
    edit->addAction(actShuffleOrder);
    edit->addSeparator();
    for (QAction* a : {actRemoveDuplicates, actRemoveMissing, actClear, actRename}) edit->addAction(a);
    edit->addSeparator();
    edit->addAction(actTrackInfo);
    actEditTags = edit->addAction(QStringLiteral("Edit Tags…"));
    actEditTags->setShortcut(QKeySequence(QStringLiteral("Alt+T")));
    connect(actEditTags, &QAction::triggered, this, [this] {
        if (centralStack->currentWidget() != area) {
            dialogs_.warning(this, QStringLiteral("Tag Editor"), QStringLiteral("Select playlist tracks or right-click a library album or track."));
            return;
        }
        TrackList tracks;
        for (int id : view()->selectedEntryIds()) tracks.append(playlist()->entry(id).track);
        if (tracks.isEmpty()) {
            const auto id = view()->currentEntryId();
            if (id && playlist()->contains(*id)) tracks.append(playlist()->entry(*id).track);
        }
        editSelectedTags(tracks);
    });
    edit->addAction(QStringLiteral("Find Duplicate Files…"), this, [this] {
        QStringList paths;
        if (library_ && library_->catalog())
            for (const auto& track : library_->catalog()->tracks()) paths.append(track.path);
        for (const auto& entry : playlist()->entries())
            if (!entry.track->isStream()) paths.append(entry.track->uri);
        showDuplicates(this, paths);
    });
    edit->addSeparator();
    edit->addAction(actPreferences);

    QMenu* playback = bar->addMenu(QStringLiteral("&Playback"));
    for (QAction* a : {transport.playPause, transport.stop, transport.previous, transport.next}) playback->addAction(a);
    playback->addAction(actStopAfter);
    playback->addSeparator();
    playback->addAction(transport.shuffle);
    QMenu* repeatMenu = playback->addMenu(QStringLiteral("&Repeat Mode"));
    repeatGroup_ = new QActionGroup(repeatMenu);
    const std::pair<RepeatMode, const char*> modes[] = {
        {RepeatMode::Off, "Off"}, {RepeatMode::Playlist, "Playlist"}, {RepeatMode::Track, "Track"}};
    for (const auto& [mode, label] : modes) {
        QAction* action = repeatMenu->addAction(QString::fromLatin1(label));
        action->setCheckable(true);
        action->setActionGroup(repeatGroup_);
        const RepeatMode m = mode;
        connect(action, &QAction::triggered, this, [this, m] { setRepeat(m); });
        repeatActions.insert(mode, action);
    }
    playback->addAction(actPlayNext);
    playback->addAction(actAddToQueue);
    playback->addSeparator();
    playback->addAction(actBack);
    playback->addAction(actForward);
    playback->addSeparator();
    for (QAction* a : {actVolUp, actVolDown, actMute}) playback->addAction(a);
    playback->addSeparator();
    deviceMenu = playback->addMenu(QStringLiteral("Output &Device"));
    connect(deviceMenu, &QMenu::aboutToShow, this, &MainWindow::populateDeviceMenu);

    auto* services = new MusicServices(player_, playerBar, this);
    connect(services, &MusicServices::authorizationRequested, services, [](const QUrl& url) { QDesktopServices::openUrl(url); });
    playback->addAction(QStringLiteral("Music Services…"), services, [services] {
        services->show();
        services->raise();
        services->activateWindow();
    });
    auto* radioMenu = playback->addMenu(QStringLiteral("Internet Radio"));
    installRadioTools(this, radioMenu, controller_, QFileInfo(session_->directory()).absoluteDir().filePath(QStringLiteral("radio-history.json")));
    QMenu* viewMenu = bar->addMenu(QStringLiteral("&View"));
    if (libraryView) {
        auto* home = home_;
        auto* heart = playerBar->favoriteButton;
        heart->show();
        const auto syncHeart = [this, heart] {
            const auto now = player_->current();
            const bool marked = now && home_->data()->stats(now->second.track->uri).favorite;
            heart->setEnabled(now.has_value());
            heart->setText(marked ? QStringLiteral("♥") : QStringLiteral("♡"));
            heart->setToolTip(marked ? QStringLiteral("Remove from Favorites") : QStringLiteral("Add to Favorites"));
            heart->setAccessibleName(heart->toolTip());
        };
        syncHeart();
        connect(player_, &PlaylistPlayer::currentEntryChanged, this, syncHeart);
        connect(home, &HomeView::listeningChanged, this, [this, syncHeart] {
            syncHeart();
            view()->viewport()->update();
        });
        connect(heart, &QToolButton::clicked, this, [this] {
            const auto now = player_->current();
            if (!now) return;
            const auto track = now->second.track;
            const auto stats = home_->data()->stats(track->uri);
            home_->markTrack(*track, !stats.favorite, stats.rating);
        });
        connect(view(), &PlaylistView::ratingRequested, this, [this](int id, int stars) {
            if (!playlist()->contains(id)) return;
            const auto track = playlist()->entry(id).track;
            const auto stats = home_->data()->stats(track->uri);
            home_->markTrack(*track, stats.favorite, stars);
        });
        centralStack->addWidget(home);
        connect(controller_, &PlaybackController::trackChanged, home, [this, home](const EngineTrackInfo& info) {
            const auto now = player_->current();
            if (now && now->second.track->uri == info.uri) home->record(*now->second.track);
        });
        connect(home, &HomeView::playRequested, this, &MainWindow::playFromLibrary);
        connect(home, &HomeView::albumRequested, this, [this](const TrackPtr& track) {
            const auto catalog = library_->catalog();
            const int album = catalog && !track->isStream() ? catalog->albumOf(track->uri) : -1;
            if (album >= 0) playFromLibrary(libraryView->tracksOf({album}));
            else playFromLibrary({track});
        });
        connect(home, &HomeView::backRequested, this, [this] { showLibrary(false); });
        auto* showHome = viewMenu->addAction(QStringLiteral("&Home"));
        showHome->setShortcut(QKeySequence(QStringLiteral("Alt+Home")));
        addAction(showHome);
        connect(showHome, &QAction::triggered, this, [this, home] {
            showLibrary(false);
            home->openHome();
            centralStack->setCurrentWidget(home);
        });
        auto* history = viewMenu->addAction(QStringLiteral("Listening &History"));
        history->setShortcut(QKeySequence(QStringLiteral("Ctrl+H")));
        addAction(history);
        connect(history, &QAction::triggered, this, [this, home] {
            showLibrary(false);
            home->openHistory();
            centralStack->setCurrentWidget(home);
        });
        actLibrary = viewMenu->addAction(icon(QStringLiteral("library")), QStringLiteral("&Library"));
        actionIcons_.append({actLibrary, QStringLiteral("library")});
        actLibrary->setObjectName(QStringLiteral("actLibrary"));
        actLibrary->setCheckable(true);
        actLibrary->setShortcut(QKeySequence(QStringLiteral("Ctrl+B")));
        actLibrary->setToolTip(QStringLiteral("Your music by album, artist and genre (Ctrl+B)"));
        addAction(actLibrary);
        connect(actLibrary, &QAction::toggled, this, &MainWindow::showLibrary);
        viewMenu->addSeparator();
    }
    viewMenu->addAction(actUpNext);
    viewMenu->addAction(actShowPlaying);
    viewMenu->addAction(actSearch);
    viewMenu->addAction(actEqualizer);
    auto* studio = new AudioStudio(controller_, &config_->playback, QFileInfo(session_->directory()).absoluteDir().filePath(QStringLiteral("dsp.ini")), this);
    auto* audioAction = viewMenu->addAction(QStringLiteral("Audio Studio…"));
    audioAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+A")));
    addAction(audioAction);
    connect(audioAction, &QAction::triggered, studio, [studio] { studio->show(); studio->raise(); studio->activateWindow(); });
    viewMenu->addSeparator();
    actTray = viewMenu->addAction(QStringLiteral("Show &Tray Icon"));
    actTray->setCheckable(true);
    actTray->setChecked(config_->window.trayIcon);
    connect(actTray, &QAction::toggled, this, &MainWindow::setTrayIconVisible);
    actCloseToTray = viewMenu->addAction(QStringLiteral("&Close to Tray"));
    actCloseToTray->setCheckable(true);
    actCloseToTray->setChecked(config_->window.closeToTray);
    actCloseToTray->setToolTip(QStringLiteral("Closing the window keeps the music playing; quit from the tray icon"));
    connect(actCloseToTray, &QAction::toggled, this, [this](bool on) { config_->window.closeToTray = on; });
    actMenuBar = viewMenu->addAction(QStringLiteral("Always Show &Menu Bar"));
    actMenuBar->setObjectName(QStringLiteral("actMenuBar"));
    actMenuBar->setCheckable(true);
    actMenuBar->setChecked(config_->window.showMenuBar);
    actMenuBar->setToolTip(QStringLiteral("Otherwise the menus are in ☰, on the app icon, on a right click on the title bar and on Alt"));
    connect(actMenuBar, &QAction::toggled, this, [this](bool on) {
        config_->window.showMenuBar = on;
        if (titleBar != nullptr) titleBar->setMenuBarAlwaysVisible(on);
    });
    if (themes_ != nullptr) {
        viewMenu->addSeparator();
        themeMenu = viewMenu->addMenu(QStringLiteral("&Theme"));
        connect(themeMenu, &QMenu::aboutToShow, this, [this] { populateThemeMenu(); });
        populateThemeMenu(false);
    }

    pluginsMenu = bar->addMenu(QStringLiteral("Plu&gins"));
    pluginsMenu->menuAction()->setVisible(false);   // vidljiv kad se priključi PluginManager

    QMenu* help = bar->addMenu(QStringLiteral("&Help"));
    help->addAction(actShortcuts);
    help->addSeparator();
    help->addAction(actAbout);
}

void MainWindow::buildStatusBar() {
    QStatusBar* status = statusBar();
    stateLabel_ = new QLabel(this);
    summaryLabel_ = new QLabel(this);
    summaryLabel_->setObjectName(QStringLiteral("summaryLabel"));
    scanLabel_ = new QLabel(this);
    scanCancel_ = new QToolButton(this);
    scanCancel_->setText(QStringLiteral("Cancel"));
    scanCancel_->setAutoRaise(true);
    connect(scanCancel_, &QToolButton::clicked, this, &MainWindow::cancelScans);
    tagsLabel_ = new QLabel(this);
    tagsLabel_->setForegroundRole(QPalette::PlaceholderText);
    tagsLabel_->hide();
    formatLabel_ = new QLabel(this);
    deviceLabel_ = new QLabel(this);
    deviceLabel_->setForegroundRole(QPalette::PlaceholderText);
    status->addWidget(stateLabel_);
    status->addWidget(summaryLabel_);
    status->addWidget(scanLabel_);
    status->addWidget(scanCancel_);
    status->addWidget(tagsLabel_);
    status->addPermanentWidget(formatLabel_);
    status->addPermanentWidget(deviceLabel_);
    scanLabel_->hide();
    scanCancel_->hide();
}

void MainWindow::connectSignals() {
    PlaybackController* c = controller_;
    connect(c, &PlaybackController::stateChanged, this, &MainWindow::onState);
    connect(c, &PlaybackController::trackChanged, this, &MainWindow::onTrack);
    connect(c, &PlaybackController::errorOccurred, this, &MainWindow::onError);
    connect(c, &PlaybackController::deviceChanged, this, [this] { updateDeviceLabel(); });
    connect(c, &PlaybackController::mutedChanged, actMute, &QAction::setChecked);
    connect(c, &PlaybackController::streamTitleChanged, this, [this] { updateWindowTitle(); });
    connect(c, &PlaybackController::reconnecting, this, &MainWindow::onReconnecting);

    PlaylistPlayer* p = player_;
    connect(p, &PlaylistPlayer::currentEntryChanged, this, &MainWindow::onCurrentEntry);
    connect(p, &PlaylistPlayer::trackUnavailable, this,
            [this](const PlaylistPtr& pl, int entryId) { area->refreshEntries(pl, {entryId}); });
    connect(p, &PlaylistPlayer::entryUpdated, this, &MainWindow::onEntryUpdated);
    connect(p, &PlaylistPlayer::queueChanged, this, &MainWindow::onQueueChanged);
    connect(p, &PlaylistPlayer::stopAfterCurrentChanged, this, [this](bool enabled) {
        actStopAfter->setChecked(enabled);
        statusBar()->showMessage(enabled ? QStringLiteral("Playback will stop after the current track")
                                         : QStringLiteral("Stop after current track: off"),
                                 3000);
    });

    connect(area, &PlaylistArea::currentPlaylistChanged, this, &MainWindow::onActivePlaylist);
    connect(area, &PlaylistArea::closeRequested, this, [this](const PlaylistPtr& pl) { closePlaylist(pl); });
    connect(area, &PlaylistArea::newPlaylistRequested, this, [this] { newPlaylist(); });
    connect(area, &PlaylistArea::tabMenuRequested, this, &MainWindow::showTabMenu);
    connect(area, &PlaylistArea::entriesDropped, this, &MainWindow::onEntriesDropped);
    connect(area, &PlaylistArea::tracksDropped, this, &MainWindow::onTracksDropped);
    connect(area, &PlaylistArea::sourcesDropped, this,
            [this](const PlaylistPtr& target, const QStringList& sources, BeforeId before) {
                addSources(sources, before, true, true, target);
            });
    connect(area, &PlaylistArea::librarySearchRequested, this, &MainWindow::onLibrarySearch);
    if (librarySearch_ != nullptr) connect(librarySearch_, &LibrarySearch::resultsReady, this, &MainWindow::onLibraryResults);
    connect(manager_, &PlaylistManager::added, this, [this](const PlaylistPtr& pl) { onPlaylistAdded(pl); });
    connect(manager_, &PlaylistManager::removed, this, [this](const PlaylistPtr& pl) { onPlaylistRemoved(pl); });
    connect(manager_, &PlaylistManager::moved, this, [this] { autosave_.start(); });

    PlaylistView* v = view();
    connect(v, &PlaylistView::entryActivated, this, [this](int entryId) { player_->playEntry(playlist(), entryId); });
    connect(v, &PlaylistView::removeRequested, this, &MainWindow::removeSelected);
    connect(v, &PlaylistView::moveRequested, this, &MainWindow::moveSelection);
    connect(v, &QWidget::customContextMenuRequested, this, &MainWindow::showContextMenu);
    connect(v->horizontalHeader(), &QHeaderView::sectionClicked, this, &MainWindow::onHeaderClicked);
}

// ======================================================================
// tabovi / plejliste
// ======================================================================

void MainWindow::onActivePlaylist(const PlaylistPtr& active) {
    if (home_) area->modelFor(active)->setListening(home_->data());
    disconnect(unwatch_);
    watched_ = active;
    std::weak_ptr<Playlist> weak = active;
    unwatch_ = connect(active.get(), &Playlist::stateChanged, this, [this, weak] {
        if (PlaylistPtr p = weak.lock()) onPlaylistState(p);
    });
    lastSort_.reset();
    onPlaylistState(active);
    if (metadata_ != nullptr) {
        TrackList tracks;
        for (const PlaylistEntry& e : active->entries()) tracks.append(e.track);
        metadata_->request(tracks, true);   // prikazana ima prednost
    }
}

void MainWindow::startMetadata() {
    if (metadata_ == nullptr) return;
    connect(metadata_, &MetadataService::tracksUpdated, this, [this](const TrackList& tracks) {
        updatedTracks_.append(tracks);
        refreshTimer_.start();
    });
    connect(metadata_, &MetadataService::progressChanged, this, [this](int remaining) {
        tagsLabel_->setVisible(remaining > 0);
        tagsLabel_->setText(QStringLiteral("Reading tags… %1").arg(remaining));
    });
    for (const PlaylistPtr& p : manager_->playlists()) watchContent(p);
    const PlaylistPtr active = playlist();
    auto tracksOf = [](const PlaylistPtr& p) {
        TrackList tracks;
        for (const PlaylistEntry& e : p->entries()) tracks.append(e.track);
        return tracks;
    };
    metadata_->request(tracksOf(active), true);
    for (const PlaylistPtr& p : manager_->playlists()) {
        if (p != active) metadata_->request(tracksOf(p));
    }
}

void MainWindow::watchContent(const PlaylistPtr& p) {
    if (metadata_ == nullptr || contentSubscriptions_.contains(p->id())) return;
    std::weak_ptr<Playlist> weak = p;
    contentSubscriptions_.insert(p->id(), connect(p.get(), &Playlist::contentChanged, this,
                                                  [this, weak](const PlaylistChange& change) {
                                                      if (PlaylistPtr locked = weak.lock()) requestInserted(locked, change);
                                                  }));
}

void MainWindow::requestInserted(const PlaylistPtr& p, const PlaylistChange& change) {
    if (metadata_ == nullptr) return;
    const EntryList& entries = p->entries();
    TrackList tracks;
    for (const ChangeOp& op : change.ops) {
        if (const auto* inserted = std::get_if<RowsInserted>(&op)) {
            for (int i = inserted->start; i < inserted->start + inserted->count && i < entries.size(); ++i) {
                tracks.append(entries.at(i).track);
            }
        }
    }
    if (!tracks.isEmpty()) metadata_->request(tracks, p == watched_);
}

void MainWindow::refreshAfterMetadata() {
    const TrackList tracks = std::exchange(updatedTracks_, {});
    area->refreshAll(tracks);
    if (watched_) onPlaylistState(watched_);
}

void MainWindow::onPlaylistState(const PlaylistPtr& p) {
    if (p != watched_) return;
    const PlaylistStats stats = p->stats();
    QStringList parts{plural(stats.trackCount, "track")};
    if (stats.durationMs) parts.append(formatMs(stats.durationMs) + (stats.unknownDurations ? QStringLiteral("+") : QString()));
    summaryLabel_->setText(parts.join(QStringLiteral("  ·  ")));
    updateEditActions();
    updateTransport();
    autosave_.start();
}

void MainWindow::updateEditActions() {
    const PlaylistHistory& history = playlist()->history();
    actUndo->setEnabled(history.canUndo());
    actRedo->setEnabled(history.canRedo());
    actUndo->setText((QStringLiteral("&Undo ") + history.undoLabel()).trimmed());
    actRedo->setText((QStringLiteral("&Redo ") + history.redoLabel()).trimmed());
    const bool hasEntries = !playlist()->isEmpty();
    for (QAction* a : {actClear, actReverse, actShuffleOrder, actRemoveDuplicates, actRemoveMissing, actSelectAll}) {
        a->setEnabled(hasEntries);
    }
}

PlaylistPtr MainWindow::newPlaylist(const QString& name) { return manager_->newPlaylist(name); }

bool MainWindow::isBlank(const Playlist& p) const { return p.isEmpty() && p.filePath().isEmpty() && !p.canUndo(); }

bool MainWindow::confirmClose(const PlaylistPtr& p) {
    // Prazna, nikad sačuvana plejlista se zatvara bez pitanja.
    if (!p->dirty() || (p->isEmpty() && p->filePath().isEmpty())) return true;
    manager_->setActive(p);
    const SaveChoice choice = dialogs_.askSaveChanges(this, *p);
    if (choice == SaveChoice::Save) return savePlaylist(p);
    return choice == SaveChoice::Discard;
}

bool MainWindow::closePlaylist(const PlaylistPtr& p, bool confirm) {
    if (!p || !manager_->contains(p)) return true;
    if (confirm && !confirmClose(p)) return false;
    cancelScansFor(p);
    manager_->remove(p);
    if (manager_->size() == 0) manager_->newPlaylist();
    return true;
}

void MainWindow::closeOtherPlaylists(const PlaylistPtr& keep) {
    const QList<PlaylistPtr> all = manager_->playlists();
    for (const PlaylistPtr& p : all) {
        if (p != keep && !closePlaylist(p)) break;
    }
    if (manager_->contains(keep)) manager_->setActive(keep);
}

void MainWindow::closeAllPlaylists() {
    const QList<PlaylistPtr> all = manager_->playlists();
    for (const PlaylistPtr& p : all) {
        if (!closePlaylist(p)) break;
    }
}

PlaylistPtr MainWindow::duplicatePlaylist(const PlaylistPtr& p) {
    PlaylistPtr copy = p->duplicate(manager_->uniqueName(p->name() + QStringLiteral(" (copy)")));
    return manager_->add(copy, manager_->indexOf(p) + 1);
}

void MainWindow::onPlaylistAdded(const PlaylistPtr& p) {
    watchContent(p);
    if (metadata_ != nullptr) {
        TrackList tracks;
        for (const PlaylistEntry& e : p->entries()) tracks.append(e.track);
        metadata_->request(tracks);
    }
    autosave_.start();
}

void MainWindow::onPlaylistRemoved(const PlaylistPtr& p) {
    auto it = contentSubscriptions_.find(p->id());
    if (it != contentSubscriptions_.end()) {
        // Plejlista koja svira i dalje dobija tagove za pesme koje se dodaju u red.
        if (p != player_->queue().playlist()) disconnect(it.value());
        contentSubscriptions_.erase(it);
    }
    autosave_.start();
}

void MainWindow::showTabMenu(const PlaylistPtr& p, const QPoint& pos) {
    QMenu menu(this);
    connect(menu.addAction(QStringLiteral("Rename")), &QAction::triggered, this, [this, p] { area->startRename(p); });
    connect(menu.addAction(QStringLiteral("Save")), &QAction::triggered, this, [this, p] { savePlaylist(p); });
    connect(menu.addAction(QStringLiteral("Save As…")), &QAction::triggered, this, [this, p] { savePlaylistAs(p); });
    connect(menu.addAction(QStringLiteral("Duplicate")), &QAction::triggered, this, [this, p] { duplicatePlaylist(p); });
    menu.addSeparator();
    QAction* clear = menu.addAction(QStringLiteral("Clear Playlist…"));
    clear->setEnabled(!p->isEmpty());
    connect(clear, &QAction::triggered, this, [this, p] { clearPlaylist(p); });
    menu.addSeparator();
    connect(menu.addAction(QStringLiteral("Close Playlist")), &QAction::triggered, this, [this, p] { closePlaylist(p); });
    QAction* others = menu.addAction(QStringLiteral("Close Other Playlists"));
    others->setEnabled(manager_->size() > 1);
    connect(others, &QAction::triggered, this, [this, p] { closeOtherPlaylists(p); });
    connect(menu.addAction(QStringLiteral("Close All Playlists")), &QAction::triggered, this,
            [this] { closeAllPlaylists(); });
    menu.exec(pos);
}

// ---- dodavanje ------------------------------------------------------------------------

ScanJob* MainWindow::addSources(const QStringList& sourcesIn, BeforeId beforeId, bool autostart, bool recursive,
                                PlaylistPtr target) {
    QStringList sources;
    for (const QString& s : sourcesIn) {
        if (!s.isEmpty()) sources.append(s);
    }
    if (sources.isEmpty()) return nullptr;
    if (!target) target = playlist();
    for (const QString& s : sources) {
        if (!s.contains(QStringLiteral("://"))) {
            const QFileInfo info(s);
            lastDir_ = info.isDir() ? info.absoluteFilePath() : info.absolutePath();
            break;
        }
    }
    auto* job = new ScanJob(sources, recursive, 250, 150, this);
    auto state = std::make_shared<ScanState>();
    state->job = job;
    state->playlist = target;
    state->anchor = beforeId;
    state->autostart = autostart;
    scans_.insert(job->jobId(), state);
    connect(job, &ScanJob::batchReady, this, [this, state](const TrackList& tracks) { onScanBatch(state, tracks); });
    connect(job, &ScanJob::progress, this, [this, state](int found) {
        state->found = found;
        updateScanStatus();
    });
    connect(job, &ScanJob::finished, this, [this, state](const ScanResult& result) { onScanFinished(state, result); });
    updateScanStatus();
    job->start();
    return job;
}

void MainWindow::onScanBatch(const std::shared_ptr<ScanState>& state, const TrackList& tracks) {
    const PlaylistPtr& target = state->playlist;
    if (!manager_->contains(target) || tracks.isEmpty()) return;
    std::optional<int> index;
    if (state->anchor && target->contains(*state->anchor)) index = target->indexOf(*state->anchor);
    const EntryList entries =
        target->addTracks(tracks, index, QStringLiteral("scan:%1").arg(state->job->jobId()));
    for (const PlaylistEntry& e : entries) state->added.append(e.entryId);
    if (state->autostart && !state->startedPlayback && !entries.isEmpty()) {
        state->startedPlayback = true;
        if (controller_->state() == PlaybackState::Stopped && !player_->current()) {
            player_->playEntry(target, entries.first().entryId);
        }
    }
}

void MainWindow::onScanFinished(const std::shared_ptr<ScanState>& state, const ScanResult& result) {
    scans_.remove(state->job->jobId());
    state->job->deleteLater();
    updateScanStatus();
    QString message;
    if (result.cancelled) {
        message = QStringLiteral("Adding cancelled after %1 file(s)").arg(state->added.size());
    } else {
        message = QStringLiteral("Added %1 file(s) to “%2”").arg(state->added.size()).arg(state->playlist->name());
        if (result.skipped) message += QStringLiteral(", skipped %1 unsupported").arg(result.skipped);
    }
    if (!result.errors.isEmpty()) {
        message += QStringLiteral(", %1 location(s) could not be read").arg(result.errors.size());
        for (const QString& error : result.errors) qCWarning(lcWindow, "add: %s", qUtf8Printable(error));
    }
    statusBar()->showMessage(message, 8000);
}

void MainWindow::updateScanStatus() {
    const bool running = !scans_.isEmpty();
    scanLabel_->setVisible(running);
    scanCancel_->setVisible(running);
    actCancelScan->setEnabled(running);
    if (running) {
        int found = 0;
        for (const auto& s : scans_) found += s->found;
        scanLabel_->setText(QStringLiteral("Adding… %1 file(s) found").arg(found));
    }
}

void MainWindow::cancelScans() {
    const auto states = scans_.values();
    for (const auto& s : states) s->job->cancel();
    for (const auto& s : states) s->job->wait();
}

void MainWindow::cancelScansFor(const PlaylistPtr& p) {
    const auto states = scans_.values();
    for (const auto& s : states) {
        if (s->playlist == p) {
            s->job->cancel();
            s->job->wait();
        }
    }
}

PlaylistPtr MainWindow::targetForAdding(bool newPlaylist_, const QString& name) {
    if (!newPlaylist_) return playlist();
    if (isBlank(*playlist())) {
        if (!name.isEmpty()) playlist()->rename(name);
        return playlist();
    }
    return newPlaylist(name);
}

void MainWindow::addFilesDialog(bool newPlaylist_) {
    const QStringList paths = dialogs_.chooseAudioFiles(this, lastDir_);
    if (!paths.isEmpty()) addSources(paths, std::nullopt, true, true, targetForAdding(newPlaylist_));
}

void MainWindow::addFolderDialog(bool recursive, bool newPlaylist_) {
    const QString folder = dialogs_.chooseFolder(this, lastDir_, recursive);
    if (folder.isEmpty()) return;
    const PlaylistPtr target = targetForAdding(newPlaylist_, QFileInfo(folder).fileName());
    addSources({folder}, std::nullopt, true, recursive, target);
}

void MainWindow::addUrlDialog() {
    const std::optional<QString> text = dialogs_.askUrl(this);
    if (!text || text->trimmed().isEmpty()) return;
    const QString source = urlToSource(QUrl::fromUserInput(text->trimmed()));
    if (source.isEmpty()) {
        warn(QStringLiteral("Add URL"), QStringLiteral("Unsupported address. Use http(s):// or a local file path."));
        return;
    }
    addSources({source});
}

// ---- uređivanje --------------------------------------------------------------------------

void MainWindow::removeSelected() {
    const QList<int> ids = view()->selectedEntryIds();
    if (ids.isEmpty()) return;
    view()->rememberRemovalRow();
    playlist()->removeEntries(ids);
}

void MainWindow::moveSelection(int direction) {
    const QList<int> ids = view()->selectedEntryIds();
    PlaylistFilterModel* rows = view()->rowsModel();
    if (ids.isEmpty() || rows == nullptr) return;
    QList<int> viewRows;
    for (int id : ids) viewRows.append(rows->viewRowOf(id));
    BeforeId before;
    if (direction < 0) {
        const int first = *std::min_element(viewRows.cbegin(), viewRows.cend());
        if (first <= 0) return;
        before = rows->beforeIdForViewRow(first - 1);
    } else {
        const int last = *std::max_element(viewRows.cbegin(), viewRows.cend());
        if (last >= rows->rowCount() - 1) return;
        before = rows->beforeIdForViewRow(last + 2);
    }
    playlist()->moveEntries(ids, before, QSet<int>(ids.cbegin(), ids.cend()));
}

void MainWindow::sort(SortField field, bool descending) {
    const QList<int> ids = view()->selectedEntryIds();
    playlist()->sort(field, descending, QSet<int>(ids.cbegin(), ids.cend()));
    lastSort_ = std::make_pair(field, descending);
}

void MainWindow::onHeaderClicked(int section) {
    if (section < 0 || section >= kColumnCount) return;
    const auto field = sortFieldFor(static_cast<Column>(section));
    if (!field) return;
    sort(*field, lastSort_ == std::make_pair(*field, false));
}

void MainWindow::removeDuplicates() {
    const int removed = playlist()->removeDuplicates();
    statusBar()->showMessage(QStringLiteral("Removed %1 duplicate(s)").arg(removed), 5000);
}

void MainWindow::removeMissing() {
    const PlaylistPtr p = playlist();
    TrackList tracks;
    for (const PlaylistEntry& e : p->entries()) tracks.append(e.track);
    const TrackList changed = refreshAvailability(tracks);
    if (!changed.isEmpty()) {
        QList<int> ids;
        for (const PlaylistEntry& e : p->entries()) {
            if (changed.contains(e.track)) ids.append(e.entryId);
        }
        area->refreshEntries(p, ids);
    }
    const int removed = p->removeUnavailable();
    statusBar()->showMessage(QStringLiteral("Removed %1 missing file(s)").arg(removed), 5000);
}

void MainWindow::clearPlaylist(const PlaylistPtr& p) {
    const int count = p->size();
    if (count && dialogs_.confirm(this, QStringLiteral("Clear Playlist"),
                                  QStringLiteral("Remove all %1 tracks from “%2”?\nYou can undo this with Ctrl+Z.")
                                      .arg(count)
                                      .arg(p->name()))) {
        p->clear();
    }
}

void MainWindow::onEntriesDropped(const PlaylistPtr& target, const QUuid& sourceId, const QList<int>& entryIds,
                                  BeforeId beforeId, bool copy) {
    const PlaylistPtr source = manager_->find(sourceId);
    if (!source) return;
    std::optional<int> index;
    if (beforeId && target->contains(*beforeId)) index = target->indexOf(*beforeId);
    if (source == target) {
        if (copy) {
            TrackList tracks;
            for (const PlaylistEntry& e : target->entriesByIds(entryIds)) tracks.append(e.track);
            target->addTracks(tracks, index);
        } else {
            target->moveEntries(entryIds, beforeId, QSet<int>(entryIds.cbegin(), entryIds.cend()));
        }
        return;
    }
    const EntryList entries = source->entriesByIds(entryIds);
    TrackList tracks;
    for (const PlaylistEntry& e : entries) tracks.append(e.track);
    const EntryList added = target->addTracks(tracks, index);
    if (!copy && !added.isEmpty()) {
        QList<int> ids;
        for (const PlaylistEntry& e : entries) ids.append(e.entryId);
        source->removeEntries(ids);
    }
    statusBar()->showMessage(QStringLiteral("%1 %2 track(s) to “%3”")
                                 .arg(copy ? QStringLiteral("Copied") : QStringLiteral("Moved"))
                                 .arg(added.size())
                                 .arg(target->name()),
                             5000);
}

void MainWindow::onTracksDropped(const PlaylistPtr& target, const QList<DraggedTrack>& tracks, BeforeId beforeId) {
    // Pesme ili stanice prevučene iz drugog dela aplikacije (npr. Radio Finder), sa naslovima.
    std::optional<int> index;
    if (beforeId && target->contains(*beforeId)) index = target->indexOf(*beforeId);
    TrackList fresh;
    for (const DraggedTrack& t : tracks) {
        TrackPtr track = Track::fromUri(t.uri);
        track->title = t.title;
        track->artist = t.artist;
        fresh.append(track);
    }
    const EntryList added = target->addTracks(fresh, index);
    if (added.isEmpty()) return;
    if (target == playlist()) {
        QSet<int> ids;
        for (const PlaylistEntry& e : added) ids.insert(e.entryId);
        view()->selectEntries(ids);
    }
    const QString what = added.size() == 1 && !tracks.first().title.isEmpty()
                             ? QStringLiteral("“%1”").arg(tracks.first().title)
                             : QStringLiteral("%1 item(s)").arg(added.size());
    statusBar()->showMessage(QStringLiteral("Added %1 to “%2”").arg(what, target->name()), 5000);
}

// ---- otvaranje i čuvanje ----------------------------------------------------------------

void MainWindow::openPlaylistDialog() {
    const QString path = dialogs_.choosePlaylistFile(this, lastDir_);
    if (!path.isEmpty()) openPlaylist(path);
}

PlaylistPtr MainWindow::openPlaylist(const QString& path) {
    if (PlaylistPtr existing = manager_->findByPath(path)) {
        manager_->setActive(existing);
        return existing;
    }
    PlaylistPtr opened;
    try {
        opened = loadPlaylist(path);
    } catch (const std::exception& error) {
        warn(QStringLiteral("Open Playlist"),
             QStringLiteral("Cannot open %1:\n%2").arg(QFileInfo(path).fileName(), QString::fromUtf8(error.what())));
        return nullptr;
    }
    lastDir_ = QFileInfo(path).absolutePath();
    const PlaylistPtr current = playlist();
    if (isBlank(*current)) {
        const int index = manager_->indexOf(current);
        manager_->add(opened, index);
        manager_->remove(current);
    } else {
        manager_->add(opened, manager_->indexOf(current) + 1);
    }
    int missing = 0;
    for (const PlaylistEntry& e : opened->entries()) missing += !e.track->available;
    QString message = QStringLiteral("Opened %1: %2 track(s)").arg(QFileInfo(path).fileName()).arg(opened->size());
    if (missing) message += QStringLiteral(", %1 missing").arg(missing);
    statusBar()->showMessage(message, 8000);
    return opened;
}

bool MainWindow::savePlaylist(const PlaylistPtr& p) {
    if (p->filePath().isEmpty()) return savePlaylistAs(p);
    return writePlaylist(p, {}, std::nullopt);
}

bool MainWindow::savePlaylistAs(const PlaylistPtr& p) {
    const auto choice = dialogs_.chooseSavePath(this, *p, lastDir_);
    if (!choice) return false;
    const auto& [path, format] = *choice;
    if (p->filePath().isEmpty()) p->rename(QFileInfo(path).completeBaseName());
    return writePlaylist(p, path, format);
}

bool MainWindow::writePlaylist(const PlaylistPtr& p, const QString& path, std::optional<PlaylistFormat> format) {
    QString target;
    try {
        target = aw::savePlaylist(*p, path, format);
    } catch (const std::exception& error) {
        warn(QStringLiteral("Save Playlist"),
             QStringLiteral("Cannot save “%1”:\n%2").arg(p->name(), QString::fromLocal8Bit(error.what())));
        return false;
    }
    lastDir_ = QFileInfo(target).absolutePath();
    statusBar()->showMessage(QStringLiteral("Saved %1").arg(target), 5000);
    return true;
}

void MainWindow::saveSession() {
    std::optional<std::pair<PlaylistPtr, int>> currentRef;
    if (const auto current = player_->current()) currentRef = std::make_pair(current->first, current->second.entryId);
    try {
        session_->save(manager_->playlists(), manager_->activeIndex(), currentRef);
    } catch (const std::exception& error) {
        qCCritical(lcWindow, "cannot save session: %s", error.what());
    }
}

// ---- reprodukcija ------------------------------------------------------------------------

void MainWindow::playPause() { player_->togglePlayPause([this] { return fallbackTarget(); }); }

std::optional<PlayTarget> MainWindow::fallbackTarget() const {
    const PlaylistPtr p = playlist();
    std::optional<int> entryId = view()->currentEntryId();
    if (!entryId && !p->isEmpty()) entryId = p->at(0).entryId;
    if (!entryId) return std::nullopt;
    return PlayTarget{p, *entryId};
}

void MainWindow::playSelected() {
    const QList<int> ids = view()->selectedEntryIds();
    if (ids.size() > 1) {
        player_->playSelection(playlist(), ids);
    } else if (const auto entryId = view()->currentEntryId()) {
        player_->playEntry(playlist(), *entryId);
    }
}

void MainWindow::playNextSelected() {
    const QList<int> ids = view()->selectedEntryIds();
    if (ids.isEmpty()) return;
    player_->playNext(playlist(), ids);
    statusBar()->showMessage(QStringLiteral("%1 track(s) will play next").arg(ids.size()), 4000);
}

void MainWindow::queueSelected() {
    const QList<int> ids = view()->selectedEntryIds();
    if (ids.isEmpty()) return;
    player_->addToQueue(playlist(), ids);
    statusBar()->showMessage(QStringLiteral("Added %1 track(s) to the queue").arg(ids.size()), 4000);
}

void MainWindow::applySavedModes() {
    player_->setShuffle(config_->playback.shuffle);
    player_->setRepeat(repeatModeFromName(config_->playback.repeat));
    onQueueChanged();
}

void MainWindow::onQueueChanged() {
    const PlaybackQueue& queue = player_->queue();
    // Shuffle/Repeat se pamte odavde, pa važi i kad ih promeni nešto drugo (npr. MPRIS).
    config_->playback.shuffle = queue.shuffle();
    config_->playback.repeat = repeatModeName(queue.repeat());
    playerBar->updateModes(queue.shuffle(), repeatModeName(queue.repeat()));
    if (QAction* action = repeatActions.value(queue.repeat())) action->setChecked(true);
    area->setQueuePositions(queue.queuePositions());
    updateTransport();
}

void MainWindow::showPlaying() {
    const auto current = player_->current();
    if (!current) return;
    const auto& [p, entry] = *current;
    if (!manager_->contains(p)) return;
    manager_->setActive(p);
    PlaylistFilterModel* rows = view()->rowsModel();
    if (rows != nullptr && rows->viewRowOf(entry.entryId) < 0) area->clearFilter(p);   // pesma je skrivena filterom
    view()->selectEntries({entry.entryId});
}

void MainWindow::moveCursor(int delta) {
    PlaylistView* v = view();
    QAbstractItemModel* model = v->model();
    const int rows = model != nullptr ? model->rowCount() : 0;
    if (rows == 0) return;
    const QModelIndex current = v->currentIndex();
    const int row = current.isValid() ? current.row() + delta : (delta > 0 ? 0 : rows - 1);
    const QModelIndex index = model->index(std::clamp(row, 0, rows - 1), current.isValid() ? current.column() : 1);
    if (QItemSelectionModel* selection = v->selectionModel()) {
        selection->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    }
    v->scrollTo(index);
}

void MainWindow::switchPlaylist(int delta) {
    const QList<PlaylistPtr>& all = manager_->playlists();
    if (all.size() < 2) return;
    const int index = std::max(0, static_cast<int>(all.indexOf(playlist())));
    const int size = static_cast<int>(all.size());
    manager_->setActive(all.at(((index + delta) % size + size) % size));
}

void MainWindow::onCurrentEntry(const PlaylistPtr& p, int entryId) {
    area->setPlaying(p, p ? std::optional<int>(entryId) : std::nullopt);
    if (config_->playlist.followPlaying && p && p == playlist()) view()->scrollToEntry(entryId);
    updateTransport();
    autosave_.start();
}

void MainWindow::onEntryUpdated(const PlaylistPtr& p, int entryId) {
    if (p->contains(entryId)) area->searchIndex().invalidate({p->entry(entryId).track});
    area->refreshEntries(p, {entryId});
    if (p == playlist()) onPlaylistState(p);
}

void MainWindow::updateTransport() {
    const PlaybackState state = controller_->state();
    const bool hasCurrent = player_->current().has_value();
    transport.stop->setEnabled(state != PlaybackState::Stopped);
    transport.playPause->setEnabled(state != PlaybackState::Stopped || hasCurrent || !playlist()->isEmpty());
    transport.next->setEnabled(player_->queue().peekNext(false).has_value());
    transport.previous->setEnabled(hasCurrent);
}

void MainWindow::showContextMenu(const QPoint& pos) {
    const bool hasSelection = !view()->selectedEntryIds().isEmpty();
    QMenu menu(this);
    const QList<QAction*> rowActions{actPlaySelected, actPlayNext, actAddToQueue, actRemove,
                                     actMoveUp,       actMoveDown, actShowInFolder, actTrackInfo};
    for (QAction* a : {actPlaySelected, actPlayNext, actAddToQueue}) menu.addAction(a);
    menu.addSeparator();
    menu.addAction(actRemove);
    menu.addAction(actMoveUp);
    menu.addAction(actMoveDown);
    menu.addSeparator();
    const auto hit = view()->indexAt(pos);
    const auto id = hit.isValid() ? std::optional<int>(hit.data(kEntryIdRole).toInt()) : view()->currentEntryId();
    if (home_ && id && playlist()->contains(*id)) {
        const auto track = playlist()->entry(*id).track;
        const auto stats = home_->data()->stats(track->uri);
        menu.addAction(stats.favorite ? QStringLiteral("♥ Remove from Favorites") : QStringLiteral("♡ Add to Favorites"),
                       this, [this, track, stats] { home_->markTrack(*track, !stats.favorite, stats.rating); });
        auto* rate = menu.addMenu(QStringLiteral("Rating"));
        for (int stars = 5; stars >= 0; --stars) {
            auto* action = rate->addAction(stars ? QString(stars, u'★') : QStringLiteral("Unrated"), this,
                [this, track, stats, stars] { home_->markTrack(*track, stats.favorite, stars); });
            action->setCheckable(true);
            action->setChecked(stars == stats.rating);
        }
        menu.addSeparator();
    }
    menu.addAction(actTrackInfo);
    menu.addAction(actEditTags);
    menu.addAction(actShowInFolder);
    menu.addSeparator();
    menu.addAction(actSelectAll);
    for (QAction* a : rowActions) a->setEnabled(hasSelection);
    menu.exec(view()->viewport()->mapToGlobal(pos));
    for (QAction* a : rowActions) a->setEnabled(true);
}

void MainWindow::showInFileManager() {
    const auto entryId = view()->currentEntryId();
    if (!entryId || !playlist()->contains(*entryId)) return;
    const TrackPtr& track = playlist()->entry(*entryId).track;
    if (!track->isStream()) QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(track->uri).absolutePath()));
}

// ---- reakcije na kontroler ------------------------------------------------------------------

void MainWindow::onState(PlaybackState state) {
    stateLabel_->setText(stateText(state));
    updateTransport();
}

QString MainWindow::playingName(const QString& uri) const {
    // Naslov iz plejliste za pesmu koja svira (za radio: ime stanice).
    const auto current = player_->current();
    if (current && current->second.track->uri == uri && !current->second.track->title.isEmpty()) {
        return current->second.track->title;
    }
    return {};
}

void MainWindow::onTrack(const EngineTrackInfo& info) {
    updateWindowTitle();
    formatLabel_->setText(describeFormat(info.format));
}

void MainWindow::updateWindowTitle() {
    const auto& info = controller_->track();
    if (!info) {
        setWindowTitle(kAppTitle);
        return;
    }
    const QString title = displayTitle(*info, controller_->streamTitle(), playingName(info->uri));
    setWindowTitle(QStringLiteral("%1 — %2").arg(title, kAppTitle));
}

void MainWindow::onReconnecting(int attempt, const QString& reason) {
    if (attempt == 0) {
        statusBar()->showMessage(QStringLiteral("Connection restored"), 4000);
    } else {
        statusBar()->showMessage(QStringLiteral("Connection lost (%1). Reconnecting, attempt %2…").arg(reason).arg(attempt),
                                 20'000);
    }
}

void MainWindow::onError(const QString& uri, const QString& message) {
    const QString where = !uri.isEmpty() && !uri.contains(QStringLiteral("://")) ? QFileInfo(uri).fileName() : uri;
    const QString text = where.isEmpty() ? QStringLiteral("Audio output: %1").arg(message)
                                         : QStringLiteral("Cannot play %1: %2").arg(where, message);
    statusBar()->showMessage(text, 10'000);
}

void MainWindow::updateDeviceLabel() {
    deviceLabel_->setText(QStringLiteral("%1 · %2").arg(controller_->backendName(), controller_->deviceName()));
}

void MainWindow::populateDeviceMenu() {
    QMenu* menu = deviceMenu;
    menu->clear();
    auto* group = new QActionGroup(menu);
    group->setExclusive(true);
    const QString selected = config_->playback.outputDevice;
    auto add = [&](const QString& label, const QString& name) {
        QAction* action = menu->addAction(label);
        action->setCheckable(true);
        action->setChecked(name == selected);
        action->setActionGroup(group);
        connect(action, &QAction::triggered, this, [this, name] { selectOutputDevice(name); });
    };
    add(QStringLiteral("System Default"), QString());
    const QList<OutputDevice> devices = controller_->devices();
    if (!devices.isEmpty()) menu->addSeparator();
    for (const OutputDevice& d : devices) add(d.name + (d.isDefault ? QStringLiteral("  (default)") : QString()), d.name);
}

void MainWindow::selectOutputDevice(const QString& name) {
    config_->playback.outputDevice = name;
    controller_->setOutputDevice(name);
}

// ======================================================================
// teme
// ======================================================================

void MainWindow::populateThemeMenu(bool reload) {
    // Lista tema sa oznakom aktivne; korisničke teme se ponovo čitaju pri svakom otvaranju.
    if (themes_ == nullptr || themeMenu == nullptr) return;
    if (reload) themes_->reload();
    QMenu* menu = themeMenu;
    menu->clear();
    auto* group = new QActionGroup(menu);
    const QString current = themes_->current() ? themes_->current()->id : QString();
    bool userStarted = false;
    for (const ThemePtr& theme : themes_->themes()) {
        if (!theme->builtin && !userStarted) {
            menu->addSeparator();
            userStarted = true;
        }
        QAction* action = menu->addAction(theme->name);
        action->setCheckable(true);
        action->setChecked(theme->id == current);
        action->setActionGroup(group);
        action->setData(theme->id);
        const QString id = theme->id;
        connect(action, &QAction::triggered, this, [this, id] { setTheme(id); });
    }
    menu->addSeparator();
    connect(menu->addAction(QStringLiteral("Open Themes Folder")), &QAction::triggered, this, &MainWindow::openThemesFolder);
    if (!themes_->errors().isEmpty()) {
        QAction* broken = menu->addAction(QStringLiteral("%1 theme file(s) could not be loaded").arg(themes_->errors().size()));
        broken->setEnabled(false);
        broken->setToolTip(themes_->errors().join(u'\n'));
    }
}

void MainWindow::setTheme(const QString& id) {
    if (themes_ != nullptr) themes_->apply(id);
}

void MainWindow::openThemesFolder() {
    if (themes_ == nullptr || themes_->userDir().isEmpty()) return;
    const QString directory = themes_->userDir();
    if (!QDir().mkpath(directory)) {
        statusBar()->showMessage(QStringLiteral("Cannot create %1").arg(directory), 5000);
        return;
    }
    QDesktopServices::openUrl(QUrl::fromLocalFile(directory));
}

void MainWindow::onThemeChanged(const ThemePtr& theme) {
    // Nova tema: SVG ikone se ponovo boje, a liste se iscrtavaju novim bojama.
    icons_->clear();
    for (const auto& [action, name] : actionIcons_) action->setIcon(icon(name));
    playerBar->applyTheme(theme.get());
    applyCaptionColors();
    applyThemedIcon(theme);
    area->setNewButtonIcon(icon(QStringLiteral("plus")));
    applyRadioStyle();
    area->view->viewport()->update();
    upNext->refresh();
    if (theme && themes_ != nullptr && !themes_->previewing()) {
        config_->appearance.theme = theme->id;
        // Naslovne trake ostalih prozora (labwc/Openbox) prate temu, ako je to uključeno.
        if (config_->window.wmThemeSync) {
            QString error;
            if (!writeWmTheme(&error).isEmpty()) {
                wmtheme::reloadLabwc();
            } else {
                statusBar()->showMessage(QStringLiteral("Window manager theme: %1").arg(error), 5000);
            }
        }
    }
}

QString MainWindow::wmThemesDir() const {
    return wmThemesDir_.isEmpty() ? wmtheme::defaultThemesDir() : wmThemesDir_;
}

QString MainWindow::writeWmTheme(QString* error) {
    if (themes_ == nullptr || !themes_->current()) {
        if (error != nullptr) *error = QStringLiteral("No theme");
        return {};
    }
    return wmtheme::write(*themes_->current(), wmThemesDir(), error);
}

void MainWindow::applyCaptionColors() {
    // Naslovna traka: classic ima tekst plejera na gradijentu (prigušen kad prozor nije aktivan),
    // modern običan tekst prozora.
    if (titleBar == nullptr) return;
    QColor active = palette().color(QPalette::WindowText);
    QColor inactive = active;
    if (themes_ != nullptr && themes_->current() && titleBar->style() == TitleBar::Style::Classic) {
        active = themes_->color(QStringLiteral("player_text"));
        inactive = themes_->color(QStringLiteral("text_muted"));
    }
    titleBar->setCaptionColors(active, inactive);
}

void MainWindow::applyRadioStyle() {
    // Radio tab i oznaka LIVE u boji `radio` iz teme (bez teme: boja upozorenja iz palete stila).
    QColor color(0xf5, 0x9e, 0x0b);
    if (themes_ != nullptr && themes_->current()) color = themes_->color(QStringLiteral("radio"));
    const QIcon radio = icons_->icon(QStringLiteral("radio"), color);
    area->tabBar->setRadioStyle(color, radio);
    area->view->setRadioStyle(color, radio);
}

void MainWindow::applyThemedIcon(const ThemePtr& theme) {
    // Ikonica aplikacije u bojama teme (prozor, naslovna traka, dijalozi, ikona u traci).
    if (!theme) return;
    const QIcon themed = themedAppIcon(theme->color(QStringLiteral("accent_alt")).toQColor(),
                                       theme->color(QStringLiteral("accent")).toQColor(),
                                       theme->color(QStringLiteral("on_accent")).toQColor());
    setWindowIcon(themed);
    QApplication::setWindowIcon(themed);
    if (titleBar != nullptr) titleBar->setLogo(themed);
    if (tray != nullptr) tray->setIcon(themed);
}

// ======================================================================
// naslovna traka i prozor bez okvira
// ======================================================================

void MainWindow::buildTitleBar() {
    titleBar = new TitleBar(this, menuBar(), [this](const QString& name, const QColor& color) {
        return icons_->icon(name, color.isValid() ? color : palette().color(QPalette::WindowText));
    });
    // Traka alata na vrhu prozora: ide preko cele širine, iznad plejera i panela Up Next.
    titleBarHost_ = new QToolBar(this);
    titleBarHost_->setObjectName(QStringLiteral("titleBarHost"));
    titleBarHost_->setMovable(false);
    titleBarHost_->setFloatable(false);
    titleBarHost_->setContextMenuPolicy(Qt::PreventContextMenu);
    titleBarHost_->toggleViewAction()->setVisible(false);
    titleBarHost_->addWidget(titleBar);
    addToolBar(Qt::TopToolBarArea, titleBarHost_);
    titleBar->setLogo(windowIcon().isNull() ? appIcon() : windowIcon());
}

void MainWindow::applyTitleBar() {
    const bool custom = config_->window.customTitleBar;
    const bool visible = isVisible();
    titleBar->setStyle(TitleBar::styleFromName(config_->window.titleBarStyle));
    titleBar->setMenuBarAlwaysVisible(config_->window.showMenuBar);
    titleBar->setMenuButtonVisible(config_->window.menuButton);
    // „Always Show Menu Bar“ ima smisla samo uz classic traku (modern ima menije u traci, okvir radne površine traku menija).
    actMenuBar->setVisible(custom && titleBar->style() == TitleBar::Style::Classic);
    applyCaptionColors();
    titleBarHost_->setVisible(custom);
    menuBar()->setVisible(!custom);
    if (windowFlags().testFlag(Qt::FramelessWindowHint) != custom) {
        setWindowFlag(Qt::FramelessWindowHint, custom);
        if (visible) show();   // promena zastavica sakrije prozor
    }
    if (custom) {
        qApp->installEventFilter(this);
    } else {
        qApp->removeEventFilter(this);
        if (edgeCursor_) unsetCursor();
        edgeCursor_ = false;
    }
    const int border = custom && !isMaximized() && !isFullScreen() ? 1 : 0;
    setContentsMargins(border, border, border, border);
    update();
}

Qt::Edges MainWindow::edgesAt(const QPoint& position) const {
    constexpr int kMargin = 6;
    Qt::Edges edges;
    if (isMaximized() || isFullScreen()) return edges;
    if (position.x() < kMargin) edges |= Qt::LeftEdge;
    if (position.x() >= width() - kMargin) edges |= Qt::RightEdge;
    if (position.y() < kMargin) edges |= Qt::TopEdge;
    if (position.y() >= height() - kMargin) edges |= Qt::BottomEdge;
    return edges;
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event) {
    const QEvent::Type type = event->type();
    if ((type != QEvent::MouseMove && type != QEvent::MouseButtonPress) || !watched->isWidgetType() ||
        !customTitleBar()) {
        return QMainWindow::eventFilter(watched, event);
    }
    auto* widget = static_cast<QWidget*>(watched);
    if (widget->window() != this) return QMainWindow::eventFilter(watched, event);
    auto* mouse = static_cast<QMouseEvent*>(event);
    const Qt::Edges edges = edgesAt(mapFromGlobal(mouse->globalPosition().toPoint()));
    if (type == QEvent::MouseMove && mouse->buttons() == Qt::NoButton) {
        if (edges) {
            Qt::CursorShape shape = Qt::SizeHorCursor;
            if (edges == (Qt::LeftEdge | Qt::TopEdge) || edges == (Qt::RightEdge | Qt::BottomEdge)) {
                shape = Qt::SizeFDiagCursor;
            } else if (edges == (Qt::RightEdge | Qt::TopEdge) || edges == (Qt::LeftEdge | Qt::BottomEdge)) {
                shape = Qt::SizeBDiagCursor;
            } else if (edges & (Qt::TopEdge | Qt::BottomEdge)) {
                shape = Qt::SizeVerCursor;
            }
            setCursor(shape);
            edgeCursor_ = true;
        } else if (edgeCursor_) {
            unsetCursor();
            edgeCursor_ = false;
        }
    } else if (type == QEvent::MouseButtonPress && mouse->button() == Qt::LeftButton && edges) {
        if (QWindow* handle = windowHandle(); handle != nullptr && handle->startSystemResize(edges)) return true;
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::changeEvent(QEvent* event) {
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange && titleBarHost_ != nullptr) {
        const int border = customTitleBar() && !isMaximized() && !isFullScreen() ? 1 : 0;
        setContentsMargins(border, border, border, border);
    }
}

void MainWindow::paintEvent(QPaintEvent* event) {
    QMainWindow::paintEvent(event);
    if (contentsMargins().left() <= 0) return;
    // Tanka ivica prozora bez okvira (inače se tamna tema stapa sa tamnom pozadinom).
    QPainter painter(this);
    painter.setPen(palette().color(QPalette::Mid));
    painter.drawRect(rect().adjusted(0, 0, -1, -1));
}

// ======================================================================
// ostalo
// ======================================================================

void MainWindow::openFromOtherInstance(const QStringList& sources) {
    showWindow();
    if (!sources.isEmpty()) addSources(sources);
}

void MainWindow::showWindow() {
    if (isMinimized()) showNormal();
    show();
    raise();
    activateWindow();
}

void MainWindow::editSelectedTags(const TrackList& tracks) {
    QStringList paths;
    QSet<QString> seen;
    for (const auto& track : tracks) {
        if (track->isStream() || seen.contains(track->uri)) continue;
        seen.insert(track->uri);
        paths.append(track->uri);
    }
    if (paths.isEmpty()) {
        dialogs_.warning(this, QStringLiteral("Tag Editor"), QStringLiteral("Select one or more local audio files."));
        return;
    }
    const auto changes = editAudioFiles(this, paths);
    if (changes.isEmpty()) return;
    TrackList updated;
    for (const auto& p : manager_->playlists()) {
        for (const auto& entry : p->entries()) {
            const auto& track = entry.track;
            const auto found = changes.constFind(track->uri);
            if (found == changes.cend()) continue;
            auto replacement = Track::fromUri(track->uri);
            applyTags(*replacement, *found);
            *track = *replacement;
            updated.append(track);
        }
    }
    area->refreshAll(updated);
    for (auto it = changes.cbegin(); it != changes.cend(); ++it) {
        if (covers_) covers_->invalidate(it.key());
        if (libraryCovers_ && libraryCovers_ != covers_) libraryCovers_->invalidate(it.key());
    }
    if (library_) library_->rescan();
    statusBar()->showMessage(QStringLiteral("Updated %1 files").arg(changes.size()), 5000);
}

void MainWindow::showTrackInfo(std::optional<int> entryId) {
    // Track Info za pesmu pod kursorom (ili datu); za pesmu koja svira i podaci iz engine-a.
    const PlaylistPtr p = playlist();
    if (!entryId) entryId = view()->currentEntryId();
    if (!entryId || !p->contains(*entryId)) {
        const QList<int> selected = view()->selectedEntryIds();
        if (selected.isEmpty()) return;
        entryId = selected.first();
    }
    const TrackPtr track = p->entry(*entryId).track;
    const auto current = player_->current();
    const bool playing = current && current->first == p && current->second.entryId == *entryId;
    std::optional<EngineTrackInfo> live;
    if (playing && controller_->state() != PlaybackState::Stopped) live = controller_->track();
    CoverRequest cover;
    if (covers_ != nullptr) {
        cover = [this](const QString& uri, std::function<void(const QImage&)> deliver) { requestCover(uri, std::move(deliver)); };
    }
    TrackInfoDialog dialog(track, live, live ? controller_->streamTitle() : QString(), cover, this);
    dialogs_.exec(&dialog);
}

void MainWindow::requestCover(const QString& uri, std::function<void(const QImage&)> deliver) {
    if (covers_ == nullptr) return;
    auto connection = std::make_shared<QMetaObject::Connection>();
    *connection = connect(covers_, &CoverLoader::coverReady, this,
                          [uri, deliver, connection](const QString& coverUri, const QImage& image) {
                              if (coverUri != uri) return;
                              QObject::disconnect(*connection);
                              deliver(image);
                          });
    covers_->request(uri);
}

void MainWindow::runRemoteCommand(const QString& command) {
    const PlaybackState state = controller_->state();
    if (command == u"show") {
        openFromOtherInstance({});
    } else if (command == u"play-pause" || (command == u"play" && state != PlaybackState::Playing)) {
        playPause();
    } else if (command == u"pause" && state == PlaybackState::Playing) {
        controller_->pause();
    } else if (command == u"stop") {
        player_->stop();
    } else if (command == u"next") {
        player_->next();
    } else if (command == u"previous") {
        player_->previous();
    }
}

void MainWindow::showShortcuts() {
    ShortcutsDialog dialog(collectShortcuts(menuBar()), extraShortcuts(), this);
    dialogs_.exec(&dialog);
}

AboutInfo MainWindow::aboutInfo() const {
    AboutInfo info;
    info.version = QStringLiteral(AW_VERSION);
    info.backend = controller_->backendName();
    info.icon = windowIcon().isNull() ? appIcon() : windowIcon();
    // Zaglavlje u bojama ikonice aplikacije (prati temu), kao što je PyQt6 verzija imala svoj gradijent.
    if (themes_ != nullptr && themes_->current()) {
        info.from = themes_->color(QStringLiteral("accent_alt"));
        info.to = themes_->color(QStringLiteral("accent"));
        info.ink = themes_->color(QStringLiteral("on_accent"));
    }
    return info;
}

void MainWindow::showAbout() {
    AboutDialog dialog(aboutInfo(), this);
    dialogs_.exec(&dialog);
}

void MainWindow::onLibrarySearch(const QString& text) {
    if (librarySearch_ == nullptr) {
        statusBar()->showMessage(QStringLiteral("Library search is not available"), 4000);
        return;
    }
    if (!text.trimmed().isEmpty()) librarySearch_->search(text);
}

void MainWindow::onLibraryResults(const QString& text, const LibraryResults& results) {
    // Rezultati idu u privremeni tab „Library Search“ (ne čuva se i zatvara se bez pitanja).
    PlaylistPtr results_ = resultsPlaylist_.lock();
    if (!results_ || !manager_->contains(results_)) {
        PlaylistOptions options;
        options.transient = true;
        results_ = Playlist::create(QStringLiteral("Library Search"), options);
        resultsPlaylist_ = results_;
        manager_->add(results_, manager_->indexOf(playlist()) + 1);
    }
    TrackList tracks;
    tracks.reserve(results.size());
    for (const auto& [path, data] : results) {
        TrackPtr track = Track::fromUri(path);
        applyTags(*track, data);
        tracks.append(track);
    }
    results_->replaceTracks(tracks, QStringLiteral("Search “%1”").arg(text));
    if (manager_->active() != results_) manager_->setActive(results_);
    statusBar()->showMessage(QStringLiteral("Library: %1 match(es) for “%2”").arg(tracks.size()).arg(text), 5000);
}

void MainWindow::warn(const QString& title, const QString& text) {
    if (dialogs_.warning) dialogs_.warning(this, title, text);
}

// ---- podešavanja koja se menjaju u Preferences --------------------------------------------------

void MainWindow::applyStepSettings() {
    // Tekst stavki menija prati korake iz podešavanja.
    const int seconds = config_->playback.seekStep;
    actForward->setText(QStringLiteral("Seek &Forward %1 s").arg(seconds));
    actBack->setText(QStringLiteral("Seek &Back %1 s").arg(seconds));
    const int percent = config_->playback.volumeStep;
    actVolUp->setText(QStringLiteral("Volume &Up %1 %").arg(percent));
    actVolDown->setText(QStringLiteral("Volume &Down %1 %").arg(percent));
}

void MainWindow::applyAudioSettings() {
    const AudioSettings& a = config_->audio;
    controller_->setReplayGain(ReplayGainOptions{a.replayGainMode, a.replayGainPreampDb, a.replayGainUntaggedDb,
                                                 a.replayGainPreventClipping});
    controller_->setCrossfade(CrossfadeOptions{a.crossfade, a.crossfadeSeconds, a.crossfadeManualMs, a.crossfadeSameAlbum});
}

void MainWindow::applySeekBarSettings() { playerBar->applySeekBar(config_->appearance, waveforms_); }

// ---- biblioteka ---------------------------------------------------------------------------------

void MainWindow::showLibrary(bool show) {
    if (!libraryView) return;
    centralStack->setCurrentWidget(show ? static_cast<QWidget*>(libraryView) : static_cast<QWidget*>(area));
    if (actLibrary && actLibrary->isChecked() != show) actLibrary->setChecked(show);
    if (show) libraryView->setFocus();
    else view()->setFocus();
}

bool MainWindow::libraryShown() const { return libraryView && centralStack->currentWidget() == libraryView; }

void MainWindow::applyLibraryFolders() {
    if (library_) library_->setFolders(config_->library.folders, true);
}

void MainWindow::addLibraryFolder() {
    QString start = lastDir_;
    const QString music = QDir::homePath() + QStringLiteral("/Music");
    if (config_->library.folders.isEmpty() && QDir(music).exists()) start = music;
    const QString folder = dialogs_.chooseFolder(this, start, true);
    if (folder.isEmpty()) return;
    const QString clean = QDir::cleanPath(folder);
    if (!config_->library.folders.contains(clean)) config_->library.folders.append(clean);
    applyLibraryFolders();
    if (preferences_) preferences_->syncLibrary();
}

namespace {

// Plejlista u koju biblioteka pušta (pravi se jednom; korisnik je može preimenovati — tada nova).
PlaylistPtr libraryPlaylist(PlaylistManager* manager) {
    for (const PlaylistPtr& p : manager->playlists()) {
        if (p->name() == u"Library") return p;
    }
    return manager->newPlaylist(QStringLiteral("Library"), std::nullopt, false);
}

}  // namespace

void MainWindow::playFromLibrary(const TrackList& tracks, int start) {
    if (tracks.isEmpty()) return;
    const PlaylistPtr list = libraryPlaylist(manager_);
    list->replaceTracks(tracks, QStringLiteral("Play from Library"));
    start = std::clamp(start, 0, list->size() - 1);
    player_->playEntry(list, list->at(start).entryId);
}

void MainWindow::playNextFromLibrary(const TrackList& tracks) {
    if (tracks.isEmpty()) return;
    const auto now = player_->current();
    if (!now || controller_->state() == PlaybackState::Stopped) {
        playFromLibrary(tracks);
        return;
    }
    const PlaylistPtr list = now->first;
    const int at = list->indexOf(now->second.entryId);
    const EntryList added = list->addTracks(tracks, at >= 0 ? std::optional<int>(at + 1) : std::nullopt);
    QList<int> ids;
    for (const PlaylistEntry& e : added) ids.append(e.entryId);
    player_->playNext(list, ids);
    statusBar()->showMessage(QStringLiteral("%1 track(s) will play next").arg(ids.size()), 4000);
}

void MainWindow::addFromLibrary(const TrackList& tracks) {
    if (tracks.isEmpty()) return;
    const PlaylistPtr list = playlist();
    list->addTracks(tracks);
    statusBar()->showMessage(QStringLiteral("Added %1 track(s) to \u201c%2\u201d").arg(tracks.size()).arg(list->name()), 4000);
}

void MainWindow::newPlaylistFromLibrary(const QString& name, const TrackList& tracks) {
    if (tracks.isEmpty()) return;
    const PlaylistPtr list = manager_->newPlaylist(name, std::nullopt, true);
    list->addTracks(tracks);
    showLibrary(false);
}

void MainWindow::applyPlaylistFont() {
    QFont listFont = font();
    if (config_->playlist.fontSize > 0) listFont.setPointSize(config_->playlist.fontSize);
    view()->setListFont(listFont);
}

void MainWindow::applyColumnSettings() {
    // Kolone plejliste iz podešavanja (desni klik na zaglavlje; Preferences u fazi 3).
    const PlaylistSettings& settings = config_->playlist;
    view()->setCompact(settings.layout != u"columns");
    QList<Column> columns;
    for (const QString& key : settings.columns) {
        if (const auto c = columnFromKey(key)) columns.append(*c);
    }
    ColumnWidths widths;
    for (auto it = settings.columnWidths.cbegin(); it != settings.columnWidths.cend(); ++it) {
        if (const auto c = columnFromKey(it.key())) widths.insert(*c, it.value());
    }
    view()->setColumnLayout(columns, widths);
}

void MainWindow::storeColumnSettings() {
    const auto [columns, widths] = view()->columnLayout();
    QStringList keys;
    for (Column c : columns) keys.append(columnKey(c));
    QMap<QString, int> stored;
    for (auto it = widths.cbegin(); it != widths.cend(); ++it) stored.insert(columnKey(it.key()), it.value());
    config_->playlist.columns = keys;
    config_->playlist.columnWidths = stored;
}

void MainWindow::restoreGeometryFromConfig() {
    const WindowSettings& window = config_->window;
    if (!window.geometry.isEmpty()) restoreGeometry(QByteArray::fromBase64(window.geometry.toLatin1()));
    applyColumnSettings();
    applyStepSettings();
    applyPlaylistFont();
    connect(view(), &PlaylistView::columnsChanged, this, &MainWindow::storeColumnSettings);
    view()->setPreferencesAction(actChooseColumns);
}

// ---- prevlačenje na ostatak prozora (plejer, statusna traka) -------------------------------------

void MainWindow::dragEnterEvent(QDragEnterEvent* event) {
    const QMimeData* mime = event->mimeData();
    bool usable = false;
    if (mime != nullptr && mime->hasUrls()) {
        for (const QUrl& url : mime->urls()) usable = usable || !urlToSource(url).isEmpty();
    }
    if (usable) {
        event->acceptProposedAction();
    } else {
        event->ignore();
    }
}

void MainWindow::dropEvent(QDropEvent* event) {
    const QMimeData* mime = event->mimeData();
    if (mime == nullptr) return;
    QStringList sources;
    for (const QUrl& url : mime->urls()) {
        const QString source = urlToSource(url);
        if (!source.isEmpty()) sources.append(source);
    }
    if (!sources.isEmpty()) {
        addSources(sources);
        event->acceptProposedAction();
    }
}

// ---- zatvaranje -------------------------------------------------------------------------------

void MainWindow::quitApp() {
    // Izlaz iz aplikacije (i kad je uključeno „Close to Tray“).
    quitting_ = true;
    close();
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (!quitting_ && config_->window.closeToTray && tray != nullptr && tray->isVisible()) {
        event->ignore();
        hide();
        saveSession();
        if (!trayHintShown_) {
            trayHintShown_ = true;
            tray->notify(QStringLiteral("AudioWave"),
                         QStringLiteral("Still playing in the tray. Use Quit in the tray menu to exit."));
        }
        return;
    }
    cancelScans();
    autosave_.stop();
    saveSession();   // nesačuvane izmene ostaju u sesiji; ništa se ne gubi
    WindowSettings& window = config_->window;
    window.geometry = QString::fromLatin1(saveGeometry().toBase64());
    storeColumnSettings();
    window.lastDirectory = lastDir_;
    window.upNextVisible = upNext->isVisible();
    config_->playback.volume = controller_->volume();
    config_->playback.muted = controller_->muted();
    if (tray != nullptr) tray->setVisible(false);
    QMainWindow::closeEvent(event);
    emit closed();
}

void MainWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    if (tray != nullptr) tray->setVisible(config_->window.trayIcon);
}

// ======================================================================
// sistemska traka
// ======================================================================

void MainWindow::setupTray() {
    const QIcon trayIcon = windowIcon().isNull() ? appIcon() : windowIcon();
    tray = createTray(trayIcon, {transport.playPause, transport.stop, transport.previous, transport.next, nullptr, actStopAfter},
                      this, [this] { return isVisible() && !isMinimized(); }, this, bus_);
    connect(tray, &TrayBase::volumeScrolled, this, &MainWindow::scrollVolume);
    connect(tray, &TrayBase::showRequested, this, &MainWindow::showWindow);
    connect(tray, &TrayBase::hideRequested, this, &QWidget::hide);
    connect(tray, &TrayBase::playPauseRequested, this, &MainWindow::playPause);
    connect(tray, &TrayBase::quitRequested, this, &MainWindow::quitApp);
    tray->setVisible(config_->window.trayIcon);
    actCloseToTray->setEnabled(config_->window.trayIcon);
    connect(controller_, &PlaybackController::stateChanged, this, [this] { updateTray(); });
    connect(controller_, &PlaybackController::trackChanged, this, [this] { updateTray(); });
    connect(controller_, &PlaybackController::streamTitleChanged, this, [this] { updateTray(); });
}

void MainWindow::updateTray() {
    if (tray == nullptr) return;
    const auto& info = controller_->track();
    const QString state = stateText(controller_->state());
    if (!info || controller_->state() == PlaybackState::Stopped) {
        tray->setTrack({}, {}, state);
        return;
    }
    const QString hint = playingName(info->uri);
    const QString streamTitle = controller_->streamTitle();
    tray->setTrack(displayTitle(*info, streamTitle, hint), displaySubtitle(*info, streamTitle, hint), state);
}

void MainWindow::scrollVolume(int steps) {
    PlaybackController* c = controller_;
    if (steps > 0 && c->muted()) c->toggleMute();
    c->setVolume(std::clamp(c->volume() + steps * volumeStep(), 0.0, 1.0));
    const int percent = static_cast<int>(std::nearbyint(c->volume() * 100));
    if (tray != nullptr) tray->showVolume(percent);
    statusBar()->showMessage(QStringLiteral("Volume %1 %").arg(percent), 1500);
}

void MainWindow::setTrayIconVisible(bool visible) {
    config_->window.trayIcon = visible;
    if (tray != nullptr) tray->setVisible(visible);
    actCloseToTray->setEnabled(visible);
    if (!visible && !isVisible()) showWindow();   // bez ikone sakriven prozor ne bi mogao da se vrati
}

// ======================================================================
// ekvilajzer i podešavanja
// ======================================================================

EqualizerWindow* MainWindow::showEqualizer() {
    if (!equalizerWindow_) equalizerWindow_ = new EqualizerWindow(equalizer_, this);
    equalizerWindow_->show();
    equalizerWindow_->raise();
    equalizerWindow_->activateWindow();
    return equalizerWindow_;
}

PreferencesDialog* MainWindow::showPreferences(const QString& page) {
    if (!preferences_) preferences_ = new PreferencesDialog(this, config_, themes_);
    if (!page.isEmpty()) preferences_->showPage(page);
    preferences_->show();
    preferences_->raise();
    preferences_->activateWindow();
    return preferences_;
}

// ======================================================================
// pluginovi
// ======================================================================

void MainWindow::attachPlugins(PluginManager* plugins) {
    plugins_ = plugins;
    if (actPluginManager == nullptr) {
        actPluginManager = makeAction(QStringLiteral("&Plugin Manager…"), [this] { showPluginManager(); }, {},
                                      QStringLiteral("plugin"));
        QAction* first = pluginsMenu->actions().value(0, nullptr);
        pluginsMenu->insertAction(first, actPluginManager);
        pluginsMenu->insertSeparator(first);
    }
    pluginsMenu->menuAction()->setVisible(true);
}

void MainWindow::showPluginManager() {
    if (plugins_ == nullptr) return;
    PluginManagerDialog dialog(plugins_, this);
    dialogs_.exec(&dialog);
}

}  // namespace aw
