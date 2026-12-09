// cpp/core/settings/plugin_settings.h
// Podešavanja jednog plugina: JSON rečnik u `~/.config/audiowave-next/plugins/<id>.json`, isti fajl
// kao u Python verziji. Čuva se atomično, samo kad se nešto promenilo.
#pragma once

#include <QJsonObject>
#include <QJsonValue>
#include <QString>

namespace aw {

class PluginSettings {
public:
    // Prazna putanja = samo u memoriji. Nečitljiv fajl daje prazna podešavanja (uz upozorenje u logu).
    explicit PluginSettings(QString path = {});

    QString path() const { return path_; }
    QJsonValue value(const QString& key, const QJsonValue& fallback = {}) const;
    bool boolValue(const QString& key, bool fallback) const;
    int intValue(const QString& key, int fallback) const;
    void setValue(const QString& key, const QJsonValue& value);
    void remove(const QString& key);
    bool dirty() const { return dirty_; }
    const QJsonObject& data() const { return data_; }
    // Baca std::system_error ako upis ne uspe.
    void save();

private:
    QString path_;
    QJsonObject data_;
    bool dirty_ = false;
};

}  // namespace aw
