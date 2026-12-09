// cpp/core/playlist/playlist.cpp
#include "playlist.h"

#include <algorithm>
#include <stdexcept>

namespace aw {

Playlist::Playlist(const QString& name, const PlaylistOptions& options)
    : id_(options.id.isNull() ? QUuid::createUuid() : options.id),
      transient_(options.transient),
      name_(name.trimmed().isEmpty() ? kDefaultPlaylistName : name.trimmed()),
      filePath_(options.filePath),
      fileFormat_(options.fileFormat),
      history_(options.historyLimit) {}

Playlist::~Playlist() = default;

PlaylistPtr Playlist::create(const QString& name, const PlaylistOptions& options) {
    return std::make_shared<Playlist>(name, options);
}

PlaylistPtr Playlist::fromTracks(const QString& name, const TrackList& tracks, const PlaylistOptions& options) {
    PlaylistOptions opts = options;
    opts.transient = false;
    auto playlist = create(name, opts);
    playlist->entries_ = playlist->makeEntries(tracks);
    return playlist;
}

// ---- osnovni pristup ----------------------------------------------------

bool Playlist::dirty() const {
    if (transient_) return false;
    return metaDirty_ || !history_.isClean();
}

const QHash<int, int>& Playlist::index() const {
    if (!positionsValid_) {
        positions_.clear();
        positions_.reserve(entries_.size());
        for (int i = 0; i < entries_.size(); ++i) positions_.insert(entries_[i].entryId, i);
        positionsValid_ = true;
    }
    return positions_;
}

int Playlist::indexOf(int entryId) const {
    const auto& positions = index();
    const auto it = positions.constFind(entryId);
    if (it == positions.cend()) throw std::out_of_range("no such playlist entry");
    return it.value();
}

std::optional<int> Playlist::findIndex(int entryId) const {
    const auto& positions = index();
    const auto it = positions.constFind(entryId);
    if (it == positions.cend()) return std::nullopt;
    return it.value();
}

EntryList Playlist::entriesByIds(const QList<int>& entryIds) const {
    const auto& positions = index();
    QList<int> found;
    QSet<int> seen;
    for (int id : entryIds) {
        const auto it = positions.constFind(id);
        if (it != positions.cend() && !seen.contains(it.value())) {
            seen.insert(it.value());
            found.append(it.value());
        }
    }
    std::sort(found.begin(), found.end());
    EntryList out;
    out.reserve(found.size());
    for (int p : found) out.append(entries_[p]);
    return out;
}

EntryList Playlist::makeEntries(const TrackList& tracks) {
    EntryList out;
    out.reserve(tracks.size());
    for (const TrackPtr& track : tracks) out.append(PlaylistEntry{nextId_++, track});
    return out;
}

PlaylistStats Playlist::stats() const {
    PlaylistStats s;
    s.trackCount = size();
    for (const PlaylistEntry& e : entries_) {
        const auto& d = e.track->durationMs;
        if (!d || *d < 0) ++s.unknownDurations;
        else s.durationMs += *d;
    }
    return s;
}

// ---- komande i istorija -------------------------------------------------

bool Playlist::execute(std::unique_ptr<PlaylistCommand> command, const QSet<int>& selection) {
    if (command->playlistId != id_) throw std::invalid_argument("command belongs to a different playlist");
    command->selectionBefore = selection;
    const ChangeOps ops = command->doIt(*this);
    if (ops.isEmpty()) return false;
    const QString label = command->label;
    const QSet<int> after = command->selectionAfter;
    history_.record(std::move(command));
    notify(ops, ChangeReason::Do, label, after);
    return true;
}

bool Playlist::undo() {
    PlaylistCommand* command = history_.takeUndo();
    if (!command) return false;
    const ChangeOps ops = command->undo(*this);
    notify(ops, ChangeReason::Undo, command->label, command->selectionBefore);
    return true;
}

bool Playlist::redo() {
    PlaylistCommand* command = history_.takeRedo();
    if (!command) return false;
    const ChangeOps ops = command->doIt(*this);
    notify(ops, ChangeReason::Redo, command->label, command->selectionAfter);
    return true;
}

void Playlist::notify(const ChangeOps& ops, ChangeReason reason, const QString& label, const QSet<int>& selection) {
    ++revision_;
    emit contentChanged(PlaylistChange{id_, ops, reason, label, selection});
    emit stateChanged();
}

// ---- operacije visokog nivoa ----------------------------------------------

EntryList Playlist::addTracks(const TrackList& tracks, std::optional<int> index, const QString& mergeKey,
                              const QSet<int>& selection) {
    EntryList entries = makeEntries(tracks);
    const int position = index ? *index : size();
    if (execute(std::make_unique<InsertEntries>(id_, entries, position, mergeKey), selection)) return entries;
    return {};
}

int Playlist::removeEntries(const QList<int>& entryIds) {
    auto command = std::make_unique<RemoveEntries>(id_, entryIds);
    RemoveEntries* raw = command.get();
    if (!execute(std::move(command))) return 0;
    // Komanda je možda spojena (nikad za uklanjanje), pa je i dalje na vrhu istorije.
    return static_cast<int>(raw->selectionBefore.size());
}

bool Playlist::moveEntries(const QList<int>& entryIds, std::optional<int> beforeId, const QSet<int>& selection) {
    return execute(std::make_unique<MoveEntries>(id_, entryIds, beforeId), selection);
}

bool Playlist::sort(SortField field, bool descending, const QSet<int>& selection) {
    QList<int> order = sortedEntryIds(entries_, field, descending);
    QString label = QStringLiteral("Sort by ") + sortFieldLabel(field);
    if (descending) label += QStringLiteral(" (Descending)");
    return execute(std::make_unique<ReorderEntries>(id_, std::move(order), label), selection);
}

bool Playlist::reverse(const QSet<int>& selection) {
    QList<int> order;
    order.reserve(entries_.size());
    for (auto it = entries_.crbegin(); it != entries_.crend(); ++it) order.append(it->entryId);
    return execute(std::make_unique<ReorderEntries>(id_, std::move(order), QStringLiteral("Reverse Order")), selection);
}

bool Playlist::shuffle(std::mt19937* rng, const QSet<int>& selection) {
    QList<int> order;
    order.reserve(entries_.size());
    for (const PlaylistEntry& e : entries_) order.append(e.entryId);
    if (rng) {
        std::shuffle(order.begin(), order.end(), *rng);
    } else {
        std::mt19937 local{std::random_device{}()};
        std::shuffle(order.begin(), order.end(), local);
    }
    return execute(std::make_unique<ReorderEntries>(id_, std::move(order), QStringLiteral("Shuffle Order")), selection);
}

bool Playlist::clear() { return execute(std::make_unique<ClearPlaylist>(id_)); }

bool Playlist::replaceTracks(const TrackList& tracks, const QString& label) {
    return execute(std::make_unique<ReplaceEntries>(id_, makeEntries(tracks), label));
}

int Playlist::removeDuplicates() {
    QSet<QString> seen;
    QList<int> duplicates;
    for (const PlaylistEntry& e : entries_) {
        if (seen.contains(e.track->uri)) duplicates.append(e.entryId);
        else seen.insert(e.track->uri);
    }
    return duplicates.isEmpty() ? 0 : removeEntries(duplicates);
}

int Playlist::removeUnavailable() {
    QList<int> missing;
    for (const PlaylistEntry& e : entries_) {
        if (!e.track->available) missing.append(e.entryId);
    }
    return missing.isEmpty() ? 0 : removeEntries(missing);
}

// ---- ime, fajl, čuvanje ---------------------------------------------------

bool Playlist::rename(const QString& name) {
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || trimmed == name_) return false;
    name_ = trimmed;
    metaDirty_ = true;
    ++revision_;
    emit stateChanged();
    return true;
}

void Playlist::markSaved(const QString& filePath, const QString& fileFormat) {
    if (!filePath.isEmpty()) filePath_ = filePath;
    if (!fileFormat.isEmpty()) fileFormat_ = fileFormat;
    history_.markClean();
    metaDirty_ = false;
    ++revision_;
    emit stateChanged();
}

void Playlist::markModified() {
    if (!metaDirty_) {
        metaDirty_ = true;
        ++revision_;
        emit stateChanged();
    }
}

PlaylistPtr Playlist::duplicate(const QString& name) const {
    TrackList tracks;
    tracks.reserve(entries_.size());
    for (const PlaylistEntry& e : entries_) tracks.append(e.track);
    PlaylistOptions options;
    options.historyLimit = history_.limit();
    auto copy = fromTracks(name.isEmpty() ? name_ + QStringLiteral(" (copy)") : name, tracks, options);
    copy->metaDirty_ = true;
    return copy;
}

// ---- primitivne operacije ---------------------------------------------------

RowsInserted Playlist::insertAt(int index, const EntryList& entries) {
    EntryList merged;
    merged.reserve(entries_.size() + entries.size());
    for (int i = 0; i < index; ++i) merged.append(std::move(entries_[i]));
    merged.append(entries);
    for (qsizetype i = index; i < entries_.size(); ++i) merged.append(std::move(entries_[i]));
    entries_ = std::move(merged);
    invalidate();
    return RowsInserted{index, static_cast<int>(entries.size())};
}

std::pair<QList<std::pair<int, PlaylistEntry>>, ChangeOps> Playlist::removeIndices(QList<int> indices) {
    std::sort(indices.begin(), indices.end());
    indices.erase(std::unique(indices.begin(), indices.end()), indices.end());
    QList<std::pair<int, PlaylistEntry>> removed;
    removed.reserve(indices.size());
    for (int i : indices) removed.append({i, entries_[i]});

    QList<std::pair<int, int>> runs;   // (start, count)
    for (int i : indices) {
        if (!runs.isEmpty() && runs.back().first + runs.back().second == i) ++runs.back().second;
        else runs.append({i, 1});
    }
    // Jedan prolaz kroz listu umesto brisanja svake grupe posebno.
    EntryList kept;
    kept.reserve(entries_.size() - indices.size());
    qsizetype next = 0;
    for (qsizetype i = 0; i < entries_.size(); ++i) {
        if (next < indices.size() && indices[next] == i) {
            ++next;
            continue;
        }
        kept.append(std::move(entries_[i]));
    }
    entries_ = std::move(kept);
    ChangeOps ops;
    ops.reserve(runs.size());
    for (auto it = runs.crbegin(); it != runs.crend(); ++it) ops.append(RowsRemoved{it->first, it->second});
    invalidate();
    return {removed, ops};
}

ChangeOps Playlist::restore(const QList<std::pair<int, PlaylistEntry>>& removed) {
    // `removed` je rastuće po indeksu u konačnoj listi: jedan prolaz koji umeće na ta mesta.
    ChangeOps ops;
    int runStart = -1;
    int runCount = 0;
    for (const auto& pair : removed) {
        if (runCount && pair.first == runStart + runCount) {
            ++runCount;
            continue;
        }
        if (runCount) ops.append(RowsInserted{runStart, runCount});
        runStart = pair.first;
        runCount = 1;
    }
    if (runCount) ops.append(RowsInserted{runStart, runCount});

    EntryList merged;
    merged.reserve(entries_.size() + removed.size());
    qsizetype fromRemoved = 0;
    qsizetype fromCurrent = 0;
    while (fromRemoved < removed.size() || fromCurrent < entries_.size()) {
        if (fromRemoved < removed.size() && removed[fromRemoved].first == merged.size()) {
            merged.append(removed[fromRemoved++].second);
        } else if (fromCurrent < entries_.size()) {
            merged.append(std::move(entries_[fromCurrent++]));
        } else {
            merged.append(removed[fromRemoved++].second);   // indeks iza kraja (ne bi trebalo da se desi)
        }
    }
    entries_ = std::move(merged);
    invalidate();
    return ops;
}

ChangeOps Playlist::applyOrder(const QList<int>& entryIds) {
    QHash<int, PlaylistEntry> byId;
    byId.reserve(entries_.size());
    for (const PlaylistEntry& e : entries_) byId.insert(e.entryId, e);
    EntryList ordered;
    ordered.reserve(entryIds.size());
    for (int id : entryIds) ordered.append(byId.value(id));
    entries_ = std::move(ordered);
    invalidate();
    return {LayoutChanged{}};
}

ChangeOps Playlist::replaceAll(const EntryList& entries) {
    const int oldCount = size();
    entries_ = entries;
    invalidate();
    ChangeOps ops;
    if (oldCount) ops.append(RowsRemoved{0, oldCount});
    if (!entries_.isEmpty()) ops.append(RowsInserted{0, size()});
    if (ops.isEmpty()) ops.append(ContentReset{});
    return ops;
}

}  // namespace aw
