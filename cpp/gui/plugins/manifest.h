// cpp/gui/plugins/manifest.h
// `plugin.json`: opis plugina (ko je, koju verziju API-ja traži i gde mu je ulazna tačka).
//
//     {
//       "schema": 1,
//       "id": "now-playing-file",
//       "name": "Now Playing to File",
//       "version": "1.0.0",
//       "api": 2,
//       "entry": "now-playing-file.so",
//       "description": "…",
//       "author": "Alen",
//       "permissions": ["playback"]
//     }
//
// `entry` je deljena biblioteka u folderu plugina (ime fajla, bez putanje). Ugrađeni pluginovi
// imaju "entry": "builtin". Manifesti starih Python pluginova ("api": 1, "entry": "modul:Klasa")
// se i dalje čitaju, ali takav plugin dobija status „Incompatible“ sa objašnjenjem.
#pragma once

#include <stdexcept>
#include <utility>

#include <QJsonValue>
#include <QList>
#include <QString>
#include <QStringList>

namespace aw {

inline const QString kManifestFile = QStringLiteral("plugin.json");
inline constexpr int kManifestSchema = 1;
inline const QString kBuiltinEntry = QStringLiteral("builtin");

// Šta plugin koristi; prikazuje se korisniku pre uključivanja. To su deklaracije, a ne zaštita:
// plugin radi sa istim pravima kao aplikacija.
const QList<std::pair<QString, QString>>& knownPermissions();
QString permissionDescription(const QString& permission);

class ManifestError : public std::runtime_error {
public:
    explicit ManifestError(const QString& message) : std::runtime_error(message.toStdString()), message_(message) {}
    QString message() const { return message_; }

private:
    QString message_;
};

struct PluginManifest {
    QString id;
    QString name;
    QString version;
    int api = 0;
    QString entry;
    QString directory;
    QString description;
    QString author;
    QString homepage;
    QStringList permissions;
    bool enabledByDefault = false;

    // Python plugin starije verzije ("modul:Klasa").
    bool pythonEntry() const { return entry.contains(u':'); }
    bool builtinEntry() const { return entry == kBuiltinEntry; }
};

// Baca ManifestError sa porukom šta tačno ne valja.
PluginManifest parseManifest(const QJsonValue& document, const QString& directory);
// Čita `<directory>/plugin.json` (radi i za Qt resurse, npr. ":/plugins/lyrics").
PluginManifest loadManifest(const QString& directory);

}  // namespace aw
