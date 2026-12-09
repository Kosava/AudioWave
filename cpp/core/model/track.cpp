// cpp/core/model/track.cpp
#include "track.h"

#include <QSet>
#include <QUrl>

namespace aw {

namespace {

const QSet<QString>& streamSchemes() {
    static const QSet<QString> schemes{QStringLiteral("http"), QStringLiteral("https"), QStringLiteral("rtsp"),
                                       QStringLiteral("rtmp"), QStringLiteral("mms"), QStringLiteral("mmsh"),
                                       QStringLiteral("icyx")};
    return schemes;
}

// PurePath(...).name: poslednji deo putanje (završne kose crte se ignorišu).
QString baseName(const QString& path) {
    qsizetype end = path.size();
    while (end > 1 && path[end - 1] == u'/') --end;
    const QString trimmed = path.left(end);
    if (trimmed == u"/") return QString();
    const qsizetype slash = trimmed.lastIndexOf(u'/');
    return slash < 0 ? trimmed : trimmed.mid(slash + 1);
}

// PurePath(...).stem: ime bez poslednje ekstenzije (".bashrc" ostaje ".bashrc").
QString stemOf(const QString& name) {
    const qsizetype dot = name.lastIndexOf(u'.');
    if (dot <= 0 || dot == name.size() - 1) return name;
    return name.left(dot);
}

}  // namespace

QString normalizeUri(const QString& uri) {
    const QString value = uri.trimmed();
    if (value.startsWith(QStringLiteral("file://"), Qt::CaseInsensitive)) {
        // urlparse(...).path + unquote: host deo („file://host/x“) se odbacuje, %xx se dekodira.
        const QString rest = value.mid(7);
        const qsizetype slash = rest.indexOf(u'/');
        QString path = slash < 0 ? QString() : rest.mid(slash);
        const qsizetype hash = path.indexOf(u'#');      // urlparse: prvo fragment, pa upit
        if (hash >= 0) path = path.left(hash);
        const qsizetype query = path.indexOf(u'?');
        if (query >= 0) path = path.left(query);
        path = QUrl::fromPercentEncoding(path.toUtf8());
#ifdef _WIN32
        // file:///C:/Muzika/a.mp3 → C:/Muzika/a.mp3
        if (path.size() >= 3 && path[0] == u'/' && path[1].isLetter() && path[2] == u':') path.remove(0, 1);
#endif
        return path;
    }
#ifdef _WIN32
    // C:\Muzika\a.mp3 → C:/Muzika/a.mp3 (Qt i ostatak programa rade sa „/“).
    if (!value.contains(QStringLiteral("://")) && value.contains(u'\\')) return QString(value).replace(u'\\', u'/');
#endif
    return value;
}

SourceKind classifyUri(const QString& uri) {
    const qsizetype sep = uri.indexOf(QStringLiteral("://"));
    if (sep > 0 && streamSchemes().contains(uri.left(sep).toLower())) return SourceKind::Stream;
    return SourceKind::File;
}

TrackPtr Track::fromUri(const QString& uri) {
    auto track = std::make_shared<Track>();
    track->uri = normalizeUri(uri);
    track->kind = classifyUri(track->uri);
    return track;
}

QString Track::fileName() const {
    if (isStream()) return uri;
    const QString name = baseName(uri);
    return name.isEmpty() ? uri : name;
}

QString Track::displayTitle() const {
    if (!title.isEmpty()) return title;
    if (isStream()) return uri;
    const QString stem = stemOf(baseName(uri));
    return stem.isEmpty() ? uri : stem;
}

}  // namespace aw
