// cpp/core/playlist/serializers/awpl.cpp
#include <cmath>
#include <cstdint>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include "playlist/serializers/formats.h"

namespace aw {

namespace {

// Migracija prima dokument verzije N i vraća verziju N + 1 (za sada nema nijedne).
QJsonObject migrate(const QJsonObject& document, int /*fromSchema*/) { return document; }

QString cleanText(const QJsonValue& v) { return v.isString() ? v.toString() : QString(); }

// int, ali ne bool (u Pythonu je bool podtip int-a, pa se izričito isključuje).
std::optional<qint64> cleanInt(const QJsonValue& v) {
    if (!v.isDouble()) return std::nullopt;
    const double d = v.toDouble();
    if (!std::isfinite(d) || std::floor(d) != d || std::abs(d) > 9.0e15) return std::nullopt;
    return static_cast<qint64>(d);
}

std::optional<int> cleanSmallInt(const QJsonValue& v) {
    const auto value = cleanInt(v);
    if (!value || *value < INT32_MIN || *value > INT32_MAX) return std::nullopt;
    return static_cast<int>(*value);
}

}  // namespace

ParsedPlaylist parseAwpl(const QString& text, const QString& baseDir) {
    QJsonParseError error{};
    const QJsonDocument parsedDoc = QJsonDocument::fromJson(text.toUtf8(), &error);
    if (error.error != QJsonParseError::NoError) {
        throw PlaylistFormatError(QStringLiteral("invalid JSON: ") + error.errorString());
    }
    QJsonObject document = parsedDoc.object();
    if (!parsedDoc.isObject() || document.value(QStringLiteral("format")).toString() != QLatin1String(kAwplFormatTag)) {
        throw PlaylistFormatError(QStringLiteral("not an AudioWave playlist"));
    }
    const auto schemaValue = cleanInt(document.value(QStringLiteral("schema")));
    if (!schemaValue || *schemaValue < 1) throw PlaylistFormatError(QStringLiteral("missing schema version"));
    qint64 schema = *schemaValue;
    if (schema > kAwplSchemaVersion) {
        throw PlaylistFormatError(QStringLiteral("playlist was saved by a newer version (schema %1)").arg(schema));
    }
    while (schema < kAwplSchemaVersion) document = migrate(document, static_cast<int>(schema++));

    ParsedPlaylist parsed;
    parsed.format = PlaylistFormat::AWPL;
    parsed.name = cleanText(document.value(QStringLiteral("name")));
    const QJsonArray entries = document.value(QStringLiteral("entries")).toArray();
    parsed.items.reserve(entries.size());
    for (const QJsonValue& value : entries) {
        if (!value.isObject()) continue;
        const QJsonObject raw = value.toObject();
        if (!raw.value(QStringLiteral("uri")).isString()) continue;
        const auto location = resolveLocation(raw.value(QStringLiteral("uri")).toString(), baseDir);
        if (!location) continue;
        ParsedItem item;
        item.uri = *location;
        item.title = cleanText(raw.value(QStringLiteral("title")));
        item.artist = cleanText(raw.value(QStringLiteral("artist")));
        item.album = cleanText(raw.value(QStringLiteral("album")));
        item.durationMs = cleanInt(raw.value(QStringLiteral("duration_ms")));
        item.albumArtist = cleanText(raw.value(QStringLiteral("album_artist")));
        item.genre = cleanText(raw.value(QStringLiteral("genre")));
        item.trackNo = cleanSmallInt(raw.value(QStringLiteral("track_no")));
        item.discNo = cleanSmallInt(raw.value(QStringLiteral("disc_no")));
        item.year = cleanSmallInt(raw.value(QStringLiteral("year")));
        parsed.items.append(item);
    }
    return parsed;
}

QString writeAwpl(const QString& name, const EntryList& entries) {
    QJsonArray serialized;
    for (const PlaylistEntry& entry : entries) {
        const Track& t = *entry.track;
        QJsonObject item{{QStringLiteral("uri"), t.uri}};
        const auto text = [&item](const char* key, const QString& value) {
            if (!value.isEmpty()) item.insert(QLatin1String(key), value);
        };
        text("title", t.title);
        text("artist", t.artist);
        text("album", t.album);
        text("album_artist", t.albumArtist);
        text("genre", t.genre);
        if (t.trackNo) item.insert(QStringLiteral("track_no"), *t.trackNo);
        if (t.discNo) item.insert(QStringLiteral("disc_no"), *t.discNo);
        if (t.year) item.insert(QStringLiteral("year"), *t.year);
        if (t.durationMs) item.insert(QStringLiteral("duration_ms"), *t.durationMs);
        serialized.append(item);
    }
    const QJsonObject document{
        {QStringLiteral("format"), QLatin1String(kAwplFormatTag)},
        {QStringLiteral("schema"), kAwplSchemaVersion},
        {QStringLiteral("name"), name},
        {QStringLiteral("entries"), serialized},
    };
    return QString::fromUtf8(QJsonDocument(document).toJson(QJsonDocument::Indented));
}

}  // namespace aw
