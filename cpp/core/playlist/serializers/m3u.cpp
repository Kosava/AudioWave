// cpp/core/playlist/serializers/m3u.cpp
#include "playlist/serializers/formats.h"

namespace aw {

namespace {

// '123 tvg-name="a,b",Prikaz' → ('123 tvg-name="a,b"', 'Prikaz'); zarez u navodnicima se ne računa.
std::pair<QString, QString> splitExtinf(const QString& payload) {
    bool inQuotes = false;
    for (qsizetype i = 0; i < payload.size(); ++i) {
        const QChar c = payload[i];
        if (c == u'"') inQuotes = !inQuotes;
        else if (c == u',' && !inQuotes) return {payload.left(i), payload.mid(i + 1)};
    }
    return {payload, QString()};
}

QString stripBom(const QString& text) {
    qsizetype i = 0;
    while (i < text.size() && text[i] == QChar(0xFEFF)) ++i;
    return text.mid(i);
}

}  // namespace

ParsedPlaylist parseM3u(const QString& text, const QString& baseDir, PlaylistFormat format) {
    ParsedPlaylist parsed;
    parsed.format = format;
    QString pendingTitle;
    QString pendingArtist;
    std::optional<qint64> pendingDuration;

    for (const QString& rawLine : splitLines(stripBom(text))) {
        const QString line = rawLine.trimmed();
        if (line.isEmpty()) continue;
        if (line.startsWith(u'#')) {
            if (line.startsWith(QStringLiteral("#EXTINF:"), Qt::CaseInsensitive)) {
                const auto [head, display] = splitExtinf(line.mid(8));
                const QString trimmedHead = head.trimmed();
                const QString durationText = trimmedHead.isEmpty() ? QString() : trimmedHead.section(u' ', 0, 0);
                pendingDuration = durationText.isEmpty() ? std::nullopt : secondsToMs(durationText);
                std::tie(pendingArtist, pendingTitle) = splitDisplay(display);
            } else if (line.startsWith(QStringLiteral("#PLAYLIST:"), Qt::CaseInsensitive)) {
                parsed.name = line.mid(10).trimmed();
            }
            continue;
        }
        const auto location = resolveLocation(line, baseDir);
        if (!location) continue;
        if (pendingArtist.isEmpty() && pendingTitle == pathStem(*location)) {
            pendingTitle.clear();   // naslov je samo ime fajla (tako ga pišemo kad tagovi nisu poznati)
        }
        ParsedItem item;
        item.uri = *location;
        item.title = pendingTitle;
        item.artist = pendingArtist;
        item.durationMs = pendingDuration;
        parsed.items.append(item);
        pendingTitle.clear();
        pendingArtist.clear();
        pendingDuration.reset();
    }
    return parsed;
}

QString writeM3u(const QString& name, const EntryList& entries, const QString& baseDir, bool relative) {
    QStringList lines{QStringLiteral("#EXTM3U"), QStringLiteral("#PLAYLIST:") + name};
    for (const PlaylistEntry& entry : entries) {
        const Track& track = *entry.track;
        const QString display = joinDisplay(track);
        if (!display.isEmpty() || track.durationMs) {
            const QString shown = display.isEmpty() ? track.displayTitle() : display;
            lines.append(QStringLiteral("#EXTINF:%1,%2").arg(msToSeconds(track.durationMs)).arg(shown));
        }
        lines.append(formatLocation(track, baseDir, relative));
    }
    return lines.join(u'\n') + u'\n';
}

}  // namespace aw
