// cpp/core/playback/queue.h
// PlaybackQueue: šta svira i šta sledi, nezavisno od toga koja je plejlista prikazana.
//
// Redosled odlučivanja o sledećoj pesmi:
// 1. „Up Next“ red (Play Next / Add to Queue), može sadržati pesme iz bilo koje plejliste;
// 2. Repeat Track (samo za automatski prelaz; ručni „Next“ ide dalje);
// 3. kontekst: plejlista iz koje se pušta, po živom redosledu ili po shuffle redosledu;
// 4. Repeat Playlist: posle poslednje pesme ponovo od početka (u shuffle-u — nov redosled).
//
// Kada se pusti pesma iz „Up Next“ reda, njena plejlista postaje kontekst, pa reprodukcija
// nastavlja posle nje. Preuređivanje plejliste dok muzika svira odmah menja „sledeću“; ako se
// ukloni trenutna pesma, sledeća je ona koja je zauzela njeno mesto. Shuffle redosled čuva već
// puštene pesme i relativni redosled preostalih, a nove pesme ubacuje na nasumična mesta.
#pragma once

#include <optional>
#include <random>

#include <QHash>
#include <QList>
#include <QObject>
#include <QPair>
#include <QString>
#include <QUuid>

#include "playlist/playlist.h"

namespace aw {

enum class RepeatMode { Off, Track, Playlist };

QString repeatModeName(RepeatMode mode);                 // "off" | "track" | "playlist"
RepeatMode repeatModeFromName(const QString& name);      // nepoznato → Off
RepeatMode cycled(RepeatMode mode);                      // Off → Playlist → Track → Off

struct Target {
    PlaylistPtr playlist;
    int entryId = 0;

    bool valid() const { return playlist && playlist->contains(entryId); }
    // Postoji u plejlisti i nije poznato da fajl nedostaje.
    bool playable() const { return valid() && playlist->entry(entryId).track->available; }
    const PlaylistEntry& entry() const { return playlist->entry(entryId); }
    bool operator==(const Target& other) const { return playlist == other.playlist && entryId == other.entryId; }
};

struct NextStep {
    Target target;
    bool fromUpNext = false;
    bool operator==(const NextStep&) const = default;
};

class PlaybackQueue : public QObject {
    Q_OBJECT

public:
    static constexpr int kHistoryLimit = 500;

    explicit PlaybackQueue(std::optional<unsigned> seed = std::nullopt, QObject* parent = nullptr);
    ~PlaybackQueue() override;

    PlaylistPtr playlist() const { return playlist_; }
    std::optional<int> currentId() const { return currentId_; }
    bool shuffle() const { return shuffle_; }
    RepeatMode repeat() const { return repeat_; }
    // Važeći unosi „Up Next“ reda (uklonjeni iz plejlista se preskaču).
    QList<Target> upNext() const;
    const PlaylistEntry* currentEntry() const;
    std::optional<Target> currentTarget() const;

    // Postavlja trenutnu pesmu (izbor korisnika ili prelaz).
    void jump(const PlaylistPtr& playlist, int entryId);
    // Prelazi na korak dobijen iz peekNext/takeNext.
    void apply(const NextStep& step);
    void clear();

    // Šta bi sledeće sviralo, bez promene stanja. `automatic` = prirodan kraj pesme (važi Repeat Track).
    std::optional<NextStep> peekNext(bool automatic = true) const;
    std::optional<NextStep> takeNext(bool automatic = true);
    std::optional<Target> peekPrevious() const;
    // Prethodna pesma; ako je nema, trenutna (ponovo od početka).
    std::optional<Target> takePrevious();
    // Pregled sledećih pesama (za panel „Up Next“): red, pa nastavak iz konteksta.
    QList<NextStep> upcoming(int limit = 20) const;

    // Dodaje na kraj reda, ili (`front`) na početak, u datom redosledu (Play Next).
    void enqueue(const QList<Target>& targets, bool front = false);
    void removeFromUpNext(int index);
    void clearUpNext();
    // (id plejliste, entryId) → pozicija u redu (od 1), za oznake u listi.
    QHash<QPair<QUuid, int>, int> queuePositions() const;

    void setShuffle(bool enabled);
    void setRepeat(RepeatMode mode);

signals:
    void changed();

private:
    void setContext(const PlaylistPtr& playlist);
    void newShuffle(std::optional<int> first);
    void rebuildShuffle();
    void onChange();
    qsizetype orderIndex(int entryId) const { return order_.indexOf(entryId); }

    std::mt19937 rng_;
    PlaylistPtr playlist_;
    std::optional<int> currentId_;
    int lastIndex_ = 0;
    QMetaObject::Connection subscription_;
    QList<Target> upNext_;
    QList<Target> history_;
    bool shuffle_ = false;
    QList<int> order_;
    int pos_ = -1;
    RepeatMode repeat_ = RepeatMode::Off;
};

}  // namespace aw
