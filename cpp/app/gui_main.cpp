// cpp/app/gui_main.cpp
// audiowave: plejer (C++20 / Qt6 Widgets).
//
// Sklapa zavisnosti (engine, kontroler, plejer, sesija, biblioteka, teme, glavni prozor, pluginovi)
// i pokreće Qt petlju. Koristi iste fajlove kao ranija Python verzija (config.json, sesija,
// library.db, teme, podešavanja pluginova) i isti protokol jedne instance.
//
//   audiowave                      otvori plejer (sa sesijom)
//   audiowave ~/Music/Album        dodaj i pusti
//   audiowave --next               komanda plejeru koji već radi
#include <csignal>

#ifndef _WIN32
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <QApplication>
#include <QCommandLineParser>
#include <QFileInfo>
#include <QMessageBox>
#include <QSocketNotifier>
#include <QTimer>

#include "app/logging.h"
#include "app/single_instance.h"
#include "error_guard.h"
#include "icons.h"
#include "library/library_search.h"
#include "library/metadata_service.h"
#include "main_window.h"
#include "playback/audio_engine.h"
#include "playback/controller.h"
#include "playback/playlist_player.h"
#include "player/cover_art.h"
#include "playlist/manager.h"
#include "plugins/plugin_manager.h"
#include "session/session_store.h"
#include "settings/config.h"
#include "playback/waveform.h"
#include "settings/paths.h"
#include "themes/theme_manager.h"
#include "util/log.h"

using namespace aw;

namespace {

#ifndef _WIN32
int signalPipe[2] = {-1, -1};

void onSignal(int) {
    const char byte = 1;
    [[maybe_unused]] const ssize_t n = ::write(signalPipe[1], &byte, 1);
}
#endif

}  // namespace

int main(int argc, char** argv) {
    const AppPaths paths = AppPaths::fromEnvironment();
    paths.ensure();

    // Argumenti se čitaju pre QApplication-a (log nivo treba odmah); Qt-ove opcije (-platform…) ostaju Qt-u.
    GuardedApplication app(argc, argv);
    const QString appName = QString::fromLatin1(kAppName);
    app.setApplicationName(appName);
    app.setApplicationVersion(QStringLiteral(AW_VERSION));
    app.setDesktopFileName(QString::fromLatin1(kAppId));
    app.setQuitOnLastWindowClosed(false);   // kraj je MainWindow::closed (kasnije i iz trake)
    app.setStyle(QStringLiteral("Fusion"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("%1 audio player (C++/Qt)").arg(appName));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QStringLiteral("files"), QStringLiteral("audio file, folder, playlist or stream URL to play"),
                                 QStringLiteral("[files…]"));
    const QCommandLineOption backend(QStringLiteral("backend"),
                                     QStringLiteral("audio output backend: auto, or null (silent, for testing)"),
                                     QStringLiteral("name"), QStringLiteral("auto"));
    const QCommandLineOption logLevel(QStringLiteral("log-level"), QStringLiteral("DEBUG, INFO, WARNING or ERROR"),
                                      QStringLiteral("level"), QStringLiteral("INFO"));
    const QCommandLineOption newInstance(QStringLiteral("new-instance"),
                                         QStringLiteral("start a separate player even if one is already running"));
    parser.addOptions({backend, logLevel, newInstance});
    const QList<std::pair<QString, QString>> commandHelp{
        {QStringLiteral("play-pause"), QStringLiteral("toggle play/pause")},
        {QStringLiteral("play"), QStringLiteral("start or resume playback")},
        {QStringLiteral("pause"), QStringLiteral("pause playback")},
        {QStringLiteral("stop"), QStringLiteral("stop playback")},
        {QStringLiteral("next"), QStringLiteral("play the next track")},
        {QStringLiteral("previous"), QStringLiteral("play the previous track")},
        {QStringLiteral("show"), QStringLiteral("bring the window to the front")},
    };
    for (const auto& [name, help] : commandHelp) {
        parser.addOption(QCommandLineOption(name, help + QStringLiteral(" (sent to the running player)")));
    }
    parser.process(app);

    const QString level = parser.value(logLevel).toUpper();
    const QString backendName = parser.value(backend);
    if (!QStringList{QStringLiteral("DEBUG"), QStringLiteral("INFO"), QStringLiteral("WARNING"), QStringLiteral("ERROR")}
             .contains(level) ||
        (backendName != u"auto" && backendName != u"null")) {
        parser.showHelp(2);
    }
    app.logFile = paths.logDir() + QStringLiteral("/audiowave.log");
    setupLogging(app.logFile, level);
    qCInfo(lcApp, "%s %s (C++/Qt) starting", qUtf8Printable(appName), AW_VERSION);
    app.setWindowIcon(appIcon());

    QString command;
    for (const auto& [name, help] : commandHelp) {
        if (parser.isSet(name)) command = name;
    }
    QStringList sources;
    for (const QString& f : parser.positionalArguments()) {
        sources.append(f.contains(QStringLiteral("://")) ? f : resolvePath(f));
    }

    SingleInstance instance(defaultSocketPath(QString::fromLatin1(kAppId)));
    if (!parser.isSet(newInstance)) {
        if (instance.sendToRunning(sources, command)) {
            qCInfo(lcApp, "already running; passed %d file(s) to it", static_cast<int>(sources.size()));
            return 0;
        }
        instance.listen();
    }

#ifndef _WIN32
    // Ctrl+C / SIGTERM uredno zatvaraju aplikaciju (sesija i podešavanja se čuvaju).
    std::unique_ptr<QSocketNotifier> signalNotifier;
    if (::socketpair(AF_UNIX, SOCK_STREAM, 0, signalPipe) == 0) {
        signalNotifier = std::make_unique<QSocketNotifier>(signalPipe[0], QSocketNotifier::Read);
        QObject::connect(signalNotifier.get(), &QSocketNotifier::activated, &app, [] {
            char byte = 0;
            [[maybe_unused]] const ssize_t n = ::read(signalPipe[0], &byte, 1);
            QCoreApplication::quit();
        });
        std::signal(SIGINT, onSignal);
        std::signal(SIGTERM, onSignal);
    }
#endif

    AppConfig config = loadConfig(paths.configFile());
    ThemeManager themes(paths.themeCacheDir(), paths.themesDir());
    config.appearance.theme = themes.apply(config.appearance.theme)->id;

    NativeEngineOptions engineOptions;
    engineOptions.backend = backendName;
    engineOptions.device = config.playback.outputDevice;
    engineOptions.outputRate = config.playback.outputRate;
    engineOptions.periodMs = config.playback.periodMs;
    engineOptions.bufferMs = config.playback.bufferMs;
    engineOptions.direct = config.playback.direct && backendName != u"null";
    engineOptions.alsaHw = config.playback.alsaHw;
    std::unique_ptr<NativeAudioEngine> engine;
    try {
        engine = std::make_unique<NativeAudioEngine>(engineOptions);
    } catch (const EngineUnavailableError& error) {
        qCCritical(lcApp, "%s", error.what());
        if (!engineOptions.direct && !engineOptions.outputRate && !engineOptions.periodMs) {
            QMessageBox::critical(nullptr, appName, QString::fromUtf8(error.what()));
            return 1;
        }
        if (QMessageBox::question(nullptr, appName, QString::fromUtf8(error.what()) +
                QStringLiteral("\nReset advanced output settings and open the default device?")) != QMessageBox::Yes) return 1;
        config.playback.direct = false;
        config.playback.outputRate = config.playback.periodMs = 0;
        config.playback.outputDevice.clear();
        try {
            engine = std::make_unique<NativeAudioEngine>();
        } catch (const EngineUnavailableError& retry) {
            QMessageBox::critical(nullptr, appName, QString::fromUtf8(retry.what()));
            return 1;
        }
    }
    PlaybackController controller(engine.get());
    controller.ownEngine(std::move(engine));
    controller.setVolume(config.playback.volume);
    controller.setMuted(config.playback.muted);
    qCInfo(lcApp, "audio output: %s / %s", qUtf8Printable(controller.backendName()),
           qUtf8Printable(controller.deviceName()));

    PlaylistPlayer player(&controller);
    SessionStore session(paths.sessionDir());
    const std::optional<SessionState> state = session.load();
    PlaylistManager manager(state ? state->playlists : QList<PlaylistPtr>{Playlist::create(QStringLiteral("Playlist"))},
                            state ? state->activeIndex : 0);

    NativeMetadataReader reader;
    MetadataService metadata(&reader, paths.libraryDb());
    CoverLoader covers([&reader](const QString& uri) { return reader.readCover(uri); });
    LibrarySearch librarySearch(paths.libraryDb());
    IconProvider icons;

    MainWindowServices services;
    services.player = &player;
    services.icons = &icons;
    services.config = &config;
    services.session = &session;
    services.manager = &manager;
    services.metadata = &metadata;
    services.covers = &covers;
    services.librarySearch = &librarySearch;
    services.themes = &themes;
    WaveformService waveforms(paths.cacheDir + QStringLiteral("/waveforms"));
    services.waveforms = &waveforms;
    LibraryService library(&reader, paths.libraryDb());
    CoverLoader libraryCovers([&reader](const QString& uri) { return reader.readCover(uri); }, 320, nullptr, 600);
    services.library = &library;
    services.libraryCovers = &libraryCovers;
    StationIcons stationIcons(paths.dataDir + QStringLiteral("/station-icons.json"),
                              paths.cacheDir + QStringLiteral("/station-icons"));
    services.stationIcons = &stationIcons;
    MainWindow window(services);
    PluginChoices& choices = config.plugins;
    PluginManager plugins(PluginHost{&window, &themes, paths.pluginDataDir(), paths.pluginSettingsDir()}, &choices,
                          paths.pluginsDir());
    window.attachPlugins(&plugins);
    // Biblioteka: katalog iz keša odmah, a novi i izmenjeni fajlovi se traže u pozadini.
    library.setFolders(config.library.folders, config.library.scanOnStartup);
    if (state && state->current) {
        const auto [playlistIndex, entryIndex] = *state->current;
        if (playlistIndex >= 0 && playlistIndex < state->playlists.size()) {
            const PlaylistPtr& playlist = state->playlists.at(playlistIndex);
            if (entryIndex >= 0 && entryIndex < playlist->size()) player.setCurrent(playlist, playlist->at(entryIndex).entryId);
        }
    }
    QObject::connect(&window, &MainWindow::closed, &app, &QCoreApplication::quit);
    window.show();
    QTimer::singleShot(0, &plugins, &PluginManager::start);   // pluginovi se pale kad je prozor već prikazan
    if (!sources.isEmpty()) window.addSources(sources);
    QObject::connect(&instance, &SingleInstance::sourcesReceived, &window, &MainWindow::openFromOtherInstance);
    QObject::connect(&instance, &SingleInstance::commandReceived, &window, &MainWindow::runRemoteCommand);
    if (!command.isEmpty() && command != u"show" && command != u"pause" && command != u"stop") {
        QTimer::singleShot(0, &window, [&window, command] { window.runRemoteCommand(command); });   // npr. --play
    }

    const int exitCode = app.exec();

    instance.close();
    plugins.shutdown();
    window.cancelScans();
    window.saveSession();   // i kad se izlazi preko Ctrl+C, bez closeEvent-a
    metadata.shutdown();
    covers.wait();
    librarySearch.wait();
    config.playback.volume = controller.volume();
    config.playback.muted = controller.muted();
    controller.shutdown();
    try {
        saveConfig(paths.configFile(), config);
    } catch (const std::exception& error) {
        qCCritical(lcApp, "cannot save configuration: %s", error.what());
    }
    if (app.errors > 0) qCWarning(lcApp, "%d unexpected error(s) during this session; see above", app.errors);
    qCInfo(lcApp, "exit with code %d", exitCode);
    return exitCode;
}
