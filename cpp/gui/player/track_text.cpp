// cpp/gui/player/track_text.cpp
#include "player/track_text.h"

#include <cmath>

#include <QHash>
#include <QStringList>
#include <QUrl>

namespace aw {

namespace {

QString localPath(const QString& uri) {
    if (uri.startsWith(QStringLiteral("file://"))) return QUrl(uri).path();
    return uri;
}

QString stem(const QString& path) {
    QString name = path.section(u'/', -1);
    const qsizetype dot = name.lastIndexOf(u'.');
    if (dot > 0) name.truncate(dot);
    return name;
}

QString parentName(const QString& path) {
    QString trimmed = path;
    while (trimmed.size() > 1 && trimmed.endsWith(u'/')) trimmed.chop(1);
    const qsizetype slash = trimmed.lastIndexOf(u'/');
    if (slash <= 0) return {};
    return trimmed.left(slash).section(u'/', -1);
}

QString host(const QString& uri) {
    // urlparse(...).netloc: sve između „//“ i sledeće kose crte (uz port i korisnika).
    const qsizetype start = uri.indexOf(QStringLiteral("://"));
    if (start < 0) return {};
    const qsizetype from = start + 3;
    qsizetype end = from;
    while (end < uri.size() && uri.at(end) != u'/' && uri.at(end) != u'?' && uri.at(end) != u'#') ++end;
    return uri.mid(from, end - from);
}

}  // namespace

bool isUrl(const QString& uri) { return uri.contains(QStringLiteral("://")) && !uri.startsWith(QStringLiteral("file://")); }

QString stationName(const EngineTrackInfo& info, const QString& nameHint) {
    if (!nameHint.isEmpty()) return nameHint;
    if (!info.tags.station.isEmpty()) return info.tags.station;
    const QString netloc = host(info.uri);
    return netloc.isEmpty() ? info.uri : netloc;
}

QString displayTitle(const EngineTrackInfo& info, const QString& streamTitle, const QString& nameHint) {
    if (isUrl(info.uri)) {
        if (!streamTitle.isEmpty()) return streamTitle;
        if (!info.tags.title.isEmpty()) return info.tags.title;
        return stationName(info, nameHint);
    }
    if (!info.tags.title.isEmpty()) return info.tags.title;
    const QString name = stem(localPath(info.uri));
    return name.isEmpty() ? info.uri : name;
}

QString displaySubtitle(const EngineTrackInfo& info, const QString& streamTitle, const QString& nameHint) {
    if (isUrl(info.uri)) {
        const QString station = stationName(info, nameHint);
        if (!streamTitle.isEmpty() || !info.tags.title.isEmpty()) return station;
        const QString netloc = host(info.uri);
        return !netloc.isEmpty() && netloc != station ? netloc : QString();
    }
    QStringList parts;
    if (!info.tags.artist.isEmpty()) parts.append(info.tags.artist);
    if (!info.tags.album.isEmpty()) parts.append(info.tags.album);
    if (!parts.isEmpty()) return parts.join(QStringLiteral(" — "));
    return parentName(localPath(info.uri));
}

QString codecDisplayName(const QString& codec) {
    static const QHash<QString, QString> names{
        {QStringLiteral("mp3"), QStringLiteral("MP3")},          {QStringLiteral("mp3float"), QStringLiteral("MP3")},
        {QStringLiteral("aac"), QStringLiteral("AAC")},          {QStringLiteral("aac_fixed"), QStringLiteral("AAC")},
        {QStringLiteral("alac"), QStringLiteral("ALAC")},        {QStringLiteral("flac"), QStringLiteral("FLAC")},
        {QStringLiteral("vorbis"), QStringLiteral("Vorbis")},    {QStringLiteral("libvorbis"), QStringLiteral("Vorbis")},
        {QStringLiteral("opus"), QStringLiteral("Opus")},        {QStringLiteral("libopus"), QStringLiteral("Opus")},
        {QStringLiteral("wmav1"), QStringLiteral("WMA")},        {QStringLiteral("wmav2"), QStringLiteral("WMA")},
        {QStringLiteral("wmapro"), QStringLiteral("WMA Pro")},   {QStringLiteral("wmalossless"), QStringLiteral("WMA Lossless")},
        {QStringLiteral("ape"), QStringLiteral("APE")},          {QStringLiteral("wavpack"), QStringLiteral("WavPack")},
        {QStringLiteral("tta"), QStringLiteral("TTA")},          {QStringLiteral("mpc7"), QStringLiteral("Musepack")},
        {QStringLiteral("mpc8"), QStringLiteral("Musepack")},
    };
    const QString name = codec.toLower();
    if (name.startsWith(QStringLiteral("pcm_"))) return QStringLiteral("PCM");
    return names.value(name, name.toUpper());
}

QString describeFormat(const StreamFormat& format) {
    QStringList parts;
    if (!format.codec.isEmpty()) parts.append(codecDisplayName(format.codec));
    if (format.sampleRate) parts.append(QString::number(format.sampleRate / 1000.0, 'g', 6) + QStringLiteral(" kHz"));
    if (format.bitsPerSample) parts.append(QStringLiteral("%1-bit").arg(format.bitsPerSample));
    if (format.channels) {
        parts.append(format.channels == 1   ? QStringLiteral("Mono")
                     : format.channels == 2 ? QStringLiteral("Stereo")
                                            : QStringLiteral("%1 ch").arg(format.channels));
    }
    if (format.bitrate > 0) {
        parts.append(QStringLiteral("%1 kbps").arg(static_cast<qint64>(std::nearbyint(format.bitrate / 1000.0))));
    }
    return parts.join(QStringLiteral(" · "));
}

}  // namespace aw
