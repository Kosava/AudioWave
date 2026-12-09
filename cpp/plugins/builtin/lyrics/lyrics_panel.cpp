// cpp/plugins/builtin/lyrics/lyrics_panel.cpp
#include "lyrics/lyrics_panel.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QScrollBar>
#include <QVBoxLayout>

namespace aw::builtin {

namespace {

constexpr int kTimeRole = Qt::UserRole;

QString clock(qint64 ms) {
    return QStringLiteral("%1:%2").arg(ms / 60000).arg(ms / 1000 % 60, 2, 10, QLatin1Char('0'));
}

}  // namespace

LyricsPanel::LyricsPanel(const QColor& accent, QWidget* parent) : QWidget(parent), accent_(accent) {
    setObjectName(QStringLiteral("lyricsPanel"));
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 6, 6, 6);
    heading = new QLabel(this);
    heading->setObjectName(QStringLiteral("lyricsHeading"));
    QFont headingFont = font();
    headingFont.setWeight(QFont::DemiBold);
    heading->setFont(headingFont);
    heading->setWordWrap(true);
    status = new QLabel(this);
    status->setObjectName(QStringLiteral("lyricsStatus"));
    status->setWordWrap(true);
    lines = new QListWidget(this);
    lines->setObjectName(QStringLiteral("lyricsLines"));
    lines->setWordWrap(true);
    lines->setSpacing(2);
    lines->setSelectionMode(QAbstractItemView::SingleSelection);
    lines->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    lines->setFocusPolicy(Qt::StrongFocus);
    connect(lines, &QListWidget::itemActivated, this, &LyricsPanel::activated);
    connect(lines, &QListWidget::itemClicked, this, &LyricsPanel::activated);
    connect(lines->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] {
        if (scrolling_) return;
        userScrolled_ = true;
        sinceUserScroll_.start();
    });

    query = new QLineEdit(this);
    query->setObjectName(QStringLiteral("lyricsQuery"));
    query->setPlaceholderText(QStringLiteral("Artist - Title"));
    query->setClearButtonEnabled(true);
    connect(query, &QLineEdit::returnPressed, this, &LyricsPanel::searchTyped);
    searchButton = new QPushButton(QStringLiteral("Search"), this);
    connect(searchButton, &QPushButton::clicked, this, &LyricsPanel::searchTyped);
    againButton = new QPushButton(QStringLiteral("Search Again"), this);
    againButton->setToolTip(QStringLiteral("Look the playing song up again, skipping the saved result"));
    connect(againButton, &QPushButton::clicked, this, [this] { emit searchRequested(QString()); });
    saveButton = new QPushButton(QStringLiteral("Save as .lrc"), this);
    saveButton->setToolTip(QStringLiteral("Save these lyrics next to the song file, so they work offline"));
    connect(saveButton, &QPushButton::clicked, this, &LyricsPanel::saveRequested);

    auto* searchRow = new QHBoxLayout;
    searchRow->addWidget(query, 1);
    searchRow->addWidget(searchButton);
    auto* buttons = new QHBoxLayout;
    buttons->addWidget(againButton);
    buttons->addWidget(saveButton);
    buttons->addStretch(1);
    layout->addWidget(heading);
    layout->addWidget(status);
    layout->addWidget(lines, 1);
    layout->addLayout(searchRow);
    layout->addLayout(buttons);
    showMessage(QString(), QStringLiteral("Nothing is playing."));
}

void LyricsPanel::setAccent(const QColor& color) {
    accent_ = color;
    const int line = currentLine_;
    currentLine_ = -1;
    setPositionLine(line);
}

void LyricsPanel::showMessage(const QString& headingText, const QString& message, bool canSearch) {
    lyrics_.reset();
    currentLine_ = -1;
    heading->setText(headingText);
    heading->setVisible(!headingText.isEmpty());
    status->setText(message);
    status->setVisible(!message.isEmpty());
    lines->clear();
    againButton->setEnabled(canSearch);
    saveButton->setEnabled(false);
}

void LyricsPanel::showLyrics(const QString& headingText, const Lyrics& lyrics, bool canSave, bool canSearch) {
    lyrics_ = lyrics;
    currentLine_ = -1;
    heading->setText(headingText);
    heading->setVisible(!headingText.isEmpty());
    QString source = lyrics.source.isEmpty() ? QString() : QStringLiteral("From ") + lyrics.source;
    if (lyrics.synced()) {
        source += source.isEmpty() ? QStringLiteral("Synced — click a line to jump there")
                                   : QStringLiteral(" · synced, click a line to jump there");
    }
    status->setText(source);
    status->setVisible(!source.isEmpty());
    lines->clear();
    for (qsizetype i = 0; i < lyrics.lines.size(); ++i) {
        const QString& text = lyrics.lines.at(i);
        auto* item = new QListWidgetItem(text.isEmpty() ? QStringLiteral("♪") : text, lines);
        item->setTextAlignment(lyrics.synced() ? Qt::AlignHCenter : Qt::AlignLeft);
        if (lyrics.synced()) {
            item->setData(kTimeRole, lyrics.times.at(i));
            item->setToolTip(clock(lyrics.times.at(i)));
        } else {
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        }
    }
    lines->scrollToTop();
    againButton->setEnabled(canSearch);
    saveButton->setEnabled(canSave);
}

void LyricsPanel::setPosition(qint64 positionMs) {
    if (lyrics_ && lyrics_->synced()) setPositionLine(lyrics_->lineAt(positionMs));
}

void LyricsPanel::setPositionLine(int line) {
    if (line == currentLine_) return;
    if (QListWidgetItem* previous = currentLine_ >= 0 ? lines->item(currentLine_) : nullptr) {
        previous->setFont(lines->font());
        previous->setData(Qt::ForegroundRole, QVariant());
    }
    currentLine_ = line;
    QListWidgetItem* item = line >= 0 ? lines->item(line) : nullptr;
    if (item == nullptr) return;
    QFont bold = lines->font();
    bold.setWeight(QFont::Bold);
    item->setFont(bold);
    item->setForeground(accent_);
    if (!userScrolled_ || sinceUserScroll_.elapsed() > kFollowPauseMs) {
        scrolling_ = true;
        lines->scrollToItem(item, QAbstractItemView::PositionAtCenter);
        scrolling_ = false;
    }
}

void LyricsPanel::setQueryText(const QString& text) {
    query->setText(text);
    query->setCursorPosition(0);
}

void LyricsPanel::activated(QListWidgetItem* item) {
    const QVariant ms = item->data(kTimeRole);
    if (ms.isValid()) {
        userScrolled_ = false;
        emit seekRequested(ms.toLongLong());
    }
}

void LyricsPanel::searchTyped() {
    const QString text = query->text().trimmed();
    if (!text.isEmpty()) emit searchRequested(text);
}

}  // namespace aw::builtin
