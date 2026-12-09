// cpp/core/playlist/serializers/io.cpp
#include "io.h"

#include <stdexcept>

#include <QFile>
#include <QFileInfo>

#include "playlist/availability.h"
#include "playlist/serializers/formats.h"
#include "util/atomic_write.h"

namespace aw {

ParsedPlaylist readPlaylist(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) throw PlaylistIoError(path + QStringLiteral(": ") + file.errorString());
    if (file.size() > kMaxPlaylistBytes) throw PlaylistFormatError(QStringLiteral("file is too large to be a playlist"));
    const QByteArray data = file.readAll();
    auto format = formatForPath(path);
    const bool utf8Only = format == PlaylistFormat::M3U8 || format == PlaylistFormat::AWPL;
    const QString text = decodeText(data, utf8Only);
    if (!format) {
        format = sniffFormat(text);
        if (!format) throw PlaylistFormatError(QStringLiteral("unknown playlist format"));
    }
    const QString baseDir = QFileInfo(path).absolutePath();
    switch (*format) {
    case PlaylistFormat::PLS: return parsePls(text, baseDir);
    case PlaylistFormat::AWPL: return parseAwpl(text, baseDir);
    default: return parseM3u(text, baseDir, *format);
    }
}

TrackPtr trackFromItem(const ParsedItem& item) {
    TrackPtr track = Track::fromUri(item.uri);
    track->title = item.title;
    track->artist = item.artist;
    track->album = item.album;
    track->durationMs = item.durationMs;
    if (!item.albumArtist.isEmpty()) track->albumArtist = item.albumArtist;
    if (!item.genre.isEmpty()) track->genre = item.genre;
    if (item.trackNo) track->trackNo = item.trackNo;
    if (item.discNo) track->discNo = item.discNo;
    if (item.year) track->year = item.year;
    return track;
}

PlaylistPtr loadPlaylist(const QString& path, int historyLimit) {
    const ParsedPlaylist parsed = readPlaylist(path);
    TrackList tracks;
    tracks.reserve(parsed.items.size());
    for (const ParsedItem& item : parsed.items) tracks.append(trackFromItem(item));
    refreshAvailability(tracks);
    PlaylistOptions options;
    options.filePath = QFileInfo(path).absoluteFilePath();
    options.fileFormat = formatName(parsed.format);
    options.historyLimit = historyLimit;
    const QString name = parsed.name.isEmpty() ? pathStem(path) : parsed.name;
    return Playlist::fromTracks(name, tracks, options);
}

QString serializePlaylist(const Playlist& playlist, PlaylistFormat format, const QString& baseDir, bool relative) {
    switch (format) {
    case PlaylistFormat::PLS: return writePls(playlist.entries(), baseDir, relative);
    case PlaylistFormat::AWPL: return writeAwpl(playlist.name(), playlist.entries());
    default: return writeM3u(playlist.name(), playlist.entries(), baseDir, relative);
    }
}

QString savePlaylist(Playlist& playlist, const QString& path, std::optional<PlaylistFormat> format, bool relative) {
    QString target = path.isEmpty() ? playlist.filePath() : path;
    if (target.isEmpty()) throw std::invalid_argument("playlist has no file; a path is required");
    target = QFileInfo(target).absoluteFilePath();
    if (!format) {
        format = formatForPath(target);
        if (!format) format = formatFromName(playlist.fileFormat());
        if (!format) format = PlaylistFormat::M3U8;
    }
    if (!formatForPath(target)) target += formatExtension(*format);
    const QString text = serializePlaylist(playlist, *format, QFileInfo(target).absolutePath(), relative);
    atomicWriteText(target, text);
    playlist.markSaved(target, formatName(*format));
    return target;
}

}  // namespace aw
