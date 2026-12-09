// cpp/gui/plugins/manifest.cpp
#include "plugins/manifest.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QRegularExpression>

namespace aw {

const QList<std::pair<QString, QString>>& knownPermissions() {
    static const QList<std::pair<QString, QString>> permissions{
        {QStringLiteral("playback"), QStringLiteral("Control playback and read the current track")},
        {QStringLiteral("playlists"), QStringLiteral("Add tracks and create playlists")},
        {QStringLiteral("network"), QStringLiteral("Connect to the internet")},
        {QStringLiteral("notifications"), QStringLiteral("Show desktop notifications")},
        {QStringLiteral("filesystem"), QStringLiteral("Read and write files outside its own data folder")},
        {QStringLiteral("appearance"), QStringLiteral("Change the theme and save new themes")},
        {QStringLiteral("input"), QStringLiteral("Read game controllers and other input devices")},
    };
    return permissions;
}

QString permissionDescription(const QString& permission) {
    for (const auto& [name, text] : knownPermissions()) {
        if (name == permission) return text;
    }
    return permission;
}

namespace {

QString text(const QJsonObject& document, const QString& key, bool required, int limit) {
    const QJsonValue value = document.value(key);
    if (!value.isUndefined() && !value.isString()) throw ManifestError(QStringLiteral("'%1' must be text").arg(key));
    const QString result = value.toString().trimmed();
    if (required && result.isEmpty()) throw ManifestError(QStringLiteral("'%1' is required").arg(key));
    if (result.size() > limit) throw ManifestError(QStringLiteral("'%1' is longer than %2 characters").arg(key).arg(limit));
    return result;
}

bool isWholeNumber(const QJsonValue& value) {
    return value.isDouble() && value.toDouble() == static_cast<double>(static_cast<qint64>(value.toDouble()));
}

}  // namespace

PluginManifest parseManifest(const QJsonValue& value, const QString& directory) {
    static const QRegularExpression idPattern(QStringLiteral("^[a-z][a-z0-9-]{1,47}$"));
    static const QRegularExpression pythonEntry(
        QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*(\\.[A-Za-z_][A-Za-z0-9_]*)*:[A-Za-z_][A-Za-z0-9_]*$"));
    static const QRegularExpression libraryEntry(QStringLiteral("^[A-Za-z0-9_][A-Za-z0-9_.+-]*\\.(so(\\.[0-9]+)*|dll)$"));

    if (!value.isObject()) throw ManifestError(QStringLiteral("expected a JSON object"));
    const QJsonObject document = value.toObject();
    if (document.contains(u"schema") && document.value(u"schema") != QJsonValue(kManifestSchema)) {
        throw ManifestError(QStringLiteral("unsupported schema %1").arg(document.value(u"schema").toVariant().toString()));
    }
    PluginManifest manifest;
    manifest.id = text(document, QStringLiteral("id"), true, 48);
    if (!idPattern.match(manifest.id).hasMatch()) {
        throw ManifestError(
            QStringLiteral("id '%1' must be 2–48 characters: a-z, 0-9 and '-', starting with a letter").arg(manifest.id));
    }
    manifest.entry = text(document, QStringLiteral("entry"), true, 120);
    const QJsonValue api = document.value(u"api");
    if (!isWholeNumber(api) || api.toDouble() < 1) throw ManifestError(QStringLiteral("'api' must be a positive whole number"));
    manifest.api = api.toInt();
    const bool legacy = pythonEntry.match(manifest.entry).hasMatch();
    if (manifest.entry != kBuiltinEntry && !legacy && !libraryEntry.match(manifest.entry).hasMatch()) {
        throw ManifestError(
            QStringLiteral("entry '%1' must be the name of the plugin library in its folder, like 'my-plugin.so'")
                .arg(manifest.entry));
    }
    const QJsonValue permissions = document.value(u"permissions");
    if (!permissions.isUndefined()) {
        const QJsonArray list = permissions.toArray();
        if (!permissions.isArray() ||
            std::any_of(list.begin(), list.end(), [](const QJsonValue& p) { return !p.isString(); })) {
            throw ManifestError(QStringLiteral("'permissions' must be a list of names"));
        }
        QStringList unknown;
        QStringList known;
        for (const auto& [name, _] : knownPermissions()) known.append(name);
        for (const QJsonValue& p : list) {
            const QString name = p.toString();
            if (!known.contains(name)) {
                unknown.append(name);
            } else if (!manifest.permissions.contains(name)) {
                manifest.permissions.append(name);
            }
        }
        if (!unknown.isEmpty()) {
            throw ManifestError(QStringLiteral("unknown permission(s): %1 (known: %2)")
                                    .arg(unknown.join(QStringLiteral(", ")), known.join(QStringLiteral(", "))));
        }
    }
    const QJsonValue byDefault = document.value(u"enabled_by_default");
    if (!byDefault.isUndefined() && !byDefault.isBool()) {
        throw ManifestError(QStringLiteral("'enabled_by_default' must be true or false"));
    }
    manifest.enabledByDefault = byDefault.toBool(false);
    manifest.name = text(document, QStringLiteral("name"), true, 60);
    manifest.version = text(document, QStringLiteral("version"), true, 30);
    manifest.description = text(document, QStringLiteral("description"), false, 500);
    manifest.author = text(document, QStringLiteral("author"), false, 100);
    manifest.homepage = text(document, QStringLiteral("homepage"), false, 200);
    manifest.directory = directory;
    return manifest;
}

PluginManifest loadManifest(const QString& directory) {
    QFile file(directory + u'/' + kManifestFile);
    if (!file.exists()) throw ManifestError(QStringLiteral("%1 not found").arg(kManifestFile));
    if (!file.open(QIODevice::ReadOnly)) {
        throw ManifestError(QStringLiteral("cannot read %1: %2").arg(kManifestFile, file.errorString()));
    }
    const QByteArray data = file.readAll();
    QJsonParseError error{};
    const QJsonDocument document = QJsonDocument::fromJson(data, &error);
    if (error.error != QJsonParseError::NoError) {
        const int line = static_cast<int>(data.left(error.offset).count('\n')) + 1;
        throw ManifestError(QStringLiteral("invalid JSON at line %1: %2").arg(line).arg(error.errorString()));
    }
    return parseManifest(document.isObject() ? QJsonValue(document.object()) : QJsonValue(document.array()), directory);
}

}  // namespace aw
