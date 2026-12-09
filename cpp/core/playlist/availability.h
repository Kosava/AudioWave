// cpp/core/playlist/availability.h
// Otkrivanje nedostupnih lokalnih fajlova u plejlisti (streamovi se ovde ne proveravaju).
#pragma once

#include "model/track.h"

namespace aw {

// Ažurira `Track::available` za lokalne fajlove. Vraća pesme kojima se stanje promenilo.
TrackList refreshAvailability(const TrackList& tracks);

// os.path.isfile: postoji i nije folder (simboličke veze se prate).
bool isRegularFile(const QString& path);

}  // namespace aw
