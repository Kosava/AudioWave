// cpp/gui/playlist/playlist_search.cpp
#include "playlist/playlist_search.h"

#include <QHBoxLayout>
#include <QKeyEvent>

namespace aw {

bool SearchEdit::event(QEvent* event) {
    if (event->type() == QEvent::ShortcutOverride && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
        event->accept();
        return true;
    }
    return QLineEdit::event(event);
}

void SearchEdit::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape) {
        emit escapePressed();
        return;
    }
    if (event->key() == Qt::Key_Down) {
        emit downPressed();
        return;
    }
    QLineEdit::keyPressEvent(event);
}

PlaylistSearchBar::PlaylistSearchBar(QWidget* parent)
    : QFrame(parent), edit(new SearchEdit(this)), scope(new QComboBox(this)), countLabel(new QLabel(this)) {
    setObjectName(QStringLiteral("playlistSearch"));
    edit->setObjectName(QStringLiteral("searchEdit"));
    edit->setPlaceholderText(QStringLiteral("Search playlist… (Ctrl+F)"));
    edit->setClearButtonEnabled(true);
    edit->setToolTip(QStringLiteral("Words match title, artist, album, genre, year and file path.\n"
                                    "Use quotes for phrases and field:value, e.g.  artist:queen year:1975"));
    scope->setObjectName(QStringLiteral("searchScope"));
    scope->addItem(QStringLiteral("This Playlist"), kScopePlaylist);
    scope->addItem(QStringLiteral("Library"), kScopeLibrary);
    scope->setToolTip(QStringLiteral("Library searches every file AudioWave has read so far"));
    countLabel->setObjectName(QStringLiteral("searchCount"));

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(4, 3, 4, 3);
    layout->setSpacing(6);
    layout->addWidget(edit, 1);
    layout->addWidget(countLabel);
    layout->addWidget(scope);

    timer_.setSingleShot(true);
    timer_.setInterval(kDebounceMs);
    connect(&timer_, &QTimer::timeout, this, &PlaylistSearchBar::emitQuery);
    connect(edit, &QLineEdit::textChanged, this, [this] { timer_.start(); });
    connect(edit, &QLineEdit::returnPressed, this, [this] {
        flush();
        emit activated();
    });
    connect(edit, &SearchEdit::escapePressed, this, [this] {
        if (!edit->text().isEmpty()) {
            edit->clear();
            flush();
        } else {
            emit leaveRequested();
        }
    });
    connect(edit, &SearchEdit::downPressed, this, &PlaylistSearchBar::leaveRequested);
    connect(scope, &QComboBox::currentIndexChanged, this, [this] {
        const QString placeholder =
            scopeValue() == kScopeLibrary ? QStringLiteral("Search library…") : QStringLiteral("Search playlist…");
        edit->setPlaceholderText(placeholder + QStringLiteral(" (Ctrl+F)"));
        emitQuery();
    });
}

void PlaylistSearchBar::setText(const QString& text) {
    timer_.stop();
    const bool blocked = edit->blockSignals(true);
    edit->setText(text);
    edit->blockSignals(blocked);
}

void PlaylistSearchBar::setCount(int shown, int total, bool filtered) {
    countLabel->setText(filtered ? QStringLiteral("%1 of %2").arg(shown).arg(total) : QString());
}

void PlaylistSearchBar::focus() {
    edit->setFocus(Qt::ShortcutFocusReason);
    edit->selectAll();
}

void PlaylistSearchBar::flush() {
    if (timer_.isActive()) {
        timer_.stop();
        emitQuery();
    }
}

void PlaylistSearchBar::emitQuery() { emit queryChanged(edit->text(), scopeValue()); }

}  // namespace aw
