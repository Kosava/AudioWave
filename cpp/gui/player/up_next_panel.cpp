// cpp/gui/player/up_next_panel.cpp
#include "player/up_next_panel.h"

#include <algorithm>
#include <functional>

#include <QApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QVBoxLayout>

namespace aw {

namespace {
constexpr int kRoleStep = Qt::UserRole + 1;         // indeks u steps_
constexpr int kRoleQueueIndex = Qt::UserRole + 2;   // pozicija u „Up Next“ redu (-1 = nastavak plejliste)
}  // namespace

QueueList::QueueList(UpNextPanel* panel) : QListWidget(panel), panel_(panel) {}

void QueueList::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Delete) {
        panel_->removeSelected();
        return;
    }
    QListWidget::keyPressEvent(event);
}

UpNextPanel::UpNextPanel(PlaylistPlayer* player, QWidget* parent)
    : QDockWidget(QStringLiteral("Up Next"), parent), player_(player) {
    setObjectName(QStringLiteral("upNextPanel"));
    setAllowedAreas(Qt::RightDockWidgetArea | Qt::LeftDockWidgetArea);

    auto* body = new QWidget(this);
    list = new QueueList(this);
    list->setObjectName(QStringLiteral("upNextList"));
    list->setAlternatingRowColors(true);
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    connect(list, &QListWidget::itemDoubleClicked, this, &UpNextPanel::playItem);
    connect(list, &QListWidget::itemSelectionChanged, this, &UpNextPanel::updateButtons);

    removeButton = new QPushButton(QStringLiteral("Remove"), body);
    clearButton = new QPushButton(QStringLiteral("Clear Queue"), body);
    connect(removeButton, &QPushButton::clicked, this, &UpNextPanel::removeSelected);
    connect(clearButton, &QPushButton::clicked, this, [this] { player_->queue().clearUpNext(); });

    auto* buttons = new QHBoxLayout;
    buttons->addWidget(removeButton);
    buttons->addWidget(clearButton);
    buttons->addStretch(1);

    auto* layout = new QVBoxLayout(body);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->addWidget(list, 1);
    layout->addLayout(buttons);
    setWidget(body);

    connect(player_, &PlaylistPlayer::queueChanged, this, &UpNextPanel::refresh);
    connect(player_, &PlaylistPlayer::currentEntryChanged, this, [this] { refresh(); });
    connect(this, &QDockWidget::visibilityChanged, this, [this](bool visible) {
        if (visible) refresh();
    });
    refresh();
}

void UpNextPanel::refresh() {
    if (!isVisible()) {
        updateButtons();
        return;
    }
    const PlaybackQueue& queue = player_->queue();
    list->clear();
    steps_ = queue.upcoming(kUpNextPreviewLimit);
    int queued = 0;
    bool following = false;
    for (const NextStep& step : steps_) {
        queued += step.fromUpNext;
        following = following || !step.fromUpNext;
    }
    if (queued > 0) {
        addHeader(QStringLiteral("Queue"));
        int index = 0;
        for (const NextStep& step : steps_) {
            if (step.fromUpNext) {
                addStep(step, QStringLiteral("%1. ").arg(index + 1), index);
                ++index;
            }
        }
    }
    if (following && queue.playlist()) {
        const QString label = queue.shuffle() ? QStringLiteral("Then (shuffled)") : QStringLiteral("Then");
        addHeader(QStringLiteral("%1 from “%2”").arg(label, queue.playlist()->name()));
        for (const NextStep& step : steps_) {
            if (!step.fromUpNext) addStep(step, {});
        }
    }
    if (steps_.isEmpty()) addHeader(QStringLiteral("Nothing queued — use Play Next or Add to Queue"));
    updateButtons();
}

void UpNextPanel::addHeader(const QString& text) {
    auto* item = new QListWidgetItem(text);
    QFont font = list->font();
    font.setBold(true);
    item->setFont(font);
    item->setFlags(Qt::NoItemFlags);
    // Paleta aplikacije, a ne panela: stylesheet panelu daje providnu PlaceholderText boju.
    item->setForeground(QApplication::palette().color(QPalette::PlaceholderText));
    list->addItem(item);
}

void UpNextPanel::addStep(const NextStep& step, const QString& prefix, int queueIndex) {
    const Track& track = *step.target.entry().track;
    const QString artist = track.artist.isEmpty() ? QString() : QStringLiteral(" — ") + track.artist;
    auto* item = new QListWidgetItem(prefix + track.displayTitle() + artist);
    item->setToolTip(QStringLiteral("%1\nPlaylist: %2").arg(track.uri, step.target.playlist->name()));
    item->setData(kRoleStep, static_cast<int>(steps_.indexOf(step)));
    item->setData(kRoleQueueIndex, queueIndex);
    list->addItem(item);
}

void UpNextPanel::playItem(QListWidgetItem* item) {
    const QVariant stepIndex = item->data(kRoleStep);
    if (!stepIndex.isValid() || stepIndex.toInt() < 0 || stepIndex.toInt() >= steps_.size()) return;
    const NextStep step = steps_.at(stepIndex.toInt());
    if (!step.target.valid()) return;
    const int queueIndex = item->data(kRoleQueueIndex).toInt();
    if (queueIndex >= 0) player_->queue().removeFromUpNext(queueIndex);
    player_->playEntry(step.target.playlist, step.target.entryId);
}

void UpNextPanel::removeSelected() {
    QList<int> indexes;
    for (QListWidgetItem* item : list->selectedItems()) {
        const QVariant value = item->data(kRoleQueueIndex);
        if (value.isValid() && value.toInt() >= 0) indexes.append(value.toInt());
    }
    std::sort(indexes.begin(), indexes.end(), std::greater<>());
    for (int index : indexes) player_->queue().removeFromUpNext(index);
}

void UpNextPanel::updateButtons() {
    bool selectedQueued = false;
    for (QListWidgetItem* item : list->selectedItems()) {
        const QVariant value = item->data(kRoleQueueIndex);
        selectedQueued = selectedQueued || (value.isValid() && value.toInt() >= 0);
    }
    clearButton->setEnabled(!player_->queue().upNext().isEmpty());
    removeButton->setEnabled(selectedQueued);
}

}  // namespace aw
