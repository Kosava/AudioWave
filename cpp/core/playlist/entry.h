// cpp/core/playlist/entry.h
// PlaylistEntry: jedno pojavljivanje pesme u plejlisti.
//
// Ista pesma može biti u plejlisti više puta, pa se selekcija, Drag & Drop, Undo i
// „trenutno svira“ uvek oslanjaju na `entryId`, a ne na putanju ili indeks.
#pragma once

#include <QList>

#include "model/track.h"

namespace aw {

struct PlaylistEntry {
    int entryId = 0;   // jedinstven unutar svoje plejliste, nikad se ne koristi ponovo
    TrackPtr track;
};

using EntryList = QList<PlaylistEntry>;

}  // namespace aw

// shared_ptr nema pokazivač na samog sebe, pa QList sme da pomera unose memmove-om
// (umetanje i brisanje u plejlisti od 50 000 pesama bez pojedinačnog premeštanja).
Q_DECLARE_TYPEINFO(aw::PlaylistEntry, Q_RELOCATABLE_TYPE);
