// cpp/core/playlist/sorting.cpp
#include "sorting.h"

#include <algorithm>
#include <compare>
#include <utility>
#include <variant>
#include <vector>

#include "util/natural_sort.h"

namespace aw {

namespace {

// Ključ je niz delova (broj ili prirodni tekst), kao Python torka; za isto polje svi ključevi
// imaju delove istog tipa na istim mestima, pa se porede leksikografski bez mešanja tipova.
using Part = std::variant<qint64, NaturalKey>;
using Key = std::vector<Part>;

std::strong_ordering comparePart(const Part& a, const Part& b) {
    if (a.index() != b.index()) return a.index() <=> b.index();   // ne dešava se za isto polje
    if (const auto* x = std::get_if<qint64>(&a)) return *x <=> std::get<qint64>(b);
    return std::get<NaturalKey>(a) <=> std::get<NaturalKey>(b);
}

std::strong_ordering compareKey(const Key& a, const Key& b) {
    const size_t n = std::min(a.size(), b.size());
    for (size_t i = 0; i < n; ++i) {
        const auto order = comparePart(a[i], b[i]);
        if (order != std::strong_ordering::equal) return order;
    }
    return a.size() <=> b.size();
}

qint64 number(const std::optional<int>& value) { return value ? *value : 0; }

// `_text(x) or ()`: prazan prirodni ključ je manji od svakog nepraznog (kao prazna torka).
NaturalKey textOrEmpty(const QString& value) { return value.isEmpty() ? NaturalKey() : naturalKey(value); }

// Disk, broj numere, pa putanja: redosled unutar albuma (ugnežđena torka se „ravna“ jer je na kraju).
void appendPosition(Key& key, const Track& t) {
    key.emplace_back(number(t.discNo));
    key.emplace_back(number(t.trackNo));
    key.emplace_back(naturalKey(t.uri));
}

// PurePath(uri).parts: "/" pa delovi bez praznih.
QStringList pathParts(const QString& uri) {
    QStringList parts;
    if (uri.startsWith(u'/')) parts.append(QStringLiteral("/"));
    for (const QString& p : uri.split(u'/', Qt::SkipEmptyParts)) {
        if (p != u".") parts.append(p);
    }
    return parts;
}

std::optional<Key> keyFor(const Track& t, SortField field) {
    Key key;
    switch (field) {
    case SortField::Title:
        key.emplace_back(naturalKey(t.displayTitle()));
        return key;
    case SortField::Artist:
        if (t.artist.isEmpty()) return std::nullopt;
        key.emplace_back(naturalKey(t.artist));
        key.emplace_back(textOrEmpty(t.album));
        appendPosition(key, t);
        return key;
    case SortField::Album:
        if (t.album.isEmpty()) return std::nullopt;
        key.emplace_back(naturalKey(t.album));
        appendPosition(key, t);
        return key;
    case SortField::AlbumArtist: {
        const QString primary = t.albumArtist.isEmpty() ? t.artist : t.albumArtist;
        if (primary.isEmpty()) return std::nullopt;
        key.emplace_back(naturalKey(primary));
        key.emplace_back(textOrEmpty(t.album));
        appendPosition(key, t);
        return key;
    }
    case SortField::Genre:
        if (t.genre.isEmpty()) return std::nullopt;
        key.emplace_back(naturalKey(t.genre));
        key.emplace_back(textOrEmpty(t.artist));
        appendPosition(key, t);
        return key;
    case SortField::Year:
        if (!t.year) return std::nullopt;
        key.emplace_back(static_cast<qint64>(*t.year));
        key.emplace_back(textOrEmpty(t.album));
        appendPosition(key, t);
        return key;
    case SortField::TrackNumber:
        if (!t.trackNo) return std::nullopt;
        key.emplace_back(number(t.discNo));
        key.emplace_back(static_cast<qint64>(*t.trackNo));
        key.emplace_back(naturalKey(t.uri));
        return key;
    case SortField::Duration:
        if (!t.durationMs) return std::nullopt;
        key.emplace_back(*t.durationMs);
        return key;
    case SortField::FileName:
        key.emplace_back(naturalKey(t.fileName()));
        return key;
    case SortField::Path:
        if (t.isStream()) {
            key.emplace_back(naturalKey(t.uri));   // isti oblik ključa kao za fajlove
            return key;
        }
        for (const QString& part : pathParts(t.uri)) key.emplace_back(naturalKey(part));
        return key;
    }
    return std::nullopt;
}

}  // namespace

QString sortFieldName(SortField field) {
    switch (field) {
    case SortField::Title: return QStringLiteral("title");
    case SortField::Artist: return QStringLiteral("artist");
    case SortField::Album: return QStringLiteral("album");
    case SortField::AlbumArtist: return QStringLiteral("album_artist");
    case SortField::Genre: return QStringLiteral("genre");
    case SortField::Year: return QStringLiteral("year");
    case SortField::TrackNumber: return QStringLiteral("track_number");
    case SortField::Duration: return QStringLiteral("duration");
    case SortField::FileName: return QStringLiteral("file_name");
    case SortField::Path: return QStringLiteral("path");
    }
    return {};
}

std::optional<SortField> sortFieldFromName(const QString& name) {
    for (SortField field : kAllSortFields) {
        if (sortFieldName(field) == name) return field;
    }
    return std::nullopt;
}

QString sortFieldLabel(SortField field) {
    switch (field) {
    case SortField::Title: return QStringLiteral("Title");
    case SortField::Artist: return QStringLiteral("Artist");
    case SortField::Album: return QStringLiteral("Album");
    case SortField::AlbumArtist: return QStringLiteral("Album Artist");
    case SortField::Genre: return QStringLiteral("Genre");
    case SortField::Year: return QStringLiteral("Year");
    case SortField::TrackNumber: return QStringLiteral("Track Number");
    case SortField::Duration: return QStringLiteral("Duration");
    case SortField::FileName: return QStringLiteral("File Name");
    case SortField::Path: return QStringLiteral("Path");
    }
    return {};
}

QList<int> sortedEntryIds(const EntryList& entries, SortField field, bool descending) {
    std::vector<std::pair<Key, int>> withKey;
    QList<int> missing;
    withKey.reserve(static_cast<size_t>(entries.size()));
    for (const PlaylistEntry& entry : entries) {
        auto key = keyFor(*entry.track, field);
        if (key) withKey.emplace_back(std::move(*key), entry.entryId);
        else missing.append(entry.entryId);
    }
    // Python sort(reverse=True) je i dalje stabilan: jednaki ostaju u postojećem redosledu.
    std::stable_sort(withKey.begin(), withKey.end(), [descending](const auto& a, const auto& b) {
        const auto order = compareKey(a.first, b.first);
        return descending ? order == std::strong_ordering::greater : order == std::strong_ordering::less;
    });
    QList<int> ids;
    ids.reserve(entries.size());
    for (const auto& pair : withKey) ids.append(pair.second);
    ids.append(missing);
    return ids;
}

}  // namespace aw
