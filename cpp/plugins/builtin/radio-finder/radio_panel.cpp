// cpp/plugins/builtin/radio-finder/radio_panel.cpp
#include "radio-finder/radio_panel.h"

#include <algorithm>

#include <QAction>
#include <QClipboard>
#include <QComboBox>
#include <QDesktopServices>
#include <QDrag>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QFileDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QPushButton>
#include <QSet>
#include <QStandardItemModel>
#include <QTabBar>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

namespace aw::builtin {

namespace {

const QStringList& columnTitles() {
    static const QStringList titles{QStringLiteral("Station"), QStringLiteral("Country"), QStringLiteral("Genre"),
                                    QStringLiteral("Format"), QStringLiteral("Votes")};
    return titles;
}

bool numericColumn(int column) {
    return column == 3 || column == 4;   // Format (bitrate) i Votes
}

}  // namespace

// ---- lista -----------------------------------------------------------------------------------

ResultsView::ResultsView(DragData dragData, QWidget* parent) : QTreeView(parent), dragData_(std::move(dragData)) {}

void ResultsView::resizeEvent(QResizeEvent* event) {
    QTreeView::resizeEvent(event);
    if (!model() || model()->columnCount() < 5) return;
    // Prvo ostavljamo prostor za naziv i zemlju. Pragovi prate veličinu fonta.
    const int unit = fontMetrics().averageCharWidth();
    const int available = viewport()->width();
    setColumnHidden(4, available < 67 * unit + 120);
    setColumnHidden(2, available < 60 * unit + 96);
    setColumnHidden(3, available < 44 * unit + 72);
}

QList<Station> ResultsView::selectedStations() const {
    QList<Station> stations;
    if (selectionModel() == nullptr || model() == nullptr) return stations;
    QList<int> rows;
    for (const QModelIndex& index : selectionModel()->selectedRows(0)) rows.append(index.row());
    std::sort(rows.begin(), rows.end());
    rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
    for (int row : rows) {
        const QVariant data = model()->index(row, 0).data(kStationRole);
        if (data.canConvert<Station>()) stations.append(data.value<Station>());
    }
    return stations;
}

void ResultsView::startDrag(Qt::DropActions) {
    const QList<Station> stations = selectedStations();
    if (stations.isEmpty() || !dragData_) return;
    auto* drag = new QDrag(this);
    drag->setMimeData(dragData_(stations));
    const QModelIndex current = currentIndex();
    if (current.isValid()) drag->setPixmap(viewport()->grab(visualRect(current.siblingAtColumn(0))));
    drag->exec(Qt::CopyAction, Qt::CopyAction);
}

void ResultsView::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        const QVariant data = currentIndex().siblingAtColumn(0).data(kStationRole);
        if (data.canConvert<Station>()) {
            emit stationActivated(data.value<Station>());
            return;
        }
    }
    QTreeView::keyPressEvent(event);
}

// ---- panel -----------------------------------------------------------------------------------

RadioFinderPanel::RadioFinderPanel(RadioBrowserClient* client, Favorites* favorites, FaviconLoader* favicons,
                                   IconFor icon, std::function<bool()> hideBroken, ResultsView::DragData dragData,
                                   QWidget* parent)
    : QWidget(parent),
      client_(client),
      favorites_(favorites),
      favicons_(favicons),
      icon_(std::move(icon)),
      hideBroken_(std::move(hideBroken)) {
    setObjectName(QStringLiteral("radioFinder"));

    search = new QLineEdit(this);
    search->setObjectName(QStringLiteral("radioSearch"));
    search->setPlaceholderText(QStringLiteral("Search stations…"));
    search->setClearButtonEnabled(true);
    searchIcon_ = search->addAction(QIcon(), QLineEdit::LeadingPosition);
    country = new QComboBox(this);
    country->setObjectName(QStringLiteral("radioCountry"));
    country->addItem(QStringLiteral("All countries"), QString());
    country->setToolTip(QStringLiteral("Country"));
    genre = new QComboBox(this);
    genre->setObjectName(QStringLiteral("radioGenre"));
    genre->setEditable(true);
    genre->setInsertPolicy(QComboBox::NoInsert);
    genre->lineEdit()->setPlaceholderText(QStringLiteral("Any genre"));
    genre->addItem(QString(), QString());
    genre->setToolTip(QStringLiteral("Genre (tag): pick one or type your own"));
    codec = new QComboBox(this);
    codec->setObjectName(QStringLiteral("radioCodec"));
    for (const char* name : {"", "MP3", "AAC", "AAC+", "OGG", "OPUS", "FLAC"}) {
        const QString value = QString::fromLatin1(name);
        codec->addItem(value.isEmpty() ? QStringLiteral("Any format") : value, value);
    }
    sort = new QComboBox(this);
    sort->setObjectName(QStringLiteral("radioSort"));
    sort->addItem(QStringLiteral("Popular"), QStringLiteral("votes"));
    sort->addItem(QStringLiteral("Most played"), QStringLiteral("clicks"));
    sort->addItem(QStringLiteral("Name"), QStringLiteral("name"));
    sort->addItem(QStringLiteral("Bitrate"), QStringLiteral("bitrate"));
    for (QComboBox* combo : {country, genre, codec, sort}) {
        combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        combo->setMinimumContentsLength(6);
    }

    tabs = new QTabBar(this);
    tabs->setObjectName(QStringLiteral("radioTabs"));
    tabs->setDocumentMode(true);
    tabs->setDrawBase(false);
    tabs->addTab(QStringLiteral("Search"));
    tabs->addTab(QStringLiteral("Favorites"));

    model = new QStandardItemModel(0, static_cast<int>(columnTitles().size()), this);
    model->setHorizontalHeaderLabels(columnTitles());
    view = new ResultsView(std::move(dragData), this);
    view->setObjectName(QStringLiteral("radioResults"));
    view->setModel(model);
    view->setRootIsDecorated(false);
    view->setUniformRowHeights(true);
    view->setAlternatingRowColors(true);
    view->setEditTriggers(QAbstractItemView::NoEditTriggers);
    view->setSelectionBehavior(QAbstractItemView::SelectRows);
    view->setSelectionMode(QAbstractItemView::ExtendedSelection);
    view->setDragEnabled(true);
    view->setDragDropMode(QAbstractItemView::DragOnly);
    view->setToolTip(QStringLiteral("Double-click to play, or drag stations into a playlist"));
    view->setIconSize(QSize(20, 20));
    view->setContextMenuPolicy(Qt::CustomContextMenu);
    // Kolone se šire mišem (dvoklik na ivicu = po sadržaju); klik na zaglavlje sortira prikazane stanice.
    QHeaderView* header = view->header();
    header->setStretchLastSection(true);
    header->setSectionResizeMode(QHeaderView::Interactive);
    header->setSectionsClickable(true);
    header->setSortIndicatorShown(false);
    connect(header, &QHeaderView::sectionClicked, this, &RadioFinderPanel::onHeaderClicked);
    connect(header, &QHeaderView::sectionHandleDoubleClicked, view, &QTreeView::resizeColumnToContents);
    const int chars[] = {26, 8, 16, 10, 7};
    for (int column = 0; column < 5; ++column) header->resizeSection(column, fontMetrics().averageCharWidth() * chars[column] + 24);
    model->setSortRole(kStationSortRole);

    status = new QLabel(this);
    status->setObjectName(QStringLiteral("radioStatus"));
    status->setWordWrap(true);
    status->setForegroundRole(QPalette::PlaceholderText);
    retryButton = new QPushButton(QStringLiteral("Retry"), this);
    moreButton = new QPushButton(QStringLiteral("Load More"), this);
    playButton = new QToolButton(this);
    playButton->setObjectName(QStringLiteral("radioPlay"));
    playButton->setToolTip(QStringLiteral("Play (Enter)"));
    addButton = new QToolButton(this);
    addButton->setObjectName(QStringLiteral("radioAdd"));
    addButton->setToolTip(QStringLiteral("Add to the playlist you are viewing"));
    favoriteButton = new QToolButton(this);
    favoriteButton->setObjectName(QStringLiteral("radioFavorite"));
    favoriteButton->setCheckable(true);
    for (QToolButton* button : {playButton, addButton, favoriteButton}) {
        button->setAutoRaise(true);
        button->setIconSize(QSize(18, 18));
    }

    auto* filterLayout = new QHBoxLayout;
    filterLayout->setSpacing(4);
    filterLayout->addWidget(country, 3);
    filterLayout->addWidget(genre, 3);
    filterLayout->addWidget(codec, 2);
    filterLayout->addWidget(sort, 2);
    filters = new QWidget(this);
    filters->setLayout(filterLayout);
    filterLayout->setContentsMargins(0, 0, 0, 0);

    auto* actions = new QHBoxLayout;
    actions->setSpacing(2);
    actions->addWidget(playButton);
    actions->addWidget(addButton);
    actions->addWidget(favoriteButton);
    auto* transfer = new QToolButton(this);
    transfer->setText(QStringLiteral("⋯"));
    transfer->setToolTip(QStringLiteral("Import or export radio favorites"));
    transfer->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(transfer);
    transfer->setMenu(menu);
    actions->addWidget(transfer);
    menu->addAction(QStringLiteral("Import favorites…"), this, [this] {
        const auto path = QFileDialog::getOpenFileName(this, QStringLiteral("Import favorites"), {}, QStringLiteral("JSON (*.json)"));
        if (path.isEmpty()) return;
        try {
            const int count = favorites_->importFile(path);
            updateTabTitles();
            if (tabs->currentIndex() == kFavoritesTab) showFavorites();
            updateButtons();
            setStatus(QStringLiteral("Imported %1 stations").arg(count));
        } catch (const std::exception& e) { setStatus(QString::fromUtf8(e.what()), true); }
    });
    menu->addAction(QStringLiteral("Export favorites…"), this, [this] {
        const auto path = QFileDialog::getSaveFileName(this, QStringLiteral("Export favorites"), QStringLiteral("favorites.json"), QStringLiteral("JSON (*.json)"));
        if (path.isEmpty()) return;
        try {
            favorites_->exportFile(path);
            setStatus(QStringLiteral("Exported %1 stations").arg(favorites_->size()));
        } catch (const std::exception& e) { setStatus(QString::fromUtf8(e.what()), true); }
    });
    actions->addSpacing(6);
    actions->addWidget(status, 1);
    actions->addWidget(retryButton);
    actions->addWidget(moreButton);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(6);
    layout->addWidget(search);
    layout->addWidget(filters);
    layout->addWidget(tabs);
    layout->addWidget(view, 1);
    layout->addLayout(actions);

    timer_ = new QTimer(this);
    timer_->setSingleShot(true);
    timer_->setInterval(kRadioSearchDelayMs);
    connect(timer_, &QTimer::timeout, this, &RadioFinderPanel::runSearch);
    connect(search, &QLineEdit::textChanged, this, &RadioFinderPanel::onTextChanged);
    connect(search, &QLineEdit::returnPressed, this, &RadioFinderPanel::onReturn);
    for (QComboBox* combo : {country, codec, sort}) {
        connect(combo, &QComboBox::currentIndexChanged, this, [this] { runSearch(); });
    }
    connect(genre, &QComboBox::activated, this, [this] { runSearch(); });
    connect(genre->lineEdit(), &QLineEdit::returnPressed, this, &RadioFinderPanel::runSearch);
    connect(tabs, &QTabBar::currentChanged, this, [this] { showMode(); });
    connect(view, &QAbstractItemView::doubleClicked, this, [this](const QModelIndex& index) {
        const QVariant data = index.siblingAtColumn(0).data(kStationRole);
        if (data.canConvert<Station>()) emit playRequested(data.value<Station>());
    });
    connect(view, &ResultsView::stationActivated, this, &RadioFinderPanel::playRequested);
    connect(view, &QWidget::customContextMenuRequested, this, &RadioFinderPanel::contextMenu);
    connect(view->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] { updateButtons(); });
    connect(playButton, &QToolButton::clicked, this, [this] { withSelected([this](const Station& s) { emit playRequested(s); }); });
    connect(addButton, &QToolButton::clicked, this, [this] { withSelected([this](const Station& s) { emit addRequested(s); }); });
    connect(favoriteButton, &QToolButton::clicked, this,
            [this] { withSelected([this](const Station& s) { toggleFavorite(s); }); });
    connect(retryButton, &QPushButton::clicked, this, &RadioFinderPanel::retry);
    connect(moreButton, &QPushButton::clicked, this, &RadioFinderPanel::loadMore);
    connect(client_, &RadioBrowserClient::stationsReady, this, &RadioFinderPanel::onStations);
    connect(client_, &RadioBrowserClient::countriesReady, this, &RadioFinderPanel::onCountries);
    connect(client_, &RadioBrowserClient::tagsReady, this, &RadioFinderPanel::onTags);
    connect(client_, &RadioBrowserClient::failed, this, &RadioFinderPanel::onFailed);
    connect(favicons_, &FaviconLoader::iconReady, this, &RadioFinderPanel::onIcon);

    refreshIcons();
    retryButton->hide();
    moreButton->hide();
    updateTabTitles();
    updateButtons();
    status->setText(QStringLiteral("Search internet radio stations from radio-browser.info"));
}

// ---- javno -----------------------------------------------------------------------------------

void RadioFinderPanel::ensureLoaded() {
    if (loaded_) return;
    loaded_ = true;
    client_->loadCountries();
    client_->loadTags();
    runSearch();
}

void RadioFinderPanel::focusSearch() {
    search->setFocus(Qt::ShortcutFocusReason);
    search->selectAll();
}

void RadioFinderPanel::refreshIcons() {
    playButton->setIcon(icon_(QStringLiteral("play")));
    addButton->setIcon(icon_(QStringLiteral("plus")));
    searchIcon_->setIcon(icon_(QStringLiteral("search")));
    for (int row = 0; row < model->rowCount(); ++row) {   // stanice bez logotipa dobijaju ikonu u boji nove teme
        QStandardItem* item = model->item(row, 0);
        const Station station = item->data(kStationRole).value<Station>();
        if (favicons_->icon(station.favicon).isNull()) item->setIcon(icon_(QStringLiteral("radio")));
    }
    updateButtons();
}

void RadioFinderPanel::setPlaying(const QString& url) {
    playingUrl_ = url;
    for (int row = 0; row < model->rowCount(); ++row) {
        const QVariant data = model->item(row, 0)->data(kStationRole);
        QFont font = view->font();
        font.setBold(data.canConvert<Station>() && data.value<Station>().url == url);
        for (int column = 0; column < model->columnCount(); ++column) model->item(row, column)->setFont(font);
    }
}

std::optional<Station> RadioFinderPanel::selectedStation() const {
    const QModelIndex index = view->currentIndex();
    if (!index.isValid() || !view->selectionModel()->isRowSelected(index.row(), QModelIndex())) return std::nullopt;
    const QVariant data = index.siblingAtColumn(0).data(kStationRole);
    if (!data.canConvert<Station>()) return std::nullopt;
    return data.value<Station>();
}

SearchQuery RadioFinderPanel::currentQuery() const {
    SearchQuery query;
    query.name = search->text().trimmed();
    query.tag = genre->currentText().trimmed();
    query.countrycode = country->currentData().toString();
    query.codec = codec->currentData().toString();
    query.order = sort->currentData().toString().isEmpty() ? QStringLiteral("votes") : sort->currentData().toString();
    query.hideBroken = hideBroken_ ? hideBroken_() : true;
    return query;
}

void RadioFinderPanel::runSearch() {
    timer_->stop();
    if (tabs->currentIndex() == kFavoritesTab) {
        showFavorites();
        return;
    }
    loaded_ = true;
    query_ = currentQuery();
    results_.clear();
    favicons_->clearQueue();
    setStatus(QStringLiteral("Searching…"));
    retryButton->hide();
    moreButton->hide();
    client_->search(*query_);
}

void RadioFinderPanel::loadMore() {
    if (!query_) return;
    query_->offset += query_->limit;
    moreButton->setEnabled(false);
    setStatus(QStringLiteral("Loading more…"));
    client_->search(*query_);
}

void RadioFinderPanel::toggleFavorite(const Station& station) {
    if (favorites_->contains(station)) {
        favorites_->remove(station);
    } else {
        favorites_->add(station);
    }
    updateTabTitles();
    if (tabs->currentIndex() == kFavoritesTab) showFavorites();
    updateButtons();
}

QStringList RadioFinderPanel::names() const {
    QStringList out;
    for (int row = 0; row < model->rowCount(); ++row) out.append(model->item(row, 0)->text());
    return out;
}

Station RadioFinderPanel::stationAt(int row) const {
    return model->item(row, 0)->data(kStationRole).value<Station>();
}

// ---- prikaz ----------------------------------------------------------------------------------

void RadioFinderPanel::setStatus(const QString& text, bool error) {
    error_ = error;
    status->setText(text);
    // BrightText je u temama boja greške.
    status->setForegroundRole(error ? QPalette::BrightText : QPalette::PlaceholderText);
}

void RadioFinderPanel::updateTabTitles() {
    const int count = favorites_->size();
    tabs->setTabText(kFavoritesTab, count > 0 ? QStringLiteral("Favorites (%1)").arg(count) : QStringLiteral("Favorites"));
}

void RadioFinderPanel::updateButtons() {
    const std::optional<Station> station = selectedStation();
    for (QToolButton* button : {playButton, addButton, favoriteButton}) button->setEnabled(station.has_value());
    const bool favorite = station && favorites_->contains(*station);
    favoriteButton->setChecked(favorite);
    favoriteButton->setIcon(icon_(favorite ? QStringLiteral("star-filled") : QStringLiteral("star")));
    favoriteButton->setToolTip(favorite ? QStringLiteral("Remove from Favorites") : QStringLiteral("Add to Favorites"));
}

void RadioFinderPanel::showMode() {
    const bool favorites = tabs->currentIndex() == kFavoritesTab;
    filters->setEnabled(!favorites);   // ostaju na mestu, da se širina panela ne menja
    search->setPlaceholderText(favorites ? QStringLiteral("Filter favorites…") : QStringLiteral("Search stations…"));
    if (favorites) {
        showFavorites();
    } else {
        fill(results_);
        updateSearchStatus();
    }
}

void RadioFinderPanel::showFavorites() {
    const QString needle = search->text().trimmed().toCaseFolded();
    QList<Station> stations;
    for (const Station& s : favorites_->stations()) {
        if (needle.isEmpty() || s.name.toCaseFolded().contains(needle) || s.tagsText().contains(needle)) stations.append(s);
    }
    fill(stations);
    retryButton->hide();
    moreButton->hide();
    const int total = favorites_->size();
    if (total == 0) {
        setStatus(QStringLiteral("No favorites yet. Select a station and click the star."));
    } else {
        setStatus(needle.isEmpty() ? QStringLiteral("%1 favorites").arg(total)
                                   : QStringLiteral("%1 of %2 favorites").arg(stations.size()).arg(total));
    }
}

void RadioFinderPanel::fill(const QList<Station>& stations) {
    model->removeRows(0, model->rowCount());
    for (const Station& station : stations) append(station);
    applySort();
    setPlaying(playingUrl_);
    if (model->rowCount() > 0) view->setCurrentIndex(model->index(0, 0));
    updateButtons();
}

void RadioFinderPanel::onHeaderClicked(int column) {
    // Klik: sortira (brojevi od najvećeg), ponovni klik: obrnuto, treći: nazad na redosled servera.
    const bool numeric = numericColumn(column);
    const Qt::SortOrder first = numeric ? Qt::DescendingOrder : Qt::AscendingOrder;
    const Qt::SortOrder second = numeric ? Qt::AscendingOrder : Qt::DescendingOrder;
    if (!sort_ || sort_->first != column) {
        sort_ = std::make_pair(column, first);
    } else if (sort_->second == first) {
        sort_ = std::make_pair(column, second);
    } else {
        sort_.reset();
        if (tabs->currentIndex() == kFavoritesTab) {
            showFavorites();
        } else {
            fill(results_);
        }
        return;
    }
    applySort();
}

void RadioFinderPanel::applySort() {
    QHeaderView* header = view->header();
    if (!sort_) {
        header->setSortIndicatorShown(false);
        return;
    }
    const auto [column, order] = *sort_;
    const std::optional<Station> current = selectedStation();
    model->sort(column, order);
    header->setSortIndicatorShown(true);
    header->setSortIndicator(column, order);
    if (current) {
        for (int row = 0; row < model->rowCount(); ++row) {
            if (stationAt(row) == *current) {
                view->setCurrentIndex(model->index(row, 0));
                break;
            }
        }
    }
}

void RadioFinderPanel::append(const Station& station) {
    auto* name = new QStandardItem(station.name);
    name->setData(QVariant::fromValue(station), kStationRole);
    QStringList tooltip{station.name, station.url};
    if (!station.homepage.isEmpty()) tooltip.append(station.homepage);
    if (!station.ok) tooltip.append(QStringLiteral("The last check of this station failed"));
    name->setToolTip(tooltip.join(u'\n'));
    const QIcon logo = favicons_->icon(station.favicon);
    name->setIcon(logo.isNull() ? icon_(QStringLiteral("radio")) : logo);
    auto* countryItem = new QStandardItem(station.countrycode.isEmpty() ? station.country : station.countrycode);
    countryItem->setToolTip(station.country);
    auto* genreItem = new QStandardItem(station.tagsText());
    genreItem->setToolTip(station.tagsText());
    auto* format = new QStandardItem(station.formatText());
    auto* votes = new QStandardItem(station.votes > 0 ? groupThousands(station.votes) : QString());
    votes->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    name->setData(station.name.toCaseFolded(), kStationSortRole);
    QString countryKey = !station.countrycode.isEmpty() ? station.countrycode : station.country;
    if (countryKey.isEmpty()) countryKey = QStringLiteral("~");
    countryItem->setData(countryKey.toCaseFolded(), kStationSortRole);
    genreItem->setData(station.tagsText().isEmpty() ? QStringLiteral("~") : station.tagsText(), kStationSortRole);
    format->setData(station.bitrate, kStationSortRole);
    votes->setData(station.votes, kStationSortRole);
    model->appendRow({name, countryItem, genreItem, format, votes});
}

void RadioFinderPanel::updateSearchStatus() {
    if (error_ || !query_) return;
    const SearchQuery& query = *query_;
    if (results_.isEmpty()) {
        setStatus(QStringLiteral("No stations found. Try fewer words or another genre or country."));
    } else if (query.name.isEmpty() && query.tag.isEmpty() && query.countrycode.isEmpty() && query.codec.isEmpty()) {
        setStatus(QStringLiteral("Top %1 stations").arg(results_.size()));
    } else {
        setStatus(QStringLiteral("%1 stations").arg(results_.size()) +
                  (moreAvailable_ ? QStringLiteral(" (more available)") : QString()));
    }
    moreButton->setVisible(moreAvailable_);
    moreButton->setEnabled(true);
}

// ---- odgovori servera ------------------------------------------------------------------------

void RadioFinderPanel::onStations(int, const QList<Station>& stations, const SearchQuery& query) {
    if (!query_ || query != *query_) return;
    error_ = false;
    retryButton->hide();
    QSet<QString> known;
    if (query.offset > 0) {
        for (const Station& s : results_) known.insert(s.uuid);
    }
    QList<Station> fresh;
    for (const Station& s : stations) {
        if (!known.contains(s.uuid)) fresh.append(s);
    }
    if (query.offset > 0) {
        results_ += fresh;
    } else {
        results_ = fresh;
    }
    moreAvailable_ = stations.size() >= query.limit;
    if (tabs->currentIndex() == kSearchTab) {
        if (query.offset > 0) {
            for (const Station& station : fresh) append(station);
            applySort();
            setPlaying(playingUrl_);
        } else {
            fill(results_);
        }
    }
    updateSearchStatus();
}

void RadioFinderPanel::onFailed(int number, const QString& message) {
    if (number == 0) return;   // liste zemalja i žanrova nisu neophodne; pretraga radi i bez njih
    setStatus(QStringLiteral("Cannot reach Radio Browser: %1").arg(message), true);
    retryButton->show();
    moreButton->setEnabled(true);
}

void RadioFinderPanel::retry() {
    if (country->count() <= 1) client_->loadCountries();
    if (genre->count() <= 1) client_->loadTags();
    if (query_ && query_->offset > 0) {
        query_->offset -= query_->limit;   // loadMore ponovo traži istu stranicu
        loadMore();
    } else {
        runSearch();
    }
}

void RadioFinderPanel::onCountries(const QList<Country>& countries) {
    const QString current = country->currentData().toString();
    const bool blocked = country->blockSignals(true);
    country->clear();
    country->addItem(QStringLiteral("All countries"), QString());
    for (const Country& c : countries) country->addItem(QStringLiteral("%1 (%2)").arg(c.name).arg(c.stations), c.code);
    country->setCurrentIndex(std::max(country->findData(current), 0));
    country->blockSignals(blocked);
}

void RadioFinderPanel::onTags(const QList<Tag>& tags) {
    const QString text = genre->currentText();
    const bool blocked = genre->blockSignals(true);
    genre->clear();
    genre->addItem(QString(), QString());
    for (const Tag& tag : tags) genre->addItem(tag.name, tag.name);
    genre->setEditText(text);
    genre->blockSignals(blocked);
}

void RadioFinderPanel::onIcon(const QString& url, const QIcon& icon) {
    for (int row = 0; row < model->rowCount(); ++row) {
        if (stationAt(row).favicon == url) model->item(row, 0)->setIcon(icon);
    }
}

// ---- korisnik --------------------------------------------------------------------------------

void RadioFinderPanel::onTextChanged() {
    if (tabs->currentIndex() == kFavoritesTab) {
        showFavorites();
    } else {
        timer_->start();
    }
}

void RadioFinderPanel::onReturn() {
    if (tabs->currentIndex() == kFavoritesTab) {
        view->setFocus();
    } else {
        runSearch();
    }
}

void RadioFinderPanel::withSelected(const std::function<void(const Station&)>& action) {
    if (const std::optional<Station> station = selectedStation()) action(*station);
}

void RadioFinderPanel::contextMenu(const QPoint& pos) {
    const QModelIndex index = view->indexAt(pos);
    const QVariant data = index.isValid() ? index.siblingAtColumn(0).data(kStationRole) : QVariant();
    if (!data.canConvert<Station>()) return;
    const Station station = data.value<Station>();
    QMenu menu(this);
    connect(menu.addAction(icon_(QStringLiteral("play")), QStringLiteral("Play")), &QAction::triggered, this,
            [this, station] { emit playRequested(station); });
    connect(menu.addAction(icon_(QStringLiteral("plus")), QStringLiteral("Add to Current Playlist")), &QAction::triggered,
            this, [this, station] { emit addRequested(station); });
    const bool favorite = favorites_->contains(station);
    connect(menu.addAction(icon_(favorite ? QStringLiteral("star-filled") : QStringLiteral("star")),
                           favorite ? QStringLiteral("Remove from Favorites") : QStringLiteral("Add to Favorites")),
            &QAction::triggered, this, [this, station] { toggleFavorite(station); });
    menu.addSeparator();
    connect(menu.addAction(QStringLiteral("Station Info…")), &QAction::triggered, this,
            [this, station] { emit infoRequested(station); });
    QAction* homepage = menu.addAction(QStringLiteral("Open Homepage"));
    connect(homepage, &QAction::triggered, this, [station] { QDesktopServices::openUrl(QUrl(station.homepage)); });
    homepage->setEnabled(!station.homepage.isEmpty());
    connect(menu.addAction(QStringLiteral("Copy Stream URL")), &QAction::triggered, this,
            [station] { QGuiApplication::clipboard()->setText(station.url); });
    menu.exec(view->viewport()->mapToGlobal(pos));
}

}  // namespace aw::builtin
