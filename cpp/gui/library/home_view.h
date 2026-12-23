#pragma once

#include <QWidget>
#include "library/listening.h"

class QComboBox;
class QLabel;
class QListWidget;
class QLineEdit;
class QPushButton;
class QTabBar;
class QTreeWidget;

namespace aw {
class CoverLoader;
class HomeView : public QWidget {
    Q_OBJECT
public:
    explicit HomeView(const QString& path, QWidget* parent, CoverLoader* covers = nullptr);
    void record(const Track& track);
    void openHistory();
    void openHome();
    std::shared_ptr<const Listening> data() const { return data_; }
    void markTrack(const Track& track, bool favorite, int rating);
signals:
    void listeningChanged();
    void playRequested(const aw::TrackList& tracks, int start);
    void albumRequested(const aw::TrackPtr& track);
    void backRequested();
protected:
    void hideEvent(QHideEvent* event) override;
    void showEvent(QShowEvent* event) override;
private:
    Listening::Page page() const;
    int selected() const;
    void refresh();
    void updateButtons();
    void play();
    void mark(bool favorite, int rating);
    void editRule(int index);
    void reloadRules(int selected);
    void buildCards(int current);
    QLabel* heading_;
    std::shared_ptr<Listening> data_;
    CoverLoader* covers_;
    QListWidget* cards_;
    QLineEdit* search_;
    QPushButton* remove_;
    QPushButton* editRule_;
    QPushButton* deleteRule_;
    QWidget* tools_;
    QList<ListeningItem> rows_;
    QTabBar* tabs_;
    QComboBox* rule_;
    QTreeWidget* table_;
    QLabel* status_;
    QPushButton* play_;
    QPushButton* favorite_;
    QComboBox* rating_;
    QPushButton* clear_;
};
}
