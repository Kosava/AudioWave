// cpp/gui/playlist/playlist_area.cpp
#include "playlist/playlist_area.h"

#include <QHBoxLayout>
#include <QPointer>
#include <QScrollBar>
#include <QVBoxLayout>

namespace aw {

namespace {

QHash<int, int> positionsFor(const QueuePositions& positions, const QUuid& id) {
    QHash<int, int> result;
    for (auto it = positions.cbegin(); it != positions.cend(); ++it) {
        if (it.key().first == id) result.insert(it.key().second, it.value());
    }
    return result;
}

}  // namespace

PlaylistArea::PlaylistArea(PlaylistManager* manager, PlaylistModel::IconProviderFn playingIcon,
                           const QIcon& plusIcon, QWidget* parent, PlaylistModel::ColorProviderFn playingColor)
    : QWidget(parent),
      tabBar(new PlaylistTabBar(this)),
      newButton(new QToolButton(this)),
      view(new PlaylistView(this)),
      searchBar(new PlaylistSearchBar(this)),
      manager_(manager),
      playingIcon_(std::move(playingIcon)),
      playingColor_(std::move(playingColor)) {
    newButton->setObjectName(QStringLiteral("newPlaylistButton"));
    newButton->setIcon(plusIcon);
    newButton->setIconSize(QSize(16, 16));
    newButton->setAutoRaise(true);
    newButton->setToolTip(QStringLiteral("New Playlist (Ctrl+T)"));
    newButton->setFocusPolicy(Qt::NoFocus);
    connect(newButton, &QToolButton::clicked, this, &PlaylistArea::newPlaylistRequested);
    connect(searchBar, &PlaylistSearchBar::queryChanged, this, &PlaylistArea::onQuery);
    connect(searchBar, &PlaylistSearchBar::leaveRequested, this, [this] { view->setFocus(); });
    connect(searchBar, &PlaylistSearchBar::activated, this, [this] {
        PlaylistFilterModel* rows = view->rowsModel();
        if (rows != nullptr && rows->rowCount() > 0) {
            view->setFocus();
            view->selectRow(0);
        }
    });

    auto* tabsRow = new QHBoxLayout;
    tabsRow->setContentsMargins(4, 4, 4, 0);
    tabsRow->setSpacing(2);
    tabsRow->addWidget(tabBar, 0);
    tabsRow->addWidget(newButton, 0);
    tabsRow->addStretch(1);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addLayout(tabsRow);
    layout->addWidget(view, 1);
    layout->addWidget(searchBar);

    connect(tabBar, &QTabBar::currentChanged, this, &PlaylistArea::onTabChanged);
    connect(tabBar, &QTabBar::tabMoved, this, &PlaylistArea::onTabMoved);
    connect(tabBar, &QTabBar::tabCloseRequested, this,
            [this](int i) { withTab(i, [this](const PlaylistPtr& p) { emit closeRequested(p); }); });
    connect(tabBar, &QTabBar::tabBarDoubleClicked, this, [this](int index) {
        if (index < 0) {
            emit newPlaylistRequested();   // dvoklik na prazan deo trake
        } else {
            withTab(index, [this](const PlaylistPtr& p) { startRename(p); });
        }
    });
    connect(tabBar, &PlaylistTabBar::renameRequested, this,
            [this](int i, const QString& name) { withTab(i, [&name](const PlaylistPtr& p) { p->rename(name); }); });
    connect(tabBar, &PlaylistTabBar::tabMenuRequested, this, [this](int i, const QPoint& pos) {
        withTab(i, [this, pos](const PlaylistPtr& p) { emit tabMenuRequested(p, pos); });
    });
    connect(tabBar, &PlaylistTabBar::entriesDroppedOnTab, this,
            [this](int i, const QUuid& source, const QList<int>& ids, bool move) {
                withTab(i, [&](const PlaylistPtr& p) { emit entriesDropped(p, source, ids, std::nullopt, !move); });
            });
    connect(tabBar, &PlaylistTabBar::sourcesDroppedOnTab, this, [this](int i, const QStringList& sources) {
        withTab(i, [&](const PlaylistPtr& p) { emit sourcesDropped(p, sources, std::nullopt); });
    });
    connect(tabBar, &PlaylistTabBar::tracksDroppedOnTab, this, [this](int i, const QList<DraggedTrack>& tracks) {
        withTab(i, [&](const PlaylistPtr& p) { emit tracksDropped(p, tracks, std::nullopt); });
    });
    connect(view, &PlaylistView::entriesDropped, this,
            [this](const QUuid& source, const QList<int>& ids, BeforeId before, bool copy) {
                emit entriesDropped(currentPlaylist(), source, ids, before, copy);
            });
    connect(view, &PlaylistView::sourcesDropped, this, [this](const QStringList& sources, BeforeId before) {
        emit sourcesDropped(currentPlaylist(), sources, before);
    });
    connect(view, &PlaylistView::tracksDropped, this, [this](const QList<DraggedTrack>& tracks, BeforeId before) {
        emit tracksDropped(currentPlaylist(), tracks, before);
    });

    connect(manager_, &PlaylistManager::added, this, &PlaylistArea::onAdded);
    connect(manager_, &PlaylistManager::removed, this, &PlaylistArea::onRemoved);
    connect(manager_, &PlaylistManager::moved, this, &PlaylistArea::onMoved);
    connect(manager_, &PlaylistManager::activeChanged, this, &PlaylistArea::onActiveChanged);

    syncing_ = true;
    for (int i = 0; i < manager_->size(); ++i) insertTab(manager_->at(i), i);
    syncing_ = false;
    if (manager_->active()) onActiveChanged(manager_->active());
}

PlaylistArea::~PlaylistArea() {
    view->setModel(nullptr);
    for (Binding& b : bindings_) {
        for (const auto& c : b.connections) disconnect(c);
        b.model->detach();
    }
}

PlaylistModel* PlaylistArea::modelFor(const PlaylistPtr& playlist) { return binding(playlist).model; }

PlaylistFilterModel* PlaylistArea::rowsFor(const PlaylistPtr& playlist) { return binding(playlist).rows; }

PlaylistArea::Binding& PlaylistArea::binding(const PlaylistPtr& playlist) {
    auto it = bindings_.find(playlist->id());
    if (it != bindings_.end()) return it.value();

    Binding b;
    b.model = new PlaylistModel(playlist, playingIcon_, this, playingColor_);
    b.rows = new PlaylistFilterModel(b.model, &searchIndex_);
    Playlist* raw = playlist.get();
    std::weak_ptr<Playlist> weak = playlist;
    b.connections.append(connect(raw, &Playlist::stateChanged, this, [this, weak] {
        if (PlaylistPtr p = weak.lock()) updateTab(p);
    }));
    b.connections.append(connect(raw, &Playlist::contentChanged, this, [this, weak](const PlaylistChange& change) {
        PlaylistPtr p = weak.lock();
        if (p && p == shown_) view->restoreSelection(change);
        if (p) updateTab(p);   // radio tab: plejlista je možda postala (ili prestala da bude) samo sa stanicama
    }));
    b.model->setPlaying(playingPlaylist_ == playlist ? playingId_ : std::nullopt);
    b.model->setNowPlayingText(playingPlaylist_ == playlist ? nowPlaying_ : QString());
    if (stationIcons_ != nullptr) {
        QPointer<StationIcons> icons = stationIcons_;
        b.model->setStationIcons([icons](const QString& uri) { return icons ? icons->icon(uri) : QIcon(); });
    }
    b.model->setQueuePositions(positionsFor(queuePositions_, playlist->id()));
    auto count = [this, weak] {
        if (PlaylistPtr p = weak.lock()) updateCount(p);
    };
    connect(b.rows, &QAbstractItemModel::rowsInserted, this, count);
    connect(b.rows, &QAbstractItemModel::rowsRemoved, this, count);
    connect(b.rows, &QAbstractItemModel::modelReset, this, count);
    return bindings_.insert(playlist->id(), b).value();
}

void PlaylistArea::startRename(const PlaylistPtr& playlist) {
    tabBar->startRename(manager_->indexOf(playlist), playlist->name());
}

// ---- oznake reprodukcije ------------------------------------------------------------

void PlaylistArea::setPlaying(const PlaylistPtr& playlist, std::optional<int> entryId) {
    playingPlaylist_ = playlist;
    playingId_ = playlist ? entryId : std::nullopt;
    for (Binding& b : bindings_) {
        b.model->setPlaying(b.model->playlist() == playlist ? playingId_ : std::nullopt);
        b.model->setNowPlayingText(b.model->playlist() == playlist ? nowPlaying_ : QString());
    }
}

void PlaylistArea::setNowPlayingText(const QString& text) {
    nowPlaying_ = text;
    for (Binding& b : bindings_) b.model->setNowPlayingText(b.model->playlist() == playingPlaylist_ ? text : QString());
}

void PlaylistArea::setStationIcons(StationIcons* icons) {
    disconnect(iconsConnection_);
    stationIcons_ = icons;
    QPointer<StationIcons> guarded = icons;
    for (Binding& b : bindings_) {
        if (icons == nullptr) {
            b.model->setStationIcons({});
        } else {
            b.model->setStationIcons([guarded](const QString& uri) { return guarded ? guarded->icon(uri) : QIcon(); });
        }
    }
    if (icons != nullptr) {
        iconsConnection_ = connect(icons, &StationIcons::iconReady, this, [this](const QString& uri) {
            for (Binding& b : bindings_) b.model->refreshUri(uri);
        });
    }
}

bool PlaylistArea::isRadioPlaylist(const PlaylistPtr& playlist) {
    return playlist && binding(playlist).model->streamsOnly();
}

void PlaylistArea::setQueuePositions(const QueuePositions& positions) {
    queuePositions_ = positions;
    for (auto it = bindings_.begin(); it != bindings_.end(); ++it) {
        it->model->setQueuePositions(positionsFor(positions, it.key()));
    }
}

void PlaylistArea::refreshAll(const std::optional<TrackList>& tracks) {
    if (tracks) {
        searchIndex_.invalidate(*tracks);
    } else {
        searchIndex_.clear();
    }
    for (Binding& b : bindings_) b.model->refreshAll();
}

void PlaylistArea::refreshEntries(const PlaylistPtr& playlist, const QList<int>& entryIds) {
    auto it = bindings_.find(playlist->id());
    if (it != bindings_.end()) it->model->refreshRows(entryIds);
}

// ---- pretraga -----------------------------------------------------------------------

QString PlaylistArea::filterText(const PlaylistPtr& playlist) const {
    auto it = bindings_.constFind(playlist->id());
    return it != bindings_.constEnd() ? it->filterText : QString();
}

void PlaylistArea::setFilter(const PlaylistPtr& playlist, const QString& text) {
    Binding& b = binding(playlist);
    b.filterText = text;
    b.rows->setQuery(text);
    if (playlist == shown_) {
        searchBar->setText(text);
        updateCount(playlist);
    }
}

void PlaylistArea::onQuery(const QString& text, const QString& scope) {
    if (scope == kScopeLibrary) {
        emit librarySearchRequested(text);
        return;
    }
    if (!shown_) return;
    const QList<int> selectedList = view->selectedEntryIds();
    const QSet<int> selected(selectedList.cbegin(), selectedList.cend());
    setFilter(shown_, text);
    if (!selected.isEmpty()) view->selectEntries(selected, true);   // zadržava izbor vidljivim kad god može
}

void PlaylistArea::updateCount(const PlaylistPtr& playlist) {
    if (playlist != shown_) return;
    auto it = bindings_.constFind(playlist->id());
    if (it != bindings_.constEnd()) searchBar->setCount(it->rows->rowCount(), it->model->rowCount(), it->rows->filtered());
}

// ---- tabovi -------------------------------------------------------------------------

QString PlaylistArea::tabText(const Playlist& playlist) {
    return playlist.dirty() ? playlist.name() + QStringLiteral(" •") : playlist.name();
}

void PlaylistArea::insertTab(const PlaylistPtr& playlist, int index) {
    tabBar->insertTab(index, tabText(*playlist));
    tabBar->setTabData(index, playlist->id());
    updateTab(playlist);
    modelFor(playlist);
}

void PlaylistArea::updateTab(const PlaylistPtr& playlist) {
    if (!manager_->contains(playlist)) return;
    const int index = manager_->indexOf(playlist);
    tabBar->setTabText(index, tabText(*playlist));
    tabBar->setRadioTab(index, isRadioPlaylist(playlist));
    const QString location = playlist->filePath().isEmpty() ? QStringLiteral("Not saved to a file") : playlist->filePath();
    tabBar->setTabToolTip(index, playlist->name() + u'\n' + location);
}

PlaylistPtr PlaylistArea::playlistAt(int index) const {
    const QVariant data = tabBar->tabData(index);
    return data.isValid() ? manager_->find(data.toUuid()) : nullptr;
}

void PlaylistArea::withTab(int index, const std::function<void(const PlaylistPtr&)>& action) const {
    if (PlaylistPtr playlist = playlistAt(index)) action(playlist);
}

void PlaylistArea::onTabChanged(int index) {
    if (syncing_ || index < 0) return;
    if (PlaylistPtr playlist = playlistAt(index)) manager_->setActive(playlist);
}

void PlaylistArea::onTabMoved(int from, int to) {
    if (syncing_) return;
    syncing_ = true;
    manager_->move(from, to);
    syncing_ = false;
}

// ---- događaji menadžera -------------------------------------------------------------

void PlaylistArea::onAdded(const PlaylistPtr& playlist, int index) {
    syncing_ = true;
    insertTab(playlist, index);
    syncing_ = false;
}

void PlaylistArea::onRemoved(const PlaylistPtr& playlist, int index) {
    auto it = bindings_.find(playlist->id());
    std::optional<Binding> removed;
    if (it != bindings_.end()) {
        removed = it.value();
        bindings_.erase(it);
    }
    states_.remove(playlist->id());
    if (playlist == shown_) shown_.reset();
    syncing_ = true;
    tabBar->setRadioTab(index, false);
    tabBar->removeTab(index);
    syncing_ = false;
    if (removed) {
        for (const auto& c : removed->connections) disconnect(c);
        removed->model->detach();
        if (view->model() == removed->rows) view->setModel(nullptr);
        removed->rows->deleteLater();
        removed->model->deleteLater();
    }
}

void PlaylistArea::onMoved(int from, int to) {
    if (syncing_) return;   // potekao iz same trake tabova
    syncing_ = true;
    tabBar->moveTab(from, to);
    syncing_ = false;
}

void PlaylistArea::onActiveChanged(const PlaylistPtr& playlist) {
    saveViewState();
    if (!playlist) {
        shown_.reset();
        return;
    }
    syncing_ = true;
    tabBar->setCurrentIndex(manager_->indexOf(playlist));
    syncing_ = false;
    Binding& b = binding(playlist);
    view->setModel(b.rows);
    shown_ = playlist;
    if (searchBar->scopeValue() != kScopeLibrary) searchBar->setText(b.filterText);
    updateCount(playlist);
    restoreViewState(playlist);
    emit currentPlaylistChanged(playlist);
}

// ---- stanje prikaza po tabu -----------------------------------------------------------

void PlaylistArea::saveViewState() {
    if (!shown_ || !bindings_.contains(shown_->id())) return;
    const QList<int> selected = view->selectedEntryIds();
    states_.insert(shown_->id(), ViewState{QSet<int>(selected.cbegin(), selected.cend()), view->currentEntryId(),
                                           view->verticalScrollBar()->value(), view->horizontalScrollBar()->value()});
}

void PlaylistArea::restoreViewState(const PlaylistPtr& playlist) {
    auto it = states_.constFind(playlist->id());
    if (it == states_.constEnd()) return;
    const ViewState state = it.value();
    view->selectEntries(state.selection, false);
    PlaylistFilterModel* rows = view->rowsModel();
    if (state.current && rows != nullptr && view->selectionModel() != nullptr) {
        const int row = rows->viewRowOf(*state.current);
        if (row >= 0) view->selectionModel()->setCurrentIndex(rows->index(row, 1), QItemSelectionModel::NoUpdate);
    }
    view->verticalScrollBar()->setValue(state.scroll);
    view->horizontalScrollBar()->setValue(state.hscroll);
}

}  // namespace aw
