// cpp/app/cli_main.cpp
// audiowave-cli: plejer u terminalu nad C++ jezgrom (bez prozora).
//
// Služi da se jezgro proveri na pravom sistemu pre nego što stigne GUI: engine, skeniranje
// foldera i plejlista, tagovi (isti library.db keš), gapless, shuffle/repeat i čitanje
// postojeće sesije. Sesiju samo čita — nikad je ne menja.
//
//   audiowave-cli ~/Music/Album                 pusti folder
//   audiowave-cli --shuffle --repeat playlist ~/Music
//   audiowave-cli --session                     pusti aktivnu plejlistu iz sesije GUI-ja
//   audiowave-cli --session --list              samo ispiši sesiju
//
// Tasteri: razmak pauza · n/p sledeća/prethodna · ←/→ ±5 s · +/- jačina · s shuffle · r repeat · q kraj
#include <csignal>
#include <cstdio>
#include <optional>

#include <sys/socket.h>
#include <termios.h>
#include <unistd.h>

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QFileInfo>
#include <QSocketNotifier>
#include <QTimer>

#include "app/logging.h"
#include "library/metadata_service.h"
#include "library/scan_job.h"
#include "playback/audio_engine.h"
#include "playback/controller.h"
#include "playback/playlist_player.h"
#include "session/session_store.h"
#include "settings/config.h"
#include "settings/paths.h"
#include "util/time_format.h"

using namespace aw;

namespace {

int signalPipe[2] = {-1, -1};

void onSignal(int) {
    const char byte = 1;
    [[maybe_unused]] const ssize_t n = ::write(signalPipe[1], &byte, 1);
}

// Terminal u „sirovom“ režimu dok program radi (tasteri bez Enter-a); vraća se pri izlasku.
class RawTerminal {
public:
    RawTerminal() {
        if (!::isatty(STDIN_FILENO) || ::tcgetattr(STDIN_FILENO, &saved_) != 0) return;
        termios raw = saved_;
        raw.c_lflag &= static_cast<tcflag_t>(~(ICANON | ECHO));
        raw.c_cc[VMIN] = 1;
        raw.c_cc[VTIME] = 0;
        active_ = ::tcsetattr(STDIN_FILENO, TCSANOW, &raw) == 0;
    }
    ~RawTerminal() {
        if (active_) ::tcsetattr(STDIN_FILENO, TCSANOW, &saved_);
    }
    bool active() const { return active_; }

private:
    termios saved_{};
    bool active_ = false;
};

void out(const QString& text) {
    const QByteArray utf8 = text.toUtf8();
    std::fwrite(utf8.constData(), 1, static_cast<size_t>(utf8.size()), stdout);
    std::fflush(stdout);
}

QString describe(const Track& t) {
    QString text = t.displayTitle();
    if (!t.artist.isEmpty()) text = t.artist + QStringLiteral(" — ") + text;
    if (!t.album.isEmpty()) text += QStringLiteral("  [") + t.album + u']';
    return text;
}

QString stateIcon(PlaybackState s) {
    switch (s) {
    case PlaybackState::Playing: return QStringLiteral("▶");
    case PlaybackState::Paused: return QStringLiteral("⏸");
    case PlaybackState::Opening: return QStringLiteral("…");
    case PlaybackState::Stopped: return QStringLiteral("■");
    }
    return {};
}

}  // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("audiowave-cli"));
    QCoreApplication::setApplicationVersion(QStringLiteral(AW_VERSION));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("AudioWave — terminal player on the C++ core"));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QStringLiteral("sources"), QStringLiteral("Files, folders, playlists or stream URLs"),
                                 QStringLiteral("[sources...]"));
    const QCommandLineOption backend(QStringLiteral("backend"), QStringLiteral("Audio output: auto or null (silent)"),
                                     QStringLiteral("name"), QStringLiteral("auto"));
    const QCommandLineOption logLevel(QStringLiteral("log-level"), QStringLiteral("DEBUG, INFO, WARNING or ERROR"),
                                      QStringLiteral("level"), QStringLiteral("WARNING"));
    const QCommandLineOption shuffle(QStringLiteral("shuffle"), QStringLiteral("Play in random order"));
    const QCommandLineOption repeat(QStringLiteral("repeat"), QStringLiteral("off, track or playlist"),
                                    QStringLiteral("mode"), QStringLiteral("off"));
    const QCommandLineOption volume(QStringLiteral("volume"), QStringLiteral("Volume 0–100 (default: from config.json)"),
                                    QStringLiteral("percent"));
    const QCommandLineOption session(QStringLiteral("session"),
                                     QStringLiteral("Play the active playlist of the saved GUI session (read-only)"));
    const QCommandLineOption list(QStringLiteral("list"), QStringLiteral("With --session: print the session and exit"));
    const QCommandLineOption noCache(QStringLiteral("no-cache"), QStringLiteral("Do not use library.db"));
    parser.addOptions({backend, logLevel, shuffle, repeat, volume, session, list, noCache});
    parser.process(app);

    const AppPaths paths = AppPaths::fromEnvironment();
    setupLogging(QString(), parser.value(logLevel));
    const AppConfig config = loadConfig(paths.configFile());   // samo čitanje

    // ---- šta se pušta -----------------------------------------------------------
    PlaylistPtr playlist;
    std::optional<int> startIndex;
    if (parser.isSet(session)) {
        SessionStore store(paths.sessionDir());
        const auto state = store.load();
        if (!state) {
            out(QStringLiteral("No saved session in %1\n").arg(paths.sessionDir()));
            return 1;
        }
        if (parser.isSet(list)) {
            for (int i = 0; i < state->playlists.size(); ++i) {
                const auto& p = state->playlists[i];
                const PlaylistStats s = p->stats();
                out(QStringLiteral("%1 %2  (%3 tracks, %4%5)%6%7\n")
                        .arg(i == state->activeIndex ? QStringLiteral("*") : QStringLiteral(" "), p->name())
                        .arg(s.trackCount)
                        .arg(formatMs(s.durationMs), s.unknownDurations ? QStringLiteral(" + ?") : QString(),
                             p->dirty() ? QStringLiteral("  unsaved") : QString(),
                             p->filePath().isEmpty() ? QString() : QStringLiteral("  ← ") + p->filePath()));
            }
            if (state->current) {
                const auto& p = state->playlists[state->current->first];
                out(QStringLiteral("current: %1 / %2\n").arg(p->name(), describe(*p->at(state->current->second).track)));
            }
            return 0;
        }
        playlist = state->playlists.at(state->activeIndex);
        if (state->current && state->current->first == state->activeIndex) startIndex = state->current->second;
    } else {
        playlist = Playlist::create(QStringLiteral("CLI"), PlaylistOptions{{}, {}, 500, {}, true});
    }

    const QStringList positional = parser.positionalArguments();
    QStringList sources;
    for (const QString& s : positional) sources.append(s.contains(QStringLiteral("://")) ? s : QFileInfo(s).absoluteFilePath());
    if (sources.isEmpty() && playlist->isEmpty()) {
        parser.showHelp(1);
    }

    // ---- jezgro -------------------------------------------------------------------
    NativeEngineOptions engineOptions;
    engineOptions.backend = parser.value(backend);
    engineOptions.device = config.playback.outputDevice;
    std::unique_ptr<NativeAudioEngine> engine;
    try {
        engine = std::make_unique<NativeAudioEngine>(engineOptions);
    } catch (const std::exception& e) {
        out(QString::fromUtf8(e.what()) + u'\n');
        return 1;
    }
    PlaybackController controller(engine.get());
    controller.setVolume(parser.isSet(volume) ? parser.value(volume).toDouble() / 100.0 : config.playback.volume);
    controller.setMuted(false);
    PlaylistPlayer player(&controller);
    player.setShuffle(parser.isSet(shuffle));
    player.setRepeat(repeatModeFromName(parser.value(repeat)));
    out(QStringLiteral("AudioWave CLI %1 · output: %2 / %3\n")
            .arg(QStringLiteral(AW_VERSION), controller.backendName(), controller.deviceName()));

    NativeMetadataReader reader;
    MetadataService metadata(&reader, parser.isSet(noCache) ? QString() : paths.libraryDb());

    // ---- prikaz -------------------------------------------------------------------
    const bool tty = ::isatty(STDOUT_FILENO);
    std::optional<int> shownEntry;
    const auto statusLine = [&] {
        if (!tty) return;
        const auto now = player.current();
        if (!now) return;
        QString line = QStringLiteral("\r\033[K%1 %2 / %3  vol %4%%5%6")
                           .arg(stateIcon(controller.state()), formatMs(controller.position()),
                                formatMs(controller.duration() >= 0 ? std::optional<qint64>(controller.duration())
                                                                    : std::nullopt))
                           .arg(qRound(controller.volume() * 100))
                           .arg(player.queue().shuffle() ? QStringLiteral("  shuffle") : QString(),
                                player.queue().repeat() != RepeatMode::Off
                                    ? QStringLiteral("  repeat ") + repeatModeName(player.queue().repeat())
                                    : QString());
        if (!controller.streamTitle().isEmpty()) line += QStringLiteral("  ♪ ") + controller.streamTitle();
        out(line);
    };
    const auto announce = [&](const PlaylistPtr& p, int entryId) {
        if (!p->contains(entryId)) return;
        shownEntry = entryId;
        const int index = p->indexOf(entryId);
        out(QStringLiteral("%1%2/%3  %4\n").arg(tty ? QStringLiteral("\r\033[K") : QString())
                .arg(index + 1).arg(p->size()).arg(describe(*p->entry(entryId).track)));
        statusLine();
    };
    QObject::connect(&player, &PlaylistPlayer::currentEntryChanged, &app,
                     [&](const PlaylistPtr& p, int id) {
                         metadata.request({p->entry(id).track}, true);
                         announce(p, id);
                     });
    QObject::connect(&metadata, &MetadataService::tracksUpdated, &app, [&](const TrackList& tracks) {
        const auto now = player.current();
        if (now && shownEntry == now->second.entryId && tracks.contains(now->second.track)) {
            announce(now->first, now->second.entryId);   // tagovi stigli za pesmu koja svira
        }
    });
    QObject::connect(&controller, &PlaybackController::errorOccurred, &app, [&](const QString& uri, const QString& msg) {
        out(QStringLiteral("%1! %2%3\n").arg(tty ? QStringLiteral("\r\033[K") : QString(),
                                             uri.isEmpty() ? QString() : uri + QStringLiteral(": "), msg));
    });
    QObject::connect(&controller, &PlaybackController::streamTitleChanged, &app, [&](const QString&) { statusLine(); });
    QTimer status;
    status.setInterval(500);
    QObject::connect(&status, &QTimer::timeout, &app, statusLine);
    status.start();

    // Kraj: reprodukcija stala, a red nema sledeću pesmu.
    QObject::connect(&controller, &PlaybackController::stateChanged, &app, [&](PlaybackState s) {
        if (s != PlaybackState::Stopped) return;
        QTimer::singleShot(400, &app, [&] {
            if (controller.state() == PlaybackState::Stopped && !player.queue().peekNext(true)) {
                out(QStringLiteral("\nDone.\n"));
                QCoreApplication::quit();
            }
        });
    });

    // ---- skeniranje i start -----------------------------------------------------------
    bool started = false;
    const auto startPlayback = [&] {
        if (started || playlist->isEmpty()) return;
        started = true;
        int index = startIndex.value_or(0);
        if (player.queue().shuffle() && !startIndex) {
            std::mt19937 rng{std::random_device{}()};
            index = std::uniform_int_distribution<int>(0, playlist->size() - 1)(rng);
        }
        player.playEntry(playlist, playlist->at(index).entryId);
    };
    std::unique_ptr<ScanJob> scan;
    if (!sources.isEmpty()) {
        scan = std::make_unique<ScanJob>(sources);
        const QString mergeKey = QStringLiteral("cli-scan-%1").arg(scan->jobId());
        QObject::connect(scan.get(), &ScanJob::batchReady, &app, [&, mergeKey](const TrackList& batch) {
            playlist->addTracks(batch, std::nullopt, mergeKey);
            metadata.request(batch);
            startPlayback();
        });
        QObject::connect(scan.get(), &ScanJob::finished, &app, [&](const ScanResult& r) {
            if (tty) out(QStringLiteral("\r\033[K"));
            for (const QString& e : r.errors) out(QStringLiteral("! %1\n").arg(e));
            if (r.skipped) out(QStringLiteral("(%1 unsupported file(s) skipped)\n").arg(r.skipped));
            if (playlist->isEmpty()) {
                out(QStringLiteral("Nothing to play.\n"));
                QCoreApplication::exit(1);
            }
            statusLine();
        });
        scan->start();
    } else {
        TrackList tracks;
        for (const PlaylistEntry& e : playlist->entries()) tracks.append(e.track);
        metadata.request(tracks);
        QTimer::singleShot(0, &app, startPlayback);
    }

    // ---- tasteri i Ctrl+C ----------------------------------------------------------------
    RawTerminal terminal;
    std::optional<QSocketNotifier> keys;
    QByteArray pendingEscape;
    if (terminal.active()) {
        keys.emplace(STDIN_FILENO, QSocketNotifier::Read);
        QObject::connect(&*keys, &QSocketNotifier::activated, &app, [&] {
            char buffer[16];
            const ssize_t n = ::read(STDIN_FILENO, buffer, sizeof buffer);
            if (n <= 0) return;
            pendingEscape.append(buffer, static_cast<qsizetype>(n));
            while (!pendingEscape.isEmpty()) {
                if (pendingEscape.startsWith("\033[")) {
                    if (pendingEscape.size() < 3) return;
                    const char code = pendingEscape.at(2);
                    pendingEscape.remove(0, 3);
                    if (code == 'C') controller.seekRelative(PlaybackController::kSeekStepMs);
                    else if (code == 'D') controller.seekRelative(-PlaybackController::kSeekStepMs);
                    else if (code == 'A') controller.setVolume(controller.volume() + 0.05);
                    else if (code == 'B') controller.setVolume(controller.volume() - 0.05);
                    continue;
                }
                const char c = pendingEscape.at(0);
                pendingEscape.remove(0, 1);
                switch (c) {
                case ' ': player.togglePlayPause(); break;
                case 'n': player.next(); break;
                case 'p': player.previous(); break;
                case '+': case '=': controller.setVolume(controller.volume() + 0.05); break;
                case '-': controller.setVolume(controller.volume() - 0.05); break;
                case 's': player.setShuffle(!player.queue().shuffle()); break;
                case 'r': player.setRepeat(cycled(player.queue().repeat())); break;
                case 'q': case 'Q': QCoreApplication::quit(); break;
                default: break;
                }
            }
            statusLine();
        });
        out(QStringLiteral("keys: space pause · n/p next/prev · ←/→ seek · ↑/↓ or +/- volume · s shuffle · r repeat · q quit\n"));
    }
    if (::socketpair(AF_UNIX, SOCK_STREAM, 0, signalPipe) == 0) {
        std::signal(SIGINT, onSignal);
        std::signal(SIGTERM, onSignal);
    }
    QSocketNotifier signalNotifier(signalPipe[0], QSocketNotifier::Read);
    QObject::connect(&signalNotifier, &QSocketNotifier::activated, &app, [] {
        char byte;
        [[maybe_unused]] const ssize_t n = ::read(signalPipe[0], &byte, 1);
        QCoreApplication::quit();
    });

    const int code = QCoreApplication::exec();
    if (tty) out(QStringLiteral("\n"));
    if (scan) {
        scan->cancel();
        scan->wait();
    }
    metadata.shutdown();
    controller.shutdown();
    return code;
}
