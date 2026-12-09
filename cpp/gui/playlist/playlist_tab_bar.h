// cpp/gui/playlist/playlist_tab_bar.h
// Traka tabova plejlista: premeštanje, zatvaranje, preimenovanje na mestu, kontekstni meni,
// spuštanje pesama i fajlova na tab i aktiviranje taba kad se prevučena stavka zadrži iznad njega.
#pragma once

#include <QColor>
#include <QIcon>
#include <QLineEdit>
#include <QList>
#include <QSet>
#include <QPointer>
#include <QTabBar>
#include <QTimer>
#include <QUuid>

#include "playlist/playlist_mime.h"

namespace aw {

class PlaylistTabBar : public QTabBar {
    Q_OBJECT

public:
    static constexpr int kHoverActivateMs = 600;

    explicit PlaylistTabBar(QWidget* parent = nullptr);

    QLineEdit* startRename(int index, const QString& currentName);
    QLineEdit* renameEditor() const { return editor_; }

    // Radio tab (plejlista samo sa stanicama): ikonica radija, blaga pozadina i linija u boji `radio`.
    // Tab se prepoznaje po podatku taba (id plejliste), pa oznaka prati tab i kad se premesti.
    void setRadioTab(int index, bool radio);
    bool isRadioTab(int index) const;
    void setRadioStyle(const QColor& color, const QIcon& icon);
    QColor radioColor() const { return radioColor_; }

signals:
    void renameRequested(int index, const QString& name);
    void tabMenuRequested(int index, const QPoint& globalPos);
    void entriesDroppedOnTab(int index, const QUuid& sourcePlaylist, const QList<int>& entryIds, bool move);
    void sourcesDroppedOnTab(int index, const QStringList& sources);
    void tracksDroppedOnTab(int index, const QList<aw::DraggedTrack>& tracks);

protected:
    void paintEvent(QPaintEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dragLeaveEvent(QDragLeaveEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    void finishRename(bool commit);
    bool accepts(const QMimeData* mime) const;

    int hoverIndex_ = -1;
    QTimer hoverTimer_;
    QPointer<QLineEdit> editor_;
    int editingIndex_ = -1;
    QSet<QUuid> radio_;
    QColor radioColor_{0xf5, 0x9e, 0x0b};
    QIcon radioIcon_;
};

}  // namespace aw
