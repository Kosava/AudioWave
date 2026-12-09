// cpp/core/playlist/serializers/base.cpp
#include "base.h"

#include <cmath>

#ifndef _WIN32
#include <pwd.h>
#endif

#include <QDir>
#include <QStringDecoder>

namespace aw {

namespace {

// Windows-1250 → Unicode za bajtove 0x80–0xFF (0 = nedefinisan bajt, kao u Python codec-u).
constexpr char16_t kCp1250[128] = {
    0x20AC, 0x0000, 0x201A, 0x0000, 0x201E, 0x2026, 0x2020, 0x2021,
    0x0000, 0x2030, 0x0160, 0x2039, 0x015A, 0x0164, 0x017D, 0x0179,
    0x0000, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
    0x0000, 0x2122, 0x0161, 0x203A, 0x015B, 0x0165, 0x017E, 0x017A,
    0x00A0, 0x02C7, 0x02D8, 0x0141, 0x00A4, 0x0104, 0x00A6, 0x00A7,
    0x00A8, 0x00A9, 0x015E, 0x00AB, 0x00AC, 0x00AD, 0x00AE, 0x017B,
    0x00B0, 0x00B1, 0x02DB, 0x0142, 0x00B4, 0x00B5, 0x00B6, 0x00B7,
    0x00B8, 0x0105, 0x015F, 0x00BB, 0x013D, 0x02DD, 0x013E, 0x017C,
    0x0154, 0x00C1, 0x00C2, 0x0102, 0x00C4, 0x0139, 0x0106, 0x00C7,
    0x010C, 0x00C9, 0x0118, 0x00CB, 0x011A, 0x00CD, 0x00CE, 0x010E,
    0x0110, 0x0143, 0x0147, 0x00D3, 0x00D4, 0x0150, 0x00D6, 0x00D7,
    0x0158, 0x016E, 0x00DA, 0x0170, 0x00DC, 0x00DD, 0x0162, 0x00DF,
    0x0155, 0x00E1, 0x00E2, 0x0103, 0x00E4, 0x013A, 0x0107, 0x00E7,
    0x010D, 0x00E9, 0x0119, 0x00EB, 0x011B, 0x00ED, 0x00EE, 0x010F,
    0x0111, 0x0144, 0x0148, 0x00F3, 0x00F4, 0x0151, 0x00F6, 0x00F7,
    0x0159, 0x016F, 0x00FA, 0x0171, 0x00FC, 0x00FD, 0x0163, 0x02D9,
};

std::optional<QString> decodeStrictUtf8(const QByteArray& data) {
    QStringDecoder decoder(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    QString text = decoder.decode(data);
    if (decoder.hasError()) return std::nullopt;
    if (text.startsWith(QChar(0xFEFF))) text.remove(0, 1);   // utf-8-sig
    return text;
}

std::optional<QString> decodeCp1250(const QByteArray& data) {
    QString text;
    text.reserve(data.size());
    for (char raw : data) {
        const auto b = static_cast<unsigned char>(raw);
        if (b < 0x80) {
            text.append(QChar(char16_t(b)));
            continue;
        }
        const char16_t u = kCp1250[b - 0x80];
        if (!u) return std::nullopt;
        text.append(QChar(u));
    }
    return text;
}

bool isLineBreak(char16_t c) {
    switch (c) {
    case u'\n': case u'\r': case 0x0B: case 0x0C: case 0x1C: case 0x1D: case 0x1E:
    case 0x85: case 0x2028: case 0x2029:
        return true;
    default:
        return false;
    }
}

QString expandUser(const QString& value) {
    // os.path.expanduser: „~“ i „~/…“ → $HOME, „~ime/…“ → home tog korisnika.
    const qsizetype slash = value.indexOf(u'/');
    const QString user = value.mid(1, slash < 0 ? -1 : slash - 1);
    QString home;
    if (user.isEmpty()) {
#ifdef _WIN32
        home = QDir::homePath();   // %USERPROFILE% (HOME iz MSYS2/Git Bash-a ovde ne važi)
#else
        home = qEnvironmentVariable("HOME");
        if (home.isEmpty()) home = QDir::homePath();
#endif
    } else {
#ifdef _WIN32
        return value;   // „~ime“ (drugi korisnik) na Windows-u ne postoji
#else
        const passwd* pw = ::getpwnam(user.toLocal8Bit().constData());
        if (!pw) return value;
        home = QString::fromLocal8Bit(pw->pw_dir);
#endif
    }
    if (home.endsWith(u'/') && home.size() > 1) home.chop(1);
    return slash < 0 ? home : home + value.mid(slash);
}

QStringList components(const QString& path) { return path.split(u'/', Qt::SkipEmptyParts); }

}  // namespace

QString formatName(PlaylistFormat format) {
    switch (format) {
    case PlaylistFormat::M3U8: return QStringLiteral("m3u8");
    case PlaylistFormat::M3U: return QStringLiteral("m3u");
    case PlaylistFormat::PLS: return QStringLiteral("pls");
    case PlaylistFormat::AWPL: return QStringLiteral("awpl");
    }
    return {};
}

QString formatExtension(PlaylistFormat format) { return u'.' + formatName(format); }

std::optional<PlaylistFormat> formatFromName(const QString& name) {
    for (PlaylistFormat f : kAllPlaylistFormats) {
        if (formatName(f) == name) return f;
    }
    return std::nullopt;
}

std::optional<PlaylistFormat> formatForPath(const QString& path) {
    const qsizetype slash = path.lastIndexOf(u'/');
    const QString base = path.mid(slash + 1);
    const qsizetype dot = base.lastIndexOf(u'.');
    if (dot <= 0 || dot == base.size() - 1) return std::nullopt;
    return formatFromName(base.mid(dot + 1).toLower());
}

std::optional<PlaylistFormat> sniffFormat(const QString& text) {
    qsizetype i = 0;
    while (i < text.size() && (text[i] == QChar(0xFEFF) || text[i] == u' ' || text[i] == u'\t' ||
                               text[i] == u'\r' || text[i] == u'\n')) {
        ++i;
    }
    const QString stripped = text.mid(i);
    if (stripped.startsWith(u'{')) return PlaylistFormat::AWPL;
    if (stripped.left(10).toLower() == u"[playlist]") return PlaylistFormat::PLS;
    if (stripped.startsWith(QStringLiteral("#EXTM3U"), Qt::CaseInsensitive)) return PlaylistFormat::M3U8;
    return std::nullopt;
}

QString decodeText(const QByteArray& data, bool utf8Only) {
    if (utf8Only) {
        QString text = QString::fromUtf8(data);   // nevažeći bajtovi → U+FFFD (errors="replace")
        if (text.startsWith(QChar(0xFEFF))) text.remove(0, 1);
        return text;
    }
    if (auto text = decodeStrictUtf8(data)) return *text;
    if (auto text = decodeCp1250(data)) return *text;
    return QString::fromLatin1(data);   // Latin-1 dekodira svaki bajt
}

QStringList splitLines(const QString& text) {
    QStringList lines;
    qsizetype start = 0;
    qsizetype i = 0;
    while (i < text.size()) {
        const char16_t c = text[i].unicode();
        if (isLineBreak(c)) {
            lines.append(text.mid(start, i - start));
            if (c == u'\r' && i + 1 < text.size() && text[i + 1] == u'\n') ++i;
            start = i + 1;
        }
        ++i;
    }
    if (start < text.size()) lines.append(text.mid(start));
    return lines;
}

namespace {

// „C:/…“ (Windows putanja sa slovom diska).
[[maybe_unused]] bool hasDrive(const QString& path) {
    return path.size() >= 3 && path[0].isLetter() && path[1] == u':' && (path[2] == u'/' || path[2] == u'\\');
}

}  // namespace

QString normPath(const QString& path) {
    if (path.isEmpty()) return QStringLiteral(".");
#ifdef _WIN32
    // Windows: „C:/a/../b“ → „C:/b“; slovo diska je koren i „..“ ga ne briše.
    if (hasDrive(path)) {
        const QString drive = path.left(2);
        QString rest = normPath(path.mid(2).replace(u'\\', u'/'));
        if (rest == u".") rest = QStringLiteral("/");
        return drive.toUpper() + rest;
    }
#endif
    const bool absolute = path.startsWith(u'/');
    // POSIX: tačno dve početne kose crte se zadržavaju, tri i više postaju jedna.
    const bool doubleSlash = absolute && path.startsWith(QStringLiteral("//")) && !path.startsWith(QStringLiteral("///"));
    QStringList out;
    for (const QString& part : components(path)) {
        if (part == u".") continue;
        if (part == u"..") {
            if (!out.isEmpty() && out.back() != u"..") out.removeLast();
            else if (!absolute) out.append(part);
            continue;
        }
        out.append(part);
    }
    QString result = out.join(u'/');
    if (absolute) result.prepend(doubleSlash ? QStringLiteral("//") : QStringLiteral("/"));
    return result.isEmpty() ? QStringLiteral(".") : result;
}

std::optional<QString> resolveLocation(const QString& raw, const QString& baseDir) {
    QString value = raw.trimmed();
    if (value.isEmpty()) return std::nullopt;
    if (value.startsWith(QStringLiteral("file://"), Qt::CaseInsensitive)) return normPath(normalizeUri(value));
    if (value.contains(QStringLiteral("://"))) return value;
#ifdef _WIN32
    value.replace(u'\\', u'/');
    if (hasDrive(value)) return normPath(value);
    if (value.startsWith(QStringLiteral("//"))) return value;   // mrežna putanja (\\server\deljeno)
    if (value.startsWith(u'/') && baseDir.size() >= 2 && baseDir[1] == u':') {
        value = baseDir.left(2) + value;   // „\Muzika\a.mp3“: isti disk kao plejlista
        return normPath(value);
    }
#else
    if (value.size() > 2 && value[1] == u':' && (value[2] == u'\\' || value[2] == u'/')) {
        return value;   // Windows apsolutna putanja; ne može se razrešiti na Linuxu
    }
    if (value.contains(u'\\') && !value.contains(u'/')) value.replace(u'\\', u'/');   // relativna, sa Windows-a
#endif
    if (value.startsWith(u'~')) value = expandUser(value);
    if (!value.startsWith(u'/')) {
        value = baseDir.endsWith(u'/') ? baseDir + value : baseDir + u'/' + value;
    } else if (!value.contains(QStringLiteral("//")) && !value.contains(QStringLiteral("/.")) && !value.endsWith(u'/')) {
        return value;   // već čista apsolutna putanja (najčešći slučaj; plejlista od 50 000 pesama)
    }
    return normPath(value);
}

QString formatLocation(const Track& track, const QString& baseDir, bool relative) {
    if (track.kind == SourceKind::Stream || classifyUri(track.uri) == SourceKind::Stream) return track.uri;
    const QString path = normPath(track.uri);
    if (relative) {
        const QString base = normPath(baseDir);
        // os.path.commonpath([base, path]) == base (obe moraju biti apsolutne ili obe relativne).
        if (base.startsWith(u'/') == path.startsWith(u'/')) {
            const QStringList b = components(base);
            const QStringList p = components(path);
            bool inside = p.size() >= b.size();
            for (qsizetype i = 0; inside && i < b.size(); ++i) inside = b[i] == p[i];
            if (inside) {
                const QString rest = p.mid(b.size()).join(u'/');
                return rest.isEmpty() ? QStringLiteral(".") : rest;
            }
        }
    }
    return path;
}

std::pair<QString, QString> splitDisplay(const QString& display) {
    const QString text = display.trimmed();
    if (text.isEmpty()) return {};
    const qsizetype sep = text.indexOf(QStringLiteral(" - "));
    if (sep >= 0) {
        const QString artist = text.left(sep).trimmed();
        const QString title = text.mid(sep + 3).trimmed();
        if (!artist.isEmpty() && !title.isEmpty()) return {artist, title};
    }
    return {QString(), text};
}

QString joinDisplay(const Track& track) {
    if (!track.artist.isEmpty() && !track.title.isEmpty()) return track.artist + QStringLiteral(" - ") + track.title;
    return track.title;
}

std::optional<qint64> secondsToMs(const QString& text) {
    bool ok = false;
    const double seconds = text.trimmed().toDouble(&ok);
    if (!ok || !std::isfinite(seconds) || seconds < 0) return std::nullopt;
    return static_cast<qint64>(std::nearbyint(seconds * 1000.0));
}

qint64 msToSeconds(std::optional<qint64> durationMs) {
    if (!durationMs || *durationMs < 0) return -1;
    return static_cast<qint64>(std::nearbyint(static_cast<double>(*durationMs) / 1000.0));
}

QString pathStem(const QString& path) {
    qsizetype end = path.size();
    while (end > 1 && path[end - 1] == u'/') --end;
    const QString trimmed = path.left(end);
    const QString name = trimmed.mid(trimmed.lastIndexOf(u'/') + 1);
    const qsizetype dot = name.lastIndexOf(u'.');
    if (dot <= 0 || dot == name.size() - 1) return name;
    return name.left(dot);
}

}  // namespace aw
