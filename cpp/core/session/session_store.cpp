// cpp/core/session/session_store.cpp
#include "session_store.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include "playlist/availability.h"
#include "playlist/serializers/formats.h"
#include "playlist/serializers/io.h"
#include "util/atomic_write.h"
#include "util/log.h"

namespace aw {

namespace {

const QString kSessionFile = QStringLiteral("session.json");

QString uuidText(const QUuid& id) { return id.toString(QUuid::WithoutBraces); }

std::optional<int> intValue(const QJsonValue& v) {
    if (!v.isDouble()) return std::nullopt;
    const double d = v.toDouble();
    if (d != static_cast<double>(static_cast<int>(d))) return std::nullopt;
    return static_cast<int>(d);
}

}  // namespace

SessionStore::SessionStore(QString directory) : directory_(std::move(directory)) {}

QString SessionStore::contentPath(const QUuid& id) const { return directory_ + u'/' + uuidText(id) + QStringLiteral(".awpl"); }

void SessionStore::save(const QList<PlaylistPtr>& all, int activeIndex,
                        const std::optional<std::pair<PlaylistPtr, int>>& current) {
    QDir().mkpath(directory_);
    const PlaylistPtr active = activeIndex >= 0 && activeIndex < all.size() ? all.at(activeIndex) : nullptr;
    QList<PlaylistPtr> playlists;
    for (const PlaylistPtr& p : all) {
        if (!p->transient()) playlists.append(p);
    }
    const qsizetype activePos = active ? playlists.indexOf(active) : -1;

    QJsonArray items;
    for (const PlaylistPtr& playlist : playlists) {
        const QString path = contentPath(playlist->id());
        const auto saved = savedRevisions_.constFind(playlist->id());
        if (saved == savedRevisions_.cend() || saved.value() != playlist->revision() || !QFile::exists(path)) {
            atomicWriteText(path, writeAwpl(playlist->name(), playlist->entries()));
            savedRevisions_.insert(playlist->id(), playlist->revision());
        }
        items.append(QJsonObject{
            {QStringLiteral("id"), uuidText(playlist->id())},
            {QStringLiteral("name"), playlist->name()},
            {QStringLiteral("linked_path"), playlist->filePath().isEmpty() ? QJsonValue() : QJsonValue(playlist->filePath())},
            {QStringLiteral("linked_format"),
             playlist->fileFormat().isEmpty() ? QJsonValue() : QJsonValue(playlist->fileFormat())},
            {QStringLiteral("dirty"), playlist->dirty()},
        });
    }

    QJsonValue currentRef;
    if (current) {
        const auto& [playlist, entryId] = *current;
        const qsizetype index = playlists.indexOf(playlist);
        if (index >= 0 && playlist->contains(entryId)) {
            currentRef = QJsonObject{{QStringLiteral("playlist"), static_cast<int>(index)},
                                     {QStringLiteral("entry"), playlist->indexOf(entryId)}};
        }
    }

    const QJsonObject document{
        {QStringLiteral("schema"), kSessionSchema},
        {QStringLiteral("playlists"), items},
        {QStringLiteral("active"), static_cast<int>(activePos >= 0 ? activePos : 0)},
        {QStringLiteral("current"), currentRef},
    };
    atomicWriteText(directory_ + u'/' + kSessionFile, QString::fromUtf8(QJsonDocument(document).toJson(QJsonDocument::Indented)));

    QSet<QUuid> keep;
    for (const PlaylistPtr& p : playlists) keep.insert(p->id());
    removeOrphans(keep);
}

void SessionStore::removeOrphans(const QSet<QUuid>& keep) {
    const QDir dir(directory_);
    for (const QFileInfo& info : dir.entryInfoList({QStringLiteral("*.awpl")}, QDir::Files)) {
        const QUuid id = QUuid::fromString(info.completeBaseName());
        if (id.isNull()) continue;
        if (!keep.contains(id) && QFile::remove(info.absoluteFilePath())) savedRevisions_.remove(id);
    }
}

std::optional<SessionState> SessionStore::load() {
    const QString sessionPath = directory_ + u'/' + kSessionFile;
    QFile file(sessionPath);
    if (!file.exists()) return std::nullopt;
    if (!file.open(QIODevice::ReadOnly)) {
        qCCritical(lcSession).noquote() << "session: cannot read" << sessionPath + u':' << file.errorString();
        return std::nullopt;
    }
    QJsonParseError error{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError) {
        qCCritical(lcSession).noquote() << "session: cannot read" << sessionPath + u':' << error.errorString();
        return std::nullopt;
    }
    const QJsonObject document = doc.object();
    if (!doc.isObject() || intValue(document.value(QStringLiteral("schema"))) != kSessionSchema) {
        qCWarning(lcSession) << "session: unsupported session file, starting fresh";
        return std::nullopt;
    }

    SessionState state;
    QHash<int, int> indexMap;
    const QJsonArray items = document.value(QStringLiteral("playlists")).toArray();
    for (int position = 0; position < items.size(); ++position) {
        if (!items.at(position).isObject()) continue;
        if (PlaylistPtr playlist = loadPlaylist(items.at(position).toObject())) {
            indexMap.insert(position, static_cast<int>(state.playlists.size()));
            state.playlists.append(playlist);
        }
    }
    if (state.playlists.isEmpty()) return std::nullopt;

    if (const auto active = intValue(document.value(QStringLiteral("active")))) state.activeIndex = indexMap.value(*active, 0);
    const QJsonObject ref = document.value(QStringLiteral("current")).toObject();
    const auto refPlaylist = intValue(ref.value(QStringLiteral("playlist")));
    const auto refEntry = intValue(ref.value(QStringLiteral("entry")));
    if (refPlaylist && refEntry && indexMap.contains(*refPlaylist)) {
        const int mapped = indexMap.value(*refPlaylist);
        if (*refEntry >= 0 && *refEntry < state.playlists.at(mapped)->size()) state.current = std::make_pair(mapped, *refEntry);
    }
    return state;
}

PlaylistPtr SessionStore::loadPlaylist(const QJsonObject& item) {
    const QString name = item.value(QStringLiteral("name")).toString();
    const QUuid id = QUuid::fromString(item.value(QStringLiteral("id")).toString());
    ParsedPlaylist parsed;
    try {
        if (id.isNull()) throw PlaylistFormatError(QStringLiteral("badly formed playlist id"));
        const QString path = contentPath(id);
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) throw PlaylistIoError(path + QStringLiteral(": ") + file.errorString());
        parsed = parseAwpl(QString::fromUtf8(file.readAll()), directory_);
    } catch (const std::exception& e) {
        qCCritical(lcSession).noquote() << "session: skipping playlist" << name << ':' << e.what();
        return nullptr;
    }
    TrackList tracks;
    tracks.reserve(parsed.items.size());
    for (const ParsedItem& entry : parsed.items) tracks.append(trackFromItem(entry));
    refreshAvailability(tracks);

    PlaylistOptions options;
    options.id = id;
    const QJsonValue linked = item.value(QStringLiteral("linked_path"));
    if (linked.isString()) options.filePath = linked.toString();
    const QJsonValue format = item.value(QStringLiteral("linked_format"));
    if (format.isString()) options.fileFormat = format.toString();
    QString title = name;
    if (title.isEmpty()) title = parsed.name.isEmpty() ? kDefaultPlaylistName : parsed.name;
    PlaylistPtr playlist = Playlist::fromTracks(title, tracks, options);
    if (item.value(QStringLiteral("dirty")).toBool(false)) playlist->markModified();
    savedRevisions_.insert(playlist->id(), playlist->revision());
    return playlist;
}

}  // namespace aw
