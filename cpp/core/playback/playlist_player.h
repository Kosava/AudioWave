// cpp/core/playback/playlist_player.h
// PlaylistPlayer: pušta pesme iz reda reprodukcije preko PlaybackController-a.
//
// - Kraj pesme → sledeća iz reda (Up Next, Repeat, Shuffle).
// - Gapless: dok pesma svira, sledeća se unapred prijavljuje engine-u, pa prelaz nema pauze.
//   Svaka promena reda ili plejliste ponovo proverava koja je sledeća i, ako se promenila,
//   menja pripremljenu.
// - Pesma koja ne može da se otvori se preskače i označava; posle onoliko uzastopnih neuspeha
//   koliko plejlista ima pesama reprodukcija staje.
#pragma once

#include <functional>
#include <optional>
#include <utility>

#include <QObject>

#include "playback/controller.h"
#include "playback/queue.h"

namespace aw {

using PlayTarget = std::pair<PlaylistPtr, int>;   // (plejlista, entryId)

class PlaylistPlayer : public QObject {
    Q_OBJECT

public:
    explicit PlaylistPlayer(PlaybackController* controller, std::optional<unsigned> seed = std::nullopt,
                            QObject* parent = nullptr);

    PlaybackQueue& queue() { return queue_; }
    const PlaybackQueue& queue() const { return queue_; }
    PlaybackController* controller() const { return controller_; }
    bool stopAfterCurrent() const { return stopAfterCurrent_; }
    // Posle trenutne pesme reprodukcija staje (jednokratno; isključuje se kad se primeni).
    void setStopAfterCurrent(bool enabled);
    // Plejlista i unos koji svira (ili je poslednji puštan).
    std::optional<std::pair<PlaylistPtr, PlaylistEntry>> current() const;

    // ---- komande ------------------------------------------------------
    // Pušta unos na zahtev korisnika.
    void playEntry(const PlaylistPtr& playlist, int entryId);
    // Pušta prvu selektovanu pesmu, a ostale stavlja na početak reda.
    void playSelection(const PlaylistPtr& playlist, const QList<int>& entryIds);
    void playNext(const PlaylistPtr& playlist, const QList<int>& entryIds);
    void addToQueue(const PlaylistPtr& playlist, const QList<int>& entryIds);
    // Postavlja trenutnu pesmu bez puštanja (npr. vraćanje sesije).
    void setCurrent(const PlaylistPtr& playlist, int entryId);
    bool next();
    bool previous();
    void setShuffle(bool enabled) { queue_.setShuffle(enabled); }
    void setRepeat(RepeatMode mode) { queue_.setRepeat(mode); }
    // Play/Pause; kad ništa ne svira, pušta trenutnu pesmu reda, a ako je nema — `fallback()`.
    void togglePlayPause(const std::function<std::optional<PlayTarget>()>& fallback = {});
    void stop();

signals:
    void currentEntryChanged(const aw::PlaylistPtr& playlist, int entryId);
    void queueChanged();                                         // Up Next, shuffle, repeat ili kontekst
    void trackUnavailable(const aw::PlaylistPtr& playlist, int entryId);   // fajl ne postoji
    void entryUpdated(const aw::PlaylistPtr& playlist, int entryId);       // metapodaci dopunjeni iz engine-a
    void stopAfterCurrentChanged(bool enabled);

private:
    struct Pending {
        quint64 requestId;
        NextStep step;
        bool overlap = false;   // prijavljena za crossfade
    };

    void startCurrent();
    void onQueueChanged();
    void syncNext();
    void onTrackInfo(const EngineTrackInfo& info);
    void updateMetadata(const EngineTrackInfo& info);
    void markIfMissing(const std::optional<Target>& target);
    void onTrackFinished(quint64 requestId, int reason);

    PlaybackController* controller_;
    PlaybackQueue queue_;
    std::optional<quint64> request_;
    std::optional<Pending> pending_;
    int failures_ = 0;
    bool syncing_ = false;
    bool stopAfterCurrent_ = false;
};

}  // namespace aw
