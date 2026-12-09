// cpp/gui/player/up_next_panel.h
// Panel „Up Next“: pesme u redu (Play Next / Add to Queue) i nastavak iz plejliste koja svira.
//
// Dvoklik pušta stavku, Delete uklanja stavku iz reda. Panel je dock sa desne strane,
// podrazumevano skriven (View → Up Next).
#pragma once

#include <QDockWidget>
#include <QListWidget>
#include <QPushButton>

#include "playback/playlist_player.h"

namespace aw {

inline constexpr int kUpNextPreviewLimit = 30;

class UpNextPanel;

class QueueList : public QListWidget {
    Q_OBJECT

public:
    explicit QueueList(UpNextPanel* panel);

protected:
    void keyPressEvent(QKeyEvent* event) override;

private:
    UpNextPanel* panel_;
};

class UpNextPanel : public QDockWidget {
    Q_OBJECT

public:
    explicit UpNextPanel(PlaylistPlayer* player, QWidget* parent = nullptr);

    void refresh();
    void removeSelected();
    // Pušta stavku liste (dvoklik); stavka iz reda se pri tome uklanja iz njega.
    void playItem(QListWidgetItem* item);

    QueueList* list;
    QPushButton* removeButton;
    QPushButton* clearButton;

private:
    void addHeader(const QString& text);
    void addStep(const NextStep& step, const QString& prefix, int queueIndex = -1);
    void updateButtons();

    PlaylistPlayer* player_;
    QList<NextStep> steps_;   // stavke liste (indeks u ROLE_STEP)
};

}  // namespace aw
