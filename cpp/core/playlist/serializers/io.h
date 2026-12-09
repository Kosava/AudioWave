// cpp/core/playlist/serializers/io.h
// Otvaranje i čuvanje plejlista kao fajlova: prepoznavanje formata, dekodiranje i atomičan upis.
#pragma once

#include <optional>

#include <QString>

#include "playlist/playlist.h"
#include "playlist/serializers/base.h"

namespace aw {

inline constexpr qint64 kMaxPlaylistBytes = 64LL * 1024 * 1024;   // zaštita od slučajnog otvaranja ogromnog fajla

// I/O greška pri čitanju ili pisanju fajla plejliste.
class PlaylistIoError : public std::runtime_error {
public:
    explicit PlaylistIoError(const QString& message) : std::runtime_error(message.toStdString()) {}
};

// Čita plejlistu bilo kog podržanog formata. Baca PlaylistIoError ili PlaylistFormatError.
ParsedPlaylist readPlaylist(const QString& path);

// Pesma iz stavke plejliste; metaState ostaje Pending (tagove proverava MetadataService, uz keš).
TrackPtr trackFromItem(const ParsedItem& item);

// Otvara fajl kao novu, nepromenjenu plejlistu povezanu sa tim fajlom.
PlaylistPtr loadPlaylist(const QString& path, int historyLimit = Playlist::kDefaultHistoryLimit);

QString serializePlaylist(const Playlist& playlist, PlaylistFormat format, const QString& baseDir, bool relative = true);

// Čuva plejlistu (podrazumevano u njen fajl i format) i označava je kao sačuvanu; vraća putanju.
// Ako fajl nema poznatu ekstenziju, dodaje se ekstenzija formata.
// Baca std::invalid_argument (nema putanje) ili std::system_error (upis nije uspeo).
QString savePlaylist(Playlist& playlist, const QString& path = {}, std::optional<PlaylistFormat> format = std::nullopt,
                     bool relative = true);

}  // namespace aw
