// cpp/gui/playlist/playlist_mime.cpp
#include "playlist/playlist_mime.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>

#include "model/track.h"

namespace aw {

QMimeData* encodeEntries(const QUuid& playlistId, const QList<int>& entryIds) {
    QJsonArray ids;
    for (int id : entryIds) ids.append(id);
    const QJsonObject payload{{QStringLiteral("playlist"), playlistId.toString(QUuid::WithoutBraces)},
                              {QStringLiteral("entries"), ids}};
    auto* mime = new QMimeData;
    mime->setData(kEntriesMime, QJsonDocument(payload).toJson(QJsonDocument::Compact));
    return mime;
}

std::optional<DraggedEntries> decodeEntries(const QMimeData* mime) {
    if (mime == nullptr || !mime->hasFormat(kEntriesMime)) return std::nullopt;
    const QJsonDocument document = QJsonDocument::fromJson(mime->data(kEntriesMime));
    if (!document.isObject()) return std::nullopt;
    const QJsonObject payload = document.object();
    const QUuid id = QUuid::fromString(payload.value(QStringLiteral("playlist")).toString());
    const QJsonValue entries = payload.value(QStringLiteral("entries"));
    if (id.isNull() || !entries.isArray()) return std::nullopt;
    DraggedEntries result{id, {}};
    for (const QJsonValue& value : entries.toArray()) {
        if (!value.isDouble()) return std::nullopt;
        result.entryIds.append(value.toInt());
    }
    return result;
}

QMimeData* encodeTracks(const QList<DraggedTrack>& tracks) {
    QJsonArray payload;
    QStringList uris;
    for (const DraggedTrack& t : tracks) {
        payload.append(QJsonObject{{QStringLiteral("uri"), t.uri},
                                   {QStringLiteral("title"), t.title},
                                   {QStringLiteral("artist"), t.artist}});
        uris.append(t.uri);
    }
    auto* mime = new QMimeData;
    mime->setData(kTracksMime, QJsonDocument(payload).toJson(QJsonDocument::Compact));
    mime->setText(uris.join(u'\n'));
    return mime;
}

std::optional<QList<DraggedTrack>> decodeTracks(const QMimeData* mime) {
    if (mime == nullptr || !mime->hasFormat(kTracksMime)) return std::nullopt;
    const QJsonDocument document = QJsonDocument::fromJson(mime->data(kTracksMime));
    if (!document.isArray()) return std::nullopt;
    QList<DraggedTrack> tracks;
    const QJsonArray items = document.array();
    for (qsizetype i = 0; i < items.size() && i < kMaxDraggedTracks; ++i) {
        const QJsonObject raw = items.at(i).toObject();
        const QJsonValue uri = raw.value(QStringLiteral("uri"));
        if (!uri.isString() || uri.toString().trimmed().isEmpty()) continue;
        const QJsonValue title = raw.value(QStringLiteral("title"));
        const QJsonValue artist = raw.value(QStringLiteral("artist"));
        tracks.append(DraggedTrack{uri.toString().trimmed(),
                                   title.isString() ? title.toString().trimmed().left(300) : QString(),
                                   artist.isString() ? artist.toString().trimmed().left(300) : QString()});
    }
    if (tracks.isEmpty()) return std::nullopt;
    return tracks;
}

QString urlToSource(const QUrl& url) {
    if (url.isLocalFile()) return url.toLocalFile();
    const QString text = url.toString();
    return classifyUri(text) == SourceKind::Stream ? text : QString();
}

}  // namespace aw
