// cpp/plugins/builtin/radio-finder/stations.cpp
#include "radio-finder/stations.h"

#include <algorithm>
#include <cmath>

#include <QJsonArray>
#include <QSet>
#include <QUrl>

namespace aw::builtin {

namespace {

QString text(const QJsonObject& raw, const char16_t* key, int limit = 300) {
    const QJsonValue value = raw.value(QStringView(key));
    return value.isString() ? value.toString().trimmed().left(limit) : QString();
}

int number(const QJsonObject& raw, const char16_t* key) {
    const QJsonValue value = raw.value(QStringView(key));
    if (value.isBool()) return value.toBool() ? 1 : 0;
    if (value.isDouble()) return std::max(static_cast<int>(std::trunc(value.toDouble())), 0);
    if (value.isString()) {
        const QString digits = value.toString().trimmed();
        if (!digits.isEmpty() && std::all_of(digits.begin(), digits.end(), [](QChar c) { return c.isDigit(); })) {
            return digits.toInt();
        }
    }
    return 0;
}

QString streamUrl(const QString& value) {
    if (value.isEmpty()) return {};
    const QUrl url(value);
    const QString scheme = url.scheme().toLower();
    return (scheme == u"http" || scheme == u"https") && !url.authority().isEmpty() ? value : QString();
}

}  // namespace

QString groupThousands(qint64 value) {
    QString digits = QString::number(std::llabs(value));
    for (qsizetype i = digits.size() - 3; i > 0; i -= 3) digits.insert(i, u' ');
    return value < 0 ? u'-' + digits : digits;
}

QString Station::formatText() const {
    const QString shown = !codec.isEmpty() && codec.toUpper() != u"UNKNOWN" ? codec : QString();
    if (!shown.isEmpty() && bitrate > 0) return QStringLiteral("%1 %2k").arg(shown).arg(bitrate);
    if (!shown.isEmpty()) return shown;
    return bitrate > 0 ? QStringLiteral("%1k").arg(bitrate) : QString();
}

QJsonObject Station::toJson() const {
    return {{QStringLiteral("uuid"), uuid},           {QStringLiteral("name"), name},
            {QStringLiteral("url"), url},             {QStringLiteral("homepage"), homepage},
            {QStringLiteral("favicon"), favicon},     {QStringLiteral("tags"), QJsonArray::fromStringList(tags)},
            {QStringLiteral("country"), country},     {QStringLiteral("countrycode"), countrycode},
            {QStringLiteral("language"), language},   {QStringLiteral("codec"), codec},
            {QStringLiteral("bitrate"), bitrate},     {QStringLiteral("votes"), votes},
            {QStringLiteral("clicks"), clicks},       {QStringLiteral("ok"), ok}};
}

std::optional<Station> parseStation(const QJsonValue& value) {
    if (!value.isObject()) return std::nullopt;
    const QJsonObject raw = value.toObject();
    Station station;
    station.name = text(raw, u"name", 200).simplified();
    station.url = streamUrl(text(raw, u"url_resolved", 2000));
    if (station.url.isEmpty()) station.url = streamUrl(text(raw, u"url", 2000));
    QString uuid = text(raw, u"stationuuid", 64);
    if (uuid.isEmpty()) uuid = text(raw, u"uuid", 64);
    if (station.name.isEmpty() || station.url.isEmpty()) return std::nullopt;
    station.uuid = uuid.isEmpty() ? station.url : uuid;

    QStringList rawTags;
    const QJsonValue tags = raw.value(u"tags");
    if (tags.isArray()) {
        for (const QJsonValue& t : tags.toArray()) {
            if (t.isString()) rawTags.append(t.toString());
        }
    } else if (tags.isString()) {
        rawTags = tags.toString().split(u',');
    }
    for (const QString& t : rawTags) {
        const QString tag = t.trimmed().toLower();
        if (!tag.isEmpty() && !station.tags.contains(tag)) station.tags.append(tag);
    }
    station.tags = station.tags.mid(0, 8);
    station.homepage = streamUrl(text(raw, u"homepage", 2000));
    station.favicon = streamUrl(text(raw, u"favicon", 2000));
    station.country = text(raw, u"country", 100);
    station.countrycode = text(raw, u"countrycode", 2).toUpper();
    station.language = text(raw, u"language", 100);
    station.codec = text(raw, u"codec", 20).toUpper();
    station.bitrate = number(raw, u"bitrate");
    station.votes = number(raw, u"votes");
    station.clicks = number(raw, u"clickcount");
    if (station.clicks == 0) station.clicks = number(raw, u"clicks");
    QJsonValue lastCheck = raw.value(u"lastcheckok");
    if (lastCheck.isUndefined()) lastCheck = raw.contains(u"ok") ? raw.value(u"ok") : QJsonValue(1);
    if (lastCheck.isString()) {
        const QString s = lastCheck.toString().trimmed();
        station.ok = !s.isEmpty() && s != u"0" && s != u"false";
    } else if (lastCheck.isBool()) {
        station.ok = lastCheck.toBool();
    } else if (lastCheck.isDouble()) {
        station.ok = lastCheck.toDouble() != 0;
    } else {
        station.ok = false;   // null, lista, objekat (Python: bool() praznog = False)
        if (lastCheck.isArray()) station.ok = !lastCheck.toArray().isEmpty();
        if (lastCheck.isObject()) station.ok = !lastCheck.toObject().isEmpty();
    }
    return station;
}

QList<Station> parseStations(const QJsonValue& document) {
    QList<Station> stations;
    if (!document.isArray()) return stations;
    QSet<QString> seen;
    for (const QJsonValue& raw : document.toArray()) {
        std::optional<Station> station = parseStation(raw);
        if (station && !seen.contains(station->uuid)) {
            seen.insert(station->uuid);
            stations.append(*station);
        }
    }
    return stations;
}

}  // namespace aw::builtin
