// cpp/gui/playlist/playlist_area.h
// PlaylistArea: tabovi + jedan prikaz liste, sinhronizovani sa PlaylistManager-om.
//
// Postoji jedan PlaylistView; pri promeni taba dobija model druge plejliste, a selekcija,
// trenutni red i skrol svakog taba se pamte i vraćaju. Modeli se prave po potrebi i ostaju
// povezani sa svojom plejlistom dok je tab otvoren. Promena taba nikad ne utiče na reprodukciju.
#pragma once

#include <functional>
#include <optional>

#include <QHash>
#include <QIcon>
#include <QPair>
#include <QSet>
#include <QToolButton>
#include <QUuid>
#include <QWidget>

#include "playlist/manager.h"
#include "playlist/playlist_filter.h"
#include "playlist/playlist_model.h"
#include "playlist/playlist_search.h"
#include "playlist/playlist_tab_bar.h"
#include "playlist/playlist_view.h"
#include "playlist/search.h"
#include "playlist/station_icons.h"

namespace aw {

using QueuePositions = QHash<QPair<QUuid, int>, int>;   // (id plejliste, entryId) → pozicija u redu

class PlaylistArea : public QWidget {
    Q_OBJECT

public:
    PlaylistArea(PlaylistManager* manager, PlaylistModel::IconProviderFn playingIcon, const QIcon& plusIcon,
                 QWidget* parent = nullptr, PlaylistModel::ColorProviderFn playingColor = {});
    ~PlaylistArea() override;

    PlaylistManager* manager() const { return manager_; }
    PlaylistPtr currentPlaylist() const { return manager_->active(); }
    PlaylistModel* modelFor(const PlaylistPtr& playlist);
    PlaylistFilterModel* rowsFor(const PlaylistPtr& playlist);
    SearchIndex& searchIndex() { return searchIndex_; }

    void setNewButtonIcon(const QIcon& icon) { newButton->setIcon(icon); }
    void startRename(const PlaylistPtr& playlist);

    // ---- oznake reprodukcije -------------------------------------------------
    void setPlaying(const PlaylistPtr& playlist, std::optional<int> entryId);
    void setQueuePositions(const QueuePositions& positions);
    // Posle promene metapodataka: novi tekst za pretragu i ponovno iscrtavanje (prazno = sve pesme).
    void refreshAll(const std::optional<TrackList>& tracks = std::nullopt);
    void refreshEntries(const PlaylistPtr& playlist, const QList<int>& entryIds);

    // ---- radio stanice ------------------------------------------------------
    // Logotipi stanica u redovima (nullptr = bez logotipa, samo ikonica radija).
    void setStationIcons(StationIcons* icons);
    StationIcons* stationIcons() const { return stationIcons_; }
    // Pesma koju stream koji svira trenutno javlja; prikazuje se u redu stanice.
    void setNowPlayingText(const QString& text);
    // Plejlista u kojoj su samo stanice ima radio tab.
    bool isRadioPlaylist(const PlaylistPtr& playlist);

    // ---- pretraga ---------------------------------------------------------
    void focusSearch() { searchBar->focus(); }
    QString filterText(const PlaylistPtr& playlist) const;
    void setFilter(const PlaylistPtr& playlist, const QString& text);
    void clearFilter(const PlaylistPtr& playlist) { setFilter(playlist, {}); }

    PlaylistTabBar* tabBar;
    QToolButton* newButton;
    PlaylistView* view;
    PlaylistSearchBar* searchBar;

signals:
    void currentPlaylistChanged(const aw::PlaylistPtr& playlist);
    void tabMenuRequested(const aw::PlaylistPtr& playlist, const QPoint& globalPos);
    void closeRequested(const aw::PlaylistPtr& playlist);
    void newPlaylistRequested();
    void librarySearchRequested(const QString& text);   // opseg „Library“
    void entriesDropped(const aw::PlaylistPtr& target, const QUuid& source, const QList<int>& entryIds,
                        aw::BeforeId beforeId, bool copy);
    void sourcesDropped(const aw::PlaylistPtr& target, const QStringList& sources, aw::BeforeId beforeId);
    void tracksDropped(const aw::PlaylistPtr& target, const QList<aw::DraggedTrack>& tracks, aw::BeforeId beforeId);

private:
    struct ViewState {
        QSet<int> selection;
        std::optional<int> current;
        int scroll = 0;
        int hscroll = 0;
    };
    struct Binding {
        PlaylistModel* model = nullptr;
        PlaylistFilterModel* rows = nullptr;
        QString filterText;
        QList<QMetaObject::Connection> connections;
    };

    Binding& binding(const PlaylistPtr& playlist);
    static QString tabText(const Playlist& playlist);
    void insertTab(const PlaylistPtr& playlist, int index);
    void updateTab(const PlaylistPtr& playlist);
    PlaylistPtr playlistAt(int index) const;
    void withTab(int index, const std::function<void(const PlaylistPtr&)>& action) const;
    void updateCount(const PlaylistPtr& playlist);
    void onQuery(const QString& text, const QString& scope);
    void onTabChanged(int index);
    void onTabMoved(int from, int to);
    void onAdded(const PlaylistPtr& playlist, int index);
    void onRemoved(const PlaylistPtr& playlist, int index);
    void onMoved(int from, int to);
    void onActiveChanged(const PlaylistPtr& playlist);
    void saveViewState();
    void restoreViewState(const PlaylistPtr& playlist);

    PlaylistManager* manager_;
    PlaylistModel::IconProviderFn playingIcon_;
    PlaylistModel::ColorProviderFn playingColor_;
    QHash<QUuid, Binding> bindings_;
    QHash<QUuid, ViewState> states_;
    PlaylistPtr shown_;
    bool syncing_ = false;
    PlaylistPtr playingPlaylist_;
    std::optional<int> playingId_;
    QueuePositions queuePositions_;
    SearchIndex searchIndex_;
    StationIcons* stationIcons_ = nullptr;
    QMetaObject::Connection iconsConnection_;
    QString nowPlaying_;
};

}  // namespace aw
