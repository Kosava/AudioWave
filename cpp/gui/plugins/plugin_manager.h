// cpp/gui/plugins/plugin_manager.h
// PluginManager: pronalazi pluginove, uključuje ih i isključuje bez restarta i drži njihovo stanje.
//
// Pluginovi su na dva mesta:
// - ugrađeni: prevedeni u aplikaciju (Lyrics, Radio Finder, Sleep Timer…), manifest u resursima;
// - korisnički: `~/.local/share/audiowave-next/plugins/<id>/` — folder sa plugin.json i deljenom
//   bibliotekom (.so) napravljenom protiv <audiowave/plugin_api.h>.
//
// Bezbednost: plugin radi sa istim pravima kao aplikacija, pa su korisnički pluginovi
// podrazumevano isključeni, a Plugin Manager pita pre uključivanja. Ugrađeni se uključuju prema
// svom `enabled_by_default`. Isključen korisnički plugin se izbacuje iz memorije, a svako
// uključivanje učitava biblioteku iz sopstvene privremene kopije (vidi loadLibrary u .cpp), pa
// Reload uvek dobija novu verziju koda, čak i kad stara ne može da se izbaci iz memorije.
#pragma once

#include <functional>
#include <memory>
#include <optional>

#include <QMap>
#include <QObject>
#include <QPluginLoader>
#include <QString>

#include <audiowave/plugin_api.h>

#include "plugins/manifest.h"
#include "plugins/plugin_context.h"
#include "settings/config.h"

namespace aw {

inline constexpr double kSlowActivationMs = 200;

enum class PluginStatus {
    Disabled,
    Active,
    Failed,         // uključen, ali activate() nije uspeo
    Incompatible,   // traži drugu verziju API-ja (npr. Python plugin starije verzije)
    Invalid,        // neispravan plugin.json ili duplikat id-ja
};

QString statusName(PluginStatus status);

using PluginFactoryFn = std::function<std::unique_ptr<plugin::Plugin>()>;

// Plugin preveden u aplikaciju: manifest (iz resursa ili zadat) i funkcija koja pravi primerak.
struct BuiltinPlugin {
    QString directory;      // npr. ":/plugins/lyrics" (manifest se čita odatle ako `manifest` nije zadat)
    QJsonObject manifest;   // za testove: manifest bez fajla
    PluginFactoryFn create;
};

// Ugrađeni pluginovi aplikacije (registrovani u builtin_plugins.cpp).
QList<BuiltinPlugin> builtinPlugins();

struct PluginRecord {
    QString key;   // id plugina (za neispravne: ime foldera)
    QString directory;
    bool builtin = false;
    std::optional<PluginManifest> manifest;
    PluginStatus status = PluginStatus::Disabled;
    QString error;       // zašto ne radi (Failed / Incompatible / Invalid)
    QString lastError;   // poslednja greška u radu (plugin i dalje radi)
    std::optional<double> loadMs;
    PluginFactoryFn factory;   // ugrađeni
    std::unique_ptr<plugin::Plugin> instance;
    std::unique_ptr<PluginContextImpl> context;
    std::shared_ptr<QPluginLoader> loader;   // korisnički, dok je učitan
    QString loadedFrom;                      // putanja kopije sa koje je biblioteka učitana

    QString name() const { return manifest ? manifest->name : key; }
    bool active() const { return status == PluginStatus::Active; }
};

class PluginManager : public QObject {
    Q_OBJECT

public:
    // `choices` je izbor korisnika (config.plugins) i mora živeti duže od menadžera.
    PluginManager(const PluginHost& host, PluginChoices* choices, QString userDir,
                  QList<BuiltinPlugin> builtins = builtinPlugins(), QObject* parent = nullptr);
    ~PluginManager() override;

    QString userDir() const { return userDir_; }
    // Ugrađeni prvo, zatim korisnički; u okviru grupe po imenu.
    QList<PluginRecord*> records() const;
    PluginRecord* record(const QString& key) const;
    bool isEnabled(const PluginRecord& record) const;
    // Primerak aktivnog plugina (npr. za testove: dynamic_cast na SleepTimerPlugin).
    plugin::Plugin* instance(const QString& key) const;

    // Ponovo čita foldere. Aktivni pluginovi rade dalje; nestali se isključuju.
    void discover();
    // Pronalazi pluginove i uključuje one koje je korisnik uključio.
    void start();
    // Isključuje sve pri izlasku (izbor korisnika ostaje sačuvan).
    void shutdown();
    // Uključuje ili isključuje plugin i pamti izbor. Vraća da li plugin sada radi kako je traženo.
    bool setEnabled(const QString& key, bool enabled);
    // Isključuje plugin, ponovo čita plugin.json i biblioteku, pa ga uključuje ako je bio uključen.
    bool reload(const QString& key);
    // Greška u povratnom pozivu aktivnog plugina: upisuje se, plugin radi dalje.
    void reportError(const QString& key, const QString& message);

signals:
    void changed();   // lista ili stanje nekog plugina se promenilo

private:
    std::shared_ptr<PluginRecord> builtinRecord(const BuiltinPlugin& builtin) const;
    QList<std::shared_ptr<PluginRecord>> scanUserDir() const;
    std::unique_ptr<plugin::Plugin> createInstance(PluginRecord& record);
    void activate(PluginRecord& record);
    void deactivate(PluginRecord& record);
    void releaseLibrary(PluginRecord& record, bool deferred);

    PluginHost host_;
    PluginChoices* choices_;
    QString userDir_;
    QList<BuiltinPlugin> builtins_;
    QMap<QString, std::shared_ptr<PluginRecord>> records_;
};

}  // namespace aw
