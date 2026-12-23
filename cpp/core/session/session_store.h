// cpp/core/session/session_store.h
// Čuvanje otvorenih plejlista između pokretanja (sesija).
//
// Svaka otvorena plejlista se čuva u sopstvenom `.awpl` fajlu u
// `$XDG_DATA_HOME/audiowave-next/session/`, nezavisno od fajla koji je korisnik sačuvao
// (taj ostaje netaknut). `session.json` pamti redosled, aktivnu plejlistu, vezu ka
// korisnikovom fajlu, oznaku nesačuvanih izmena i trenutnu pesmu. Tako zatvaranje
// aplikacije nikad ne gubi izmene, a korisnikovi M3U8 fajlovi se ne prepisuju bez njegove radnje.
//
// Format je isti kao u Python verziji, pa C++ verzija otvara postojeću sesiju.
#pragma once

#include <optional>
#include <utility>

#include <QHash>
#include <QJsonObject>
#include <QSet>
#include <QList>
#include <QString>
#include <QUuid>

#include "playlist/playlist.h"

namespace aw {

inline constexpr int kSessionSchema = 1;

struct SessionState {
    QList<PlaylistPtr> playlists;
    int activeIndex = 0;
    std::optional<std::pair<int, int>> current;   // (indeks plejliste, indeks unosa) poslednje puštane pesme
};

class SessionStore {
public:
    explicit SessionStore(QString directory);

    QString directory() const { return directory_; }

    // Upisuje izmenjene plejliste i session.json. Neizmenjene se ne prepisuju; privremene se preskaču.
    // Baca std::system_error ako upis ne uspe.
    void save(const QList<PlaylistPtr>& playlists, int activeIndex = 0,
              const std::optional<std::pair<PlaylistPtr, int>>& current = std::nullopt);

    // Prethodna sesija ili nullopt ako je nema. Oštećene plejliste se preskaču uz upis u log.
    std::optional<SessionState> load();

private:
    std::optional<SessionState> recoverPlaylists();
    QString contentPath(const QUuid& id) const;
    void removeOrphans(const QSet<QUuid>& keep);
    PlaylistPtr loadPlaylist(const QJsonObject& item);

    QString directory_;
    bool preserveIndex_ = false;
    QHash<QUuid, quint64> savedRevisions_;
};

}  // namespace aw
