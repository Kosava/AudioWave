// cpp/gui/library/library_view.cpp
#include "library/library_view.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <QContextMenuEvent>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLinearGradient>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QUrl>
#include <QVBoxLayout>

#include "library/tag_data.h"
#include "util/time_format.h"

namespace aw {

namespace {

QColor withAlpha(QColor c, int alpha) {
    c.setAlpha(alpha);
    return c;
}

// Boja omota-zamene: ton iz naziva albuma, svetlina prema temi.
QColor placeholderColor(const QString& title, const QPalette& palette) {
    const uint hash = qHash(title);
    const bool dark = palette.color(QPalette::Window).lightness() < 128;
    return QColor::fromHsl(static_cast<int>(hash % 360), dark ? 70 : 90, dark ? 70 : 200);
}

void drawCover(QPainter* p, const QRectF& rect, const QImage& image, const LibraryAlbum& album, const QPalette& palette,
               qreal radius) {
    QPainterPath clip;
    clip.addRoundedRect(rect, radius, radius);
    p->save();
    p->setClipPath(clip);
    if (!image.isNull()) {
        const QSizeF size = QSizeF(image.size()).scaled(rect.size(), Qt::KeepAspectRatioByExpanding);
        p->drawImage(QRectF(rect.center().x() - size.width() / 2, rect.center().y() - size.height() / 2, size.width(),
                            size.height()),
                     image);
    } else {
        const QColor base = placeholderColor(album.title, palette);
        QLinearGradient g(rect.topLeft(), rect.bottomRight());
        g.setColorAt(0, base.lighter(115));
        g.setColorAt(1, base.darker(125));
        p->fillRect(rect, g);
        QFont f = p->font();
        f.setPixelSize(static_cast<int>(rect.height() * 0.42));
        f.setBold(true);
        p->setFont(f);
        p->setPen(withAlpha(Qt::white, 200));
        const QString initial = album.title.trimmed().isEmpty() ? QStringLiteral("♪") : album.title.trimmed().left(1).toUpper();
        p->drawText(rect, Qt::AlignCenter, initial);
    }
    p->restore();
}

QString albumMetaText(const LibraryAlbum& a) {
    QStringList parts;
    if (a.year) parts.append(QString::number(a.year));
    if (!a.genre.isEmpty()) parts.append(a.genre);
    parts.append(a.tracks.size() == 1 ? QStringLiteral("1 track") : QStringLiteral("%1 tracks").arg(a.tracks.size()));
    if (a.durationMs > 0) parts.append(formatMs(a.durationMs));
    return parts.join(QStringLiteral(" · "));
}

QMimeData* urlsMime(const QStringList& paths) {
    auto* mime = new QMimeData;
    QList<QUrl> urls;
    for (const QString& p : paths) urls.append(QUrl::fromLocalFile(p));
    mime->setUrls(urls);
    return mime;
}

// Lista pesama albuma; prevlači se kao fajlovi (u plejlistu ili na njen tab).
class TrackTree : public QTreeWidget {
public:
    using QTreeWidget::QTreeWidget;

protected:
    QStringList mimeTypes() const override { return {QStringLiteral("text/uri-list")}; }
    QMimeData* mimeData(const QList<QTreeWidgetItem*>& items) const override {
        QList<QTreeWidgetItem*> ordered = items;
        std::sort(ordered.begin(), ordered.end(), [this](QTreeWidgetItem* a, QTreeWidgetItem* b) {
            return indexOfTopLevelItem(a) < indexOfTopLevelItem(b);
        });
        QStringList paths;
        for (QTreeWidgetItem* item : ordered) paths.append(item->toolTip(1));
        return urlsMime(paths);
    }
};

QString plural(qsizetype n, const char* one, const char* many) {
    return n == 1 ? QStringLiteral("1 ") + QString::fromLatin1(one) : QStringLiteral("%1 ").arg(n) + QString::fromLatin1(many);
}

constexpr int kGroupSubtitleRole = Qt::UserRole + 1;

// Red izvođača/žanra: ime, ispod broj albuma i pesama.
class GroupDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex&) const override {
        return {200, option.fontMetrics.height() * 2 + 16};
    }
    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        const QPalette& pal = option.palette;
        const QRect r = option.rect.adjusted(4, 1, -4, -1);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        if (option.state.testFlag(QStyle::State_Selected)) {
            p->setPen(Qt::NoPen);
            p->setBrush(pal.color(QPalette::Highlight));
            p->drawRoundedRect(QRectF(r), 6, 6);
        } else if (option.state.testFlag(QStyle::State_MouseOver)) {
            p->setPen(Qt::NoPen);
            p->setBrush(withAlpha(pal.color(QPalette::Text), 16));
            p->drawRoundedRect(QRectF(r), 6, 6);
        }
        const bool selected = option.state.testFlag(QStyle::State_Selected);
        QFont name = option.font;
        name.setWeight(QFont::DemiBold);
        const QFontMetrics nm(name);
        const QRect text = r.adjusted(10, 6, -10, -6);
        p->setFont(name);
        p->setPen(selected ? pal.color(QPalette::HighlightedText) : pal.color(QPalette::Text));
        p->drawText(QRect(text.left(), text.top(), text.width(), nm.height()), Qt::AlignLeft | Qt::AlignVCenter,
                    nm.elidedText(index.data().toString(), Qt::ElideRight, text.width()));
        QFont small = option.font;
        small.setPointSizeF(small.pointSizeF() * 0.88);
        p->setFont(small);
        QColor sub = selected ? pal.color(QPalette::HighlightedText) : pal.color(QPalette::PlaceholderText);
        if (selected) sub.setAlpha(190);
        p->setPen(sub);
        p->drawText(QRect(text.left(), text.top() + nm.height() + 1, text.width(), QFontMetrics(small).height()),
                    Qt::AlignLeft | Qt::AlignVCenter, index.data(kGroupSubtitleRole).toString());
        p->restore();
    }
};

}  // namespace

// ======================================================================
// AlbumGridModel
// ======================================================================

AlbumGridModel::AlbumGridModel(QObject* parent) : QAbstractListModel(parent) {}

void AlbumGridModel::setAlbums(const CatalogPtr& catalog, const QList<int>& albums) {
    beginResetModel();
    catalog_ = catalog;
    albums_ = albums;
    rowsByCover_.clear();
    for (int row = 0; row < albums_.size(); ++row) {
        rowsByCover_[catalog_->albums().at(albums_.at(row)).coverPath].append(row);
    }
    endResetModel();
}

int AlbumGridModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : static_cast<int>(albums_.size()); }

QVariant AlbumGridModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || !catalog_ || index.row() >= albums_.size()) return {};
    const int album = albums_.at(index.row());
    const LibraryAlbum& a = catalog_->albums().at(album);
    switch (role) {
        case Qt::DisplayRole:
        case Qt::AccessibleTextRole: return a.title + QStringLiteral(" — ") + a.artist;
        case Qt::ToolTipRole: return a.title + u'\n' + a.artist + u'\n' + albumMetaText(a);
        case AlbumRole: return album;
        default: return {};
    }
}

Qt::ItemFlags AlbumGridModel::flags(const QModelIndex& index) const {
    return QAbstractListModel::flags(index) | Qt::ItemIsDragEnabled;
}

QStringList AlbumGridModel::mimeTypes() const { return {QStringLiteral("text/uri-list")}; }

QMimeData* AlbumGridModel::mimeData(const QModelIndexList& indexes) const {
    QList<int> albums;
    for (const QModelIndex& i : indexes) albums.append(albumAt(i.row()));
    return urlsMime(catalog_ ? catalog_->trackPaths(albums) : QStringList());
}

void AlbumGridModel::coverArrived(const QString& path) {
    const auto it = rowsByCover_.constFind(path);
    if (it == rowsByCover_.cend()) return;
    for (int row : *it) emit dataChanged(index(row), index(row), {Qt::DecorationRole});
}

// ======================================================================
// AlbumDelegate
// ======================================================================

AlbumDelegate::AlbumDelegate(CoverLoader* covers, QObject* parent) : QStyledItemDelegate(parent), covers_(covers) {}

QSize AlbumDelegate::sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const { return {kCardWidth, kCardHeight}; }

QRectF AlbumDelegate::playButtonRect(const QRect& rect) {
    const QRectF cover(rect.left() + (rect.width() - kCover) / 2.0, rect.top() + 8, kCover, kCover);
    return QRectF(cover.right() - 2 * kPlayRadius - 8, cover.bottom() - 2 * kPlayRadius - 8, 2 * kPlayRadius, 2 * kPlayRadius);
}

void AlbumDelegate::paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const {
    const auto* model = qobject_cast<const AlbumGridModel*>(index.model());
    if (!model || !model->catalog()) return;
    const LibraryAlbum& a = model->catalog()->albums().at(index.data(AlbumGridModel::AlbumRole).toInt());
    const QPalette& pal = option.palette;
    const QRect r = option.rect;
    const bool hover = option.state.testFlag(QStyle::State_MouseOver);
    const bool selected = option.state.testFlag(QStyle::State_Selected);
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    p->setRenderHint(QPainter::SmoothPixmapTransform);
    const QColor accent = pal.color(QPalette::Link);
    if (selected || hover) {
        p->setPen(Qt::NoPen);
        p->setBrush(selected ? withAlpha(accent, 50) : withAlpha(pal.color(QPalette::Text), 18));
        p->drawRoundedRect(QRectF(r).adjusted(2, 2, -2, -2), 10, 10);
    }
    const QRectF cover(r.left() + (r.width() - kCover) / 2.0, r.top() + 8, kCover, kCover);
    QImage image;
    if (covers_) {
        if (const auto hit = covers_->cached(a.coverPath)) image = *hit;
        else covers_->request(a.coverPath);   // stiže kasnije, kartica se tada ponovo iscrta
    }
    // Senka ispod omota.
    p->setPen(Qt::NoPen);
    for (int i = 4; i >= 1; --i) {
        p->setBrush(QColor(0, 0, 0, 10));
        p->drawRoundedRect(cover.adjusted(-i / 2.0, i, i / 2.0, i), 8, 8);
    }
    drawCover(p, cover, image, a, pal, 8);
    if (hover) {
        const QRectF play = playButtonRect(r);
        p->setBrush(withAlpha(QColor(0, 0, 0), 60));
        p->drawEllipse(play.adjusted(-2, -1, 2, 3));
        p->setBrush(accent);
        p->drawEllipse(play);
        const QPointF c = play.center();
        QPainterPath tri;
        tri.moveTo(c.x() - 5, c.y() - 7.5);
        tri.lineTo(c.x() + 8, c.y());
        tri.lineTo(c.x() - 5, c.y() + 7.5);
        tri.closeSubpath();
        p->fillPath(tri, pal.color(QPalette::Window).darker(130));
    }
    // Tekst: naziv (podebljan) i izvođač · godina.
    QFont titleFont = option.font;
    titleFont.setWeight(QFont::DemiBold);
    const QFontMetrics tm(titleFont);
    const QRect text(static_cast<int>(cover.left()), static_cast<int>(cover.bottom()) + 8, kCover, kCardHeight - kCover - 16);
    p->setFont(titleFont);
    p->setPen(pal.color(QPalette::Text));
    p->drawText(QRect(text.left(), text.top(), text.width(), tm.height()), Qt::AlignLeft | Qt::AlignVCenter,
                tm.elidedText(a.title, Qt::ElideRight, text.width()));
    QFont small = option.font;
    small.setPointSizeF(small.pointSizeF() * 0.9);
    const QFontMetrics sm(small);
    p->setFont(small);
    p->setPen(pal.color(QPalette::PlaceholderText));
    const QString sub = a.year ? a.artist + QStringLiteral(" · ") + QString::number(a.year) : a.artist;
    p->drawText(QRect(text.left(), text.top() + tm.height() + 2, text.width(), sm.height()), Qt::AlignLeft | Qt::AlignVCenter,
                sm.elidedText(sub, Qt::ElideRight, text.width()));
    p->restore();
}

bool AlbumDelegate::editorEvent(QEvent* event, QAbstractItemModel* model, const QStyleOptionViewItem& option,
                                const QModelIndex& index) {
    if (event->type() == QEvent::MouseButtonRelease) {
        auto* mouse = static_cast<QMouseEvent*>(event);
        if (mouse->button() == Qt::LeftButton && playButtonRect(option.rect).contains(mouse->position())) {
            emit playClicked(index.data(AlbumGridModel::AlbumRole).toInt());
            return true;
        }
    }
    return QStyledItemDelegate::editorEvent(event, model, option, index);
}

// ======================================================================
// AlbumGrid
// ======================================================================

AlbumGrid::AlbumGrid(CoverLoader* covers, QWidget* parent) : QListView(parent) {
    model_ = new AlbumGridModel(this);
    delegate_ = new AlbumDelegate(covers, this);
    setModel(model_);
    setItemDelegate(delegate_);
    setViewMode(QListView::IconMode);
    setResizeMode(QListView::Adjust);
    setMovement(QListView::Static);
    setUniformItemSizes(true);
    setLayoutMode(QListView::Batched);
    setBatchSize(200);
    setSpacing(6);
    setWordWrap(false);
    setMouseTracking(true);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setDragEnabled(true);
    setDragDropMode(QAbstractItemView::DragOnly);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    verticalScrollBar()->setSingleStep(24);
    setFrameShape(QFrame::NoFrame);
    viewport()->setAttribute(Qt::WA_Hover);
    connect(this, &QListView::clicked, this, [this](const QModelIndex& index) {
        // Klik na „play“ je već obrađen; Ctrl/Shift klik samo menja izbor.
        if (std::exchange(playClicked_, false)) return;
        if (QGuiApplication::keyboardModifiers() & (Qt::ControlModifier | Qt::ShiftModifier)) return;
        emit albumActivated(model_->albumAt(index.row()));
    });
    connect(delegate_, &AlbumDelegate::playClicked, this, [this](int album) {
        playClicked_ = true;   // QListView posle javlja i „clicked“ za isti klik
        emit albumPlayed(album);
    });
    if (covers != nullptr) {
        connect(covers, &CoverLoader::coverReady, model_, [this](const QString& uri) { model_->coverArrived(uri); });
    }
}

QList<int> AlbumGrid::selectedAlbums() const {
    QList<int> out;
    QModelIndexList rows = selectionModel()->selectedIndexes();
    std::sort(rows.begin(), rows.end(), [](const QModelIndex& a, const QModelIndex& b) { return a.row() < b.row(); });
    for (const QModelIndex& i : rows) out.append(model_->albumAt(i.row()));
    return out;
}

void AlbumGrid::contextMenuEvent(QContextMenuEvent* event) {
    const QModelIndex index = indexAt(event->pos());
    if (!index.isValid()) return;
    if (!selectionModel()->isSelected(index)) selectionModel()->select(index, QItemSelectionModel::ClearAndSelect);
    emit contextMenuForAlbums(selectedAlbums(), event->globalPos());
}

void AlbumGrid::keyPressEvent(QKeyEvent* event) {
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && currentIndex().isValid()) {
        if (event->modifiers() & Qt::ShiftModifier) emit albumPlayed(model_->albumAt(currentIndex().row()));
        else emit albumActivated(model_->albumAt(currentIndex().row()));
        return;
    }
    QListView::keyPressEvent(event);
}

// ======================================================================
// GroupListModel
// ======================================================================

GroupListModel::GroupListModel(QObject* parent) : QAbstractListModel(parent) {}

void GroupListModel::setGroups(const CatalogPtr& catalog, const QList<LibraryGroup>* groups, const QList<int>& rows) {
    beginResetModel();
    catalog_ = catalog;
    groups_ = groups;
    rows_ = rows;
    endResetModel();
}

int GroupListModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : static_cast<int>(rows_.size()); }

QVariant GroupListModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || !groups_ || index.row() >= rows_.size()) return {};
    const LibraryGroup& g = groups_->at(rows_.at(index.row()));
    if (role == Qt::DisplayRole) return g.name;
    if (role == kGroupSubtitleRole) return plural(g.albums.size(), "album", "albums") + QStringLiteral(" · ") +
                                           plural(g.trackCount, "track", "tracks");
    if (role == Qt::ToolTipRole) return g.name;
    if (role == Qt::UserRole) return g.name;
    return {};
}

int GroupListModel::rowOf(const QString& name) const {
    if (!groups_) return -1;
    for (int row = 0; row < rows_.size(); ++row) {
        if (groups_->at(rows_.at(row)).name == name) return row;
    }
    return -1;
}

// ======================================================================
// LibraryView
// ======================================================================

LibraryView::LibraryView(LibraryService* library, CoverLoader* covers, LibrarySettings* settings, QWidget* parent)
    : QWidget(parent), library_(library), covers_(covers), settings_(settings) {
    setObjectName(QStringLiteral("libraryView"));

    // ---- zaglavlje -----------------------------------------------------------------------------
    const auto modeButton = [this](const QString& text, const char* name) {
        auto* b = new QToolButton(this);
        b->setObjectName(QString::fromLatin1(name));
        b->setText(text);
        b->setCheckable(true);
        b->setAutoRaise(true);
        b->setToolButtonStyle(Qt::ToolButtonTextOnly);
        b->setCursor(Qt::PointingHandCursor);
        return b;
    };
    albumsButton = modeButton(QStringLiteral("Albums"), "libraryAlbums");
    artistsButton = modeButton(QStringLiteral("Artists"), "libraryArtists");
    genresButton = modeButton(QStringLiteral("Genres"), "libraryGenres");
    modeGroup_ = new QButtonGroup(this);
    modeGroup_->setExclusive(true);
    for (QToolButton* b : {albumsButton, artistsButton, genresButton}) modeGroup_->addButton(b);
    connect(albumsButton, &QToolButton::clicked, this, [this] { showMode(QStringLiteral("albums")); });
    connect(artistsButton, &QToolButton::clicked, this, [this] { showMode(QStringLiteral("artists")); });
    connect(genresButton, &QToolButton::clicked, this, [this] { showMode(QStringLiteral("genres")); });

    filter = new QLineEdit(this);
    filter->setObjectName(QStringLiteral("libraryFilter"));
    filter->setPlaceholderText(QStringLiteral("Filter albums, artists, tracks…"));
    filter->setClearButtonEnabled(true);
    filter->setMaximumWidth(320);
    connect(filter, &QLineEdit::textChanged, this, [this] { refresh(); });

    sort = new QComboBox(this);
    sort->setObjectName(QStringLiteral("librarySort"));
    sort->addItem(QStringLiteral("Artist"), QStringLiteral("artist"));
    sort->addItem(QStringLiteral("Title"), QStringLiteral("title"));
    sort->addItem(QStringLiteral("Year"), QStringLiteral("year"));
    sort->addItem(QStringLiteral("Recently added"), QStringLiteral("added"));
    sort->setCurrentIndex(std::max(sort->findData(settings_->albumSort), 0));
    sort->setToolTip(QStringLiteral("Order of the albums"));
    connect(sort, &QComboBox::activated, this, [this] {
        settings_->albumSort = sort->currentData().toString();
        refresh();
    });

    summary = new QLabel(this);
    summary->setObjectName(QStringLiteral("librarySummary"));
    summary->setForegroundRole(QPalette::PlaceholderText);
    rescanButton = new QToolButton(this);
    rescanButton->setObjectName(QStringLiteral("libraryRescan"));
    rescanButton->setText(QStringLiteral("Rescan"));
    rescanButton->setToolTip(QStringLiteral("Look for new, changed and removed files in your music folders"));
    rescanButton->setAutoRaise(true);
    connect(rescanButton, &QToolButton::clicked, library_, &LibraryService::rescan);
    foldersButton = new QToolButton(this);
    foldersButton->setObjectName(QStringLiteral("libraryFolders"));
    foldersButton->setText(QStringLiteral("Folders…"));
    foldersButton->setToolTip(QStringLiteral("Choose your music folders (Preferences → Library)"));
    foldersButton->setAutoRaise(true);
    connect(foldersButton, &QToolButton::clicked, this, &LibraryView::foldersRequested);

    auto* header = new QHBoxLayout;
    header->setContentsMargins(12, 8, 12, 4);
    header->setSpacing(4);
    for (QToolButton* b : {albumsButton, artistsButton, genresButton}) header->addWidget(b);
    header->addSpacing(12);
    header->addWidget(filter, 1);
    header->addWidget(sort);
    header->addSpacing(8);
    header->addWidget(summary);
    header->addStretch(0);
    header->addWidget(rescanButton);
    header->addWidget(foldersButton);

    // ---- stranice ------------------------------------------------------------------------------
    pages = new QStackedWidget(this);
    grid = new AlbumGrid(covers_, this);
    grid->setObjectName(QStringLiteral("libraryGrid"));

    auto* groupsPage = new QSplitter(Qt::Horizontal, this);
    groupsPage->setObjectName(QStringLiteral("libraryGroups"));
    groupList = new QListView(groupsPage);
    groupList->setObjectName(QStringLiteral("libraryGroupList"));
    groupModel_ = new GroupListModel(this);
    groupList->setModel(groupModel_);
    groupList->setUniformItemSizes(true);
    groupList->setFrameShape(QFrame::NoFrame);
    groupList->setMinimumWidth(180);
    groupList->setItemDelegate(new GroupDelegate(groupList));
    groupList->setMouseTracking(true);
    groupList->viewport()->setAttribute(Qt::WA_Hover);
    connect(groupList->selectionModel(), &QItemSelectionModel::currentChanged, this, [this] { updateGroupAlbums(); });
    groupGrid = new AlbumGrid(covers_, groupsPage);
    groupGrid->setObjectName(QStringLiteral("libraryGroupGrid"));
    groupsPage->addWidget(groupList);
    groupsPage->addWidget(groupGrid);
    groupsPage->setStretchFactor(1, 1);
    groupsPage->setSizes({220, 700});

    emptyPage = new QWidget(this);
    emptyPage->setObjectName(QStringLiteral("libraryEmpty"));
    auto* emptyLayout = new QVBoxLayout(emptyPage);
    emptyLayout->addStretch(1);
    emptyText = new QLabel(emptyPage);
    emptyText->setAlignment(Qt::AlignCenter);
    emptyText->setWordWrap(true);
    emptyLayout->addWidget(emptyText);
    addFolderButton = new QPushButton(QStringLiteral("Add Music Folder…"), emptyPage);
    addFolderButton->setObjectName(QStringLiteral("libraryAddFolder"));
    connect(addFolderButton, &QPushButton::clicked, this, &LibraryView::addFolderRequested);
    auto* buttonRow = new QHBoxLayout;
    buttonRow->addStretch(1);
    buttonRow->addWidget(addFolderButton);
    buttonRow->addStretch(1);
    emptyLayout->addLayout(buttonRow);
    emptyLayout->addStretch(2);

    albumPage = buildAlbumPage();
    pages->addWidget(grid);        // 0
    pages->addWidget(groupsPage);  // 1
    pages->addWidget(albumPage);   // 2
    pages->addWidget(emptyPage);   // 3

    for (AlbumGrid* g : {grid, groupGrid}) {
        connect(g, &AlbumGrid::albumActivated, this, &LibraryView::showAlbum);
        connect(g, &AlbumGrid::albumPlayed, this, [this](int album) { emit playRequested(tracksOf({album}), 0); });
        connect(g, &AlbumGrid::contextMenuForAlbums, this, &LibraryView::albumMenu);
    }

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addLayout(header);
    layout->addWidget(pages, 1);

    if (covers_ != nullptr) connect(covers_, &CoverLoader::coverReady, this, &LibraryView::onCover);
    connect(library_, &LibraryService::catalogChanged, this, [this] { refresh(); });
    connect(library_, &LibraryService::scanStarted, this, [this] {
        scanText_ = QStringLiteral("Scanning your music folders…");
        updateSummary();
    });
    connect(library_, &LibraryService::scanProgress, this, [this](int found, int read, int toRead) {
        scanText_ = toRead > 0 ? QStringLiteral("Reading tags: %1 of %2").arg(read).arg(toRead)
                               : QStringLiteral("Scanning: %1 files found").arg(found);
        updateSummary();
    });
    connect(library_, &LibraryService::scanFinished, this, [this] {
        scanText_.clear();
        updateSummary();
    });

    mode_ = settings_->view;
    (mode_ == u"artists" ? artistsButton : mode_ == u"genres" ? genresButton : albumsButton)->setChecked(true);
    refresh();
}

QWidget* LibraryView::buildAlbumPage() {
    auto* page = new QWidget(this);
    page->setObjectName(QStringLiteral("libraryAlbumPage"));
    backButton = new QToolButton(page);
    backButton->setObjectName(QStringLiteral("libraryBack"));
    backButton->setText(QStringLiteral("‹  Back"));
    backButton->setAutoRaise(true);
    backButton->setToolTip(QStringLiteral("Back (Esc)"));
    connect(backButton, &QToolButton::clicked, this, &LibraryView::back);

    albumCover = new QLabel(page);
    albumCover->setFixedSize(200, 200);
    albumTitle = new QLabel(page);
    albumTitle->setObjectName(QStringLiteral("libraryAlbumTitle"));
    albumTitle->setWordWrap(true);
    QFont big = albumTitle->font();
    big.setPointSizeF(big.pointSizeF() * 1.7);
    big.setBold(true);
    albumTitle->setFont(big);
    albumArtist = new QLabel(page);
    albumArtist->setObjectName(QStringLiteral("libraryAlbumArtist"));
    QFont mid = albumArtist->font();
    mid.setPointSizeF(mid.pointSizeF() * 1.15);
    albumArtist->setFont(mid);
    albumMeta = new QLabel(page);
    albumMeta->setForegroundRole(QPalette::PlaceholderText);

    playButton = new QPushButton(QStringLiteral("Play"), page);
    playButton->setObjectName(QStringLiteral("libraryPlay"));
    playButton->setDefault(true);
    playNextButton = new QPushButton(QStringLiteral("Play Next"), page);
    addButton = new QPushButton(QStringLiteral("Add to Playlist"), page);
    connect(playButton, &QPushButton::clicked, this, [this] { emit playRequested(tracksOf({shownAlbum_}), 0); });
    connect(playNextButton, &QPushButton::clicked, this, [this] { emit playNextRequested(tracksOf({shownAlbum_})); });
    connect(addButton, &QPushButton::clicked, this, [this] { emit addRequested(tracksOf({shownAlbum_})); });

    auto* info = new QVBoxLayout;
    info->addStretch(1);
    info->addWidget(albumTitle);
    info->addWidget(albumArtist);
    info->addWidget(albumMeta);
    info->addSpacing(10);
    auto* buttons = new QHBoxLayout;
    buttons->addWidget(playButton);
    buttons->addWidget(playNextButton);
    buttons->addWidget(addButton);
    buttons->addStretch(1);
    info->addLayout(buttons);
    auto* top = new QHBoxLayout;
    top->setSpacing(20);
    top->addWidget(albumCover);
    top->addLayout(info, 1);

    trackList = new TrackTree(page);
    trackList->setObjectName(QStringLiteral("libraryTracks"));
    trackList->setRootIsDecorated(false);
    trackList->setUniformRowHeights(true);
    trackList->setSelectionMode(QAbstractItemView::ExtendedSelection);
    trackList->setDragEnabled(true);
    trackList->setDragDropMode(QAbstractItemView::DragOnly);
    trackList->setContextMenuPolicy(Qt::CustomContextMenu);
    trackList->setFrameShape(QFrame::NoFrame);
    trackList->setHeaderLabels({QStringLiteral("#"), QStringLiteral("Title"), QStringLiteral("Artist"), QStringLiteral("Time")});
    trackList->header()->setStretchLastSection(false);
    trackList->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    trackList->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    trackList->header()->setSectionResizeMode(2, QHeaderView::Interactive);
    trackList->header()->setSectionResizeMode(3, QHeaderView::Fixed);
    trackList->header()->resizeSection(3, trackList->fontMetrics().horizontalAdvance(QStringLiteral("00:00:00")) + 24);
    trackList->header()->resizeSection(2, 220);
    trackList->header()->setMinimumSectionSize(48);
    trackList->setAlternatingRowColors(true);
    trackList->setStyleSheet(QStringLiteral("QTreeView::item { padding: 5px 4px; }"));
    connect(trackList, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* item) {
        emit playRequested(tracksOf({shownAlbum_}), trackList->indexOfTopLevelItem(item));
    });
    connect(trackList, &QTreeWidget::customContextMenuRequested, this, &LibraryView::trackMenu);

    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 4, 16, 8);
    auto* backRow = new QHBoxLayout;
    backRow->addWidget(backButton);
    backRow->addStretch(1);
    layout->addLayout(backRow);
    layout->addLayout(top);
    layout->addSpacing(12);
    layout->addWidget(trackList, 1);
    return page;
}

// ---- prikaz -----------------------------------------------------------------------------------

void LibraryView::showMode(const QString& mode) {
    mode_ = mode == u"artists" || mode == u"genres" ? mode : QStringLiteral("albums");
    settings_->view = mode_;
    (mode_ == u"artists" ? artistsButton : mode_ == u"genres" ? genresButton : albumsButton)->setChecked(true);
    shownAlbum_ = -1;
    refresh();
    emit modeChanged(mode_);
}

void LibraryView::refresh() {
    const auto nextCatalog = library_->catalog();
    if (nextCatalog != catalog_) {
        catalog_ = nextCatalog;
        sortedAlbums_.clear();
    }
    const bool empty = !catalog_ || catalog_->empty();
    filter->setEnabled(!empty);
    sort->setEnabled(!empty);
    sort->setVisible(mode_ != u"artists" && shownAlbum_ < 0);
    updateSummary();
    if (empty) {
        const bool noFolders = library_->folders().isEmpty();
        emptyText->setText(noFolders ? QStringLiteral("<h2>Your library is empty</h2><p>Add the folder with your music, and "
                                                      "AudioWave sorts it into albums, artists and genres.</p>")
                                     : library_->scanning() ? QStringLiteral("<h2>Scanning your music…</h2>")
                                                            : QStringLiteral("<h2>No music found</h2><p>Your music folders "
                                                                             "have no audio files AudioWave can play.</p>"));
        addFolderButton->setVisible(!library_->scanning());
        pages->setCurrentWidget(emptyPage);
        return;
    }
    if (shownAlbum_ >= catalog_->albums().size()) shownAlbum_ = -1;
    const QString text = filter->text();
    if (mode_ == u"albums") {
        // Filtriranje zadržava redosled, pa ne sortiramo ponovo za svako slovo.
        if (sortedAlbums_.isEmpty() || cachedSort_ != settings_->albumSort) {
            cachedSort_ = settings_->albumSort;
            sortedAlbums_ = catalog_->sortAlbums(catalog_->allAlbums(), cachedSort_);
        }
        grid->albumModel()->setAlbums(catalog_, catalog_->filterAlbums(sortedAlbums_, text));
        returnPage_ = grid;
    } else {
        const QList<LibraryGroup>* groups = mode_ == u"artists" ? &catalog_->artists() : &catalog_->genres();
        const QString current = groupList->currentIndex().data(Qt::UserRole).toString();
        groupModel_->setGroups(catalog_, groups, catalog_->filterGroups(*groups, text));
        const int row = std::max(groupModel_->rowOf(current), 0);
        if (groupModel_->rowCount() > 0) groupList->setCurrentIndex(groupModel_->index(row));
        updateGroupAlbums();
        returnPage_ = pages->widget(1);
    }
    if (shownAlbum_ >= 0) {
        fillAlbumPage();
        pages->setCurrentWidget(albumPage);
    } else {
        pages->setCurrentWidget(returnPage_);
    }
}

void LibraryView::updateGroupAlbums() {
    if (!catalog_ || mode_ == u"albums") return;
    const QList<LibraryGroup>& groups = mode_ == u"artists" ? catalog_->artists() : catalog_->genres();
    const int g = groupModel_->groupAt(groupList->currentIndex().row());
    QList<int> albums = g >= 0 ? groups.at(g).albums : QList<int>();
    // Izvođač: albumi po godini; žanr: po izabranom redosledu.
    albums = catalog_->sortAlbums(catalog_->filterAlbums(albums, filter->text()),
                                  mode_ == u"artists" ? QStringLiteral("artist") : settings_->albumSort);
    groupGrid->albumModel()->setAlbums(catalog_, albums);
}

void LibraryView::selectGroup(const QString& name) {
    const int row = groupModel_->rowOf(name);
    if (row >= 0) groupList->setCurrentIndex(groupModel_->index(row));
}

void LibraryView::updateSummary() {
    if (!scanText_.isEmpty()) {
        summary->setText(scanText_);
        rescanButton->setEnabled(false);
        return;
    }
    rescanButton->setEnabled(!library_->folders().isEmpty());
    if (!catalog_ || catalog_->empty()) {
        summary->clear();
        return;
    }
    const qint64 minutes = catalog_->totalDurationMs() / 60'000;
    const QString length = minutes >= 60 ? QStringLiteral("%1 h").arg(minutes / 60) : QStringLiteral("%1 min").arg(minutes);
    summary->setText(plural(catalog_->albums().size(), "album", "albums") + QStringLiteral(" · ") +
                     plural(catalog_->tracks().size(), "track", "tracks") + QStringLiteral(" · ") + length);
}

void LibraryView::showAlbum(int album) {
    if (!catalog_ || album < 0 || album >= catalog_->albums().size()) return;
    if (pages->currentWidget() != albumPage) returnPage_ = pages->currentWidget();
    shownAlbum_ = album;
    fillAlbumPage();
    pages->setCurrentWidget(albumPage);
    sort->setVisible(false);
    trackList->setFocus();
}

void LibraryView::back() {
    shownAlbum_ = -1;
    pages->setCurrentWidget(returnPage_ ? returnPage_ : grid);
    sort->setVisible(mode_ != u"artists");
}

void LibraryView::fillAlbumPage() {
    const LibraryAlbum& a = catalog_->albums().at(shownAlbum_);
    albumTitle->setText(a.title);
    albumArtist->setText(a.artist);
    albumMeta->setText(albumMetaText(a));
    QImage image;
    if (covers_) {
        if (const auto hit = covers_->cached(a.coverPath)) image = *hit;
        else covers_->request(a.coverPath);
    }
    const qreal ratio = devicePixelRatioF();
    QPixmap pixmap(static_cast<int>(200 * ratio), static_cast<int>(200 * ratio));
    pixmap.fill(Qt::transparent);
    {
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        drawCover(&p, QRectF(0, 0, 200 * ratio, 200 * ratio), image, a, palette(), 12 * ratio);
    }
    pixmap.setDevicePixelRatio(ratio);
    albumCover->setPixmap(pixmap);

    trackList->clear();
    trackList->setColumnHidden(2, !a.compilation);
    for (int t : a.tracks) {
        const LibraryTrack& track = catalog_->tracks().at(t);
        auto* item = new QTreeWidgetItem(trackList);
        QString number = track.tags.trackNo ? QString::number(*track.tags.trackNo) : QString();
        if (track.tags.discNo && *track.tags.discNo > 1 && !number.isEmpty()) number = QStringLiteral("%1.%2").arg(*track.tags.discNo).arg(number);
        item->setText(0, number);
        item->setTextAlignment(0, Qt::AlignRight | Qt::AlignVCenter);
        item->setText(1, track.title());
        item->setText(2, track.tags.artist);
        item->setText(3, track.tags.durationMs ? formatMs(track.tags.durationMs) : QString());
        item->setTextAlignment(3, Qt::AlignRight | Qt::AlignVCenter);
        item->setData(0, Qt::UserRole, t);
        item->setToolTip(1, track.path);
    }
}

void LibraryView::onCover(const QString& uri, const QImage&) {
    if (shownAlbum_ >= 0 && catalog_ && catalog_->albums().at(shownAlbum_).coverPath == uri) fillAlbumPage();
}

void LibraryView::focusFilter() {
    filter->setFocus();
    filter->selectAll();
}

// ---- pesme za plejlistu -------------------------------------------------------------------------

TrackList LibraryView::tracksAt(const QList<int>& trackIndices) const {
    TrackList out;
    if (!catalog_) return out;
    for (int t : trackIndices) {
        const LibraryTrack& lt = catalog_->tracks().at(t);
        TrackPtr track = Track::fromUri(lt.path);
        applyTags(*track, lt.tags);
        out.append(track);
    }
    return out;
}

TrackList LibraryView::tracksOf(const QList<int>& albums) const {
    QList<int> indices;
    if (catalog_) {
        for (int a : albums) {
            if (a >= 0 && a < catalog_->albums().size()) indices += catalog_->albums().at(a).tracks;
        }
    }
    return tracksAt(indices);
}

// ---- meniji -------------------------------------------------------------------------------------

void LibraryView::albumMenu(const QList<int>& albums, const QPoint& globalPos) {
    if (albums.isEmpty()) return;
    QMenu menu(this);
    const TrackList tracks = tracksOf(albums);
    menu.addAction(QStringLiteral("Play"), this, [this, tracks] { emit playRequested(tracks, 0); });
    menu.addAction(QStringLiteral("Play Next"), this, [this, tracks] { emit playNextRequested(tracks); });
    menu.addAction(QStringLiteral("Add to Playlist"), this, [this, tracks] { emit addRequested(tracks); });
    menu.addAction(QStringLiteral("Edit Tags…"), this, [this, tracks] { emit editTagsRequested(tracks); });
    const QString name = albums.size() == 1 ? catalog_->albums().at(albums.first()).title : QStringLiteral("Albums");
    menu.addAction(QStringLiteral("New Playlist"), this, [this, name, tracks] { emit newPlaylistRequested(name, tracks); });
    menu.addSeparator();
    if (albums.size() == 1) {
        menu.addAction(QStringLiteral("Open Album"), this, [this, a = albums.first()] { showAlbum(a); });
        menu.addAction(QStringLiteral("Show in Folder"), this,
                       [this, path = catalog_->albums().at(albums.first()).coverPath] { emit showInFolderRequested(path); });
    }
    menu.exec(globalPos);
}

void LibraryView::trackMenu(const QPoint& pos) {
    if (!trackList->itemAt(pos) || shownAlbum_ < 0) return;
    QList<int> indices;
    for (QTreeWidgetItem* item : trackList->selectedItems()) indices.append(item->data(0, Qt::UserRole).toInt());
    std::sort(indices.begin(), indices.end(), [this](int a, int b) {
        const QList<int>& order = catalog_->albums().at(shownAlbum_).tracks;
        return order.indexOf(a) < order.indexOf(b);
    });
    const TrackList tracks = tracksAt(indices);
    const int start = trackList->indexOfTopLevelItem(trackList->itemAt(pos));
    QMenu menu(this);
    menu.addAction(QStringLiteral("Play From Here"), this, [this, start] { emit playRequested(tracksOf({shownAlbum_}), start); });
    menu.addAction(QStringLiteral("Play Next"), this, [this, tracks] { emit playNextRequested(tracks); });
    menu.addAction(QStringLiteral("Add to Playlist"), this, [this, tracks] { emit addRequested(tracks); });
    menu.addAction(QStringLiteral("Edit Tags…"), this, [this, tracks] { emit editTagsRequested(tracks); });
    menu.addSeparator();
    menu.addAction(QStringLiteral("Show in Folder"), this, [this, tracks] {
        if (!tracks.isEmpty()) emit showInFolderRequested(tracks.first()->uri);
    });
    menu.exec(trackList->viewport()->mapToGlobal(pos));
}

void LibraryView::keyPressEvent(QKeyEvent* event) {
    if ((event->key() == Qt::Key_Escape || event->key() == Qt::Key_Backspace) && pages->currentWidget() == albumPage) {
        back();
        return;
    }
    if (event->matches(QKeySequence::Find)) {
        focusFilter();
        return;
    }
    QWidget::keyPressEvent(event);
}

}  // namespace aw
