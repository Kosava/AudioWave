// cpp/core/library/tag_data.h
// Metapodaci pesama: tip TagData, čitač (TagLib/FFmpeg ili test dubler) i primena na Track.
#pragma once

#include <optional>

#include <QByteArray>
#include <QList>
#include <QMetaType>
#include <QString>
#include <QStringList>

#include "model/track.h"

namespace aw {

struct TagInfo;   // cpp/metadata/metadata.h

struct TagData {
    bool ok = false;
    QString title;
    QString artist;
    QString album;
    QString albumArtist;
    QString genre;
    std::optional<int> year;
    std::optional<int> trackNo;
    std::optional<int> discNo;
    std::optional<qint64> durationMs;
    std::optional<int> bitrate;
    std::optional<int> sampleRate;
    std::optional<int> channels;

    static TagData fromNative(const TagInfo& info);
    bool operator==(const TagData&) const = default;
};

// Čitanje tagova. readBatch se poziva iz više niti istovremeno, pa mora biti bezbedno za to.
class MetadataReader {
public:
    virtual ~MetadataReader() = default;
    virtual QList<TagData> readBatch(const QStringList& paths) = 0;
    virtual std::optional<QByteArray> readCover(const QString& path) = 0;
};

// TagLib (tagovi, trajanje) i FFmpeg (omot).
class NativeMetadataReader : public MetadataReader {
public:
    QList<TagData> readBatch(const QStringList& paths) override;
    std::optional<QByteArray> readCover(const QString& path) override;
};

// Kodek po ekstenziji, kad engine još nije otvorio fajl.
QString codecForExtension(const QString& extension);

// Upisuje pročitane metapodatke u pesmu. Prazni tagovi ne brišu postojeće vrednosti (npr. iz plejliste).
void applyTags(Track& track, const TagData& data);

}  // namespace aw

Q_DECLARE_METATYPE(aw::TagData)
