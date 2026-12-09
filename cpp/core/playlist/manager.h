// cpp/core/playlist/manager.h
// PlaylistManager: otvorene plejliste (tabovi), njihov redosled i aktivna plejlista.
//
// Aktivna plejlista je samo ona koja je prikazana; ne utiče na reprodukciju.
// Zatvaranje plejliste je ne briše sa diska.
#pragma once

#include <optional>

#include <QList>
#include <QObject>
#include <QString>
#include <QUuid>

#include "playlist/playlist.h"

namespace aw {

class PlaylistManager : public QObject {
    Q_OBJECT

public:
    explicit PlaylistManager(const QList<PlaylistPtr>& playlists = {}, int activeIndex = 0,
                             QObject* parent = nullptr);

    const QList<PlaylistPtr>& playlists() const { return playlists_; }
    PlaylistPtr active() const { return active_; }
    int activeIndex() const;
    int size() const { return static_cast<int>(playlists_.size()); }
    bool contains(const PlaylistPtr& playlist) const { return playlists_.contains(playlist); }
    int indexOf(const PlaylistPtr& playlist) const { return static_cast<int>(playlists_.indexOf(playlist)); }
    PlaylistPtr at(int index) const { return playlists_.at(index); }
    PlaylistPtr find(const QUuid& id) const;
    // Plejlista povezana sa fajlom (putanje se porede posle razrešavanja „..“ i simboličkih veza).
    PlaylistPtr findByPath(const QString& path) const;
    QString uniqueName(const QString& base = kDefaultPlaylistName) const;

    // Baca std::invalid_argument ako je plejlista već otvorena.
    PlaylistPtr add(const PlaylistPtr& playlist, std::optional<int> index = std::nullopt, bool activate = true);
    PlaylistPtr newPlaylist(const QString& name = {}, std::optional<int> index = std::nullopt, bool activate = true);
    void remove(const PlaylistPtr& playlist);
    void move(int fromIndex, int toIndex);
    // Baca std::invalid_argument ako plejlista nije otvorena.
    void setActive(const PlaylistPtr& playlist);

signals:
    void added(const aw::PlaylistPtr& playlist, int index);
    void removed(const aw::PlaylistPtr& playlist, int index);
    void moved(int fromIndex, int toIndex);
    void activeChanged(const aw::PlaylistPtr& playlist);   // nullptr kad nema otvorenih

private:
    QList<PlaylistPtr> playlists_;
    PlaylistPtr active_;
};

// Path.resolve(strict=False): apsolutna putanja bez „..“, sa razrešenim vezama za delove koji postoje.
QString resolvePath(const QString& path);

}  // namespace aw
