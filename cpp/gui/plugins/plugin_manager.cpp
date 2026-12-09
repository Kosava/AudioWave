// cpp/gui/plugins/plugin_manager.cpp
#include "plugins/plugin_manager.h"

#include <algorithm>
#include <atomic>
#include <utility>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QTimer>

Q_LOGGING_CATEGORY(lcPlugins, "audiowave.plugins")

namespace aw {

namespace {

// Biblioteka korisničkog plugina se ne učitava direktno, nego iz kopije sa jedinstvenim imenom
// (`.<entry>.load-<pid>-<n>.so` u folderu plugina, obriše se odmah posle učitavanja). Razlog:
// - GCC pravi „unique“ simbole (STB_GNU_UNIQUE, npr. za Qt meta-tipove), pa glibc-ov dlclose
//   takvu biblioteku nikad ne izbaci iz memorije;
// - Qt (QLibrary) pamti učitane biblioteke po imenu fajla.
// Sa istom putanjom bi Reload zato mogao da dobije staru verziju koda (viđeno na Qt 6.11).
// Folder plugina se koristi jer se iz njega ionako učitava (/tmp je ponegde montiran noexec).
// Ako kopija ne može da se napravi (folder samo za čitanje), učitava se original.
#ifdef _WIN32
const QString kLibrarySuffix = QStringLiteral(".dll");
#else
const QString kLibrarySuffix = QStringLiteral(".so");
#endif

QString privateCopy(const QString& path) {
    static std::atomic<quint64> counter{0};
    const QFileInfo info(path);
    const QString copy = info.absolutePath() + QStringLiteral("/.%1.load-%2-%3%4")
                                                   .arg(info.fileName())
                                                   .arg(QCoreApplication::applicationPid())
                                                   .arg(++counter)
                                                   .arg(kLibrarySuffix);
    QFile::remove(copy);
    if (!QFile::copy(path, copy)) return path;
    return copy;
}

#ifdef _WIN32
// Windows ne da da se obriše učitan DLL, pa kopija ostaje dok se plugin ne izbaci. Kopije koje su
// ostale posle pada programa brišu se pri sledećem pregledu foldera (učitane se ionako ne daju).
void removeStaleCopies(const QString& directory) {
    const QDir dir(directory);
    const QStringList copies =
        dir.entryList({QStringLiteral(".*.load-*")}, QDir::Files | QDir::Hidden | QDir::System);
    for (const QString& name : copies) QFile::remove(dir.filePath(name));
}
#endif

}  // namespace

QString statusName(PluginStatus status) {
    switch (status) {
        case PluginStatus::Disabled: return QStringLiteral("Disabled");
        case PluginStatus::Active: return QStringLiteral("Active");
        case PluginStatus::Failed: return QStringLiteral("Failed");
        case PluginStatus::Incompatible: return QStringLiteral("Incompatible");
        case PluginStatus::Invalid: return QStringLiteral("Invalid");
    }
    return {};
}

PluginManager::PluginManager(const PluginHost& host, PluginChoices* choices, QString userDir,
                             QList<BuiltinPlugin> builtins, QObject* parent)
    : QObject(parent), host_(host), choices_(choices), userDir_(std::move(userDir)), builtins_(std::move(builtins)) {}

PluginManager::~PluginManager() {
    shutdown();
}

// ---- pregled -------------------------------------------------------------------------------

QList<PluginRecord*> PluginManager::records() const {
    QList<PluginRecord*> list;
    for (const auto& record : records_) list.append(record.get());
    std::sort(list.begin(), list.end(), [](const PluginRecord* a, const PluginRecord* b) {
        if (a->builtin != b->builtin) return a->builtin;
        const int order = QString::compare(a->name(), b->name(), Qt::CaseInsensitive);
        return order != 0 ? order < 0 : a->key < b->key;
    });
    return list;
}

PluginRecord* PluginManager::record(const QString& key) const {
    const auto it = records_.constFind(key);
    return it != records_.cend() ? it->get() : nullptr;
}

plugin::Plugin* PluginManager::instance(const QString& key) const {
    const PluginRecord* r = record(key);
    return r != nullptr ? r->instance.get() : nullptr;
}

bool PluginManager::isEnabled(const PluginRecord& record) const {
    if (choices_->enabled.contains(record.key)) return true;
    if (choices_->disabled.contains(record.key)) return false;
    return record.builtin && record.manifest && record.manifest->enabledByDefault;
}

// ---- pronalaženje --------------------------------------------------------------------------

std::shared_ptr<PluginRecord> PluginManager::builtinRecord(const BuiltinPlugin& builtin) const {
    auto record = std::make_shared<PluginRecord>();
    record->directory = builtin.directory;
    record->builtin = true;
    record->factory = builtin.create;
    record->key = QFileInfo(builtin.directory).fileName();
    try {
        record->manifest = builtin.manifest.isEmpty() ? loadManifest(builtin.directory)
                                                      : parseManifest(builtin.manifest, builtin.directory);
        record->key = record->manifest->id;
        if (record->manifest->api != plugin::kApiVersion) {
            record->status = PluginStatus::Incompatible;
            record->error = QStringLiteral("needs plugin API %1, this version of AudioWave provides API %2")
                                .arg(record->manifest->api)
                                .arg(plugin::kApiVersion);
        }
    } catch (const ManifestError& error) {
        record->manifest.reset();
        record->status = PluginStatus::Invalid;
        record->error = kManifestFile + QStringLiteral(": ") + error.message();
    }
    return record;
}

QList<std::shared_ptr<PluginRecord>> PluginManager::scanUserDir() const {
    QList<std::shared_ptr<PluginRecord>> found;
    if (userDir_.isEmpty()) return found;
    const QDir root(userDir_);
    if (!root.exists()) return found;
    QStringList folders = root.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    std::sort(folders.begin(), folders.end());
    for (const QString& folder : folders) {
        if (folder.startsWith(u'.') || folder.startsWith(u'_')) continue;
        const QString directory = root.filePath(folder);
        if (!QFileInfo::exists(directory + u'/' + kManifestFile)) continue;
#ifdef _WIN32
        removeStaleCopies(directory);
#endif
        auto record = std::make_shared<PluginRecord>();
        record->key = folder;
        record->directory = directory;
        try {
            record->manifest = loadManifest(directory);
        } catch (const ManifestError& error) {
            record->status = PluginStatus::Invalid;
            record->error = kManifestFile + QStringLiteral(": ") + error.message();
            found.append(record);
            continue;
        }
        const PluginManifest& manifest = *record->manifest;
        record->key = manifest.id;
        if (manifest.api != plugin::kApiVersion) {
            record->status = PluginStatus::Incompatible;
            record->error = manifest.api == 1 || manifest.pythonEntry()
                                ? QStringLiteral("written for the Python version of AudioWave (plugin API 1); "
                                                 "this version runs C++ plugins (API %1)")
                                      .arg(plugin::kApiVersion)
                                : QStringLiteral("needs plugin API %1, this version of AudioWave provides API %2")
                                      .arg(manifest.api)
                                      .arg(plugin::kApiVersion);
        } else if (manifest.pythonEntry() || manifest.builtinEntry()) {
            record->manifest.reset();
            record->key = folder;
            record->status = PluginStatus::Invalid;
            record->error = QStringLiteral("%1: 'entry' must be the name of the plugin library in its folder, like "
                                           "'my-plugin.so'")
                                .arg(kManifestFile);
        }
        found.append(record);
    }
    return found;
}

void PluginManager::discover() {
    QList<std::shared_ptr<PluginRecord>> scanned;
    for (const BuiltinPlugin& builtin : builtins_) scanned.append(builtinRecord(builtin));
    scanned.append(scanUserDir());

    QMap<QString, std::shared_ptr<PluginRecord>> fresh;
    for (std::shared_ptr<PluginRecord> record : scanned) {
        if (fresh.contains(record->key)) {
            const PluginRecord& owner = *fresh.value(record->key);
            const QString who = owner.builtin ? QStringLiteral("a built-in plugin") : owner.directory;
            auto duplicate = std::make_shared<PluginRecord>();
            duplicate->key = QStringLiteral("%1 (%2)").arg(record->key, QFileInfo(record->directory).fileName());
            duplicate->directory = record->directory;
            duplicate->builtin = record->builtin;
            duplicate->status = PluginStatus::Invalid;
            duplicate->error = QStringLiteral("id '%1' is already used by %2").arg(record->key, who);
            record = duplicate;
        }
        fresh.insert(record->key, record);
    }
    for (auto it = records_.begin(); it != records_.end(); ++it) {
        const std::shared_ptr<PluginRecord>& old = it.value();
        const std::shared_ptr<PluginRecord> next = fresh.value(it.key());
        if (old->active() && (!next || next->directory != old->directory)) {
            deactivate(*old);
        } else if (old->active() && next) {
            fresh.insert(it.key(), old);   // radi dalje sa učitanim kodom; Reload učitava novi
        } else if (next && old->status == PluginStatus::Failed && next->status == PluginStatus::Disabled) {
            next->status = old->status;
            next->error = old->error;
        }
    }
    records_ = fresh;
    emit changed();
}

void PluginManager::start() {
    discover();
    for (PluginRecord* record : records()) {
        if (record->status == PluginStatus::Disabled && isEnabled(*record)) activate(*record);
    }
    emit changed();
}

void PluginManager::shutdown() {
    const QList<PluginRecord*> list = records();
    for (auto it = list.rbegin(); it != list.rend(); ++it) {
        if ((*it)->active()) deactivate(**it);
    }
}

// ---- uključivanje --------------------------------------------------------------------------

bool PluginManager::setEnabled(const QString& key, bool enabled) {
    PluginRecord* record = this->record(key);
    if (record == nullptr || !record->manifest) return false;
    choices_->enabled.removeAll(key);
    choices_->disabled.removeAll(key);
    (enabled ? choices_->enabled : choices_->disabled).append(key);
    if (enabled && !record->active()) {
        if (record->status == PluginStatus::Incompatible) {
            emit changed();
            return false;
        }
        activate(*record);
    } else if (!enabled) {
        if (record->active()) deactivate(*record);
        if (record->status == PluginStatus::Failed) {
            record->status = PluginStatus::Disabled;
            record->error.clear();
        }
    }
    emit changed();
    return record->active() == enabled;
}

bool PluginManager::reload(const QString& key) {
    PluginRecord* record = this->record(key);
    if (record == nullptr) return false;
    const bool wasEnabled = isEnabled(*record);
    if (record->active()) deactivate(*record);
    releaseLibrary(*record, false);
    discover();
    record = this->record(key);
    if (record != nullptr && wasEnabled && record->status == PluginStatus::Disabled) activate(*record);
    emit changed();
    return record != nullptr && (record->active() || !wasEnabled);
}

void PluginManager::reportError(const QString& key, const QString& message) {
    qCWarning(lcPlugins, "plugin %s: error in callback: %s", qUtf8Printable(key), qUtf8Printable(message));
    if (PluginRecord* record = this->record(key)) {
        record->lastError = message;
        emit changed();
    }
}

// ---- interno -------------------------------------------------------------------------------

std::unique_ptr<plugin::Plugin> PluginManager::createInstance(PluginRecord& record) {
    if (record.builtin) {
        if (!record.factory) throw plugin::PluginError(QStringLiteral("built-in plugin has no code"));
        return record.factory();
    }
    const QString path = record.directory + u'/' + record.manifest->entry;
    if (!QFileInfo::exists(path)) {
        throw plugin::PluginError(QStringLiteral("%1 not found in the plugin folder").arg(record.manifest->entry));
    }
    const QString loadPath = privateCopy(path);
    record.loader = std::make_shared<QPluginLoader>(loadPath);
    record.loader->setLoadHints(QLibrary::ResolveAllSymbolsHint);   // greška u .so odmah, a ne usred rada
    const bool loaded = record.loader->load();
    // Kopija više ne treba: učitana biblioteka ostaje mapirana i bez fajla.
    if (loadPath != path) QFile::remove(loadPath);
    if (!loaded) {
        QString reason = record.loader->errorString();
        reason.replace(loadPath, path);   // poruka pominje pravi fajl, ne privremenu kopiju
        throw plugin::PluginError(QStringLiteral("cannot load %1: %2").arg(record.manifest->entry, reason));
    }
    record.loadedFrom = loadPath;
    auto* factory = qobject_cast<plugin::PluginFactory*>(record.loader->instance());
    if (factory == nullptr) {
        throw plugin::PluginError(
            QStringLiteral("%1 is not an AudioWave plugin (no aw::plugin::PluginFactory for API %2)")
                .arg(record.manifest->entry)
                .arg(plugin::kApiVersion));
    }
    std::unique_ptr<plugin::Plugin> instance(factory->create());
    if (!instance) throw plugin::PluginError(QStringLiteral("the plugin factory returned no plugin"));
    return instance;
}

void PluginManager::activate(PluginRecord& record) {
    Q_ASSERT(record.manifest);
    QElapsedTimer timer;
    timer.start();
    const QString key = record.key;
    record.context = std::make_unique<PluginContextImpl>(
        *record.manifest, host_, [this](const QString& id, const QString& message) { reportError(id, message); });
    QString failure;
    try {
        record.instance = createInstance(record);
        record.instance->activate(*record.context);
    } catch (const std::exception& error) {
        failure = QString::fromUtf8(error.what());
    } catch (...) {
        failure = QStringLiteral("unknown error");
    }
    if (!failure.isEmpty()) {
        qCWarning(lcPlugins, "plugin %s failed to start: %s", qUtf8Printable(key), qUtf8Printable(failure));
        if (record.instance) {
            try {
                record.instance->deactivate();
            } catch (const std::exception& error) {
                qCWarning(lcPlugins, "plugin %s: deactivate after failed start: %s", qUtf8Printable(key), error.what());
            }
        }
        record.context->close();
        record.instance.reset();
        record.context.reset();
        releaseLibrary(record, false);
        record.status = PluginStatus::Failed;
        record.error = failure;
        record.loadMs.reset();
        return;
    }
    record.loadMs = static_cast<double>(timer.nsecsElapsed()) / 1e6;
    if (*record.loadMs > kSlowActivationMs) {
        qCWarning(lcPlugins, "plugin %s took %.0f ms to start", qUtf8Printable(key), *record.loadMs);
    }
    record.status = PluginStatus::Active;
    record.error.clear();
    record.lastError.clear();
    qCInfo(lcPlugins, "plugin %s %s started (%.1f ms)", qUtf8Printable(key), qUtf8Printable(record.manifest->version),
           *record.loadMs);
}

void PluginManager::deactivate(PluginRecord& record) {
    const bool busy = record.context && record.context->busy();
    if (record.instance) {
        try {
            record.instance->deactivate();
        } catch (const std::exception& error) {   // registracije se uklanjaju i kad deactivate padne
            reportError(record.key, QString::fromUtf8(error.what()));
        }
    }
    if (record.context) record.context->close();
    record.instance.reset();
    record.context.reset();
    record.status = PluginStatus::Disabled;
    record.loadMs.reset();
    releaseLibrary(record, busy);
    qCInfo(lcPlugins, "plugin %s stopped", qUtf8Printable(record.key));
}

void PluginManager::releaseLibrary(PluginRecord& record, bool deferred) {
    std::shared_ptr<QPluginLoader> loader = std::move(record.loader);
    const QString loadedFrom = std::exchange(record.loadedFrom, QString());
    if (!loader || !loader->isLoaded()) return;
    // Pre izbacivanja biblioteke moraju nestati svi njeni objekti (i oni obrisani sa deleteLater).
    auto unload = [loader, loadedFrom] {
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        if (!loader->unload()) qCDebug(lcPlugins, "plugin library stays loaded: %s", qUtf8Printable(loader->errorString()));
#ifdef _WIN32
        // Na Linuxu je kopija obrisana odmah posle učitavanja; na Windowsu tek sad može.
        if (loadedFrom.contains(QStringLiteral(".load-"))) QFile::remove(loadedFrom);
#else
        Q_UNUSED(loadedFrom);
#endif
    };
    if (deferred) {
        QTimer::singleShot(0, this, unload);   // plugin se isključio iz sopstvenog povratnog poziva
    } else {
        unload();
    }
}

}  // namespace aw
