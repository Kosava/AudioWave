// cpp/gui/playlist/playlist_tab_bar.cpp
#include "playlist/playlist_tab_bar.h"

#include <algorithm>

#include <QDragEnterEvent>
#include <QKeyEvent>
#include <QPaintEvent>
#include <QPainter>

namespace aw {

PlaylistTabBar::PlaylistTabBar(QWidget* parent) : QTabBar(parent) {
    setObjectName(QStringLiteral("playlistTabs"));
    setMovable(true);
    setTabsClosable(true);
    setUsesScrollButtons(true);
    setExpanding(false);
    setElideMode(Qt::ElideRight);
    setDocumentMode(true);
    setAcceptDrops(true);
    setContextMenuPolicy(Qt::CustomContextMenu);
    connect(this, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        const int index = tabAt(pos);
        if (index >= 0) emit tabMenuRequested(index, mapToGlobal(pos));
    });
    hoverTimer_.setSingleShot(true);
    hoverTimer_.setInterval(kHoverActivateMs);
    connect(&hoverTimer_, &QTimer::timeout, this, [this] {
        if (hoverIndex_ >= 0 && hoverIndex_ < count()) setCurrentIndex(hoverIndex_);
    });
}

// ---- radio tab ------------------------------------------------------------------------

void PlaylistTabBar::setRadioTab(int index, bool radio) {
    if (index < 0 || index >= count()) return;
    const QUuid id = tabData(index).toUuid();
    if (radio == radio_.contains(id)) return;
    if (radio) {
        radio_.insert(id);
    } else {
        radio_.remove(id);
    }
    setTabIcon(index, radio ? radioIcon_ : QIcon());
    update();
}

bool PlaylistTabBar::isRadioTab(int index) const {
    return index >= 0 && index < count() && radio_.contains(tabData(index).toUuid());
}

void PlaylistTabBar::setRadioStyle(const QColor& color, const QIcon& icon) {
    radioColor_ = color;
    radioIcon_ = icon;
    for (int i = 0; i < count(); ++i) {
        if (isRadioTab(i)) setTabIcon(i, icon);
    }
    update();
}

void PlaylistTabBar::paintEvent(QPaintEvent* event) {
    QTabBar::paintEvent(event);
    if (radio_.isEmpty()) return;
    // Preko tabova iz stila: providna nijansa i donja linija u boji radija (izabran tab je jači).
    QPainter painter(this);
    for (int i = 0; i < count(); ++i) {
        if (!isRadioTab(i)) continue;
        const QRect rect = tabRect(i);
        if (!rect.isValid() || !event->rect().intersects(rect)) continue;
        const bool selected = i == currentIndex();
        QColor tint = radioColor_;
        tint.setAlpha(selected ? 46 : 26);
        painter.fillRect(rect.adjusted(0, 0, -2, -2), tint);   // margin-right iz stila, linija ispod
        QColor line = radioColor_;
        line.setAlpha(selected ? 255 : 150);
        painter.fillRect(QRect(rect.left(), rect.bottom() - 1, rect.width() - 2, 2), line);
    }
}

// ---- preimenovanje ---------------------------------------------------------------------

QLineEdit* PlaylistTabBar::startRename(int index, const QString& currentName) {
    if (index < 0 || index >= count()) return nullptr;
    finishRename(false);
    auto* editor = new QLineEdit(currentName, this);
    editor->setObjectName(QStringLiteral("tabRenameEditor"));
    editor->setGeometry(tabRect(index).adjusted(2, 2, -2, -2));
    editor->selectAll();
    editor->installEventFilter(this);
    connect(editor, &QLineEdit::editingFinished, this, [this] { finishRename(true); });
    editor->show();
    editor->setFocus();
    editor_ = editor;
    editingIndex_ = index;
    return editor;
}

void PlaylistTabBar::finishRename(bool commit) {
    QLineEdit* editor = editor_;
    const int index = editingIndex_;
    if (editor == nullptr) return;
    editor_ = nullptr;
    editingIndex_ = -1;
    const QString text = editor->text().trimmed();
    editor->disconnect(this);
    editor->deleteLater();
    if (commit && !text.isEmpty()) emit renameRequested(index, text);
}

bool PlaylistTabBar::eventFilter(QObject* watched, QEvent* event) {
    if (watched == editor_ && event->type() == QEvent::KeyPress &&
        static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
        finishRename(false);
        return true;
    }
    return QTabBar::eventFilter(watched, event);
}

// ---- prevlačenje na tab ------------------------------------------------------------------

bool PlaylistTabBar::accepts(const QMimeData* mime) const {
    if (mime == nullptr) return false;
    if (decodeEntries(mime) || decodeTracks(mime)) return true;
    if (!mime->hasUrls()) return false;
    const QList<QUrl> urls = mime->urls();
    return std::any_of(urls.cbegin(), urls.cend(), [](const QUrl& u) { return !urlToSource(u).isEmpty(); });
}

void PlaylistTabBar::dragEnterEvent(QDragEnterEvent* event) {
    if (accepts(event->mimeData())) {
        event->acceptProposedAction();
    } else {
        event->ignore();
    }
}

void PlaylistTabBar::dragMoveEvent(QDragMoveEvent* event) {
    if (!accepts(event->mimeData())) {
        event->ignore();
        return;
    }
    const int index = tabAt(event->position().toPoint());
    if (index != hoverIndex_) {
        hoverIndex_ = index;
        if (index >= 0 && index != currentIndex()) {
            hoverTimer_.start();
        } else {
            hoverTimer_.stop();
        }
    }
    event->setDropAction(event->modifiers() & Qt::ShiftModifier ? Qt::MoveAction : Qt::CopyAction);
    event->accept();
}

void PlaylistTabBar::dragLeaveEvent(QDragLeaveEvent* event) {
    hoverTimer_.stop();
    hoverIndex_ = -1;
    QTabBar::dragLeaveEvent(event);
}

void PlaylistTabBar::dropEvent(QDropEvent* event) {
    hoverTimer_.stop();
    hoverIndex_ = -1;
    const QMimeData* mime = event->mimeData();
    if (!accepts(mime)) {
        event->ignore();
        return;
    }
    const int index = tabAt(event->position().toPoint());
    if (index < 0) {
        event->ignore();
        return;
    }
    bool move = event->modifiers() & Qt::ShiftModifier;
    if (const auto dragged = decodeEntries(mime)) {
        emit entriesDroppedOnTab(index, dragged->playlistId, dragged->entryIds, move);
    } else if (const auto tracks = decodeTracks(mime)) {
        emit tracksDroppedOnTab(index, *tracks);
        move = false;
    } else {
        QStringList sources;
        for (const QUrl& url : mime->urls()) {
            const QString source = urlToSource(url);
            if (!source.isEmpty()) sources.append(source);
        }
        emit sourcesDroppedOnTab(index, sources);
    }
    event->setDropAction(move ? Qt::MoveAction : Qt::CopyAction);
    event->accept();
}

}  // namespace aw
