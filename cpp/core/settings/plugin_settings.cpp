// cpp/core/settings/plugin_settings.cpp
#include "settings/plugin_settings.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>

#include "util/atomic_write.h"
#include "util/log.h"

namespace aw {

PluginSettings::PluginSettings(QString path) : path_(std::move(path)) {
    if (path_.isEmpty() || !QFileInfo::exists(path_)) return;
    QFile file(path_);
    QJsonParseError error{};
    const QJsonDocument document = file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll(), &error)
                                                                   : QJsonDocument();
    if (document.isObject()) {
        data_ = document.object();
    } else {
        qCWarning(lcConfig, "plugin settings %s unreadable, using defaults", qUtf8Printable(path_));
    }
}

QJsonValue PluginSettings::value(const QString& key, const QJsonValue& fallback) const {
    return data_.contains(key) ? data_.value(key) : fallback;
}

bool PluginSettings::boolValue(const QString& key, bool fallback) const {
    const QJsonValue v = data_.value(key);
    return v.isBool() ? v.toBool() : fallback;
}

int PluginSettings::intValue(const QString& key, int fallback) const {
    const QJsonValue v = data_.value(key);
    if (!v.isDouble()) return fallback;
    const double d = v.toDouble();
    return d == static_cast<double>(static_cast<int>(d)) ? static_cast<int>(d) : fallback;
}

void PluginSettings::setValue(const QString& key, const QJsonValue& value) {
    if (data_.contains(key) && data_.value(key) == value) return;
    data_.insert(key, value);
    dirty_ = true;
}

void PluginSettings::remove(const QString& key) {
    if (!data_.contains(key)) return;
    data_.remove(key);
    dirty_ = true;
}

void PluginSettings::save() {
    if (!dirty_ || path_.isEmpty()) return;
    QDir().mkpath(QFileInfo(path_).absolutePath());
    atomicWriteBytes(path_, QJsonDocument(data_).toJson(QJsonDocument::Indented));
    dirty_ = false;
}

}  // namespace aw
