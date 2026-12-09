// cpp/core/model/formats.cpp
#include "formats.h"

namespace aw {

const QSet<QString>& audioExtensions() {
    static const QSet<QString> extensions{
        QStringLiteral("mp3"), QStringLiteral("mp2"), QStringLiteral("flac"), QStringLiteral("wav"), QStringLiteral("ogg"), QStringLiteral("oga"), QStringLiteral("opus"), QStringLiteral("m4a"),
        QStringLiteral("m4b"), QStringLiteral("aac"), QStringLiteral("alac"), QStringLiteral("wma"), QStringLiteral("ape"), QStringLiteral("wv"), QStringLiteral("aiff"), QStringLiteral("aif"),
        QStringLiteral("aifc"), QStringLiteral("mka"), QStringLiteral("mpc"), QStringLiteral("tta"), QStringLiteral("dsf"), QStringLiteral("dff"), QStringLiteral("ac3"), QStringLiteral("caf"),
    };
    return extensions;
}

const QSet<QString>& playlistExtensions() {
    static const QSet<QString> extensions{QStringLiteral("m3u8"), QStringLiteral("m3u"), QStringLiteral("pls"), QStringLiteral("awpl")};
    return extensions;
}

QString fileExtension(const QString& name) {
    // PurePath.suffix: poslednji deo imena posle tačke; ime koje počinje tačkom nema ekstenziju.
    const qsizetype slash = name.lastIndexOf(u'/');
    const QString base = slash < 0 ? name : name.mid(slash + 1);
    const qsizetype dot = base.lastIndexOf(u'.');
    if (dot <= 0 || dot == base.size() - 1) return QString();
    return base.mid(dot + 1).toLower();
}

bool isAudioFile(const QString& name) { return audioExtensions().contains(fileExtension(name)); }

bool isPlaylistFile(const QString& name) { return playlistExtensions().contains(fileExtension(name)); }

}  // namespace aw
