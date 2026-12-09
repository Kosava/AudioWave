// cpp/core/settings/paths.h
// Lokacije podešavanja, podataka, keša i logova prema XDG Base Directory specifikaciji.
#pragma once

#include <QHash>
#include <QString>

namespace aw {

inline constexpr char kAppId[] = "audiowave";      // program, .desktop, ikonica, D-Bus, socket
inline constexpr char kAppName[] = "AudioWave";
// Folderi podešavanja i podataka (~/.config/audiowave-next, ~/.local/share/audiowave-next…) zadržavaju
// ime iz vremena kad se program zvao AudioWave Next: postojeća podešavanja, plejliste, biblioteka i
// pluginovi ostaju na mestu, a ~/.config/audiowave i dalje pripada staroj Python verziji.
inline constexpr char kDataId[] = "audiowave-next";

// Sve putanje koje aplikacija koristi. Instanca se prosleđuje servisima, nema globalnog stanja.
struct AppPaths {
    QString configDir;
    QString dataDir;
    QString cacheDir;
    QString stateDir;

    // `env` = nullptr: prave promenljive okruženja procesa.
    static AppPaths fromEnvironment(const QHash<QString, QString>* env = nullptr,
                                    const QString& appId = QString::fromLatin1(kDataId));

    QString configFile() const { return configDir + QStringLiteral("/config.json"); }
    QString logDir() const { return stateDir + QStringLiteral("/logs"); }
    QString pluginsDir() const { return dataDir + QStringLiteral("/plugins"); }
    QString pluginDataDir() const { return dataDir + QStringLiteral("/plugin-data"); }
    QString pluginSettingsDir() const { return configDir + QStringLiteral("/plugins"); }
    QString libraryDb() const { return dataDir + QStringLiteral("/library.db"); }
    QString themesDir() const { return dataDir + QStringLiteral("/themes"); }
    QString themeCacheDir() const { return cacheDir + QStringLiteral("/theme-assets"); }
    QString sessionDir() const { return dataDir + QStringLiteral("/session"); }

    // Kreira direktorijume koji moraju postojati pri pokretanju.
    void ensure() const;
};

}  // namespace aw
