// cpp/plugins/builtin/radio-finder/favorites.cpp
#include "radio-finder/favorites.h"

#include <algorithm>
#include <stdexcept>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QLoggingCategory>
#include <QSaveFile>
#include <QSet>

Q_LOGGING_CATEGORY(lcFavorites, "audiowave.plugin.radio-finder")

namespace aw::builtin {

Favorites::Favorites(QString path) : path_(std::move(path)) {
    load();
}

void Favorites::load() {
    QFile file(path_);
    if (!file.exists()) return;
    QJsonParseError error{};
    QJsonDocument document;
    if (file.open(QIODevice::ReadOnly)) document = QJsonDocument::fromJson(file.readAll(), &error);
    if (!file.isOpen() || error.error != QJsonParseError::NoError) {
        const QFileInfo info(path_);
        const QString backup = info.dir().filePath(info.completeBaseName() + QStringLiteral(".broken.json"));
        qCCritical(lcFavorites, "favorites unreadable (%s); keeping a copy at %s",
                   qUtf8Printable(file.isOpen() ? error.errorString() : file.errorString()), qUtf8Printable(backup));
        file.close();
        QFile::remove(backup);
        QFile::rename(path_, backup);
        return;
    }
    const QJsonArray items = document.object().value(u"stations").toArray();
    for (const QJsonValue& raw : items) {
        if (std::optional<Station> station = parseStation(raw)) {
            if (!stations_.contains(station->uuid)) order_.append(station->uuid);
            stations_.insert(station->uuid, *station);
        }
    }
}

QList<Station> Favorites::stations() const {
    QList<Station> list;
    for (const QString& uuid : order_) list.append(stations_.value(uuid));
    std::stable_sort(list.begin(), list.end(), [](const Station& a, const Station& b) {
        return a.name.toCaseFolded() < b.name.toCaseFolded();
    });
    return list;
}

void Favorites::add(const Station& station) {
    if (!stations_.contains(station.uuid)) order_.append(station.uuid);
    stations_.insert(station.uuid, station);
    save();
}

void Favorites::remove(const Station& station) {
    if (stations_.remove(station.uuid) > 0) {
        order_.removeAll(station.uuid);
        save();
    }
}

void Favorites::save() const { exportFile(path_); }

int Favorites::importFile(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 16 * 1024 * 1024)
        throw std::runtime_error("Cannot read favorites file (max 16 MiB)");
    const auto root = QJsonDocument::fromJson(file.readAll()).object();
    if (root.value(u"schema").toInt() != 1 || !root.value(u"stations").isArray())
        throw std::runtime_error("Expected AudioWave favorites JSON");
    auto merged = *this;
    QSet<QString> urls;
    for (const auto& station : stations_) urls.insert(station.url);
    const auto list = root.value(u"stations").toArray();
    for (const auto value : list) {
        const auto station = parseStation(value);
        if (!station) throw std::runtime_error("Invalid station. Nothing imported.");
        if (merged.contains(*station) || urls.contains(station->url)) continue;
        urls.insert(station->url);
        merged.stations_.insert(station->uuid, *station);
        merged.order_.append(station->uuid);
    }
    const int added = merged.size() - size();
    if (added) {
        merged.save();
        *this = std::move(merged);
    }
    return added;
}

void Favorites::exportFile(const QString& path) const {
    QJsonArray list;
    for (const QString& uuid : order_) list.append(stations_.value(uuid).toJson());
    const QJsonObject document{{QStringLiteral("schema"), 1}, {QStringLiteral("stations"), list}};
    // Atomično: privremeni fajl u istom folderu, pa zamena (nikad poluupisan fajl).
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(QJsonDocument(document).toJson(QJsonDocument::Indented)) < 0 ||
        !file.commit()) {
        throw std::runtime_error(QStringLiteral("cannot save favorites: %1").arg(file.errorString()).toStdString());
    }
}

}  // namespace aw::builtin
