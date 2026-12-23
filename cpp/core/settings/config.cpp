// cpp/core/settings/config.cpp
#include "config.h"

#include <algorithm>
#include <cmath>
#include <system_error>

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>

#include "playback/equalizer_curve.h"
#include "util/atomic_write.h"
#include "util/log.h"

namespace aw {

namespace {

// ---- čitanje polja uz proveru tipa (kao Python `_merge`) -----------------

bool isIntegral(const QJsonValue& v) {
    if (!v.isDouble()) return false;
    const double d = v.toDouble();
    return std::isfinite(d) && std::floor(d) == d && std::abs(d) < 9.0e15;
}

void warnType(const char* name, const QJsonValue& v, const char* expected) {
    const QString shown = QString::fromUtf8(QJsonDocument(QJsonArray{v}).toJson(QJsonDocument::Compact)).mid(1).chopped(1);
    qCWarning(lcConfig).noquote() << QStringLiteral("config: ignoring %1=%2 (expected %3)")
                                         .arg(QString::fromLatin1(name), shown, QString::fromLatin1(expected));
}

void readBool(const QJsonObject& o, const char* key, bool& out) {
    const auto it = o.find(QLatin1String(key));
    if (it != o.end() && it->isBool()) out = it->toBool();
}

void readDouble(const QJsonObject& o, const char* key, double& out) {
    const auto it = o.find(QLatin1String(key));
    if (it != o.end() && it->isDouble()) out = it->toDouble();
}

void readInt(const QJsonObject& o, const char* key, int& out) {
    const auto it = o.find(QLatin1String(key));
    if (it == o.end()) return;
    if (isIntegral(*it)) out = static_cast<int>(std::clamp(it->toDouble(), -2.0e9, 2.0e9));
    else warnType(key, *it, "int");
}

void readString(const QJsonObject& o, const char* key, QString& out) {
    const auto it = o.find(QLatin1String(key));
    if (it == o.end()) return;
    if (it->isString()) out = it->toString();
    else warnType(key, *it, "str");
}

// Lista stringova: element koji nije string se odbacuje (normalize bi ga ionako izbacio).
void readStringList(const QJsonObject& o, const char* key, QStringList& out) {
    const auto it = o.find(QLatin1String(key));
    if (it == o.end()) return;
    if (!it->isArray()) {
        warnType(key, *it, "list");
        return;
    }
    out.clear();
    for (const QJsonValue& v : it->toArray()) {
        if (v.isString()) out.append(v.toString());
    }
}

QJsonObject objectAt(const QJsonObject& o, const char* key) {
    const auto it = o.find(QLatin1String(key));
    return it != o.end() && it->isObject() ? it->toObject() : QJsonObject();
}

bool hasObject(const QJsonObject& o, const char* key) {
    const auto it = o.find(QLatin1String(key));
    return it != o.end() && it->isObject();
}

QJsonArray toArray(const QList<double>& values) {
    QJsonArray a;
    for (double v : values) a.append(v);
    return a;
}

QStringList unique(const QStringList& items) {
    QStringList out;
    QSet<QString> seen;
    for (const QString& s : items) {
        if (!s.isEmpty() && !seen.contains(s)) {
            seen.insert(s);
            out.append(s);
        }
    }
    return out;
}

const QSet<QString>& knownColumns() {
    static const QSet<QString> known{
        QStringLiteral("number"), QStringLiteral("title"), QStringLiteral("artist"), QStringLiteral("album"),
        QStringLiteral("duration"), QStringLiteral("album_artist"), QStringLiteral("genre"), QStringLiteral("year"),
        QStringLiteral("track_number"), QStringLiteral("format"), QStringLiteral("file_name"), QStringLiteral("path"),
        QStringLiteral("rating"), QStringLiteral("plays"), QStringLiteral("last_played"),
    };
    return known;
}

// 1.2.0: kolone plejliste se čuvaju po imenu (Preferences → Playlist), a ne kao blob QHeaderView-a.
// Stari raspored (# Title Artist Album Duration) se ne prenosi: novi podrazumevani je Artist, Title, Duration.
QJsonObject v1ToV2(QJsonObject raw) {
    const auto it = raw.find(QStringLiteral("window"));
    if (it != raw.end() && it->isObject()) {
        QJsonObject window = it->toObject();
        window.remove(QStringLiteral("playlist_columns"));
        raw.insert(QStringLiteral("window"), window);
    }
    return raw;
}

}  // namespace

// ---- AppConfig -------------------------------------------------------------

void AppConfig::normalize() {
    playback.volume = std::clamp(playback.volume, 0.0, 1.0);
    if (!std::isfinite(playback.volume)) playback.volume = 0.8;
    if (!QList<int>{0, 44100, 48000, 88200, 96000, 176400, 192000}.contains(playback.outputRate)) playback.outputRate = 0;
    playback.bufferMs = std::clamp(playback.bufferMs, 100, 5000);
    if (playback.periodMs) playback.periodMs = std::clamp(playback.periodMs, 5, 100);
    playback.volumeStep = std::clamp(playback.volumeStep, 1, 20);
    playback.seekStep = std::clamp(playback.seekStep, 1, 60);
    if (playlist.fontSize) playlist.fontSize = std::clamp(playlist.fontSize, 7, 24);
    if (playback.repeat != u"off" && playback.repeat != u"track" && playback.repeat != u"playlist") {
        playback.repeat = QStringLiteral("off");
    }

    equalizer.gainsDb = eq::clampGains(equalizer.gainsDb);
    const double preamp = std::isfinite(equalizer.preampDb) ? equalizer.preampDb : 0.0;
    equalizer.preampDb = eq::round1(std::clamp(preamp, -eq::kMaxDb, eq::kMaxDb));
    QMap<QString, QList<double>> presets;
    for (auto it = equalizer.userPresets.cbegin(); it != equalizer.userPresets.cend(); ++it) {
        const QString name = it.key().trimmed().left(40);
        if (!name.isEmpty()) presets.insert(name, eq::clampGains(it.value()));
    }
    equalizer.userPresets = presets;
    equalizer.stereoWidth = std::isfinite(equalizer.stereoWidth) ? std::clamp(equalizer.stereoWidth, 0.0, 3.0) : 1.0;
    equalizer.stereoWidth = std::round(equalizer.stereoWidth * 100.0) / 100.0;

    static const QStringList rgModes{QStringLiteral("off"), QStringLiteral("track"), QStringLiteral("album"),
                                     QStringLiteral("auto")};
    if (!rgModes.contains(audio.replayGainMode)) audio.replayGainMode = QStringLiteral("off");
    const auto db = [](double v) { return eq::round1(std::isfinite(v) ? std::clamp(v, -15.0, 15.0) : 0.0); };
    audio.replayGainPreampDb = db(audio.replayGainPreampDb);
    audio.replayGainUntaggedDb = db(audio.replayGainUntaggedDb);
    audio.crossfadeSeconds = eq::round1(std::isfinite(audio.crossfadeSeconds)
                                            ? std::clamp(audio.crossfadeSeconds, 0.5, 12.0)
                                            : 4.0);
    audio.crossfadeManualMs = std::clamp(audio.crossfadeManualMs, 0, 3000);

    QStringList columns;
    for (const QString& c : unique(playlist.columns)) {
        if (knownColumns().contains(c)) columns.append(c);
    }
    if (!columns.contains(QStringLiteral("title"))) columns.prepend(QStringLiteral("title"));
    playlist.columns = columns;
    QMap<QString, int> widths;
    for (auto it = playlist.columnWidths.cbegin(); it != playlist.columnWidths.cend(); ++it) {
        if (knownColumns().contains(it.key()) && it.value() >= 16 && it.value() <= 4000) widths.insert(it.key(), it.value());
    }
    playlist.columnWidths = widths;

    if (appearance.theme.trimmed().isEmpty()) appearance.theme = QStringLiteral("midnight");
    if (appearance.seekBar != u"classic" && appearance.seekBar != u"waveform") appearance.seekBar = QStringLiteral("classic");
    if (appearance.waveformStyle != u"mirror" && appearance.waveformStyle != u"line" && appearance.waveformStyle != u"bars") {
        appearance.waveformStyle = QStringLiteral("mirror");
    }
    QStringList folders;
    for (const QString& f : library.folders) {
        QString clean = QDir::cleanPath(f.trimmed());
        if (clean.isEmpty() || !QDir::isAbsolutePath(clean)) continue;
        if (!folders.contains(clean)) folders.append(clean);
    }
    library.folders = folders;
    static const QStringList views{QStringLiteral("albums"), QStringLiteral("artists"), QStringLiteral("genres")};
    if (!views.contains(library.view)) library.view = QStringLiteral("albums");
    static const QStringList sorts{QStringLiteral("artist"), QStringLiteral("title"), QStringLiteral("year"),
                                   QStringLiteral("added")};
    if (!sorts.contains(library.albumSort)) library.albumSort = QStringLiteral("artist");
    plugins.enabled = unique(plugins.enabled);
    plugins.disabled = unique(plugins.disabled);
}

QJsonObject AppConfig::toJson() const {
    QJsonObject presets;
    for (auto it = equalizer.userPresets.cbegin(); it != equalizer.userPresets.cend(); ++it) {
        presets.insert(it.key(), toArray(it.value()));
    }
    QJsonObject widths;
    for (auto it = playlist.columnWidths.cbegin(); it != playlist.columnWidths.cend(); ++it) {
        widths.insert(it.key(), it.value());
    }
    return QJsonObject{
        {QStringLiteral("schema_version"), kConfigSchemaVersion},
        {QStringLiteral("playback"), QJsonObject{
            {QStringLiteral("volume"), playback.volume},
            {QStringLiteral("muted"), playback.muted},
            {QStringLiteral("output_device"), playback.outputDevice},
            {QStringLiteral("output_rate"), playback.outputRate},
            {QStringLiteral("period_ms"), playback.periodMs},
            {QStringLiteral("buffer_ms"), playback.bufferMs},
            {QStringLiteral("direct_pcm16"), playback.direct},
            {QStringLiteral("alsa_hw"), playback.alsaHw},
            {QStringLiteral("shuffle"), playback.shuffle},
            {QStringLiteral("repeat"), playback.repeat},
            {QStringLiteral("volume_step"), playback.volumeStep},
            {QStringLiteral("seek_step"), playback.seekStep},
        }},
        {QStringLiteral("equalizer"), QJsonObject{
            {QStringLiteral("enabled"), equalizer.enabled},
            {QStringLiteral("preamp_db"), equalizer.preampDb},
            {QStringLiteral("gains_db"), toArray(equalizer.gainsDb)},
            {QStringLiteral("preset"), equalizer.preset},
            {QStringLiteral("prevent_clipping"), equalizer.preventClipping},
            {QStringLiteral("user_presets"), presets},
            {QStringLiteral("stereo_width"), equalizer.stereoWidth},
        }},
        {QStringLiteral("audio"), QJsonObject{
            {QStringLiteral("replaygain_mode"), audio.replayGainMode},
            {QStringLiteral("replaygain_preamp_db"), audio.replayGainPreampDb},
            {QStringLiteral("replaygain_untagged_db"), audio.replayGainUntaggedDb},
            {QStringLiteral("replaygain_prevent_clipping"), audio.replayGainPreventClipping},
            {QStringLiteral("crossfade"), audio.crossfade},
            {QStringLiteral("crossfade_seconds"), audio.crossfadeSeconds},
            {QStringLiteral("crossfade_manual_ms"), audio.crossfadeManualMs},
            {QStringLiteral("crossfade_same_album"), audio.crossfadeSameAlbum},
        }},
        {QStringLiteral("window"), QJsonObject{
            {QStringLiteral("geometry"), window.geometry},
            {QStringLiteral("last_directory"), window.lastDirectory},
            {QStringLiteral("up_next_visible"), window.upNextVisible},
            {QStringLiteral("tray_icon"), window.trayIcon},
            {QStringLiteral("close_to_tray"), window.closeToTray},
            {QStringLiteral("custom_title_bar"), window.customTitleBar},
            {QStringLiteral("title_bar_style"), window.titleBarStyle},
            {QStringLiteral("wm_theme_sync"), window.wmThemeSync},
            {QStringLiteral("show_menu_bar"), window.showMenuBar},
            {QStringLiteral("menu_button"), window.menuButton},
        }},
        {QStringLiteral("playlist"), QJsonObject{
            {QStringLiteral("columns"), QJsonArray::fromStringList(playlist.columns)},
            {QStringLiteral("column_widths"), widths},
            {QStringLiteral("follow_playing"), playlist.followPlaying},
            {QStringLiteral("font_size"), playlist.fontSize},
            {QStringLiteral("layout"), playlist.layout},
        }},
        {QStringLiteral("appearance"), QJsonObject{
            {QStringLiteral("theme"), appearance.theme},
            {QStringLiteral("seek_bar"), appearance.seekBar},
            {QStringLiteral("waveform_style"), appearance.waveformStyle},
            {QStringLiteral("seek_bar_pulse"), appearance.seekBarPulse},
        }},
        {QStringLiteral("library"), QJsonObject{
            {QStringLiteral("folders"), QJsonArray::fromStringList(library.folders)},
            {QStringLiteral("scan_on_startup"), library.scanOnStartup},
            {QStringLiteral("view"), library.view},
            {QStringLiteral("album_sort"), library.albumSort},
        }},
        {QStringLiteral("plugins"), QJsonObject{
            {QStringLiteral("enabled"), QJsonArray::fromStringList(plugins.enabled)},
            {QStringLiteral("disabled"), QJsonArray::fromStringList(plugins.disabled)},
        }},
    };
}

void AppConfig::merge(const QJsonObject& raw) {
    if (hasObject(raw, "playback")) {
        const QJsonObject o = objectAt(raw, "playback");
        readDouble(o, "volume", playback.volume);
        readBool(o, "muted", playback.muted);
        readString(o, "output_device", playback.outputDevice);
        readInt(o, "output_rate", playback.outputRate);
        readInt(o, "period_ms", playback.periodMs);
        readInt(o, "buffer_ms", playback.bufferMs);
        readBool(o, "direct_pcm16", playback.direct);
        readString(o, "alsa_hw", playback.alsaHw);
        readBool(o, "shuffle", playback.shuffle);
        readString(o, "repeat", playback.repeat);
        readInt(o, "volume_step", playback.volumeStep);
        readInt(o, "seek_step", playback.seekStep);
    }
    if (hasObject(raw, "equalizer")) {
        const QJsonObject o = objectAt(raw, "equalizer");
        readBool(o, "enabled", equalizer.enabled);
        readDouble(o, "preamp_db", equalizer.preampDb);
        if (const auto it = o.find(QStringLiteral("gains_db")); it != o.end()) {
            if (it->isArray()) equalizer.gainsDb = eq::clampGains(*it, 1.0e9);
            else warnType("gains_db", *it, "list");
        }
        readString(o, "preset", equalizer.preset);
        readBool(o, "prevent_clipping", equalizer.preventClipping);
        readDouble(o, "stereo_width", equalizer.stereoWidth);
        if (const auto it = o.find(QStringLiteral("user_presets")); it != o.end()) {
            if (it->isObject()) {
                equalizer.userPresets.clear();
                const QJsonObject presets = it->toObject();
                for (auto p = presets.begin(); p != presets.end(); ++p) {
                    if (p->isArray()) equalizer.userPresets.insert(p.key(), eq::clampGains(*p, 1.0e9));
                }
            } else {
                warnType("user_presets", *it, "dict");
            }
        }
    }
    if (hasObject(raw, "window")) {
        const QJsonObject o = objectAt(raw, "window");
        readString(o, "geometry", window.geometry);
        readString(o, "last_directory", window.lastDirectory);
        readBool(o, "up_next_visible", window.upNextVisible);
        readBool(o, "tray_icon", window.trayIcon);
        readBool(o, "close_to_tray", window.closeToTray);
        readBool(o, "custom_title_bar", window.customTitleBar);
        readString(o, "title_bar_style", window.titleBarStyle);
        if (window.titleBarStyle != u"classic" && window.titleBarStyle != u"modern") window.titleBarStyle = QStringLiteral("classic");
        readBool(o, "wm_theme_sync", window.wmThemeSync);
        readBool(o, "show_menu_bar", window.showMenuBar);
        readBool(o, "menu_button", window.menuButton);
    }
    if (hasObject(raw, "playlist")) {
        const QJsonObject o = objectAt(raw, "playlist");
        readStringList(o, "columns", playlist.columns);
        if (const auto it = o.find(QStringLiteral("column_widths")); it != o.end()) {
            if (it->isObject()) {
                playlist.columnWidths.clear();
                const QJsonObject widths = it->toObject();
                for (auto w = widths.begin(); w != widths.end(); ++w) {
                    if (isIntegral(*w)) playlist.columnWidths.insert(w.key(), static_cast<int>(std::clamp(w->toDouble(), -1.0, 1.0e6)));
                }
            } else {
                warnType("column_widths", *it, "dict");
            }
        }
        readBool(o, "follow_playing", playlist.followPlaying);
        readInt(o, "font_size", playlist.fontSize);
        readString(o, "layout", playlist.layout);
        if (playlist.layout != u"compact" && playlist.layout != u"columns") playlist.layout = QStringLiteral("compact");
    }
    if (hasObject(raw, "audio")) {
        const QJsonObject o = objectAt(raw, "audio");
        readString(o, "replaygain_mode", audio.replayGainMode);
        readDouble(o, "replaygain_preamp_db", audio.replayGainPreampDb);
        readDouble(o, "replaygain_untagged_db", audio.replayGainUntaggedDb);
        readBool(o, "replaygain_prevent_clipping", audio.replayGainPreventClipping);
        readBool(o, "crossfade", audio.crossfade);
        readDouble(o, "crossfade_seconds", audio.crossfadeSeconds);
        readInt(o, "crossfade_manual_ms", audio.crossfadeManualMs);
        readBool(o, "crossfade_same_album", audio.crossfadeSameAlbum);
    }
    if (hasObject(raw, "appearance")) {
        const QJsonObject o = objectAt(raw, "appearance");
        readString(o, "theme", appearance.theme);
        readString(o, "seek_bar", appearance.seekBar);
        readString(o, "waveform_style", appearance.waveformStyle);
        readBool(o, "seek_bar_pulse", appearance.seekBarPulse);
    }
    if (hasObject(raw, "library")) {
        const QJsonObject o = objectAt(raw, "library");
        readStringList(o, "folders", library.folders);
        readBool(o, "scan_on_startup", library.scanOnStartup);
        readString(o, "view", library.view);
        readString(o, "album_sort", library.albumSort);
    }
    if (hasObject(raw, "plugins")) {
        const QJsonObject o = objectAt(raw, "plugins");
        readStringList(o, "enabled", plugins.enabled);
        readStringList(o, "disabled", plugins.disabled);
    }
}

// ---- migracije, učitavanje, čuvanje --------------------------------------

const ConfigMigrations& configMigrations() {
    static const ConfigMigrations migrations{{1, v1ToV2}};
    return migrations;
}

QJsonObject migrateConfig(QJsonObject raw, int target, const ConfigMigrations& migrations) {
    const QJsonValue v = raw.value(QStringLiteral("schema_version"));
    int version = isIntegral(v) ? static_cast<int>(v.toDouble()) : target;
    while (version < target) {
        const auto step = migrations.find(version);
        if (step == migrations.end()) {
            qCWarning(lcConfig, "config: no migration from schema %d, using defaults for unknown fields", version);
            break;
        }
        raw = step->second(raw);
        ++version;
    }
    raw.insert(QStringLiteral("schema_version"), target);
    return raw;
}

AppConfig loadConfig(const QString& path) {
    AppConfig config;
    QFile file(path);
    if (!file.exists()) return config;

    QString problem;
    QJsonDocument document;
    if (!file.open(QIODevice::ReadOnly)) {
        problem = file.errorString();
    } else {
        QJsonParseError error{};
        document = QJsonDocument::fromJson(file.readAll(), &error);
        file.close();
        if (error.error != QJsonParseError::NoError) problem = error.errorString();
    }
    if (!problem.isEmpty()) {
        const QString backup = path + QStringLiteral(".broken-%1").arg(QDateTime::currentSecsSinceEpoch());
        qCCritical(lcConfig).noquote() << "config: cannot read" << path << u'(' + problem + QStringLiteral(");")
                                       << "keeping a copy at" << backup;
        if (!QFile::rename(path, backup)) qCCritical(lcConfig) << "config: cannot back up broken file";
        return config;
    }
    if (document.isObject()) config.merge(migrateConfig(document.object()));
    config.normalize();
    return config;
}

void saveConfig(const QString& path, AppConfig& config) {
    config.normalize();
    atomicWriteText(path, QString::fromUtf8(QJsonDocument(config.toJson()).toJson(QJsonDocument::Indented)));
}

}  // namespace aw
