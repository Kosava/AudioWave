// cpp/gui/playlist/playlist_filter.cpp
#include "playlist/playlist_filter.h"

namespace aw {

PlaylistFilterModel::PlaylistFilterModel(PlaylistModel* source, SearchIndex* index)
    : QSortFilterProxyModel(source), source_(source), index_(index) {
    setSourceModel(source);
    setDynamicSortFilter(true);
}

bool PlaylistFilterModel::setQuery(const QString& text) {
    SearchQuery query = parseQuery(text);
    const QString newText = query.empty() ? QString() : query.text;
    if (newText == queryText()) return false;
    if (query.empty()) {
        query_.reset();
    } else {
        query_ = std::move(query);
    }
    invalidateFilter();
    return true;
}

bool PlaylistFilterModel::filterAcceptsRow(int sourceRow, const QModelIndex&) const {
    if (!query_) return true;
    const PlaylistEntry* entry = source_->entryAt(sourceRow);
    return entry != nullptr && index_->matches(entry->track, *query_);
}

const PlaylistEntry* PlaylistFilterModel::entryAt(int viewRow) const {
    if (viewRow < 0 || viewRow >= rowCount()) return nullptr;
    return source_->entryAt(mapToSource(index(viewRow, 0)).row());
}

int PlaylistFilterModel::viewRowOf(int entryId) const {
    const int sourceRow = source_->rowOf(entryId);
    if (sourceRow < 0) return -1;
    return mapFromSource(source_->index(sourceRow, 0)).row();
}

std::optional<int> PlaylistFilterModel::beforeIdForViewRow(int viewRow) const {
    if (const PlaylistEntry* entry = entryAt(viewRow)) return entry->entryId;
    const int count = rowCount();
    if (count == 0 || !filtered()) return std::nullopt;
    const int lastVisible = mapToSource(index(count - 1, 0)).row();
    if (const PlaylistEntry* following = source_->entryAt(lastVisible + 1)) return following->entryId;
    return std::nullopt;
}

}  // namespace aw
