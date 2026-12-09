// cpp/core/playlist/search.h
// Pretraga pesama: parsiranje upita i brzo poređenje sa keširanim tekstom pesme.
//
// Pravila upita:
// - reči se razdvajaju razmakom i sve moraju da se nađu (bilo gde, bilo kojim redom);
// - "fraza pod navodnicima" se traži kao celina;
// - polje:vrednost ograničava reč na jedno polje: title, artist, album, albumartist,
//   genre, year, track, file, path (npr. `artist:queen year:1975`);
// - velika i mala slova i dijakritici se ne razlikuju, a đ odgovara i „dj“
//   (pa „djordje“ nalazi „Đorđe“, a „cevapi“ nalazi „Ćevapi“).
#pragma once

#include <memory>
#include <unordered_map>
#include <utility>

#include <QList>
#include <QString>
#include <QStringList>

#include "model/track.h"

namespace aw {

// Polja koja upit prepoznaje, redom.
const QStringList& searchFields();

// Oblik teksta za poređenje: bez razlike u velikim slovima i dijakriticima.
QString fold(const QString& text);

// shlex.split(posix=True): reči, navodnici ('…', "…") i obrnuta kosa crta.
// Vraća false za nezatvorene navodnike ili kosu crtu na kraju.
bool shellSplit(const QString& text, QStringList& out);

struct SearchQuery {
    QString text;
    QStringList terms;                           // bilo gde
    QList<std::pair<QString, QString>> fielded;  // (polje, vrednost)

    bool empty() const { return terms.isEmpty() && fielded.isEmpty(); }
};

SearchQuery parseQuery(const QString& text);

// Kešira presavijen tekst svake pesme; keš se briše za pesme čiji se metapodaci promene.
class SearchIndex {
public:
    bool matches(const TrackPtr& track, const SearchQuery& query);
    void invalidate(const TrackList& tracks);
    void clear() { cache_.clear(); }

private:
    struct Cached {
        std::weak_ptr<Track> owner;   // ista adresa posle brisanja pesme ne sme da vrati stari tekst
        QString everything;
        QList<QString> fields;        // redom kao searchFields()
    };
    const Cached& entry(const TrackPtr& track);

    std::unordered_map<const Track*, Cached> cache_;
};

}  // namespace aw
