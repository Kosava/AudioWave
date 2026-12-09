// cpp/core/playlist/serializers/pls.cpp
#include <map>

#include <QRegularExpression>

#include "playlist/serializers/formats.h"

namespace aw {

ParsedPlaylist parsePls(const QString& text, const QString& baseDir) {
    QString body = text;
    while (body.startsWith(QChar(0xFEFF))) body.remove(0, 1);
    QStringList content;
    for (const QString& raw : splitLines(body)) {
        const QString line = raw.trimmed();
        if (!line.isEmpty() && !line.startsWith(u';') && !line.startsWith(u'#')) content.append(line);
    }
    if (content.isEmpty() || content.first().toLower() != u"[playlist]") {
        throw PlaylistFormatError(QStringLiteral("PLS file must start with [playlist]"));
    }

    static const QRegularExpression entryRe(QStringLiteral("^(file|title|length)(\\d+)\\s*=(.*)$"),
                                            QRegularExpression::CaseInsensitiveOption);
    std::map<qint64, QString> files;
    std::map<qint64, QString> titles;
    std::map<qint64, QString> lengths;
    for (qsizetype i = 1; i < content.size(); ++i) {
        const QString& line = content[i];
        if (line.startsWith(u'[')) break;   // sledeća sekcija nije deo plejliste
        const auto match = entryRe.match(line);
        if (!match.hasMatch()) continue;
        const QString key = match.captured(1).toLower();
        bool ok = false;
        const qint64 number = match.captured(2).toLongLong(&ok);
        if (!ok) continue;
        const QString value = match.captured(3);
        if (key == u"file") files[number] = value;
        else if (key == u"title") titles[number] = value;
        else lengths[number] = value;
    }

    ParsedPlaylist parsed;
    parsed.format = PlaylistFormat::PLS;
    for (const auto& [number, file] : files) {
        const auto location = resolveLocation(file, baseDir);
        if (!location) continue;
        ParsedItem item;
        item.uri = *location;
        const auto t = titles.find(number);
        std::tie(item.artist, item.title) = splitDisplay(t != titles.end() ? t->second : QString());
        const auto l = lengths.find(number);
        if (l != lengths.end()) item.durationMs = secondsToMs(l->second);
        parsed.items.append(item);
    }
    return parsed;
}

QString writePls(const EntryList& entries, const QString& baseDir, bool relative) {
    QStringList lines{QStringLiteral("[playlist]")};
    int count = 0;
    for (const PlaylistEntry& entry : entries) {
        ++count;
        const Track& track = *entry.track;
        const QString display = joinDisplay(track);
        lines.append(QStringLiteral("File%1=%2").arg(count).arg(formatLocation(track, baseDir, relative)));
        lines.append(QStringLiteral("Title%1=%2").arg(count).arg(display.isEmpty() ? track.displayTitle() : display));
        lines.append(QStringLiteral("Length%1=%2").arg(count).arg(msToSeconds(track.durationMs)));
    }
    lines.append(QStringLiteral("NumberOfEntries=%1").arg(count));
    lines.append(QStringLiteral("Version=2"));
    return lines.join(u'\n') + u'\n';
}

}  // namespace aw
