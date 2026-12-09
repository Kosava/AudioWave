// cpp/tests/core/test_settings.cpp
// XDG putanje, atomično upisivanje, verzionisana konfiguracija, formatiranje vremena i prirodno sortiranje.
#include <QJsonArray>

#include <algorithm>
#include <system_error>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#ifndef _WIN32
#include <sys/stat.h>
#endif

#include "settings/config.h"
#include "settings/paths.h"
#include "test_support.h"
#include "util/atomic_write.h"
#include "util/natural_sort.h"
#include "util/time_format.h"

using namespace aw;
using namespace aw::test;

namespace {

QJsonObject readJson(const QString& path) { return QJsonDocument::fromJson(readText(path).toUtf8()).object(); }

void writeJson(const QString& path, const QJsonObject& o) { touch(path, QJsonDocument(o).toJson()); }

}  // namespace

class TestSettings : public QObject {
    Q_OBJECT

private slots:
    // ---- putanje ------------------------------------------------------------
#ifdef _WIN32
    void pathsFollowAppData() {
        QTemporaryDir tmp;
        const QString t = tmp.path();
        const QHash<QString, QString> env{{QStringLiteral("APPDATA"), QDir::toNativeSeparators(t + QStringLiteral("/roaming"))},
                                          {QStringLiteral("LOCALAPPDATA"), t + QStringLiteral("/local")}};
        const AppPaths paths = AppPaths::fromEnvironment(&env, QStringLiteral("aw"));
        QCOMPARE(paths.configDir, t + QStringLiteral("/roaming/aw"));
        QCOMPARE(paths.dataDir, t + QStringLiteral("/local/aw/data"));
        QCOMPARE(paths.cacheDir, t + QStringLiteral("/local/aw/cache"));
        QCOMPARE(paths.logDir(), t + QStringLiteral("/local/aw/state/logs"));
    }

    void audiowaveHomeOverridesAppData() {
        QTemporaryDir tmp;
        const QHash<QString, QString> env{{QStringLiteral("APPDATA"), QStringLiteral("C:/nowhere")},
                                          {QStringLiteral("AUDIOWAVE_HOME"), tmp.path()}};
        const AppPaths paths = AppPaths::fromEnvironment(&env, QStringLiteral("aw"));
        QCOMPARE(paths.configDir, tmp.path() + QStringLiteral("/aw"));
        QCOMPARE(paths.dataDir, tmp.path() + QStringLiteral("/aw/data"));
    }
#else
    void pathsFollowXdgVariables() {
        QTemporaryDir tmp;
        const QString t = tmp.path();
        const QHash<QString, QString> env{{QStringLiteral("HOME"), t + QStringLiteral("/home")},
                                          {QStringLiteral("XDG_CONFIG_HOME"), t + QStringLiteral("/cfg")},
                                          {QStringLiteral("XDG_DATA_HOME"), t + QStringLiteral("/data")},
                                          {QStringLiteral("XDG_CACHE_HOME"), t + QStringLiteral("/cache")},
                                          {QStringLiteral("XDG_STATE_HOME"), t + QStringLiteral("/state")}};
        const AppPaths paths = AppPaths::fromEnvironment(&env, QStringLiteral("aw"));
        QCOMPARE(paths.configDir, t + QStringLiteral("/cfg/aw"));
        QCOMPARE(paths.dataDir, t + QStringLiteral("/data/aw"));
        QCOMPARE(paths.cacheDir, t + QStringLiteral("/cache/aw"));
        QCOMPARE(paths.logDir(), t + QStringLiteral("/state/aw/logs"));
        QVERIFY(paths.configFile().endsWith(QStringLiteral("/config.json")));
    }

    void pathsDefaultUnderHomeAndIgnoreRelative() {
        QTemporaryDir tmp;
        const QHash<QString, QString> env{{QStringLiteral("HOME"), tmp.path()},
                                          {QStringLiteral("XDG_CONFIG_HOME"), QStringLiteral("relative/dir")}};
        const AppPaths paths = AppPaths::fromEnvironment(&env, QStringLiteral("aw"));
        QCOMPARE(paths.configDir, tmp.path() + QStringLiteral("/.config/aw"));
        QCOMPARE(paths.dataDir, tmp.path() + QStringLiteral("/.local/share/aw"));
        QCOMPARE(paths.stateDir, tmp.path() + QStringLiteral("/.local/state/aw"));
    }
#endif

    void pathsEnsureCreatesDirectories() {
        QTemporaryDir tmp;
        const QHash<QString, QString> env{{QStringLiteral("HOME"), tmp.path()}};
        const AppPaths paths = AppPaths::fromEnvironment(&env, QStringLiteral("aw"));
        paths.ensure();
        for (const QString& dir : {paths.configDir, paths.dataDir, paths.cacheDir, paths.logDir()}) {
            QVERIFY(QFileInfo(dir).isDir());
        }
    }

    // ---- atomično upisivanje ------------------------------------------------
    void atomicWriteCreatesAndReplaces() {
        QTemporaryDir tmp;
        const QString target = tmp.path() + QStringLiteral("/sub/file.txt");
        atomicWriteText(target, QStringLiteral("one"));
        atomicWriteText(target, QStringLiteral("two"));
        QCOMPARE(readText(target), QStringLiteral("two"));
        QCOMPARE(QDir(tmp.path() + QStringLiteral("/sub")).entryList(QDir::Files | QDir::Hidden), QStringList{QStringLiteral("file.txt")});
    }

#ifndef _WIN32   // Windows nema POSIX dozvole
    void atomicWriteKeepsExistingMode() {
        QTemporaryDir tmp;
        const QString target = touch(tmp.path() + QStringLiteral("/private.txt"), "x");
        ::chmod(QFile::encodeName(target).constData(), 0600);
        atomicWriteText(target, QStringLiteral("y"));
        struct stat st {};
        ::stat(QFile::encodeName(target).constData(), &st);
        QCOMPARE(st.st_mode & 07777, 0600u);
        QCOMPARE(readText(target), QStringLiteral("y"));
    }
#endif

    void atomicWriteLeavesNothingBehindOnFailure() {
        QTemporaryDir tmp;
        // Zamena ne može da uspe (cilj je folder): ništa se ne menja i ne ostaje privremeni fajl.
        const QString target = tmp.path() + QStringLiteral("/keep");
        QDir().mkpath(target + QStringLiteral("/inside"));
        QVERIFY_THROWS_EXCEPTION(std::system_error, atomicWriteText(target, QStringLiteral("new")));
        QVERIFY(QFileInfo(target).isDir());
        QCOMPARE(QDir(tmp.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot), QStringList{QStringLiteral("keep")});
    }

    // ---- konfiguracija -----------------------------------------------------
    void missingConfigGivesDefaults() {
        QTemporaryDir tmp;
        QCOMPARE(loadConfig(tmp.path() + QStringLiteral("/config.json")), AppConfig());
    }

    void configRoundtrip() {
        QTemporaryDir tmp;
        const QString path = tmp.path() + QStringLiteral("/config.json");
        AppConfig config;
        config.playback.volume = 0.35;
        config.playback.muted = true;
        config.playback.outputDevice = QStringLiteral("USB DAC");
        config.window.geometry = QStringLiteral("AAAA");
        config.equalizer.userPresets.insert(QStringLiteral("Moj"), QList<double>(10, 1.5));
        config.playlist.columnWidths.insert(QStringLiteral("album"), 120);
        config.plugins.enabled = {QStringLiteral("lyrics")};
        config.playlist.layout = QStringLiteral("columns");
        config.window.customTitleBar = false;
        config.window.titleBarStyle = QStringLiteral("modern");
        config.window.wmThemeSync = true;
        config.window.showMenuBar = true;
        config.window.menuButton = false;
        saveConfig(path, config);
        QCOMPARE(readJson(path).value(QStringLiteral("schema_version")).toInt(), kConfigSchemaVersion);
        QCOMPARE(readJson(path).value(QStringLiteral("playback")).toObject().value(QStringLiteral("output_device")).toString(),
                 QStringLiteral("USB DAC"));
        QCOMPARE(loadConfig(path), config);
    }

    void brokenConfigIsBackedUp() {
        QTemporaryDir tmp;
        const QString path = touch(tmp.path() + QStringLiteral("/config.json"), "{ not json");
        QCOMPARE(loadConfig(path), AppConfig());
        QVERIFY(!QFile::exists(path));
        QCOMPARE(QDir(tmp.path()).entryList({QStringLiteral("config.json.broken-*")}).size(), 1);
    }

    void wrongTypesAreIgnoredAndValuesClamped() {
        QTemporaryDir tmp;
        const QString path = tmp.path() + QStringLiteral("/config.json");
        writeJson(path, QJsonObject{{QStringLiteral("schema_version"), 1},
                                    {QStringLiteral("playback"), QJsonObject{{QStringLiteral("volume"), 7},
                                                                             {QStringLiteral("muted"), QStringLiteral("yes")},
                                                                             {QStringLiteral("unknown"), 1}}},
                                    {QStringLiteral("window"), QJsonObject{{QStringLiteral("geometry"), 5},
                                                                           {QStringLiteral("title_bar_style"), QStringLiteral("fancy")}}},
                                    {QStringLiteral("playlist"), QJsonObject{{QStringLiteral("layout"), QStringLiteral("grid")}}}});
        const AppConfig config = loadConfig(path);
        QCOMPARE(config.playlist.layout, QStringLiteral("compact"));   // nepoznat raspored → u jednom redu
        QVERIFY(config.window.customTitleBar);
        QCOMPARE(config.window.titleBarStyle, QStringLiteral("classic"));   // nepoznat stil → classic
        QVERIFY(!config.window.wmThemeSync);
        QVERIFY(!config.window.showMenuBar);   // meniji u ☰, red na Alt
        QVERIFY(config.window.menuButton);     // ☰ podrazumevano postoji
        QCOMPARE(config.playback.volume, 1.0);
        QCOMPARE(config.playback.muted, false);
        QCOMPARE(config.window.geometry, QString());
    }

    void migrationsRunInOrder() {
        ConfigMigrations migrations{{1, [](QJsonObject raw) {
            raw.insert(QStringLiteral("playback"), QJsonObject{{QStringLiteral("volume"), raw.take(QStringLiteral("old_volume"))}});
            return raw;
        }}};
        const QJsonObject raw = migrateConfig(QJsonObject{{QStringLiteral("schema_version"), 1},
                                                          {QStringLiteral("old_volume"), 0.5}}, 2, migrations);
        QCOMPARE(raw, (QJsonObject{{QStringLiteral("schema_version"), 2},
                                   {QStringLiteral("playback"), QJsonObject{{QStringLiteral("volume"), 0.5}}}}));
    }

    void v1ConfigGetsNewDefaultColumns() {
        QTemporaryDir tmp;
        const QString path = tmp.path() + QStringLiteral("/config.json");
        writeJson(path, QJsonObject{{QStringLiteral("schema_version"), 1},
                                    {QStringLiteral("window"), QJsonObject{{QStringLiteral("playlist_columns"), QStringLiteral("AAAA")},
                                                                           {QStringLiteral("tray_icon"), false}}},
                                    {QStringLiteral("playlist"), QJsonObject{{QStringLiteral("columns"), QJsonArray{QStringLiteral("bogus")}}}}});
        AppConfig config = loadConfig(path);
        QCOMPARE(config.playlist.columns, QStringList{QStringLiteral("title")});   // nepoznate kolone se odbacuju
        QCOMPARE(config.window.trayIcon, false);
        writeJson(path, QJsonObject{{QStringLiteral("schema_version"), 1},
                                    {QStringLiteral("window"), QJsonObject{{QStringLiteral("playlist_columns"), QStringLiteral("AAAA")}}}});
        config = loadConfig(path);
        QCOMPARE(config.playlist.columns,
                 (QStringList{QStringLiteral("artist"), QStringLiteral("title"), QStringLiteral("duration")}));
        saveConfig(path, config);
        const QJsonObject saved = readJson(path);
        QCOMPARE(saved.value(QStringLiteral("schema_version")).toInt(), 2);
        QVERIFY(!saved.value(QStringLiteral("window")).toObject().contains(QStringLiteral("playlist_columns")));
        config.playlist.columns = {QStringLiteral("album"), QStringLiteral("album"), QStringLiteral("artist")};
        config.playlist.columnWidths = {{QStringLiteral("album"), 120}, {QStringLiteral("nope"), 50}, {QStringLiteral("title"), 5}};
        config.normalize();
        QCOMPARE(config.playlist.columns, (QStringList{QStringLiteral("title"), QStringLiteral("album"), QStringLiteral("artist")}));
        QCOMPARE(config.playlist.columnWidths, (QMap<QString, int>{{QStringLiteral("album"), 120}}));
    }

    void readsConfigWrittenByPythonVersion() {
        // Stvaran oblik config.json iz Python verzije (json.dumps(indent=2)).
        QTemporaryDir tmp;
        const QString path = touch(tmp.path() + QStringLiteral("/config.json"), R"({
  "schema_version": 2,
  "playback": {"volume": 0.42, "muted": false, "output_device": "", "shuffle": true, "repeat": "playlist",
               "volume_step": 7, "seek_step": 10},
  "equalizer": {"enabled": true, "preamp_db": -2.5, "gains_db": [1, 2, 3, 4, 5, 6, 7, 8, 9, 10.04],
                "preset": "", "prevent_clipping": true, "user_presets": {"Moj": [1, 1, 1, 1, 1, 1, 1, 1, 1, 1]}},
  "window": {"geometry": "AdnQywAD", "last_directory": "/home/alen/Muzika", "up_next_visible": true,
             "tray_icon": true, "close_to_tray": true},
  "playlist": {"columns": ["number", "artist", "title", "duration"], "column_widths": {"title": 300},
               "follow_playing": true, "font_size": 11},
  "appearance": {"theme": "nord"},
  "plugins": {"enabled": ["lyrics", "mpris"], "disabled": ["gamepad"]}
}
)");
        const AppConfig c = loadConfig(path);
        QCOMPARE(c.playback.volume, 0.42);
        QCOMPARE(c.playback.repeat, QStringLiteral("playlist"));
        QCOMPARE(c.playback.volumeStep, 7);
        QVERIFY(c.equalizer.enabled);
        QCOMPARE(c.equalizer.gainsDb.last(), 10.0);
        QCOMPARE(c.equalizer.userPresets.value(QStringLiteral("Moj")).size(), 10);
        QCOMPARE(c.window.lastDirectory, QStringLiteral("/home/alen/Muzika"));
        QCOMPARE(c.playlist.columns.first(), QStringLiteral("number"));
        QCOMPARE(c.playlist.columnWidths.value(QStringLiteral("title")), 300);
        QCOMPARE(c.appearance.theme, QStringLiteral("nord"));
        QCOMPARE(c.plugins.disabled, QStringList{QStringLiteral("gamepad")});
    }

    // ---- vreme i prirodno sortiranje ------------------------------------------
    void formatMsValues() {
        QCOMPARE(formatMs(0), QStringLiteral("0:00"));
        QCOMPARE(formatMs(999), QStringLiteral("0:00"));
        QCOMPARE(formatMs(5'000), QStringLiteral("0:05"));
        QCOMPARE(formatMs(65'000), QStringLiteral("1:05"));
        QCOMPARE(formatMs(3'600'000), QStringLiteral("1:00:00"));
        QCOMPARE(formatMs(3'725'000), QStringLiteral("1:02:05"));
        QCOMPARE(formatMs(-1), QStringLiteral("--:--"));
        QCOMPARE(formatMs(std::nullopt), QStringLiteral("--:--"));
    }

    void naturalOrder() {
        QStringList names{QStringLiteral("Track 10"), QStringLiteral("track 2"), QStringLiteral("Track 1"),
                          QStringLiteral("a"), QStringLiteral("A1"), QStringLiteral("a01b"), QStringLiteral("a1a"),
                          QStringLiteral("x99999999999999999999999"), QStringLiteral("x100000000000000000000000")};
        std::stable_sort(names.begin(), names.end(), naturalLess);
        QCOMPARE(names, (QStringList{QStringLiteral("a"), QStringLiteral("A1"), QStringLiteral("a1a"), QStringLiteral("a01b"),
                                     QStringLiteral("Track 1"), QStringLiteral("track 2"), QStringLiteral("Track 10"),
                                     QStringLiteral("x99999999999999999999999"), QStringLiteral("x100000000000000000000000")}));
        QVERIFY(naturalKey(QStringLiteral("007")) == naturalKey(QStringLiteral("7")));
    }
};

QTEST_GUILESS_MAIN(TestSettings)
#include "test_settings.moc"
