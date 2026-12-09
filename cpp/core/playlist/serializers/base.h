// cpp/core/playlist/serializers/base.h
// Zajednički tipovi i pomoćne funkcije za formate plejlista: prepoznavanje formata,
// dekodiranje teksta i putanje.
#pragma once

#include <optional>
#include <stdexcept>
#include <utility>

#include <QByteArray>
#include <QList>
#include <QString>

#include "model/track.h"

namespace aw {

enum class PlaylistFormat { M3U8, M3U, PLS, AWPL };   // AWPL: interni JSON format AudioWave-a

inline constexpr PlaylistFormat kAllPlaylistFormats[] = {PlaylistFormat::M3U8, PlaylistFormat::M3U,
                                                         PlaylistFormat::PLS, PlaylistFormat::AWPL};

QString formatName(PlaylistFormat format);        // "m3u8", "m3u", "pls", "awpl"
QString formatExtension(PlaylistFormat format);   // ".m3u8" …
std::optional<PlaylistFormat> formatFromName(const QString& name);

// Fajl nije ispravna plejlista ili je napravljen novijom verzijom aplikacije.
class PlaylistFormatError : public std::runtime_error {
public:
    explicit PlaylistFormatError(const QString& message) : std::runtime_error(message.toStdString()) {}
};

struct ParsedItem {
    QString uri;
    QString title;
    QString artist;
    QString album;
    std::optional<qint64> durationMs;
    // Dodatni metapodaci iz internog formata (M3U/PLS ih nemaju).
    QString albumArtist;
    QString genre;
    std::optional<int> trackNo;
    std::optional<int> discNo;
    std::optional<int> year;
};

struct ParsedPlaylist {
    PlaylistFormat format = PlaylistFormat::M3U8;
    QList<ParsedItem> items;
    QString name;   // prazno = format ne čuva ime
};

std::optional<PlaylistFormat> formatForPath(const QString& path);
// Prepoznaje format po sadržaju kad ekstenzija ne pomaže.
std::optional<PlaylistFormat> sniffFormat(const QString& text);

// Stari .m3u/.pls fajlovi sa Windows-a često nisu UTF-8: redom UTF-8 (uz BOM), cp1250
// (č/ć/š/ž/đ), pa Latin-1, kao u Python verziji. `utf8Only`: UTF-8 sa zamenom nevažećih bajtova.
QString decodeText(const QByteArray& data, bool utf8Only = false);

// Deli tekst na redove kao Python str.splitlines().
QStringList splitLines(const QString& text);

// os.path.normpath za POSIX putanje.
QString normPath(const QString& path);

// Pretvara zapis iz plejliste u apsolutnu putanju ili URL. Prazno → nullopt.
std::optional<QString> resolveLocation(const QString& raw, const QString& baseDir);
// Putanja za upis: relativna ako je pesma u folderu plejliste (ili ispod), inače apsolutna.
QString formatLocation(const Track& track, const QString& baseDir, bool relative);

// 'Izvođač - Naslov' → (izvođač, naslov). Bez separatora ceo tekst je naslov.
std::pair<QString, QString> splitDisplay(const QString& display);
QString joinDisplay(const Track& track);

std::optional<qint64> secondsToMs(const QString& text);
qint64 msToSeconds(std::optional<qint64> durationMs);

// PurePath(path).stem
QString pathStem(const QString& path);

}  // namespace aw
