// cpp/gui/playlist/playlist_mime.h
// Sadržaj prevlačenja: unosi plejliste (ID plejliste i entryId-jevi) i pesme/stanice spolja
// (URI + naslov, npr. iz Radio Finder-a), u sopstvenim MIME tipovima (isti JSON kao u Python verziji).
//
// Namerno se ne dodaje `text/uri-list`: file manager bi tada „premestio“ prave audio fajlove
// kad se pesme prevuku iz plejliste u folder.
#pragma once

#include <optional>

#include <QList>
#include <QMimeData>
#include <QString>
#include <QUrl>
#include <QUuid>

namespace aw {

inline const QString kEntriesMime = QStringLiteral("application/x-audiowave-entries");
inline const QString kTracksMime = QStringLiteral("application/x-audiowave-tracks");
inline constexpr int kMaxDraggedTracks = 5000;

struct DraggedEntries {
    QUuid playlistId;
    QList<int> entryIds;
};

struct DraggedTrack {
    QString uri;
    QString title;
    QString artist;
};

// Vlasništvo nad QMimeData prelazi na pozivaoca (QDrag ili model).
QMimeData* encodeEntries(const QUuid& playlistId, const QList<int>& entryIds);
std::optional<DraggedEntries> decodeEntries(const QMimeData* mime);

// Pesme ili stanice sa naslovom; tekst je lista URI-ja (prevlačenje u polje za unos ili editor).
QMimeData* encodeTracks(const QList<DraggedTrack>& tracks);
std::optional<QList<DraggedTrack>> decodeTracks(const QMimeData* mime);

// Putanja lokalnog fajla ili URL streama iz prevučenog URL-a (prazno ako se ne može pustiti).
QString urlToSource(const QUrl& url);

}  // namespace aw
