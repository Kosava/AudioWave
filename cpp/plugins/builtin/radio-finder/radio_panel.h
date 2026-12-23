// cpp/plugins/builtin/radio-finder/radio_panel.h
// Panel Radio Finder: pretraga stanica po imenu, zemlji, žanru i formatu, lista rezultata i omiljene.
#pragma once

#include <functional>
#include <optional>

#include <QIcon>
#include <QTreeView>
#include <QWidget>

#include "radio-finder/favicons.h"
#include "radio-finder/favorites.h"
#include "radio-finder/radio_api.h"

class QAction;
class QComboBox;
class QLabel;
class QLineEdit;
class QMimeData;
class QPushButton;
class QStandardItem;
class QStandardItemModel;
class QTabBar;
class QTimer;
class QToolButton;

namespace aw::builtin {

inline constexpr int kStationRole = Qt::UserRole + 1;
inline constexpr int kStationSortRole = Qt::UserRole + 2;
inline constexpr int kSearchTab = 0;
inline constexpr int kFavoritesTab = 1;
inline constexpr int kRadioSearchDelayMs = 450;

// Lista stanica. Stanice se prevlače u plejlistu (ili na njen tab) zajedno sa imenom.
class ResultsView : public QTreeView {
    Q_OBJECT

public:
    using DragData = std::function<QMimeData*(const QList<Station>&)>;

    explicit ResultsView(DragData dragData, QWidget* parent = nullptr);
    QList<Station> selectedStations() const;

signals:
    void stationActivated(const aw::builtin::Station& station);

protected:
    void resizeEvent(QResizeEvent* event) override;
    void startDrag(Qt::DropActions supported) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    DragData dragData_;
};

class RadioFinderPanel : public QWidget {
    Q_OBJECT

public:
    using IconFor = std::function<QIcon(const QString&)>;

    RadioFinderPanel(RadioBrowserClient* client, Favorites* favorites, FaviconLoader* favicons, IconFor icon,
                     std::function<bool()> hideBroken, ResultsView::DragData dragData, QWidget* parent = nullptr);

    // Prvi prikaz panela: liste zemalja i žanrova i najpopularnije stanice (tek tada ide na mrežu).
    void ensureLoaded();
    void focusSearch();
    void refreshIcons();
    void setPlaying(const QString& url);
    std::optional<Station> selectedStation() const;
    SearchQuery currentQuery() const;
    void runSearch();
    void loadMore();
    void toggleFavorite(const Station& station);
    void onHeaderClicked(int column);
    QStringList names() const;
    Station stationAt(int row) const;

    QLineEdit* search;
    QComboBox* country;
    QComboBox* genre;
    QComboBox* codec;
    QComboBox* sort;
    QTabBar* tabs;
    QStandardItemModel* model;
    ResultsView* view;
    QLabel* status;
    QPushButton* retryButton;
    QPushButton* moreButton;
    QToolButton* playButton;
    QToolButton* addButton;
    QToolButton* favoriteButton;
    QWidget* filters;

signals:
    void playRequested(const aw::builtin::Station& station);
    void addRequested(const aw::builtin::Station& station);
    void infoRequested(const aw::builtin::Station& station);

private:
    void setStatus(const QString& text, bool error = false);
    void updateTabTitles();
    void updateButtons();
    void showMode();
    void showFavorites();
    void fill(const QList<Station>& stations);
    void applySort();
    void append(const Station& station);
    void updateSearchStatus();
    void onStations(int number, const QList<Station>& stations, const SearchQuery& query);
    void onFailed(int number, const QString& message);
    void retry();
    void onCountries(const QList<Country>& countries);
    void onTags(const QList<Tag>& tags);
    void onIcon(const QString& url, const QIcon& icon);
    void onTextChanged();
    void onReturn();
    void withSelected(const std::function<void(const Station&)>& action);
    void contextMenu(const QPoint& pos);

    RadioBrowserClient* client_;
    Favorites* favorites_;
    FaviconLoader* favicons_;
    IconFor icon_;
    std::function<bool()> hideBroken_;
    bool loaded_ = false;
    std::optional<SearchQuery> query_;
    QList<Station> results_;
    bool moreAvailable_ = false;
    QString playingUrl_;
    bool error_ = false;
    std::optional<std::pair<int, Qt::SortOrder>> sort_;   // nullopt = redosled servera (izbor „Sort“)
    QAction* searchIcon_ = nullptr;
    QTimer* timer_ = nullptr;
};

}  // namespace aw::builtin
