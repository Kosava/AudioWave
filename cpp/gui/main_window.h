// cpp/gui/main_window.h
// Glavni prozor: plejer, tabovane plejliste, meniji, prečice, statusna traka i čuvanje sesije.
//
// Prozor povezuje delove, ali ne sadrži logiku plejlista ni reprodukcije: izmene idu kroz komande
// plejliste (Undo/Redo), puštanje kroz PlaylistPlayer, a dodavanje fajlova kroz ScanJob u
// pozadinskoj niti. Tab koji je prikazan nikad ne određuje šta svira.
//
// Pluginovi (Plugin Manager, Radio Finder, Lyrics, MPRIS, obaveštenja…) se priključuju preko
// attachPlugins(); bez njih je meni Plugins sakriven.
#pragma once

#include <functional>
#include <memory>
#include <optional>

#include <QAction>
#include <QActionGroup>
#include <QDialog>
#include <QHash>
#include <QLabel>
#include <QMainWindow>
#include <QPointer>
#include <QMap>
#include <QMenu>
#include <QStackedWidget>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>

#include "dialogs/playlist_dialogs.h"
#include "equalizer.h"
#include "icons.h"
#include "library/library_search.h"
#include "library/library_service.h"
#include "library/library_view.h"
#include "library/metadata_service.h"
#include "library/scan_job.h"
#include "playback/player_api.h"
#include "playback/playlist_player.h"
#include "player/cover_art.h"
#include "player/player_bar.h"
#include "player/up_next_panel.h"
#include "playlist/manager.h"
#include "platform/bus.h"
#include "dialogs/about_dialog.h"
#include "playlist/playlist_area.h"
#include "session/session_store.h"
#include "settings/config.h"
#include "themes/theme_manager.h"
#include "tray/tray.h"
#include "window/title_bar.h"

namespace aw {
class HomeView;

QString stateText(PlaybackState state);

// Servisi koje prozor koristi. Obavezni su player, icons, config, session i manager; ostali mogu
// izostati (testovi), pa prozor radi i bez njih.
struct MainWindowServices {
    PlaylistPlayer* player = nullptr;
    IconProvider* icons = nullptr;
    AppConfig* config = nullptr;
    SessionStore* session = nullptr;
    PlaylistManager* manager = nullptr;
    MetadataService* metadata = nullptr;
    CoverLoader* covers = nullptr;
    LibrarySearch* librarySearch = nullptr;
    ThemeManager* themes = nullptr;
    // Talasi pesama za progress bar (nullptr = prozor pravi svoj, bez keša na disku).
    WaveformService* waveforms = nullptr;
    // Biblioteka (View → Library); nullptr = bez biblioteke. Omoti za mrežu albuma (može nullptr).
    LibraryService* library = nullptr;
    CoverLoader* libraryCovers = nullptr;
    // Logotipi radio stanica u plejlistama (nullptr = prozor pravi svoje, samo u memoriji).
    StationIcons* stationIcons = nullptr;
    // D-Bus za tray ikonu, MPRIS i obaveštenja (nullopt = sesijska magistrala; testovi daju svoju).
    std::optional<BusConnection> bus;
};

class PreferencesDialog;
class PluginManager;

// Dijalozi koje prozor otvara; testovi ih zamenjuju (kao monkeypatch u Python testovima).
struct WindowDialogs {
    std::function<bool(QWidget*, const QString&, const QString&)> confirm = aw::confirm;
    std::function<SaveChoice(QWidget*, const Playlist&)> askSaveChanges = aw::askSaveChanges;
    std::function<std::optional<std::pair<QString, PlaylistFormat>>(QWidget*, const Playlist&, const QString&)>
        chooseSavePath = aw::chooseSavePath;
    std::function<QString(QWidget*, const QString&)> choosePlaylistFile = aw::choosePlaylistFile;
    std::function<QStringList(QWidget*, const QString&)> chooseAudioFiles = aw::chooseAudioFiles;
    std::function<QString(QWidget*, const QString&, bool)> chooseFolder = aw::chooseFolder;
    std::function<std::optional<QString>(QWidget*)> askUrl;          // nullopt = odustao
    std::function<void(QWidget*, const QString&, const QString&)> warning;
    std::function<void(QDialog*)> exec = [](QDialog* dialog) { dialog->exec(); };
};

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    static constexpr int kAutosaveDelayMs = 3000;

    explicit MainWindow(const MainWindowServices& services, QWidget* parent = nullptr);
    ~MainWindow() override;

    // ---- pristup ----------------------------------------------------------
    PlaylistView* view() const { return area->view; }
    PlaylistManager* manager() const { return manager_; }
    PlaylistPtr playlist() const { return area->currentPlaylist(); }   // prikazana (aktivna) plejlista
    PlaybackController* controller() const { return controller_; }
    PlaylistPlayer* player() const { return player_; }
    WindowDialogs& dialogs() { return dialogs_; }
    bool scanning() const { return !scans_.isEmpty(); }
    QString summaryText() const { return summaryLabel_->text(); }
    // Ikona iz resursa u boji teksta teme.
    QIcon icon(const QString& name) const;
    double volumeStep() const { return config_->playback.volumeStep / 100.0; }
    qint64 seekStepMs() const { return config_->playback.seekStep * 1000LL; }

    // ---- plejliste --------------------------------------------------------
    PlaylistPtr newPlaylist(const QString& name = {});
    // Zatvara tab (fajl na disku ostaje). Muzika iz te plejliste svira dalje do kraja.
    bool closePlaylist(const PlaylistPtr& playlist, bool confirm = true);
    void closeOtherPlaylists(const PlaylistPtr& keep);
    void closeAllPlaylists();
    PlaylistPtr duplicatePlaylist(const PlaylistPtr& playlist);
    void clearPlaylist(const PlaylistPtr& playlist);

    // ---- dodavanje --------------------------------------------------------
    // Dodaje fajlove, foldere, plejliste ili URL-ove u pozadini, ispred unosa `beforeId`.
    ScanJob* addSources(const QStringList& sources, BeforeId beforeId = std::nullopt, bool autostart = true,
                        bool recursive = true, PlaylistPtr playlist = nullptr);
    void cancelScans();
    void addFilesDialog(bool newPlaylist = false);
    void addFolderDialog(bool recursive, bool newPlaylist = false);
    void addUrlDialog();

    // ---- uređivanje -------------------------------------------------------
    void removeSelected();
    // Pomera selektovane za jedno mesto među vidljivim pesmama (radi i u filtriranom prikazu).
    void moveSelection(int direction);
    void sort(SortField field, bool descending);
    void removeDuplicates();
    void removeMissing();

    // ---- otvaranje i čuvanje ------------------------------------------------
    void openPlaylistDialog();
    // Otvara plejlistu u novom tabu (ili aktivira tab ako je već otvorena).
    PlaylistPtr openPlaylist(const QString& path);
    bool savePlaylist(const PlaylistPtr& playlist);
    bool savePlaylistAs(const PlaylistPtr& playlist);
    void saveSession();

    // ---- reprodukcija -----------------------------------------------------
    void playPause();
    void playSelected();
    void playNextSelected();
    void queueSelected();
    void setShuffle(bool enabled) { player_->setShuffle(enabled); }
    void setRepeat(RepeatMode mode) { player_->setRepeat(mode); }
    void showPlaying();
    // Pomera kursor (i selekciju) za `delta` redova — upravljanje bez tastature (gamepad).
    void moveCursor(int delta);
    // Sledeća (delta=1) ili prethodna plejlista, ukrug.
    void switchPlaylist(int delta);
    void selectOutputDevice(const QString& name);

    // ---- ostalo -----------------------------------------------------------
    void setTheme(const QString& id);
    void populateThemeMenu(bool reload = true);
    void editSelectedTags(const TrackList& tracks);
    void showTrackInfo(std::optional<int> entryId = std::nullopt);
    void showShortcuts();
    void showAbout();
    AboutInfo aboutInfo() const;
    EqualizerWindow* showEqualizer();
    // Edit → Preferences (Ctrl+,); `page` otvara određenu stranicu (npr. "playlist").
    PreferencesDialog* showPreferences(const QString& page = {});
    EqualizerController* equalizer() const { return equalizer_; }
    PlayerApi* playerApi() const { return playerApi_; }

    // ---- sistemska traka --------------------------------------------------
    // Točkić iznad ikone u traci: korak jačine kao Ctrl+↑/↓ (isključuje i mute pri pojačavanju).
    void scrollVolume(int steps);
    void setTrayIconVisible(bool visible);

    // ---- pluginovi ----------------------------------------------------------
    // Povezuje PluginManager: meni Plugins dobija Plugin Manager, a pluginovi svoje stavke ispod njega.
    void attachPlugins(PluginManager* plugins);
    PluginManager* plugins() const { return plugins_; }
    void showPluginManager();
    // D-Bus veza za tray, MPRIS i obaveštenja.
    BusConnection bus() const { return bus_; }
    void showInFileManager();
    // Komanda sa komandne linije (`audiowave --next`) ili iz drugog pokretanja.
    void runRemoteCommand(const QString& command);
    // Drugo pokretanje (npr. „Open with“) predaje fajlove ovom prozoru.
    void openFromOtherInstance(const QStringList& sources);
    void showWindow();
    void quitApp();
    void applyColumnSettings();
    void storeColumnSettings();
    void applyStepSettings();
    // Sopstvena naslovna traka (bez okvira radne površine) ili okvir sistema, po podešavanju.
    void applyTitleBar();
    // Tema „AudioWave“ za labwc/Openbox u bojama trenutne teme; vraća putanju (prazno = greška).
    QString writeWmTheme(QString* error = nullptr);
    void setWmThemesDir(const QString& dir) { wmThemesDir_ = dir; }
    QString wmThemesDir() const;
    bool customTitleBar() const { return titleBarHost_ != nullptr && !titleBarHost_->isHidden(); }
    void applyPlaylistFont();
    // ReplayGain i crossfade iz config.audio (posle izmene u Preferences).
    void applyAudioSettings();
    // Izgled progress bara iz config.appearance.
    void applySeekBarSettings();
    // Biblioteka: prikaz umesto plejliste (View → Library, Ctrl+B) i muzički folderi iz config.library.
    void showLibrary(bool show);
    bool libraryShown() const;
    void applyLibraryFolders();
    void addLibraryFolder();
    LibraryService* library() const { return library_; }
    // Puštanje iz biblioteke: plejlista „Library“ dobija pesme i kreće od `start`.
    void playFromLibrary(const TrackList& tracks, int start = 0);
    void playNextFromLibrary(const TrackList& tracks);
    void addFromLibrary(const TrackList& tracks);
    void newPlaylistFromLibrary(const QString& name, const TrackList& tracks);
    WaveformService* waveforms() const { return waveforms_; }
    StationIcons* stationIcons() const { return stationIcons_; }
    CoverLoader* covers() const { return covers_; }
    AppConfig* config() const { return config_; }
    // Ime pesme/stanice iz plejliste (za naslov u plejeru i mini plejeru).
    QString trackNameHint(const QString& uri) const { return playingName(uri); }

    // ---- komponente (javne zbog testova i pluginova) ------------------------
    PlayerBar* playerBar;
    PlaylistArea* area;
    LibraryView* libraryView = nullptr;
    TitleBar* titleBar = nullptr;
    QStackedWidget* centralStack = nullptr;
    QAction* actLibrary = nullptr;
    UpNextPanel* upNext;
    Transport transport;
    QMenu* themeMenu = nullptr;
    QMenu* deviceMenu = nullptr;
    QMenu* pluginsMenu = nullptr;

    QAction* actNew;
    QAction* actAddFiles;
    QAction* actAddFolder;
    QAction* actAddFolderRecursive;
    QAction* actAddUrl;
    QAction* actAddFilesNew;
    QAction* actAddFolderNew;
    QAction* actOpenPlaylist;
    QAction* actSave;
    QAction* actSaveAs;
    QAction* actClose;
    QAction* actQuit;
    QAction* actUndo;
    QAction* actRedo;
    QAction* actRemove;
    QAction* actSelectAll;
    QAction* actMoveUp;
    QAction* actMoveDown;
    QAction* actReverse;
    QAction* actShuffleOrder;
    QAction* actRemoveDuplicates;
    QAction* actRemoveMissing;
    QAction* actClear;
    QAction* actRename;
    QAction* actPlaySelected;
    QAction* actPlayNext;
    QAction* actAddToQueue;
    QAction* actShowInFolder;
    QAction* actEditTags;
    QAction* actTrackInfo;
    QAction* actForward;
    QAction* actBack;
    QAction* actVolUp;
    QAction* actVolDown;
    QAction* actMute;
    QAction* actStopAfter;
    QAction* actShowPlaying;
    QAction* actSearch;
    QAction* actCancelScan;
    QAction* actAbout;
    QAction* actShortcuts;
    QAction* actEqualizer;
    QAction* actPreferences;
    QAction* actChooseColumns;
    QAction* actUpNext;
    QAction* actTray;
    QAction* actCloseToTray;
    QAction* actMenuBar;   // View → Always Show Menu Bar (classic naslovna traka)
    QAction* actPluginManager = nullptr;
    TrayBase* tray = nullptr;
    QMap<RepeatMode, QAction*> repeatActions;

signals:
    void closed();   // prozor je stvarno zatvoren: kraj aplikacije

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void changeEvent(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    // Bez okvira radne površine: menjanje veličine prevlačenjem ivica prozora.
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct ScanState {
        ScanJob* job = nullptr;
        PlaylistPtr playlist;
        BeforeId anchor;
        bool autostart = true;
        int found = 0;
        bool startedPlayback = false;
        QList<int> added;
    };

    QAction* makeAction(const QString& text, std::function<void()> slot, const QList<QKeySequence>& shortcuts = {},
                        const QString& iconName = {});
    void buildActions();
    void buildMenus();
    void buildStatusBar();
    void connectSignals();
    QColor playingColor() const;
    QIcon playingIcon() const;
    QString playingName(const QString& uri) const;

    void onActivePlaylist(const PlaylistPtr& playlist);
    void startMetadata();
    void watchContent(const PlaylistPtr& playlist);
    void requestInserted(const PlaylistPtr& playlist, const PlaylistChange& change);
    void refreshAfterMetadata();
    void onPlaylistState(const PlaylistPtr& playlist);
    void updateEditActions();
    bool isBlank(const Playlist& playlist) const;
    bool confirmClose(const PlaylistPtr& playlist);
    void onPlaylistAdded(const PlaylistPtr& playlist);
    void onPlaylistRemoved(const PlaylistPtr& playlist);
    void showTabMenu(const PlaylistPtr& playlist, const QPoint& pos);
    void onScanBatch(const std::shared_ptr<ScanState>& state, const TrackList& tracks);
    void onScanFinished(const std::shared_ptr<ScanState>& state, const ScanResult& result);
    void updateScanStatus();
    void cancelScansFor(const PlaylistPtr& playlist);
    PlaylistPtr targetForAdding(bool newPlaylist, const QString& name = {});
    void onHeaderClicked(int section);
    void onEntriesDropped(const PlaylistPtr& target, const QUuid& sourceId, const QList<int>& entryIds,
                          BeforeId beforeId, bool copy);
    void onTracksDropped(const PlaylistPtr& target, const QList<DraggedTrack>& tracks, BeforeId beforeId);
    bool writePlaylist(const PlaylistPtr& playlist, const QString& path, std::optional<PlaylistFormat> format);
    std::optional<PlayTarget> fallbackTarget() const;
    void applySavedModes();
    void onQueueChanged();
    void onCurrentEntry(const PlaylistPtr& playlist, int entryId);
    void onEntryUpdated(const PlaylistPtr& playlist, int entryId);
    void updateTransport();
    void showContextMenu(const QPoint& pos);
    void onState(PlaybackState state);
    void onTrack(const EngineTrackInfo& info);
    void updateWindowTitle();
    void onReconnecting(int attempt, const QString& reason);
    void onError(const QString& uri, const QString& message);
    void updateDeviceLabel();
    void populateDeviceMenu();
    void openThemesFolder();
    void onThemeChanged(const ThemePtr& theme);
    void buildTitleBar();
    void applyThemedIcon(const ThemePtr& theme);
    void applyRadioStyle();
    void applyCaptionColors();
    Qt::Edges edgesAt(const QPoint& position) const;
    QToolBar* titleBarHost_ = nullptr;
    QString wmThemesDir_;   // prazno = ~/.local/share/themes
    bool edgeCursor_ = false;   // kursor za menjanje veličine je postavio prozor (na ivici)
    void onLibrarySearch(const QString& text);
    void onLibraryResults(const QString& text, const LibraryResults& results);
    void requestCover(const QString& uri, std::function<void(const QImage&)> deliver);
    void restoreGeometryFromConfig();
    void warn(const QString& title, const QString& text);
    void setupTray();
    void updateTray();

    PlaylistPlayer* player_;
    PlaybackController* controller_;
    IconProvider* icons_;
    AppConfig* config_;
    HomeView* home_ = nullptr;
    SessionStore* session_;
    PlaylistManager* manager_;
    MetadataService* metadata_;
    CoverLoader* libraryCovers_ = nullptr;
    CoverLoader* covers_;
    LibrarySearch* librarySearch_;
    ThemeManager* themes_;
    WaveformService* waveforms_;
    StationIcons* stationIcons_;
    LibraryService* library_;
    WindowDialogs dialogs_;

    QList<std::pair<QAction*, QString>> actionIcons_;
    std::weak_ptr<Playlist> resultsPlaylist_;
    QHash<QUuid, QMetaObject::Connection> contentSubscriptions_;
    PlaylistPtr watched_;
    QMetaObject::Connection unwatch_;
    QHash<int, std::shared_ptr<ScanState>> scans_;
    std::optional<std::pair<SortField, bool>> lastSort_;
    QString lastDir_;
    QTimer autosave_;
    QTimer refreshTimer_;   // skuplja osvežavanja posle čitanja tagova
    TrackList updatedTracks_;

    QLabel* stateLabel_ = nullptr;
    QLabel* summaryLabel_ = nullptr;
    QLabel* scanLabel_ = nullptr;
    QToolButton* scanCancel_ = nullptr;
    QLabel* tagsLabel_ = nullptr;
    QLabel* formatLabel_ = nullptr;
    QLabel* deviceLabel_ = nullptr;
    QActionGroup* repeatGroup_ = nullptr;

    BusConnection bus_;
    bool quitting_ = false;
    bool trayHintShown_ = false;
    EqualizerController* equalizer_ = nullptr;
    QPointer<EqualizerWindow> equalizerWindow_;
    QPointer<PreferencesDialog> preferences_;
    PlayerApi* playerApi_ = nullptr;
    PluginManager* plugins_ = nullptr;
};

}  // namespace aw
