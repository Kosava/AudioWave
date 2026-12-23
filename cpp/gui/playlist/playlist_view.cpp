// cpp/gui/playlist/playlist_view.cpp
#include "playlist/playlist_view.h"

#include <algorithm>

#include <QDrag>
#include <QDragEnterEvent>
#include <QHeaderView>
#include <QItemSelection>
#include <QKeyEvent>
#include <QMenu>
#include <QPainter>
#include <QScrollBar>

namespace aw {

PlaylistView::PlaylistView(QWidget* parent) : QTableView(parent), columns_(defaultColumns()) {
    setObjectName(QStringLiteral("playlistView"));
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setDragEnabled(true);
    setAcceptDrops(true);
    setDropIndicatorShown(true);
    setDragDropOverwriteMode(false);
    setDragDropMode(QAbstractItemView::DragDrop);
    setDefaultDropAction(Qt::MoveAction);
    setAlternatingRowColors(true);
    setShowGrid(false);
    setWordWrap(false);
    setCornerButtonEnabled(false);
    setTextElideMode(Qt::ElideRight);
    setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setContextMenuPolicy(Qt::CustomContextMenu);
    setTabKeyNavigation(false);

    QHeaderView* rows = verticalHeader();
    rows->setVisible(false);
    rows->setSectionResizeMode(QHeaderView::Fixed);
    rows->setDefaultSectionSize(lineHeight(font()));
    compactDelegate_ = new CompactRowDelegate(this);

    QHeaderView* header = horizontalHeader();
    header->setHighlightSections(false);
    header->setSectionsClickable(true);
    header->setSectionsMovable(true);      // kolone se premeštaju prevlačenjem zaglavlja
    header->setStretchLastSection(true);   // poslednja vidljiva kolona popunjava širinu
    header->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    header->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(header, &QHeaderView::customContextMenuRequested, this, &PlaylistView::showHeaderMenu);
    connect(header, &QHeaderView::sectionMoved, this, [this] { onHeaderMoved(); });
    connect(header, &QHeaderView::sectionResized, this, &PlaylistView::onHeaderResized);

    resizeTimer_.setSingleShot(true);
    resizeTimer_.setInterval(300);
    connect(&resizeTimer_, &QTimer::timeout, this, [this] {
        rememberWidths();
        emit columnsChanged();
    });
}

// ---- model i kolone ---------------------------------------------------------------

PlaylistFilterModel* PlaylistView::rowsModel() const { return qobject_cast<PlaylistFilterModel*>(model()); }

PlaylistModel* PlaylistView::playlistModel() const {
    PlaylistFilterModel* rows = rowsModel();
    return rows != nullptr ? rows->source() : nullptr;
}

void PlaylistView::setModel(QAbstractItemModel* newModel) {
    // Novi model resetuje zaglavlje; raspored kolona je zajednički za sve tabove, pa se ponovo primenjuje.
    if (model() != nullptr) rememberWidths();
    applying_ = true;   // Qt pri tome sam menja širine; to nije korisnikova izmena
    QTableView::setModel(newModel);
    applying_ = false;
    if (newModel != nullptr) applyColumns();
}

std::pair<QList<Column>, ColumnWidths> PlaylistView::columnLayout() {
    rememberWidths();
    ColumnWidths widths;
    for (auto it = widths_.cbegin(); it != widths_.cend(); ++it) {
        if (columns_.contains(it.key())) widths.insert(it.key(), it.value());
    }
    return {columns_, widths};
}

void PlaylistView::setColumnLayout(const QList<Column>& columns, const std::optional<ColumnWidths>& widths) {
    QList<Column> ordered;
    for (Column c : columns) {
        if (!ordered.contains(c)) ordered.append(c);
    }
    if (!ordered.contains(Column::Title)) ordered.prepend(Column::Title);
    columns_ = ordered;
    if (widths) {
        widths_.clear();
        for (auto it = widths->cbegin(); it != widths->cend(); ++it) {
            if (it.value() >= 16) widths_.insert(it.key(), it.value());
        }
        titleAuto_ = !widths_.contains(Column::Title);
    }
    applyColumns();
}

int PlaylistView::lineHeight(const QFont& font) const {
    return QFontMetrics(font).height() + (compact_ ? 10 : 8);
}

void PlaylistView::setRadioStyle(const QColor& color, const QIcon& icon) {
    compactDelegate_->setRadioStyle(color, icon);
    viewport()->update();
}

void PlaylistView::setCompact(bool compact) {
    if (compact == compact_) return;
    if (compact) rememberWidths();   // širine kolona ostaju za raspored u kolonama
    compact_ = compact;
    setItemDelegateForColumn(static_cast<int>(Column::Title), compact ? compactDelegate_ : nullptr);
    horizontalHeader()->setVisible(!compact);
    verticalHeader()->setDefaultSectionSize(lineHeight(font()));
    applyColumns();
    viewport()->update();
}

int PlaylistView::defaultWidth(Column column) const {
    const QFontMetrics metrics = fontMetrics();
    auto ms = [&metrics](int n) { return metrics.horizontalAdvance(QString(n, u'M')); };
    switch (column) {
        case Column::Number: return metrics.horizontalAdvance(QStringLiteral("0000 [00]")) + 12;
        case Column::Title: return ms(22);
        case Column::Artist: return ms(13);
        case Column::Album:
        case Column::AlbumArtist: return ms(11);
        case Column::Duration: return metrics.horizontalAdvance(QStringLiteral("00:00:00")) + 16;
        case Column::Year: return metrics.horizontalAdvance(QStringLiteral("00000")) + 12;
        case Column::TrackNumber: return metrics.horizontalAdvance(QStringLiteral("Track")) + 16;
        case Column::Format: return metrics.horizontalAdvance(QStringLiteral("FLAC · 44.1 kHz")) + 12;
        case Column::Rating: return metrics.horizontalAdvance(QStringLiteral("★★★★★")) + 18;
        case Column::Plays: return ms(6);
        case Column::LastPlayed: return metrics.horizontalAdvance(QStringLiteral("2000-12-31 23:59")) + 20;
        case Column::Path: return ms(16);
        default: return ms(8);
    }
}

void PlaylistView::applyColumns() {
    QHeaderView* header = horizontalHeader();
    if (header->count() == 0) return;
    applying_ = true;
    if (compact_) {
        // Jedan red: samo kolona naslova (crta je CompactRowDelegate), preko cele širine.
        for (Column c : allColumns()) header->setSectionHidden(static_cast<int>(c), c != Column::Title);
        header->setSectionResizeMode(QHeaderView::Interactive);
        header->resizeSection(static_cast<int>(Column::Title), viewport()->width());
        applying_ = false;
        return;
    }
    header->setSectionResizeMode(QHeaderView::Interactive);
    QList<Column> order = columns_;
    for (Column c : allColumns()) {
        if (!order.contains(c)) order.append(c);
    }
    for (int visual = 0; visual < order.size(); ++visual) {
        header->moveSection(header->visualIndex(static_cast<int>(order.at(visual))), visual);
    }
    for (Column c : allColumns()) {
        const int logical = static_cast<int>(c);
        header->setSectionHidden(logical, !columns_.contains(c));
        header->resizeSection(logical, widths_.value(c, defaultWidth(c)));
    }
    applying_ = false;
    fitTitle();
}

void PlaylistView::fitTitle() {
    // Naslov dobija sav prostor koji ostale kolone ne koriste (dok korisnik sam ne podesi širine).
    if (compact_) {
        applying_ = true;
        horizontalHeader()->resizeSection(static_cast<int>(Column::Title), viewport()->width());
        applying_ = false;
        return;
    }
    if (!titleAuto_ || columns_.isEmpty() || columns_.last() == Column::Title) return;
    QHeaderView* header = horizontalHeader();
    if (header->count() == 0) return;
    const Column last = columns_.last();
    int others = 0;
    for (Column c : columns_) {
        if (c != Column::Title && c != last) others += header->sectionSize(static_cast<int>(c));
    }
    const int width = viewport()->width() - others - defaultWidth(last);
    applying_ = true;
    header->resizeSection(static_cast<int>(Column::Title), std::max(width, defaultWidth(Column::Title)));
    applying_ = false;
}

void PlaylistView::resizeEvent(QResizeEvent* event) {
    QTableView::resizeEvent(event);
    fitTitle();
}

void PlaylistView::rememberWidths() {
    QHeaderView* header = horizontalHeader();
    if (compact_ || header->count() == 0 || columns_.isEmpty()) return;
    const Column last = columns_.last();
    for (Column c : columns_) {
        // Poslednja se rasteže do ivice prozora, a automatski naslov prati prozor: te širine ne znače ništa.
        if (c != last && !(c == Column::Title && titleAuto_)) widths_.insert(c, header->sectionSize(static_cast<int>(c)));
    }
}

void PlaylistView::onHeaderMoved() {
    // Korisnik je prevukao kolonu: novi redosled vidljivih kolona.
    if (applying_ || compact_) return;
    QHeaderView* header = horizontalHeader();
    rememberWidths();
    QList<Column> visible;
    for (Column c : allColumns()) {
        if (!header->isSectionHidden(static_cast<int>(c))) visible.append(c);
    }
    std::sort(visible.begin(), visible.end(), [header](Column a, Column b) {
        return header->visualIndex(static_cast<int>(a)) < header->visualIndex(static_cast<int>(b));
    });
    columns_ = visible;
    emit columnsChanged();
}

void PlaylistView::onHeaderResized(int logical, int oldSize, int newSize) {
    const auto column = static_cast<Column>(logical);
    if (applying_ || compact_ || oldSize == 0 || newSize == 0 || !columns_.contains(column)) return;   // sakrivanje/prikazivanje
    if (column == columns_.last()) return;   // poslednju kolonu rasteže Qt sam, prema širini prozora
    titleAuto_ = false;                      // korisnik je sam pomerio ivicu: od sada važe njegove širine
    resizeTimer_.start();
}

void PlaylistView::resetColumns() {
    widths_.clear();
    titleAuto_ = true;
    setColumnLayout(defaultColumns());
    emit columnsChanged();
}

QMenu* PlaylistView::buildHeaderMenu() {
    QHeaderView* header = horizontalHeader();
    auto* menu = new QMenu(this);
    for (Column c : allColumns()) {
        QAction* action = menu->addAction(columnHeader(c));
        action->setCheckable(true);
        action->setChecked(!header->isSectionHidden(static_cast<int>(c)));
        action->setEnabled(c != Column::Title);   // naslov uvek ostaje
        action->setData(static_cast<int>(c));
        connect(action, &QAction::toggled, this, [this, c](bool on) { setColumnVisible(c, on); });
    }
    menu->addSeparator();
    connect(menu->addAction(QStringLiteral("Fit Columns to Content")), &QAction::triggered, this, &PlaylistView::fitColumns);
    connect(menu->addAction(QStringLiteral("Reset Columns")), &QAction::triggered, this, &PlaylistView::resetColumns);
    if (preferencesAction_) menu->addAction(preferencesAction_);
    return menu;
}

void PlaylistView::showHeaderMenu(const QPoint& pos) {
    QMenu* menu = buildHeaderMenu();
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->popup(horizontalHeader()->mapToGlobal(pos));
}

void PlaylistView::setColumnVisible(Column column, bool visible) {
    if (column == Column::Title || columns_.contains(column) == visible) return;
    rememberWidths();
    QList<Column> columns = columns_;
    columns.removeAll(column);
    if (visible) columns.append(column);
    setColumnLayout(columns);
    emit columnsChanged();
}

void PlaylistView::fitColumns() {
    titleAuto_ = false;
    for (Column c : columns_) resizeColumnToContents(static_cast<int>(c));
    rememberWidths();
    emit columnsChanged();
}

// ---- selekcija ----------------------------------------------------------------------

QList<int> PlaylistView::selectedEntryIds() const {
    PlaylistFilterModel* rows = rowsModel();
    QItemSelectionModel* selection = selectionModel();
    if (rows == nullptr || selection == nullptr) return {};
    QList<std::pair<int, int>> present;   // (red u plejlisti, entryId)
    for (const QModelIndex& index : selection->selectedRows()) {
        if (const PlaylistEntry* entry = rows->entryAt(index.row())) {
            present.append({rows->source()->rowOf(entry->entryId), entry->entryId});
        }
    }
    std::sort(present.begin(), present.end());
    QList<int> ids;
    ids.reserve(present.size());
    for (const auto& [row, id] : present) ids.append(id);
    return ids;
}

std::optional<int> PlaylistView::currentEntryId() const {
    PlaylistFilterModel* rows = rowsModel();
    if (rows == nullptr) return std::nullopt;
    const PlaylistEntry* entry = rows->entryAt(currentIndex().row());
    return entry != nullptr ? std::optional<int>(entry->entryId) : std::nullopt;
}

void PlaylistView::selectEntries(const QSet<int>& entryIds, bool scroll) {
    PlaylistFilterModel* rows = rowsModel();
    QItemSelectionModel* selectionModel_ = selectionModel();
    if (rows == nullptr || selectionModel_ == nullptr) return;
    QList<int> viewRows;
    for (int id : entryIds) {
        const int row = rows->viewRowOf(id);
        if (row >= 0) viewRows.append(row);
    }
    std::sort(viewRows.begin(), viewRows.end());
    QItemSelection selection;
    const int lastColumn = rows->columnCount() - 1;
    // Uzastopni redovi idu kao jedan opseg (brzo i za 50 000 selektovanih).
    for (qsizetype i = 0; i < viewRows.size();) {
        qsizetype j = i;
        while (j + 1 < viewRows.size() && viewRows.at(j + 1) == viewRows.at(j) + 1) ++j;
        selection.select(rows->index(viewRows.at(i), 0), rows->index(viewRows.at(j), lastColumn));
        i = j + 1;
    }
    selectionModel_->select(selection, QItemSelectionModel::ClearAndSelect);
    if (!viewRows.isEmpty()) {
        const QModelIndex first = rows->index(viewRows.first(), static_cast<int>(Column::Title));
        selectionModel_->setCurrentIndex(first, QItemSelectionModel::NoUpdate);
        if (scroll) scrollTo(first);
    }
}

void PlaylistView::scrollToEntry(int entryId) {
    PlaylistFilterModel* rows = rowsModel();
    if (rows == nullptr) return;
    const int row = rows->viewRowOf(entryId);
    if (row >= 0) scrollTo(rows->index(row, static_cast<int>(Column::Title)), QAbstractItemView::EnsureVisible);
}

void PlaylistView::setListFont(const QFont& font) {
    setFont(font);
    verticalHeader()->setDefaultSectionSize(lineHeight(font));
}

void PlaylistView::selectRow(int row) {
    PlaylistFilterModel* rows = rowsModel();
    if (rows == nullptr || rows->rowCount() == 0) return;
    if (const PlaylistEntry* entry = rows->entryAt(std::clamp(row, 0, rows->rowCount() - 1))) {
        selectEntries({entry->entryId});
    }
}

void PlaylistView::restoreSelection(const PlaylistChange& change) {
    const bool onlyInserted = std::all_of(change.ops.cbegin(), change.ops.cend(), [](const ChangeOp& op) {
        return std::holds_alternative<RowsInserted>(op);
    });
    if (change.reason == ChangeReason::Do && onlyInserted) return;
    if (!change.selection.isEmpty()) {
        selectEntries(change.selection);
        return;
    }
    const bool removed = std::any_of(change.ops.cbegin(), change.ops.cend(), [](const ChangeOp& op) {
        return std::holds_alternative<RowsRemoved>(op);
    });
    if (removed && change.reason != ChangeReason::Undo && removalRow_) selectRow(*removalRow_);
}

void PlaylistView::rememberRemovalRow() {
    removalRow_.reset();
    if (selectionModel() == nullptr) return;
    for (const QModelIndex& index : selectionModel()->selectedRows()) {
        if (!removalRow_ || index.row() < *removalRow_) removalRow_ = index.row();
    }
}

// ---- prevlačenje ----------------------------------------------------------------------

void PlaylistView::startDrag(Qt::DropActions) {
    PlaylistModel* source = playlistModel();
    const QList<int> ids = selectedEntryIds();
    if (source == nullptr || ids.isEmpty()) return;
    auto* drag = new QDrag(this);
    drag->setMimeData(encodeEntries(source->playlist()->id(), ids));   // samo vidljive, selektovane stavke
    drag->exec(Qt::MoveAction | Qt::CopyAction, Qt::MoveAction);
}

bool PlaylistView::accepts(const QMimeData* mime) const {
    if (mime == nullptr) return false;
    if (decodeEntries(mime) || decodeTracks(mime)) return true;
    if (!mime->hasUrls()) return false;
    const QList<QUrl> urls = mime->urls();
    return std::any_of(urls.cbegin(), urls.cend(), [](const QUrl& u) { return !urlToSource(u).isEmpty(); });
}

Qt::DropAction PlaylistView::dropAction(const QMimeData* mime, Qt::KeyboardModifiers modifiers) const {
    const auto dragged = decodeEntries(mime);
    PlaylistModel* source = playlistModel();
    const bool internal = dragged && source != nullptr && dragged->playlistId == source->playlist()->id();
    if (internal && !(modifiers & Qt::ControlModifier)) return Qt::MoveAction;
    if (dragged && !internal && (modifiers & Qt::ShiftModifier)) return Qt::MoveAction;   // iz druge: Shift premešta
    return Qt::CopyAction;
}

void PlaylistView::dragEnterEvent(QDragEnterEvent* event) {
    if (!accepts(event->mimeData())) {
        event->ignore();
        return;
    }
    QTableView::dragEnterEvent(event);
    event->setDropAction(dropAction(event->mimeData(), event->modifiers()));
    event->accept();
}

void PlaylistView::dragMoveEvent(QDragMoveEvent* event) {
    if (!accepts(event->mimeData())) {
        event->ignore();
        return;
    }
    QTableView::dragMoveEvent(event);   // linija pozicije i automatski skrol
    event->setDropAction(dropAction(event->mimeData(), event->modifiers()));
    event->accept();
}

BeforeId PlaylistView::dropTarget(const QPointF& pos) const {
    PlaylistFilterModel* rows = rowsModel();
    if (rows == nullptr) return std::nullopt;
    int row = rowAt(static_cast<int>(pos.y()));
    if (row < 0) {
        row = rows->rowCount();
    } else {
        const int top = rowViewportPosition(row);   // ne zavisi od toga koje su kolone vidljive
        if (pos.y() >= top + rowHeight(row) / 2.0) ++row;
    }
    return rows->beforeIdForViewRow(row);
}

void PlaylistView::dropEvent(QDropEvent* event) {
    QTableView::dropEvent(event);   // gasi automatski skrol i liniju; model sam ne prihvata spuštanje
    const QMimeData* mime = event->mimeData();
    if (!accepts(mime)) {
        event->ignore();
        return;
    }
    const BeforeId before = dropTarget(event->position());
    const Qt::DropAction action = dropAction(mime, event->modifiers());
    if (const auto dragged = decodeEntries(mime)) {
        emit entriesDropped(dragged->playlistId, dragged->entryIds, before, action == Qt::CopyAction);
    } else if (const auto tracks = decodeTracks(mime)) {
        emit tracksDropped(*tracks, before);
    } else {
        QStringList sources;
        for (const QUrl& url : mime->urls()) {
            const QString source = urlToSource(url);
            if (!source.isEmpty()) sources.append(source);
        }
        emit sourcesDropped(sources, before);
    }
    event->setDropAction(action);
    event->accept();
}

// ---- tastatura i miš ------------------------------------------------------------------

void PlaylistView::keyPressEvent(QKeyEvent* event) {
    const int key = event->key();
    const Qt::KeyboardModifiers modifiers = event->modifiers() & ~Qt::KeypadModifier;
    if (key == Qt::Key_Delete && modifiers == Qt::NoModifier) {
        emit removeRequested();
        return;
    }
    if (key == Qt::Key_Return || key == Qt::Key_Enter) {
        if (const auto id = currentEntryId()) emit entryActivated(*id);
        return;
    }
    if (modifiers == Qt::AltModifier && (key == Qt::Key_Up || key == Qt::Key_Down)) {
        emit moveRequested(key == Qt::Key_Up ? -1 : 1);
        return;
    }
    QTableView::keyPressEvent(event);
}

void PlaylistView::mousePressEvent(QMouseEvent* event) {
    const auto index = indexAt(event->position().toPoint());
    if (event->button() == Qt::LeftButton && index.column() == static_cast<int>(Column::Rating)) {
        const int x = event->position().toPoint().x() - visualRect(index).left() - 3;
        const int width = std::max(1, fontMetrics().horizontalAdvance(QStringLiteral("★")));
        const int rating = std::clamp(x / width + 1, 1, 5);
        emit ratingRequested(index.data(kEntryIdRole).toInt(), rating);
        event->accept();
        return;
    }
    QTableView::mousePressEvent(event);
}

void PlaylistView::mouseDoubleClickEvent(QMouseEvent* event) {
    // Direktno umesto preko `doubleClicked`, koji zavisi od stanja prethodnog pritiska
    // (pri uključenom prevlačenju ume da izostane).
    if (event->button() == Qt::LeftButton) {
        PlaylistFilterModel* rows = rowsModel();
        const QModelIndex index = indexAt(event->position().toPoint());
        if (index.column() == static_cast<int>(Column::Rating)) return;
        const PlaylistEntry* entry = rows != nullptr && index.isValid() ? rows->entryAt(index.row()) : nullptr;
        if (entry != nullptr) {
            emit entryActivated(entry->entryId);
            event->accept();
            return;
        }
    }
    QTableView::mouseDoubleClickEvent(event);
}

void PlaylistView::paintEvent(QPaintEvent* event) {
    QTableView::paintEvent(event);
    PlaylistFilterModel* rows = rowsModel();
    if (rows != nullptr && rows->rowCount() == 0) {
        const QString hint = rows->filtered() ? QStringLiteral("No matches") : kEmptyPlaylistHint;
        QPainter painter(viewport());
        painter.setPen(palette().color(QPalette::PlaceholderText));
        painter.drawText(viewport()->rect(), Qt::AlignCenter, hint);
    }
}

QUuid PlaylistView::playlistId() const {
    PlaylistModel* source = playlistModel();
    return source != nullptr ? source->playlist()->id() : QUuid();
}

}  // namespace aw
