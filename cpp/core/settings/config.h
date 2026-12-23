// cpp/core/settings/config.h
// Verzionisana konfiguracija aplikacije: učitavanje, migracije, validacija i bezbedno čuvanje.
//
// Format fajla (config.json) je isti kao u Python verziji, pa obe verzije čitaju ista podešavanja.
#pragma once

#include <functional>
#include <map>

#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

namespace aw {

inline constexpr int kConfigSchemaVersion = 2;

struct PlaybackSettings {
    double volume = 0.8;          // perceptivna jačina 0..1 (pozicija klizača)
    bool muted = false;
    QString outputDevice;         // prazno = podrazumevani uređaj sistema
    bool shuffle = false;
    QString repeat = QStringLiteral("off");   // off | track | playlist
    int outputRate = 0;
    int periodMs = 0;
    int bufferMs = 500;
    bool direct = false;
    QString alsaHw = QStringLiteral("hw:0,0");
    int volumeStep = 5;           // % po Ctrl+↑/↓ i zubu točkića iznad tray ikone
    int seekStep = 5;             // sekundi po ←/→
    bool operator==(const PlaybackSettings&) const = default;
};

struct EqualizerSettings {
    bool enabled = false;
    double preampDb = 0.0;
    QList<double> gainsDb = QList<double>(10, 0.0);      // 31 Hz … 16 kHz
    QString preset = QStringLiteral("Flat");            // poslednji izabrani preset ("" = ručno podešeno)
    bool preventClipping = true;                        // preamp se sam spušta za vrh krive
    QMap<QString, QList<double>> userPresets;
    double stereoWidth = 1.0;                           // ExtraStereo: 1 = isključeno, 0 = mono, do 3
    bool operator==(const EqualizerSettings&) const = default;
};

// ReplayGain i crossfade (sekcija "audio"; vidi playback/audio_effects.h).
struct AudioSettings {
    QString replayGainMode = QStringLiteral("off");   // off | track | album | auto
    double replayGainPreampDb = 0.0;                   // -15 .. +15
    double replayGainUntaggedDb = 0.0;                 // fajlovi bez ReplayGain tagova, -15 .. +15
    bool replayGainPreventClipping = true;
    bool crossfade = false;
    double crossfadeSeconds = 4.0;                     // 0,5 .. 12
    int crossfadeManualMs = 0;                         // pretapanje pri ručnoj promeni pesme, 0 = ne (do 3000)
    bool crossfadeSameAlbum = false;                   // i između pesama istog albuma
    bool operator==(const AudioSettings&) const = default;
};

struct WindowSettings {
    QString geometry;             // QMainWindow::saveGeometry() kao base64
    QString lastDirectory;        // poslednji folder u dijalozima za dodavanje
    bool upNextVisible = false;
    bool trayIcon = true;         // ikona u sistemskoj traci
    bool closeToTray = false;     // zatvaranje prozora ga samo sakriva (muzika svira dalje)
    bool customTitleBar = true;   // sopstvena naslovna traka (bez okvira radne površine), kao u PyQt6 verziji
    QString titleBarStyle = QStringLiteral("classic");   // classic („kao Linux WM“) | modern (jedan red, kao PyQt6)
    bool wmThemeSync = false;     // tema za labwc/Openbox u bojama AudioWave teme, osvežava se sa temom
    bool showMenuBar = false;     // classic: red sa menijima stalno vidljiv (inače ☰, klik na ikonicu ili Alt)
    bool menuButton = true;       // classic: dugme ☰ u traci (bez njega meni otvara klik na ikonicu programa)
    bool operator==(const WindowSettings&) const = default;
};

struct PlaylistSettings {
    QStringList columns{QStringLiteral("artist"), QStringLiteral("title"), QStringLiteral("duration")};
    QMap<QString, int> columnWidths;   // piksela
    bool followPlaying = false;        // lista se sama pomera do pesme koja počne da svira
    int fontSize = 0;                  // tačaka; 0 = veličina iz sistema
    QString layout = QStringLiteral("compact");   // compact („12. Artist - Naslov … 3:58“) | columns
    bool operator==(const PlaylistSettings&) const = default;
};

struct AppearanceSettings {
    QString theme = QStringLiteral("midnight");   // id teme; nepoznat id → podrazumevana tema
    QString seekBar = QStringLiteral("classic");  // classic | waveform (talas pesme, kao u AIMP-u)
    QString waveformStyle = QStringLiteral("mirror");   // mirror | line | bars
    bool seekBarPulse = false;                    // i fajlovi pulsiraju u ritmu (radio uvek, uz waveform)
    bool operator==(const AppearanceSettings&) const = default;
};

// Biblioteka (View → Library): muzički folderi i izgled prikaza.
struct LibrarySettings {
    QStringList folders;                              // apsolutne putanje
    bool scanOnStartup = true;                        // pri pokretanju se pronađu novi i izmenjeni fajlovi
    QString view = QStringLiteral("albums");          // albums | artists | genres
    QString albumSort = QStringLiteral("artist");     // artist | title | year | added
    bool operator==(const LibrarySettings&) const = default;
};

struct PluginChoices {
    QStringList enabled;    // id-jevi koje je korisnik uključio
    QStringList disabled;   // i isključio (pobeđuje enabled_by_default)
    bool operator==(const PluginChoices&) const = default;
};

struct AppConfig {
    PlaybackSettings playback;
    EqualizerSettings equalizer;
    AudioSettings audio;
    WindowSettings window;
    PlaylistSettings playlist;
    AppearanceSettings appearance;
    LibrarySettings library;
    PluginChoices plugins;

    // Dovodi vrednosti u dozvoljeni opseg.
    void normalize();
    bool operator==(const AppConfig&) const = default;

    // JSON u istom obliku kao Python `asdict()` (snake_case ključevi), sa schema_version.
    QJsonObject toJson() const;
    // Prepisuje polja iz `raw` uz proveru tipova; nepoznata polja i pogrešni tipovi se ignorišu.
    void merge(const QJsonObject& raw);
};

// Migracija prima JSON verzije N i vraća JSON verzije N + 1.
using ConfigMigration = std::function<QJsonObject(QJsonObject)>;
using ConfigMigrations = std::map<int, ConfigMigration>;

const ConfigMigrations& configMigrations();

// Primenjuje migracije redom dok šema ne dostigne `target`.
QJsonObject migrateConfig(QJsonObject raw, int target = kConfigSchemaVersion,
                          const ConfigMigrations& migrations = configMigrations());

// Oštećen fajl se sačuva kao rezervna kopija (config.json.broken-<vreme>) i vraćaju se podrazumevane vrednosti.
AppConfig loadConfig(const QString& path);
// Atomično čuva konfiguraciju (normalizuje je pre upisa). Baca std::system_error.
void saveConfig(const QString& path, AppConfig& config);

}  // namespace aw
