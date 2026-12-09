// cpp/core/library/library_catalog.h
// Katalog biblioteke: pesme iz muzičkih foldera složene u albume, izvođače i žanrove.
//
// Pravi se iz zapisa SQLite keša (LibraryDatabase::rowsUnder) i posle se samo čita, pa ga
// prikaz i pozadinske niti dele bez zaključavanja (std::shared_ptr<const LibraryCatalog>).
//
// Pravila grupisanja:
// - Album = isti naziv albuma i isti izvođač albuma (album artist). Bez izvođača albuma: isti
//   naziv u istom folderu, pri čemu se podfolderi „CD1“, „Disc 2“… računaju kao folder albuma.
// - Bez naziva albuma: album se zove kao folder.
// - Kompilacija: bez izvođača albuma, a pesme imaju više izvođača → „Various Artists“; takav
//   album se vidi i kod svakog od izvođača pesama.
// - Velika i mala slova i dijakritici ne prave nove grupe („ABBA“ = „Abba“).
#pragma once

#include <memory>

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include "library/library_database.h"

namespace aw {

inline const QString kUnknownArtist = QStringLiteral("Unknown Artist");
inline const QString kUnknownGenre = QStringLiteral("Unknown Genre");
inline const QString kVariousArtists = QStringLiteral("Various Artists");

struct LibraryTrack {
    QString path;
    TagData tags;
    double added = 0.0;
    int album = -1;          // indeks u albums()

    QString title() const;   // naslov ili ime fajla
};

struct LibraryAlbum {
    QString title;
    QString artist;          // izvođač albuma za prikaz („Various Artists“ za kompilaciju)
    QString genre;           // najčešći žanr pesama ("" = nepoznat)
    int year = 0;            // najčešća godina (0 = nepoznata)
    QString folder;
    bool compilation = false;
    QList<int> tracks;       // indeksi u tracks(), redom: disk, broj pesme, naslov, ime fajla
    qint64 durationMs = 0;
    double added = 0.0;      // najnovija pesma
    QString coverPath;       // pesma čiji se omot prikazuje (prva)
    QString searchText;      // presavijen tekst za filter (naslov, izvođači, žanr, godina, pesme)
};

struct LibraryGroup {        // izvođač ili žanr
    QString name;
    QList<int> albums;       // indeksi u albums()
    int trackCount = 0;
};

class LibraryCatalog {
public:
    static std::shared_ptr<const LibraryCatalog> build(const QList<LibraryRow>& rows);

    const QList<LibraryTrack>& tracks() const { return tracks_; }
    const QList<LibraryAlbum>& albums() const { return albums_; }
    const QList<LibraryGroup>& artists() const { return artists_; }   // po imenu
    const QList<LibraryGroup>& genres() const { return genres_; }     // po imenu, nepoznat na kraju
    bool empty() const { return tracks_.isEmpty(); }
    qint64 totalDurationMs() const { return totalMs_; }

    // Albumi čiji tekst sadrži sve reči filtera (bez obzira na velika slova i dijakritike).
    QList<int> filterAlbums(const QList<int>& albums, const QString& filter) const;
    QList<int> allAlbums() const;
    // sort: artist | title | year (novije prvo) | added (novije prvo)
    QList<int> sortAlbums(QList<int> albums, const QString& sort) const;
    // Grupe koje imaju bar jedan album koji prolazi filter.
    QList<int> filterGroups(const QList<LibraryGroup>& groups, const QString& filter) const;
    QStringList trackPaths(const QList<int>& albums) const;
    int albumOf(const QString& path) const;   // -1 ako pesma nije u biblioteci

private:
    QList<LibraryTrack> tracks_;
    QList<LibraryAlbum> albums_;
    QList<LibraryGroup> artists_;
    QList<LibraryGroup> genres_;
    QHash<QString, int> byPath_;
    qint64 totalMs_ = 0;
};

using CatalogPtr = std::shared_ptr<const LibraryCatalog>;

// Ključ za poređenje imena („The Beatles“ se sortira kao „Beatles“).
QString sortKey(const QString& name);

}  // namespace aw
