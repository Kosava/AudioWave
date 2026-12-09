// cpp/plugins/builtin/lyrics/lyrics_panel.h
// Panel sa tekstom: naslov pesme, stanje pretrage, redovi teksta i ručna pretraga.
//
// Kod sinhronizovanog teksta trenutni red je istaknut i drži se u sredini liste, a klik (ili Enter)
// na red premotava pesmu na taj trenutak. Ako korisnik skroluje sam, praćenje se pauzira nekoliko
// sekundi da mu lista ne beži ispod miša.
#pragma once

#include <optional>

#include <QColor>
#include <QElapsedTimer>
#include <QWidget>

#include "lyrics/lrc.h"

class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPushButton;

namespace aw::builtin {

inline constexpr qint64 kFollowPauseMs = 4000;

class LyricsPanel : public QWidget {
    Q_OBJECT

public:
    explicit LyricsPanel(const QColor& accent, QWidget* parent = nullptr);

    void setAccent(const QColor& color);
    void showMessage(const QString& heading, const QString& message, bool canSearch = false);
    void showLyrics(const QString& heading, const Lyrics& lyrics, bool canSave, bool canSearch = true);
    void setPosition(qint64 positionMs);
    void setPositionLine(int line);
    void setQueryText(const QString& text);

    const std::optional<Lyrics>& lyrics() const { return lyrics_; }
    int currentLine() const { return currentLine_; }

    QLabel* heading;
    QLabel* status;
    QListWidget* lines;
    QLineEdit* query;
    QPushButton* searchButton;
    QPushButton* againButton;
    QPushButton* saveButton;

signals:
    void seekRequested(qint64 ms);
    void searchRequested(const QString& text);   // "Izvođač - Naslov"; "" = ponovo za pesmu koja svira
    void saveRequested();

private:
    void activated(QListWidgetItem* item);
    void searchTyped();

    std::optional<Lyrics> lyrics_;
    int currentLine_ = -1;
    QColor accent_;
    QElapsedTimer sinceUserScroll_;
    bool userScrolled_ = false;
    bool scrolling_ = false;
};

}  // namespace aw::builtin
