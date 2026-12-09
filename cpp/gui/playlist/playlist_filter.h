// cpp/gui/playlist/playlist_filter.h
// Filtrirani prikaz plejliste. Samo sakriva redove; redosled i sadržaj plejliste se ne menjaju.
//
// Nove pesme koje odgovaraju upitu odmah se pojavljuju (dinamičko filtriranje), a broj u
// koloni # ostaje pozicija u celoj plejlisti.
#pragma once

#include <optional>

#include <QSortFilterProxyModel>

#include "playlist/playlist_model.h"
#include "playlist/search.h"

namespace aw {

class PlaylistFilterModel : public QSortFilterProxyModel {
    Q_OBJECT

public:
    // `index` je zajednički keš pretrage i mora živeti duže od modela.
    PlaylistFilterModel(PlaylistModel* source, SearchIndex* index);

    PlaylistModel* source() const { return source_; }
    QString queryText() const { return query_ ? query_->text : QString(); }
    bool filtered() const { return query_.has_value(); }

    // Postavlja filter; vraća true ako se promenio.
    bool setQuery(const QString& text);

    // ---- mapiranje unos ↔ red prikaza -------------------------------------------
    const PlaylistEntry* entryAt(int viewRow) const;
    int viewRowOf(int entryId) const;
    // Unos ispred kog se ubacuje kad je ciljna pozicija `viewRow` u prikazu. Ispod poslednjeg
    // vidljivog reda to je unos odmah posle njega u plejlisti (a ne kraj plejliste), pa skrivene
    // pesme nikad ne menjaju mesto neočekivano. nullopt = na kraj.
    std::optional<int> beforeIdForViewRow(int viewRow) const;

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const override;

private:
    PlaylistModel* source_;
    SearchIndex* index_;
    std::optional<SearchQuery> query_;
};

}  // namespace aw
