// cpp/core/model/track.h
// Track: jedan izvor zvuka (lokalni fajl ili stream) sa metapodacima koji se popunjavaju postepeno.
//
// Isti Track objekat može biti u više plejlista (deli se preko TrackPtr); poređenje je po
// identitetu, ne po poljima. Prazan QString znači „nepoznato“ (kao None u Python verziji).
#pragma once

#include <memory>
#include <optional>

#include <QList>
#include <QMetaType>
#include <QString>

namespace aw {

enum class SourceKind { File, Stream };

enum class MetaState {
    Pending,  // metapodaci još nisu pročitani
    Loaded,
    Failed,   // fajl postoji, ali tagovi/zaglavlje nisu čitljivi
};

// `file://` URI pretvara u običnu putanju; ostalo vraća bez promene (osim razmaka na krajevima).
QString normalizeUri(const QString& uri);
SourceKind classifyUri(const QString& uri);

struct Track;
using TrackPtr = std::shared_ptr<Track>;
using TrackList = QList<TrackPtr>;

struct Track {
    QString uri;
    SourceKind kind = SourceKind::File;
    QString title;
    QString artist;
    QString album;
    QString albumArtist;
    QString genre;
    std::optional<int> trackNo;
    std::optional<int> discNo;
    std::optional<int> year;
    std::optional<qint64> durationMs;
    std::optional<int> bitrate;
    std::optional<int> sampleRate;
    std::optional<int> channels;
    QString codec;
    MetaState metaState = MetaState::Pending;
    bool available = true;

    // Novi Track iz URI-ja ili putanje (normalizuje file:// i prepoznaje stream).
    static TrackPtr fromUri(const QString& uri);

    bool isStream() const { return kind == SourceKind::Stream; }
    QString fileName() const;
    QString displayTitle() const;
};

}  // namespace aw

Q_DECLARE_METATYPE(aw::TrackPtr)
Q_DECLARE_METATYPE(aw::TrackList)
