// cpp/core/library/library_catalog.cpp
#include "library/library_catalog.h"

#include <algorithm>
#include <climits>
#include <map>

#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>

#include "playlist/search.h"
#include "util/natural_sort.h"

namespace aw {

namespace {

// Folder albuma: „…/Album/CD1“ → „…/Album“.
QString albumFolder(const QString& path) {
    static const QRegularExpression disc(QStringLiteral("^(cd|disc|disk)[\\s_-]*\\d+$"),
                                         QRegularExpression::CaseInsensitiveOption);
    const QFileInfo info(path);
    QString folder = info.absolutePath();
    if (disc.match(QFileInfo(folder).fileName()).hasMatch()) folder = QFileInfo(folder).absolutePath();
    return folder;
}

// Najčešća neprazna vrednost (pri jednakom broju — prva).
template <class T>
T mostCommon(const QList<T>& values, const T& none) {
    std::map<T, int> counts;
    T best = none;
    int bestCount = 0;
    for (const T& v : values) {
        if (v == none) continue;
        const int n = ++counts[v];
        if (n > bestCount) {
            best = v;
            bestCount = n;
        }
    }
    return best;
}

struct GroupBuilder {
    QHash<QString, int> index;   // presavijeno ime → mesto u listi
    QList<LibraryGroup> groups;

    void add(const QString& name, int album, int tracks) {
        const QString key = fold(name.trimmed());
        auto it = index.find(key);
        if (it == index.end()) {
            it = index.insert(key, static_cast<int>(groups.size()));
            groups.append(LibraryGroup{name.trimmed(), {}, 0});
        }
        LibraryGroup& g = groups[*it];
        if (!g.albums.contains(album)) g.albums.append(album);
        g.trackCount += tracks;
    }
    QList<LibraryGroup> sorted(const QString& last = {}) {
        std::sort(groups.begin(), groups.end(), [&last](const LibraryGroup& a, const LibraryGroup& b) {
            if ((a.name == last) != (b.name == last)) return b.name == last;   // „nepoznato“ na kraj
            return naturalLess(sortKey(a.name), sortKey(b.name));
        });
        return groups;
    }
};

}  // namespace

QString LibraryTrack::title() const {
    return tags.title.trimmed().isEmpty() ? QFileInfo(path).completeBaseName() : tags.title;
}

QString sortKey(const QString& name) {
    QString key = fold(name.trimmed());
    if (key.startsWith(QStringLiteral("the "))) key = key.mid(4);
    return key;
}

std::shared_ptr<const LibraryCatalog> LibraryCatalog::build(const QList<LibraryRow>& rows) {
    auto catalog = std::make_shared<LibraryCatalog>();
    LibraryCatalog& c = *catalog;
    QHash<QString, int> albumIndex;
    QList<QList<QString>> trackArtists;   // po albumu
    QList<QList<QString>> trackGenres;
    QList<QList<int>> trackYears;
    for (const LibraryRow& row : rows) {
        if (!row.tags.ok || c.byPath_.contains(row.path)) continue;
        LibraryTrack t{row.path, row.tags, row.scannedAt, -1};
        const QString folder = albumFolder(row.path);
        const QString albumName = row.tags.album.trimmed().isEmpty() ? QFileInfo(folder).fileName()
                                                                     : row.tags.album.trimmed();
        const QString albumArtist = row.tags.albumArtist.trimmed();
        const QString key = albumArtist.isEmpty() ? fold(albumName) + u'\x1f' + folder
                                                  : fold(albumName) + u'\x1e' + fold(albumArtist);
        auto it = albumIndex.find(key);
        if (it == albumIndex.end()) {
            it = albumIndex.insert(key, static_cast<int>(c.albums_.size()));
            LibraryAlbum a;
            a.title = albumName;
            a.artist = albumArtist;
            a.folder = folder;
            c.albums_.append(a);
            trackArtists.append(QList<QString>());
            trackGenres.append(QList<QString>());
            trackYears.append(QList<int>());
        }
        t.album = *it;
        const int index = static_cast<int>(c.tracks_.size());
        c.byPath_.insert(t.path, index);
        c.tracks_.append(t);
        LibraryAlbum& a = c.albums_[*it];
        a.tracks.append(index);
        a.durationMs += row.tags.durationMs.value_or(0);
        a.added = std::max(a.added, row.scannedAt);
        c.totalMs_ += row.tags.durationMs.value_or(0);
        trackArtists[*it].append(row.tags.artist.trimmed());
        trackGenres[*it].append(row.tags.genre.trimmed());
        trackYears[*it].append(row.tags.year.value_or(0));
    }

    GroupBuilder artists;
    GroupBuilder genres;
    for (int i = 0; i < c.albums_.size(); ++i) {
        LibraryAlbum& a = c.albums_[i];
        // Redosled pesama: disk, broj, naslov, ime fajla.
        std::sort(a.tracks.begin(), a.tracks.end(), [&c](int x, int y) {
            const LibraryTrack& p = c.tracks_.at(x);
            const LibraryTrack& q = c.tracks_.at(y);
            const int dp = p.tags.discNo.value_or(1);
            const int dq = q.tags.discNo.value_or(1);
            if (dp != dq) return dp < dq;
            const int tp = p.tags.trackNo.value_or(INT_MAX);
            const int tq = q.tags.trackNo.value_or(INT_MAX);
            if (tp != tq) return tp < tq;
            return naturalLess(QFileInfo(p.path).fileName(), QFileInfo(q.path).fileName());
        });
        a.coverPath = c.tracks_.at(a.tracks.first()).path;
        QStringList distinct;
        QSet<QString> seen;
        for (const QString& name : trackArtists.at(i)) {
            if (name.isEmpty()) continue;
            const QString key = fold(name);
            if (!seen.contains(key)) {
                seen.insert(key);
                distinct.append(name);
            }
        }
        if (a.artist.isEmpty()) {
            if (distinct.size() > 1) {
                a.artist = kVariousArtists;
                a.compilation = true;
            } else {
                a.artist = distinct.isEmpty() ? kUnknownArtist : distinct.first();
            }
        }
        a.genre = mostCommon<QString>(trackGenres.at(i), QString());
        a.year = mostCommon<int>(trackYears.at(i), 0);
        const int count = static_cast<int>(a.tracks.size());
        artists.add(a.artist, i, count);
        if (a.compilation) {
            for (const QString& name : distinct) {
                int own = 0;
                for (const QString& t : trackArtists.at(i)) own += fold(t) == fold(name);
                artists.add(name, i, own);
            }
        }
        genres.add(a.genre.isEmpty() ? kUnknownGenre : a.genre, i, count);
        QStringList text{a.title, a.artist, a.genre, a.year ? QString::number(a.year) : QString()};
        text += distinct;
        for (int t : a.tracks) text.append(c.tracks_.at(t).title());
        a.searchText = fold(text.join(u' '));
    }
    c.artists_ = artists.sorted(kUnknownArtist);
    c.genres_ = genres.sorted(kUnknownGenre);
    return catalog;
}

QList<int> LibraryCatalog::allAlbums() const {
    QList<int> out;
    out.reserve(albums_.size());
    for (int i = 0; i < albums_.size(); ++i) out.append(i);
    return out;
}

QList<int> LibraryCatalog::filterAlbums(const QList<int>& albums, const QString& filter) const {
    const QStringList words = fold(filter).split(u' ', Qt::SkipEmptyParts);
    if (words.isEmpty()) return albums;
    QList<int> out;
    for (int i : albums) {
        const QString& text = albums_.at(i).searchText;
        if (std::all_of(words.cbegin(), words.cend(), [&text](const QString& w) { return text.contains(w); })) {
            out.append(i);
        }
    }
    return out;
}

QList<int> LibraryCatalog::sortAlbums(QList<int> albums, const QString& sort) const {
    const auto byArtist = [this](int x, int y) {
        const LibraryAlbum& a = albums_.at(x);
        const LibraryAlbum& b = albums_.at(y);
        const QString ka = sortKey(a.artist);
        const QString kb = sortKey(b.artist);
        if (ka != kb) {
            // Nepoznat izvođač i kompilacije na kraj.
            const int ra = a.artist == kUnknownArtist ? 2 : a.compilation ? 1 : 0;
            const int rb = b.artist == kUnknownArtist ? 2 : b.compilation ? 1 : 0;
            if (ra != rb) return ra < rb;
            return naturalLess(ka, kb);
        }
        if (a.year != b.year) return a.year < b.year;
        return naturalLess(sortKey(a.title), sortKey(b.title));
    };
    if (sort == u"title") {
        std::stable_sort(albums.begin(), albums.end(),
                         [this](int x, int y) { return naturalLess(sortKey(albums_.at(x).title), sortKey(albums_.at(y).title)); });
    } else if (sort == u"year") {
        std::stable_sort(albums.begin(), albums.end(), [this, &byArtist](int x, int y) {
            if (albums_.at(x).year != albums_.at(y).year) return albums_.at(x).year > albums_.at(y).year;
            return byArtist(x, y);
        });
    } else if (sort == u"added") {
        std::stable_sort(albums.begin(), albums.end(), [this, &byArtist](int x, int y) {
            if (albums_.at(x).added != albums_.at(y).added) return albums_.at(x).added > albums_.at(y).added;
            return byArtist(x, y);
        });
    } else {
        std::stable_sort(albums.begin(), albums.end(), byArtist);
    }
    return albums;
}

QList<int> LibraryCatalog::filterGroups(const QList<LibraryGroup>& groups, const QString& filter) const {
    QList<int> out;
    const QString folded = fold(filter);
    for (int i = 0; i < groups.size(); ++i) {
        const LibraryGroup& g = groups.at(i);
        if (folded.trimmed().isEmpty() || fold(g.name).contains(folded.trimmed()) ||
            !filterAlbums(g.albums, filter).isEmpty()) {
            out.append(i);
        }
    }
    return out;
}

QStringList LibraryCatalog::trackPaths(const QList<int>& albums) const {
    QStringList out;
    for (int a : albums) {
        for (int t : albums_.at(a).tracks) out.append(tracks_.at(t).path);
    }
    return out;
}

int LibraryCatalog::albumOf(const QString& path) const {
    const auto it = byPath_.constFind(path);
    return it == byPath_.cend() ? -1 : tracks_.at(*it).album;
}

}  // namespace aw
