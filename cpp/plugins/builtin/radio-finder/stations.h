// cpp/plugins/builtin/radio-finder/stations.h
// Stanica iz Radio Browser-a i provera podataka koje server vrati (ne verujemo im slepo).
#pragma once

#include <optional>

#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QMetaType>
#include <QString>
#include <QStringList>

namespace aw::builtin {

struct Station {
    QString uuid;
    QString name;
    QString url;   // adresa za puštanje (url_resolved ako postoji)
    QString homepage;
    QString favicon;
    QStringList tags;
    QString country;
    QString countrycode;
    QString language;
    QString codec;
    int bitrate = 0;   // kbps, 0 = nepoznato
    int votes = 0;
    int clicks = 0;
    bool ok = true;    // poslednja provera servera je uspela

    QString formatText() const;
    QString tagsText() const { return tags.join(QStringLiteral(", ")); }
    // Isti ključevi kao Python verzija (favorites.json ostaje čitljiv u obe).
    QJsonObject toJson() const;
    bool operator==(const Station&) const = default;
};

// Stanica iz JSON-a servera; nullopt ako nema ime ili ispravan http(s) URL streama.
std::optional<Station> parseStation(const QJsonValue& raw);
QList<Station> parseStations(const QJsonValue& document);
// 12345 → "12 345" (kao f"{n:,}".replace(",", " ")).
QString groupThousands(qint64 value);

}  // namespace aw::builtin

Q_DECLARE_METATYPE(aw::builtin::Station)
