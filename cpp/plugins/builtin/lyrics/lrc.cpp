// cpp/plugins/builtin/lyrics/lrc.cpp
#include "lyrics/lrc.h"

#include <algorithm>

#include <QRegularExpression>
#include <QStringDecoder>

namespace aw::builtin {

namespace {

// Windows-1250, bajtovi 0x80–0xFF (iz Pythonovog kodeka cp1250; nedefinisani = U+FFFD).
constexpr char16_t kCp1250[128] = {
    0x20AC, 0xFFFD, 0x201A, 0xFFFD, 0x201E, 0x2026, 0x2020, 0x2021,
    0xFFFD, 0x2030, 0x0160, 0x2039, 0x015A, 0x0164, 0x017D, 0x0179,
    0xFFFD, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
    0xFFFD, 0x2122, 0x0161, 0x203A, 0x015B, 0x0165, 0x017E, 0x017A,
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

QString strippedRight(const QString& text) {
    qsizetype end = text.size();
    while (end > 0 && text.at(end - 1).isSpace()) --end;
    return text.left(end);
}

}  // namespace

int Lyrics::lineAt(qint64 positionMs) const {
    if (times.isEmpty()) return -1;
    return static_cast<int>(std::upper_bound(times.cbegin(), times.cend(), positionMs) - times.cbegin()) - 1;
}

QString Lyrics::toLrc() const {
    if (!synced()) return lines.join(u'\n') + u'\n';
    QStringList out;
    for (qsizetype i = 0; i < lines.size(); ++i) {
        const qint64 ms = times.at(i);
        out.append(QStringLiteral("[%1:%2.%3]%4")
                       .arg(ms / 60000, 2, 10, QLatin1Char('0'))
                       .arg(ms / 1000 % 60, 2, 10, QLatin1Char('0'))
                       .arg(ms % 1000 / 10, 2, 10, QLatin1Char('0'))
                       .arg(lines.at(i)));
    }
    return out.join(u'\n') + u'\n';
}

Lyrics parseLrc(const QString& text, const QString& source) {
    static const QRegularExpression timePattern(QStringLiteral("\\[(\\d{1,3}):(\\d{1,2})(?:[.:](\\d{1,3}))?\\]"));
    static const QRegularExpression offsetPattern(QStringLiteral("^\\[offset:\\s*([+-]?\\d+)\\s*\\]\\s*$"),
                                                  QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression metaPattern(QStringLiteral("^\\[[a-zA-Z]+:.*\\]\\s*$"));

    qint64 offset = 0;
    QList<std::pair<qint64, QString>> timed;
    QStringList plain;
    QString normalized = text;
    normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(u'\r', u'\n');
    for (const QString& raw : normalized.split(u'\n')) {
        QString line = raw;
        while (line.startsWith(QChar(0xFEFF))) line.remove(0, 1);
        while (line.endsWith(QChar(0xFEFF))) line.chop(1);
        line = strippedRight(line);
        const QRegularExpressionMatch offsetMatch = offsetPattern.match(line.trimmed());
        if (offsetMatch.hasMatch()) {
            offset = offsetMatch.captured(1).toLongLong();
            continue;
        }
        QRegularExpressionMatchIterator stamps = timePattern.globalMatch(line);
        QList<QRegularExpressionMatch> found;
        while (stamps.hasNext()) found.append(stamps.next());
        if (!found.isEmpty() && found.first().capturedStart() == 0) {
            qsizetype end = 0;
            QList<qint64> times;
            for (const QRegularExpressionMatch& stamp : found) {
                if (stamp.capturedStart() != end) break;
                const QString fraction = stamp.captured(3).isEmpty() ? QStringLiteral("0") : stamp.captured(3);
                const qint64 ms = (stamp.captured(1).toLongLong() * 60 + stamp.captured(2).toLongLong()) * 1000 +
                                  fraction.leftJustified(3, u'0').left(3).toLongLong();
                times.append(ms);
                end = stamp.capturedEnd();
            }
            const QString words = line.mid(end).trimmed();
            for (qint64 ms : times) timed.append({ms, words});
        } else if (metaPattern.match(line.trimmed()).hasMatch()) {
            continue;
        } else {
            plain.append(line.trimmed());
        }
    }
    Lyrics lyrics;
    lyrics.source = source;
    if (!timed.isEmpty()) {
        std::stable_sort(timed.begin(), timed.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        for (const auto& [ms, words] : timed) {
            lyrics.lines.append(words);
            lyrics.times.append(std::max<qint64>(ms - offset, 0));   // LRC offset: pozitivan = tekst ranije
        }
        return lyrics;
    }
    while (!plain.isEmpty() && plain.first().isEmpty()) plain.removeFirst();
    while (!plain.isEmpty() && plain.last().isEmpty()) plain.removeLast();
    lyrics.lines = plain;
    return lyrics;
}

QString decodeLyricsText(const QByteArray& data) {
    QStringDecoder utf8(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    QString text = utf8.decode(data);
    if (!utf8.hasError()) {
        if (text.startsWith(QChar(0xFEFF))) text.remove(0, 1);
        return text;
    }
    QString result;
    result.reserve(data.size());
    for (const char byte : data) {
        const auto value = static_cast<unsigned char>(byte);
        result.append(value < 0x80 ? QChar(char16_t(value)) : QChar(kCp1250[value - 0x80]));
    }
    return result;
}

}  // namespace aw::builtin
