// cpp/core/session/session_store.cpp
#include "session_store.h"

#include <system_error>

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
    if (preserveIndex_) {
        QFile index(directory_ + u'/' + kSessionFile);
        const QString backup = directory_ + QStringLiteral("/session-recovery-") + uuidText(QUuid::createUuid()) + QStringLiteral(".json");
        if (!index.copy(backup)) {
            throw std::system_error(std::make_error_code(std::errc::io_error),
                                    "cannot preserve session index: " + index.errorString().toStdString());
        }
        preserveIndex_ = false;
        qCWarning(lcSession) << "session: preserved previous index at" << backup;
    }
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
    // Nepoznati fajlovi mogu pripadati sesiji koju nismo uspeli da učitamo.
    for (auto it = savedRevisions_.begin(); it != savedRevisions_.end();) {
        if (!keep.contains(it.key()) && QFile::remove(contentPath(it.key()))) {
            it = savedRevisions_.erase(it);
        } else {
            ++it;
        }
    }
}

// Bez indeksa ne znamo izvorni fajl ni redosled tabova. Oporavljene liste
// ostaju nevezane i označene kao izmenjene dok ih korisnik ne sačuva.
std::optional<SessionState> SessionStore::recoverPlaylists() {
    SessionState state;
    const QDir dir(directory_);
    const auto files = dir.entryInfoList({QStringLiteral("*.awpl")}, QDir::Files | QDir::NoSymLinks, QDir::Name);
    for (const auto& file : files) {
        const QUuid id(file.completeBaseName());
        if (id.isNull() || file.fileName() != uuidText(id) + QStringLiteral(".awpl")) continue;
        const QJsonObject item{{QStringLiteral("id"), uuidText(id)}, {QStringLiteral("dirty"), true}};
        if (auto playlist = loadPlaylist(item)) state.playlists.append(playlist);
    }
    if (state.playlists.isEmpty()) return std::nullopt;
    qCWarning(lcSession) << "session: recovered playlists without index:" << state.playlists.size();
    return state;
}

std::optional<SessionState> SessionStore::load() {
    const QString sessionPath = directory_ + u'/' + kSessionFile;
    QFile file(sessionPath);
    savedRevisions_.clear();
    preserveIndex_ = file.exists();
    if (!preserveIndex_) return recoverPlaylists();
    if (!file.open(QIODevice::ReadOnly)) {
        qCCritical(lcSession).noquote() << "session: cannot read" << sessionPath + u':' << file.errorString();
        return recoverPlaylists();
    }
    QJsonParseError error{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError) {
        qCCritical(lcSession).noquote() << "session: cannot read" << sessionPath + u':' << error.errorString();
        return recoverPlaylists();
    }
    const QJsonObject document = doc.object();
    const auto schema = intValue(document.value(QStringLiteral("schema")));
    if (!schema) return recoverPlaylists();
    if (*schema != kSessionSchema) {
        qCWarning(lcSession) << "session: unsupported session file, starting fresh";
        return std::nullopt;
    }

    if (!document.value(QStringLiteral("playlists")).isArray()) return recoverPlaylists();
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
    preserveIndex_ = state.playlists.size() != items.size();
    if (preserveIndex_ && state.playlists.isEmpty()) return recoverPlaylists();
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
