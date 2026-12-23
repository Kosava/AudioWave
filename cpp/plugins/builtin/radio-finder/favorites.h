// cpp/plugins/builtin/radio-finder/favorites.h
// Omiljene stanice: JSON u folderu plugina (~/.local/share/audiowave-next/plugin-data/radio-finder/),
// isti format kao u Python verziji.
#pragma once

#include <QList>
#include <QMap>
#include <QString>

#include "radio-finder/stations.h"

namespace aw::builtin {

class Favorites {
public:
    explicit Favorites(QString path);

    QString path() const { return path_; }
    // Po imenu, bez obzira na velika i mala slova.
    QList<Station> stations() const;
    bool contains(const Station& station) const { return stations_.contains(station.uuid); }
    int size() const { return static_cast<int>(stations_.size()); }
    // Čuvaju odmah (atomično); bacaju std::runtime_error ako upis ne uspe.
    void add(const Station& station);
    void remove(const Station& station);
    void save() const;
    void exportFile(const QString& path) const;
    int importFile(const QString& path);

private:
    void load();

    QString path_;
    QMap<QString, Station> stations_;   // uuid → stanica
    QStringList order_;                 // redosled dodavanja (kao Python dict)
};

}  // namespace aw::builtin
