// cpp/core/playlist/search.cpp
#include "search.h"

#include <QRegularExpression>

namespace aw {

namespace {

bool isAscii(const QString& text) {
    for (QChar c : text) {
        if (c.unicode() > 0x7f) return false;
    }
    return true;
}

// Slova koja NFKD ne rastavlja na osnovno slovo + znak.
QString translateSpecial(const QString& text) {
    QString out;
    out.reserve(text.size() + 4);
    for (QChar c : text) {
        switch (c.unicode()) {
        case 0x0111: case 0x0110: out += QStringLiteral("dj"); break;   // đ Đ
        case 0x00DF: out += QStringLiteral("ss"); break;               // ß
        case 0x00F8: out += u'o'; break;                               // ø
        case 0x00E6: out += QStringLiteral("ae"); break;               // æ
        case 0x0142: out += u'l'; break;                               // ł
        default: out += c;
        }
    }
    return out;
}

// Vrednosti polja pesme redom kao searchFields(); obične operacije nad stringom (poziva se za svaku pesmu).
QList<QString> fieldValues(const Track& track) {
    const QString& uri = track.uri;
    QString name;
    QString parent;
    QString stem;
    if (track.isStream()) {
        name = parent = stem = uri;
    } else {
        const qsizetype slash = uri.lastIndexOf(u'/');
        name = uri.mid(slash + 1);
        // Python uri[:slash]: bez '/' (slash = -1) to je uri[:-1], tj. bez poslednjeg znaka.
        parent = uri.left(slash < 0 ? uri.size() - 1 : slash);
        const qsizetype dot = name.lastIndexOf(u'.');
        stem = dot > 0 ? name.left(dot) : name;
    }
    return {
        track.title.isEmpty() ? stem : track.title,
        track.artist,
        track.album,
        track.albumArtist,
        track.genre,
        track.year && *track.year ? QString::number(*track.year) : QString(),
        track.trackNo && *track.trackNo ? QString::number(*track.trackNo) : QString(),
        name,
        parent,
    };
}

}  // namespace

const QStringList& searchFields() {
    static const QStringList fields{QStringLiteral("title"), QStringLiteral("artist"), QStringLiteral("album"),
                                    QStringLiteral("albumartist"), QStringLiteral("genre"), QStringLiteral("year"),
                                    QStringLiteral("track"), QStringLiteral("file"), QStringLiteral("path")};
    return fields;
}

QString fold(const QString& text) {
    if (isAscii(text)) return text.toLower();   // najčešći slučaj; dekompozicija nije potrebna
    // Mala slova pa zamena (Python radi obrnuto, pa mu „Ł“, „Ø“, „Æ“ ostaju nezamenjeni).
    const QString decomposed = translateSpecial(text.toCaseFolded()).normalized(QString::NormalizationForm_KD);
    QString out;
    out.reserve(decomposed.size());
    for (QChar c : decomposed) {
        if (c.combiningClass() == 0) out += c;   // unicodedata.combining(ch) == 0
    }
    return out;
}

bool shellSplit(const QString& text, QStringList& out) {
    out.clear();
    QString token;
    bool inToken = false;
    qsizetype i = 0;
    const qsizetype n = text.size();
    while (i < n) {
        const QChar c = text[i];
        if (c.isSpace()) {
            if (inToken) {
                out.append(token);
                token.clear();
                inToken = false;
            }
            ++i;
        } else if (c == u'\\') {
            if (i + 1 >= n) return false;   // „No escaped character“
            token += text[i + 1];
            inToken = true;
            i += 2;
        } else if (c == u'\'') {
            const qsizetype end = text.indexOf(u'\'', i + 1);
            if (end < 0) return false;      // „No closing quotation“
            token += text.mid(i + 1, end - i - 1);
            inToken = true;
            i = end + 1;
        } else if (c == u'"') {
            ++i;
            bool closed = false;
            while (i < n) {
                const QChar d = text[i];
                if (d == u'"') {
                    closed = true;
                    ++i;
                    break;
                }
                // U dvostrukim navodnicima kosa crta štiti samo \ i " (ostalo ostaje doslovno).
                if (d == u'\\' && i + 1 < n && (text[i + 1] == u'\\' || text[i + 1] == u'"')) {
                    token += text[i + 1];
                    i += 2;
                    continue;
                }
                token += d;
                ++i;
            }
            if (!closed) return false;
            inToken = true;
        } else {
            token += c;
            inToken = true;
            ++i;
        }
    }
    if (inToken) out.append(token);
    return true;
}

SearchQuery parseQuery(const QString& text) {
    QStringList tokens;
    if (!shellSplit(text, tokens)) {
        // Nezatvoreni navodnici: obične reči.
        tokens = QString(text).replace(u'"', u' ').split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    }
    SearchQuery query;
    query.text = text;
    for (const QString& token : tokens) {
        const qsizetype colon = token.indexOf(u':');
        if (colon >= 0) {
            const QString name = fold(token.left(colon));
            const QString value = token.mid(colon + 1);
            if (searchFields().contains(name) && !value.isEmpty()) {
                query.fielded.append({name, fold(value)});
                continue;
            }
        }
        if (!token.trimmed().isEmpty()) query.terms.append(fold(token));
    }
    return query;
}

const SearchIndex::Cached& SearchIndex::entry(const TrackPtr& track) {
    auto it = cache_.find(track.get());
    if (it != cache_.end() && !it->second.owner.expired()) return it->second;
    Cached cached;
    cached.owner = track;
    QStringList parts;
    for (const QString& value : fieldValues(*track)) {
        const QString folded = value.isEmpty() ? QString() : fold(value);
        cached.fields.append(folded);
        parts.append(folded);
    }
    cached.everything = parts.join(u'\n');
    return cache_.insert_or_assign(track.get(), std::move(cached)).first->second;
}

bool SearchIndex::matches(const TrackPtr& track, const SearchQuery& query) {
    if (query.empty()) return true;
    const Cached& cached = entry(track);
    for (const QString& term : query.terms) {
        if (!cached.everything.contains(term)) return false;
    }
    for (const auto& [name, value] : query.fielded) {
        const qsizetype index = searchFields().indexOf(name);
        if (index < 0 || !cached.fields.at(index).contains(value)) return false;
    }
    return true;
}

void SearchIndex::invalidate(const TrackList& tracks) {
    for (const TrackPtr& track : tracks) cache_.erase(track.get());
}

}  // namespace aw
