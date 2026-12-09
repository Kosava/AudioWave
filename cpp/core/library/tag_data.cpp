// cpp/core/library/tag_data.cpp
#include "tag_data.h"

#include <QHash>

#include "metadata.h"   // cpp/metadata/metadata.h: aw::TagInfo, read_tags_batch, read_cover
#include "model/formats.h"

namespace aw {

namespace {

QString text(const std::string& value) { return QString::fromStdString(value).trimmed(); }

std::optional<int> number(long long value) {
    if (value <= 0) return std::nullopt;
    return static_cast<int>(value);
}

}  // namespace

TagData TagData::fromNative(const TagInfo& info) {
    TagData d;
    d.ok = info.ok && info.duration_ms > 0;
    d.title = text(info.title);
    d.artist = text(info.artist);
    d.album = text(info.album);
    d.albumArtist = text(info.album_artist);
    d.genre = text(info.genre);
    d.year = number(info.year);
    d.trackNo = number(info.track_no);
    d.discNo = number(info.disc_no);
    if (info.duration_ms > 0) d.durationMs = info.duration_ms;
    d.bitrate = number(info.bitrate);
    d.sampleRate = number(info.sample_rate);
    d.channels = number(info.channels);
    return d;
}

QList<TagData> NativeMetadataReader::readBatch(const QStringList& paths) {
    std::vector<std::string> native;
    native.reserve(static_cast<size_t>(paths.size()));
    for (const QString& p : paths) native.push_back(p.toStdString());
    QList<TagData> out;
    out.reserve(paths.size());
    for (const TagInfo& info : read_tags_batch(native)) out.append(TagData::fromNative(info));
    return out;
}

std::optional<QByteArray> NativeMetadataReader::readCover(const QString& path) {
    const auto data = read_cover(path.toStdString());
    if (!data) return std::nullopt;
    return QByteArray(data->data(), static_cast<qsizetype>(data->size()));
}

QString codecForExtension(const QString& extension) {
    static const QHash<QString, QString> codecs{
        {QStringLiteral("mp3"), QStringLiteral("mp3")},     {QStringLiteral("mp2"), QStringLiteral("mp2")},
        {QStringLiteral("flac"), QStringLiteral("flac")},   {QStringLiteral("ogg"), QStringLiteral("vorbis")},
        {QStringLiteral("oga"), QStringLiteral("vorbis")},  {QStringLiteral("opus"), QStringLiteral("opus")},
        {QStringLiteral("m4a"), QStringLiteral("aac")},     {QStringLiteral("m4b"), QStringLiteral("aac")},
        {QStringLiteral("aac"), QStringLiteral("aac")},     {QStringLiteral("alac"), QStringLiteral("alac")},
        {QStringLiteral("wma"), QStringLiteral("wmav2")},   {QStringLiteral("ape"), QStringLiteral("ape")},
        {QStringLiteral("wv"), QStringLiteral("wavpack")},  {QStringLiteral("wav"), QStringLiteral("pcm")},
        {QStringLiteral("aiff"), QStringLiteral("pcm")},    {QStringLiteral("aif"), QStringLiteral("pcm")},
        {QStringLiteral("aifc"), QStringLiteral("pcm")},    {QStringLiteral("mpc"), QStringLiteral("mpc8")},
        {QStringLiteral("tta"), QStringLiteral("tta")},     {QStringLiteral("dsf"), QStringLiteral("dsd")},
        {QStringLiteral("dff"), QStringLiteral("dsd")},     {QStringLiteral("ac3"), QStringLiteral("ac3")},
    };
    return codecs.value(extension);
}

void applyTags(Track& track, const TagData& data) {
    if (!data.ok) {
        track.metaState = MetaState::Failed;
        return;
    }
    const auto setText = [](QString& field, const QString& value) {
        if (!value.isEmpty()) field = value;
    };
    setText(track.title, data.title);
    setText(track.artist, data.artist);
    setText(track.album, data.album);
    setText(track.albumArtist, data.albumArtist);
    setText(track.genre, data.genre);
    if (data.year) track.year = data.year;
    if (data.trackNo) track.trackNo = data.trackNo;
    if (data.discNo) track.discNo = data.discNo;
    if (data.durationMs) track.durationMs = data.durationMs;
    if (data.bitrate) track.bitrate = data.bitrate;
    if (data.sampleRate) track.sampleRate = data.sampleRate;
    if (data.channels) track.channels = data.channels;
    if (track.codec.isEmpty()) track.codec = codecForExtension(fileExtension(track.uri));
    track.metaState = MetaState::Loaded;
}

}  // namespace aw
