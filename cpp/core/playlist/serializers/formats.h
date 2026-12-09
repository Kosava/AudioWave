// cpp/core/playlist/serializers/formats.h
// Čitanje i pisanje pojedinačnih formata plejlista.
//
// M3U8 / M3U (Extended M3U): #EXTM3U, #EXTINF:<sekunde>[ atributi],<prikaz>, #PLAYLIST:<ime>,
//   komentari, prazni redovi, relativne putanje, file:// URI-ji i URL-ovi. Ostale direktive se
//   preskaču; za reprodukciju je dovoljna linija lokacije.
// PLS (verzija 2): [playlist], FileN, TitleN, LengthN, NumberOfEntries, Version.
// AWPL: interni JSON format sa verzionisanom šemom; čuva album, žanr, broj numere… i koristi
//   se i za nesačuvane plejliste u sesiji. Putanje su uvek apsolutne.
#pragma once

#include <QString>

#include "playlist/entry.h"
#include "playlist/serializers/base.h"

namespace aw {

inline constexpr char kAwplFormatTag[] = "audiowave-playlist";
inline constexpr int kAwplSchemaVersion = 1;

ParsedPlaylist parseM3u(const QString& text, const QString& baseDir, PlaylistFormat format = PlaylistFormat::M3U8);
QString writeM3u(const QString& name, const EntryList& entries, const QString& baseDir, bool relative = true);

// Baca PlaylistFormatError ako fajl ne počinje sa [playlist].
ParsedPlaylist parsePls(const QString& text, const QString& baseDir);
QString writePls(const EntryList& entries, const QString& baseDir, bool relative = true);

// Baca PlaylistFormatError za neispravan JSON, tuđ format ili noviju šemu.
ParsedPlaylist parseAwpl(const QString& text, const QString& baseDir);
QString writeAwpl(const QString& name, const EntryList& entries);

}  // namespace aw
