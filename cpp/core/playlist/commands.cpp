// cpp/core/playlist/commands.cpp
#include "commands.h"

#include <algorithm>
#include <stdexcept>

#include "playlist/playlist.h"

namespace aw {

namespace {

// dict.fromkeys(ids): bez ponavljanja, redosled prvog pojavljivanja.
QList<int> uniqueIds(const QList<int>& ids) {
    QList<int> out;
    QSet<int> seen;
    for (int id : ids) {
        if (!seen.contains(id)) {
            seen.insert(id);
            out.append(id);
        }
    }
    return out;
}

QList<int> sortedIndices(const Playlist& playlist, const QList<int>& ids) {
    QList<int> indices;
    for (int id : ids) {
        if (const auto index = playlist.findIndex(id)) indices.append(*index);
    }
    std::sort(indices.begin(), indices.end());
    return indices;
}

QSet<int> idsOf(const EntryList& entries) {
    QSet<int> ids;
    for (const PlaylistEntry& e : entries) ids.insert(e.entryId);
    return ids;
}

}  // namespace

QString tracksLabel(const QString& verb, qsizetype count) {
    return QStringLiteral("%1 %2 Track%3").arg(verb).arg(count).arg(count == 1 ? QString() : QStringLiteral("s"));
}

// ---- InsertEntries --------------------------------------------------------------

InsertEntries::InsertEntries(const QUuid& playlistId, EntryList entries_, int index_, QString mergeKey_)
    : PlaylistCommand(playlistId), entries(std::move(entries_)), index(index_), mergeKey(std::move(mergeKey_)) {
    label = tracksLabel(QStringLiteral("Add"), entries.size());
}

ChangeOps InsertEntries::doIt(Playlist& playlist) {
    if (entries.isEmpty()) return {};
    index = std::clamp(index, 0, playlist.size());
    selectionAfter = idsOf(entries);
    return {playlist.insertAt(index, entries)};
}

ChangeOps InsertEntries::undo(Playlist& playlist) {
    QList<int> indices;
    for (int i = index; i < index + entries.size(); ++i) indices.append(i);
    return playlist.removeIndices(indices).second;
}

bool InsertEntries::merge(PlaylistCommand& other) {
    auto* insert = dynamic_cast<InsertEntries*>(&other);
    if (insert && !mergeKey.isEmpty() && insert->mergeKey == mergeKey && insert->index == index + entries.size()) {
        entries.append(insert->entries);
        label = tracksLabel(QStringLiteral("Add"), entries.size());
        selectionAfter.unite(insert->selectionAfter);
        return true;
    }
    return false;
}

// ---- RemoveEntries ---------------------------------------------------------------

RemoveEntries::RemoveEntries(const QUuid& playlistId, const QList<int>& ids)
    : PlaylistCommand(playlistId), entryIds(uniqueIds(ids)) {
    label = tracksLabel(QStringLiteral("Remove"), entryIds.size());
}

ChangeOps RemoveEntries::doIt(Playlist& playlist) {
    const QList<int> indices = sortedIndices(playlist, entryIds);
    if (indices.isEmpty()) return {};
    auto [removed, ops] = playlist.removeIndices(indices);
    removed_ = std::move(removed);
    label = tracksLabel(QStringLiteral("Remove"), removed_.size());
    selectionBefore.clear();
    for (const auto& pair : removed_) selectionBefore.insert(pair.second.entryId);
    selectionAfter.clear();
    return ops;
}

ChangeOps RemoveEntries::undo(Playlist& playlist) { return playlist.restore(removed_); }

// ---- MoveEntries -------------------------------------------------------------------

MoveEntries::MoveEntries(const QUuid& playlistId, const QList<int>& ids, std::optional<int> before)
    : PlaylistCommand(playlistId), entryIds(uniqueIds(ids)), beforeId(before) {
    label = tracksLabel(QStringLiteral("Move"), entryIds.size());
}

std::optional<int> MoveEntries::resolveAnchor(const Playlist& playlist, const QSet<int>& moved) const {
    if (!beforeId || !playlist.contains(*beforeId)) return std::nullopt;
    if (!moved.contains(*beforeId)) return beforeId;
    const EntryList& entries = playlist.entries();
    for (int i = playlist.indexOf(*beforeId); i < entries.size(); ++i) {
        if (!moved.contains(entries[i].entryId)) return entries[i].entryId;
    }
    return std::nullopt;
}

ChangeOps MoveEntries::doIt(Playlist& playlist) {
    const QList<int> indices = sortedIndices(playlist, entryIds);
    if (indices.isEmpty()) return {};
    QSet<int> moved;
    for (int i : indices) moved.insert(playlist.at(i).entryId);
    const auto anchor = resolveAnchor(playlist, moved);
    int target;
    if (!anchor) {
        target = playlist.size() - static_cast<int>(indices.size());
    } else {
        const int anchorIndex = playlist.indexOf(*anchor);
        target = anchorIndex - static_cast<int>(std::count_if(indices.begin(), indices.end(),
                                                              [anchorIndex](int i) { return i < anchorIndex; }));
    }
    bool inPlace = true;
    for (int k = 0; k < indices.size(); ++k) {
        if (indices[k] != target + k) {
            inPlace = false;
            break;
        }
    }
    if (inPlace) return {};   // već su tu

    auto [removed, ops] = playlist.removeIndices(indices);
    original_ = removed;
    EntryList entries;
    for (const auto& pair : removed) entries.append(pair.second);
    ops.append(playlist.insertAt(target, entries));
    selectionAfter = moved;
    return ops;
}

ChangeOps MoveEntries::undo(Playlist& playlist) {
    QList<int> current;
    for (const auto& pair : original_) current.append(playlist.indexOf(pair.second.entryId));
    auto [removed, ops] = playlist.removeIndices(current);
    ops.append(playlist.restore(original_));
    return ops;
}

// ---- ReorderEntries ------------------------------------------------------------------

ReorderEntries::ReorderEntries(const QUuid& playlistId, QList<int> order, QString label_)
    : PlaylistCommand(playlistId), newOrder(std::move(order)) {
    label = std::move(label_);
}

ChangeOps ReorderEntries::doIt(Playlist& playlist) {
    QList<int> current;
    current.reserve(playlist.size());
    for (const PlaylistEntry& e : playlist.entries()) current.append(e.entryId);
    if (!oldOrder_) {
        const QSet<int> a(current.begin(), current.end());
        const QSet<int> b(newOrder.begin(), newOrder.end());
        if (current.size() != newOrder.size() || a != b) {
            throw std::invalid_argument("new order must contain exactly the playlist's entries");
        }
        oldOrder_ = current;
    }
    if (current == newOrder) return {};
    selectionAfter = selectionBefore;
    return playlist.applyOrder(newOrder);
}

ChangeOps ReorderEntries::undo(Playlist& playlist) { return playlist.applyOrder(*oldOrder_); }

// ---- ReplaceEntries / ClearPlaylist ------------------------------------------------------

ReplaceEntries::ReplaceEntries(const QUuid& playlistId, EntryList entries_, QString label_)
    : PlaylistCommand(playlistId), entries(std::move(entries_)) {
    label = std::move(label_);
}

ChangeOps ReplaceEntries::doIt(Playlist& playlist) {
    if (entries.isEmpty() && playlist.isEmpty()) return {};
    old_ = playlist.entries();
    return playlist.replaceAll(entries);
}

ChangeOps ReplaceEntries::undo(Playlist& playlist) { return playlist.replaceAll(old_); }

ClearPlaylist::ClearPlaylist(const QUuid& playlistId) : PlaylistCommand(playlistId) {
    label = QStringLiteral("Clear Playlist");
}

ChangeOps ClearPlaylist::doIt(Playlist& playlist) {
    if (playlist.isEmpty()) return {};
    entries_ = playlist.entries();
    return playlist.replaceAll({});
}

ChangeOps ClearPlaylist::undo(Playlist& playlist) { return playlist.replaceAll(entries_); }

}  // namespace aw
