// cpp/core/playlist/sorting.h
// Sortiranje unosa plejliste po metapodacima. Unosi bez vrednosti uvek idu na kraj, u oba smera.
#pragma once

#include <optional>

#include <QList>
#include <QString>

#include "playlist/entry.h"

namespace aw {

enum class SortField { Title, Artist, Album, AlbumArtist, Genre, Year, TrackNumber, Duration, FileName, Path };

inline constexpr SortField kAllSortFields[] = {
    SortField::Title, SortField::Artist, SortField::Album, SortField::AlbumArtist, SortField::Genre,
    SortField::Year, SortField::TrackNumber, SortField::Duration, SortField::FileName, SortField::Path,
};

// Ime polja kao u Python verziji ("title", "album_artist", …) i nazad.
QString sortFieldName(SortField field);
std::optional<SortField> sortFieldFromName(const QString& name);
// Naziv za meni i Undo („Album Artist“).
QString sortFieldLabel(SortField field);

// Stabilan sort: jednaki ključevi zadržavaju postojeći međusobni redosled.
QList<int> sortedEntryIds(const EntryList& entries, SortField field, bool descending = false);

}  // namespace aw
