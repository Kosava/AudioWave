#include "library/home_view.h"

#include "player/cover_art.h"
#include "playlist/search.h"
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QListWidget>
#include <QLineEdit>
#include <QPainter>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QComboBox>
#include <QDateTime>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTabBar>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace aw {
HomeView::HomeView(const QString& path, QWidget* parent, CoverLoader* covers)
    : QWidget(parent), data_(std::make_shared<Listening>(path)), covers_(covers) {
    setObjectName(QStringLiteral("homeView"));
    auto* layout = new QVBoxLayout(this);
    auto* top = new QHBoxLayout;
    auto* back = new QPushButton(tr("← Playlists"));
    connect(back, &QPushButton::clicked, this, &HomeView::backRequested);
    tabs_ = new QTabBar;
    for (const auto& label : {tr("Home"), tr("History"), tr("Favorites"), tr("Smart Playlists")})
        tabs_->addTab(label);
    top->addWidget(tabs_, 1);
    top->addWidget(back);
    layout->addLayout(top);
    rule_ = new QComboBox;
    rule_->addItems({tr("Top rated · 4–5 stars"), tr("Most played · Top 50"), tr("Recent radio stations")});
    tools_ = new QWidget;
    auto* tools = new QHBoxLayout(tools_);
    tools->setContentsMargins(0, 0, 0, 0);
    auto* add = new QPushButton(tr("+ New"));
    editRule_ = new QPushButton(tr("Edit"));
    deleteRule_ = new QPushButton(tr("Delete"));
    tools->addWidget(rule_, 1);
    tools->addWidget(add);
    tools->addWidget(editRule_);
    tools->addWidget(deleteRule_);
    layout->addWidget(tools_);
    for (const auto& rule : data_->rules()) rule_->addItem(rule.name);
    connect(add, &QPushButton::clicked, this, [this] { editRule(-1); });
    connect(editRule_, &QPushButton::clicked, this, [this] { editRule(rule_->currentIndex() - 3); });
    connect(deleteRule_, &QPushButton::clicked, this, [this] {
        const int index = rule_->currentIndex() - 3;
        if (index >= 0 && QMessageBox::question(this, tr("Delete rule"), tr("Delete this smart playlist?"),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes) {
            if (data_->removeRule(index)) reloadRules(0);
            else status_->setText(data_->error());
        }
    });
    search_ = new QLineEdit;
    search_->setObjectName(QStringLiteral("historySearch"));
    search_->setClearButtonEnabled(true);
    search_->setPlaceholderText(tr("Search history by song, artist, album or station…"));
    layout->addWidget(search_);
    connect(search_, &QLineEdit::textChanged, this, &HomeView::refresh);
    heading_ = new QLabel(tr("Recently played"));
    auto headingFont = heading_->font();
    headingFont.setBold(true);
    headingFont.setPointSizeF(headingFont.pointSizeF() > 0 ? headingFont.pointSizeF() + 3 : 14);
    heading_->setFont(headingFont);
    heading_->setContentsMargins(8, 7, 0, 3);
    layout->addWidget(heading_);
    cards_ = new QListWidget;
    cards_->setObjectName(QStringLiteral("recentAlbums"));
    cards_->setViewMode(QListView::IconMode);
    cards_->setMovement(QListView::Static);
    cards_->setResizeMode(QListView::Adjust);
    cards_->setIconSize(QSize(128, 128));
    cards_->setGridSize(QSize(166, 182));
    cards_->setUniformItemSizes(true);
    cards_->setContentsMargins(4, 6, 4, 4);
    cards_->setFrameShape(QFrame::NoFrame);
    layout->addWidget(cards_, 1);
    connect(cards_, &QListWidget::currentRowChanged, this, &HomeView::updateButtons);
    connect(cards_, &QListWidget::itemActivated, this, &HomeView::play);
    if (covers_) connect(covers_, &CoverLoader::coverReady, this, [this](const QString& uri, const QImage& image) {
        if (image.isNull()) return;
        for (int i = 0; i < cards_->count(); ++i) {
            auto* card = cards_->item(i);
            if (card->data(Qt::UserRole).toString() == uri)
                card->setIcon(QPixmap::fromImage(image.scaled(128, 128, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
        }
    });
    table_ = new QTreeWidget;
    table_->setRootIsDecorated(false);
    table_->setUniformRowHeights(true);
    table_->setAlternatingRowColors(true);
    table_->setHeaderLabels({tr("Title"), tr("Artist"), tr("Rating"), tr("Plays"), tr("Played")});
    table_->header()->setStretchLastSection(false);
    table_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    table_->setColumnWidth(1, 130);
    table_->setColumnWidth(2, 90);
    table_->setColumnWidth(3, 55);
    table_->setColumnWidth(4, 145);
    layout->addWidget(table_, 1);
    status_ = new QLabel;
    status_->setWordWrap(true);
    status_->setTextFormat(Qt::PlainText);
    layout->addWidget(status_);
    auto* buttons = new QHBoxLayout;
    play_ = new QPushButton(tr("Play"));
    favorite_ = new QPushButton(tr("♡ Favorite"));
    rating_ = new QComboBox;
    rating_->addItem(tr("Unrated"));
    for (int i = 1; i <= 5; ++i) rating_->addItem(QString(i, u'★'));
    clear_ = new QPushButton(tr("Clear history…"));
    buttons->addWidget(play_);
    buttons->addWidget(favorite_);
    buttons->addWidget(rating_);
    buttons->addStretch();
    remove_ = new QPushButton(tr("Remove"));
    remove_->setObjectName(QStringLiteral("removeHistoryEvent"));
    remove_->setToolTip(tr("Remove this play from history"));
    buttons->addWidget(remove_);
    buttons->addWidget(clear_);
    connect(remove_, &QPushButton::clicked, this, [this] {
        const int i = selected();
        if (i >= 0 && data_->removeEvent(rows_.at(i).eventIndex)) emit listeningChanged();
        refresh();
    });
    layout->addLayout(buttons);
    connect(tabs_, &QTabBar::currentChanged, this, &HomeView::refresh);
    connect(rule_, &QComboBox::currentIndexChanged, this, &HomeView::refresh);
    connect(table_, &QTreeWidget::itemSelectionChanged, this, &HomeView::updateButtons);
    connect(table_, &QTreeWidget::itemActivated, this, &HomeView::play);
    connect(play_, &QPushButton::clicked, this, &HomeView::play);
    connect(favorite_, &QPushButton::clicked, this, [this] {
        const int i = selected();
        if (i >= 0) mark(!rows_[i].favorite, rows_[i].rating);
    });
    connect(rating_, &QComboBox::activated, this, [this](int rating) {
        const int i = selected();
        if (i >= 0) mark(rows_[i].favorite, rating);
    });
    connect(clear_, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, tr("Clear history"), tr("Clear all plays? Favorites and ratings will be kept."),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes) {
            if (data_->clearHistory()) emit listeningChanged();
            refresh();
        }
    });
}

void HomeView::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    refresh();
}

void HomeView::record(const Track& track) {
    if (!data_->record(track)) qWarning() << "Listening history:" << data_->error();
    emit listeningChanged();
    if (isVisible()) refresh();
}

void HomeView::openHome() { tabs_->setCurrentIndex(0); }
void HomeView::openHistory() { tabs_->setCurrentIndex(1); }

Listening::Page HomeView::page() const {
    if (tabs_->currentIndex() == 3) {
        if (rule_->currentIndex() == 1) return Listening::MostPlayed;
        if (rule_->currentIndex() == 2) return Listening::Radio;
        return rule_->currentIndex() >= 3 ? Listening::Custom : Listening::TopRated;
    }
    if (tabs_->currentIndex() == 1) return Listening::History;
    return tabs_->currentIndex() == 2 ? Listening::Favorites : Listening::Home;
}

int HomeView::selected() const {
    return cards_->isHidden() ? table_->indexOfTopLevelItem(table_->currentItem()) : cards_->currentRow();
}

void HomeView::updateButtons() {
    const int i = selected();
    const bool valid = i >= 0 && i < rows_.size();
    remove_->setEnabled(valid);
    play_->setEnabled(valid);
    favorite_->setEnabled(valid);
    rating_->setEnabled(valid);
    favorite_->setText(valid && rows_[i].favorite ? tr("♥ Remove favorite") : tr("♡ Favorite"));
    rating_->setCurrentIndex(valid ? rows_[i].rating : 0);
}

void HomeView::refresh() {
    const int previous = selected();
    const QString uri = previous >= 0 && previous < rows_.size() ? rows_.at(previous).track->uri : QString();
    const auto mode = page();
    tools_->setVisible(tabs_->currentIndex() == 3);
    editRule_->setEnabled(mode == Listening::Custom);
    deleteRule_->setEnabled(mode == Listening::Custom);
    search_->setVisible(mode == Listening::History);
    remove_->setVisible(mode == Listening::History);
    heading_->setVisible(mode == Listening::Home);
    cards_->setVisible(mode == Listening::Home);
    table_->setVisible(mode != Listening::Home);
    clear_->setVisible(mode == Listening::History);

    table_->clear();
    rows_ = data_->items(mode, mode == Listening::Custom ? data_->rules().value(rule_->currentIndex() - 3) : SmartRule{});
    const QString query = fold(search_->text().trimmed());
    if (mode == Listening::History && !query.isEmpty()) {
        rows_.removeIf([&](const ListeningItem& row) {
            const auto& t = *row.track;
            return !fold(t.displayTitle() + u' ' + t.artist + u' ' + t.album + u' ' + t.uri).contains(query);
        });
    }
    cards_->clear();
    int current = 0;
    for (int i = 0; i < rows_.size(); ++i) {
        if (rows_.at(i).track->uri == uri) {
            current = i;
            break;
        }
    }
    if (mode == Listening::Home) {
        buildCards(current);
    } else {
        for (const auto& row : rows_) {
            const auto& track = *row.track;
            QString title = track.displayTitle();
            if (row.favorite) title.prepend(QStringLiteral("♥  "));
            auto* item = new QTreeWidgetItem(table_, {title, track.artist, QString(row.rating, u'★'),
                QString::number(row.plays), row.time ? QDateTime::fromMSecsSinceEpoch(row.time).toString(QStringLiteral("dd MMM yyyy HH:mm")) : QString()});
            item->setToolTip(0, track.displayTitle());
        }
        table_->setCurrentItem(table_->topLevelItem(current));
    }
    clear_->setEnabled(!rows_.isEmpty());
    status_->setText(!data_->error().isEmpty() ? data_->error() :
        rows_.isEmpty() ? tr("No matches yet. Play a song or station, then rate it or add it to Favorites.") :
        mode == Listening::Home ? tr("Play an album from your library or resume a station. Ratings apply to the last track played.") :
        tr("%1 items · Play counts use the last 1,000 starts.").arg(rows_.size()));
    updateButtons();
}

void HomeView::mark(bool favorite, int rating) {
    markTrack(*rows_.at(selected()).track, favorite, rating);
}

void HomeView::markTrack(const Track& track, bool favorite, int rating) {
    if (data_->mark(track, favorite, rating)) emit listeningChanged();
    else QMessageBox::warning(this, tr("Listening data"), data_->error());
    if (isVisible()) refresh();
}

void HomeView::hideEvent(QHideEvent* event) {
    QWidget::hideEvent(event);
    cards_->clear();
    table_->clear();
    rows_.clear();
}

void HomeView::buildCards(int current) {
    for (const auto& row : rows_) {
        const auto& track = *row.track;
        auto title = track.isStream() || track.album.isEmpty() ? track.displayTitle() : track.album;
        if (row.favorite) title.prepend(QStringLiteral("♥  "));
        const auto subtitle = track.isStream() ? tr("Internet radio") : track.artist;
        QPixmap placeholder(128, 128);
        placeholder.fill(palette().color(QPalette::AlternateBase));
        QPainter painter(&placeholder);
        painter.setPen(palette().color(QPalette::Highlight));
        auto font = painter.font();
        font.setPixelSize(56);
        painter.setFont(font);
        painter.drawText(placeholder.rect(), Qt::AlignCenter, track.isStream() ? QStringLiteral("◉") : QStringLiteral("♫"));
        painter.end();
        const auto label = fontMetrics().elidedText(title, Qt::ElideRight, 150) + u'\n' +
                           fontMetrics().elidedText(subtitle, Qt::ElideRight, 150);
        auto* card = new QListWidgetItem(QIcon(placeholder), label, cards_);
        card->setToolTip(title + u'\n' + subtitle);
        card->setData(Qt::UserRole, track.uri);
        if (covers_ && !track.isStream()) covers_->request(track.uri);
    }
    cards_->setCurrentRow(current);
}

void HomeView::reloadRules(int selected) {
    const QSignalBlocker block(rule_);
    while (rule_->count() > 3) rule_->removeItem(3);
    for (const auto& rule : data_->rules()) rule_->addItem(rule.name);
    rule_->setCurrentIndex(selected);
    refresh();
}

void HomeView::editRule(int index) {
    const auto rules = data_->rules();
    const auto initial = rules.value(index);
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Smart playlist"));
    auto* form = new QFormLayout(&dialog);
    auto* name = new QLineEdit(initial.name);
    auto* text = new QLineEdit(initial.text);
    auto* rating = new QSpinBox;
    rating->setRange(0, 5);
    rating->setValue(initial.rating);
    auto* plays = new QSpinBox;
    plays->setRange(0, 1000);
    plays->setValue(initial.plays);
    auto* source = new QComboBox;
    source->addItems({tr("All sources"), tr("Local files"), tr("Radio")});
    source->setCurrentIndex(initial.source);
    auto* favorites = new QCheckBox(tr("Favorites only"));
    favorites->setChecked(initial.favorites);
    form->addRow(tr("Name"), name);
    form->addRow(tr("Title, artist or album contains"), text);
    form->addRow(tr("Minimum stars"), rating);
    form->addRow(tr("Minimum plays"), plays);
    form->addRow(tr("Source"), source);
    form->addRow(favorites);
    form->addRow(new QLabel(tr("Matches all conditions in history and rated or favorite tracks.")));
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    auto* save = buttons->button(QDialogButtonBox::Save);
    save->setEnabled(!initial.name.isEmpty());
    connect(name, &QLineEdit::textChanged, save, [save](const QString& value) { save->setEnabled(!value.trimmed().isEmpty()); });
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return;
    const int target = index < 0 ? rules.size() : index;
    if (data_->setRule(target, {name->text(), text->text(), rating->value(), plays->value(),
                                favorites->isChecked(), source->currentIndex()})) reloadRules(target + 3);
    else status_->setText(data_->error());
}

void HomeView::play() {
    const int i = selected();
    if (i < 0 || i >= rows_.size()) return;
    if (page() == Listening::Home) {
        const auto track = rows_.at(i).track;
        emit albumRequested(track);
        return;
    }
    TrackList tracks;
    for (const auto& row : rows_) tracks.append(row.track);
    emit playRequested(tracks, i);
}
}  // namespace aw
