// cpp/gui/library/library_view.h
// Biblioteka u prozoru (View → Library, Ctrl+B): albumi kao mreža omota, izvođači i žanrovi
// (lista levo, njihovi albumi desno) i stranica albuma sa pesmama.
//
// - Klik na album otvara njegovu stranicu; okrugli „play“ na omotu (vidi se kad je miš iznad)
//   odmah pušta album. Dvoklik na pesmu pušta album od te pesme.
// - Desni klik: Play, Play Next, Add to Playlist, New Playlist, Show in Folder.
// - Albumi i pesme se prevlače u plejlistu ili na njen tab (kao fajlovi).
// - Filter iznad traži po albumu, izvođaču, žanru, godini i nazivima pesama.
//
// Prikaz samo čita katalog (LibraryService::catalog()); puštanje i dodavanje radi glavni prozor
// preko signala, pa biblioteka ne zna ništa o plejlistama.
#pragma once

#include <QAbstractListModel>
#include <QButtonGroup>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPushButton>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QTreeWidget>

#include "library/library_service.h"
#include "model/track.h"
#include "player/cover_art.h"
#include "settings/config.h"

namespace aw {

// Albumi (indeksi u katalogu) kao redovi modela.
class AlbumGridModel : public QAbstractListModel {
    Q_OBJECT

public:
    static constexpr int AlbumRole = Qt::UserRole + 1;

    explicit AlbumGridModel(QObject* parent = nullptr);
    void setAlbums(const CatalogPtr& catalog, const QList<int>& albums);
    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;
    QStringList mimeTypes() const override;
    QMimeData* mimeData(const QModelIndexList& indexes) const override;

    int albumAt(int row) const { return albums_.value(row, -1); }
    const QList<int>& albums() const { return albums_; }
    const CatalogPtr& catalog() const { return catalog_; }
    // Stigao omot (ključ je putanja prve pesme albuma): osvežava kartice tog albuma.
    void coverArrived(const QString& path);

private:
    CatalogPtr catalog_;
    QList<int> albums_;
    QHash<QString, QList<int>> rowsByCover_;
};

// Kartica albuma: omot, naziv, izvođač i godina; „play“ na omotu kad je miš iznad.
class AlbumDelegate : public QStyledItemDelegate {
    Q_OBJECT

public:
    static constexpr int kCover = 156;
    static constexpr int kCardWidth = kCover + 20;
    static constexpr int kCardHeight = kCover + 62;
    static constexpr int kPlayRadius = 19;

    AlbumDelegate(CoverLoader* covers, QObject* parent = nullptr);
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    bool editorEvent(QEvent* event, QAbstractItemModel* model, const QStyleOptionViewItem& option,
                     const QModelIndex& index) override;
    // Krug „play“ na omotu kartice u `rect`.
    static QRectF playButtonRect(const QRect& rect);

signals:
    void playClicked(int album);

private:
    CoverLoader* covers_;
};

// Mreža albuma (QListView u režimu ikona).
class AlbumGrid : public QListView {
    Q_OBJECT

public:
    explicit AlbumGrid(CoverLoader* covers, QWidget* parent = nullptr);
    AlbumGridModel* albumModel() const { return model_; }
    AlbumDelegate* albumDelegate() const { return delegate_; }
    QList<int> selectedAlbums() const;

signals:
    void albumActivated(int album);
    void albumPlayed(int album);
    void contextMenuForAlbums(const QList<int>& albums, const QPoint& globalPos);

protected:
    void contextMenuEvent(QContextMenuEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    AlbumGridModel* model_;
    AlbumDelegate* delegate_;
    bool playClicked_ = false;   // klik je bio na „play“ (ne otvara stranicu albuma)
};

// Izvođači ili žanrovi: ime i broj albuma.
class GroupListModel : public QAbstractListModel {
    Q_OBJECT

public:
    explicit GroupListModel(QObject* parent = nullptr);
    void setGroups(const CatalogPtr& catalog, const QList<LibraryGroup>* groups, const QList<int>& rows);
    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    int groupAt(int row) const { return rows_.value(row, -1); }
    int rowOf(const QString& name) const;

private:
    CatalogPtr catalog_;
    const QList<LibraryGroup>* groups_ = nullptr;
    QList<int> rows_;
};

class LibraryView : public QWidget {
    Q_OBJECT

public:
    LibraryView(LibraryService* library, CoverLoader* covers, LibrarySettings* settings, QWidget* parent = nullptr);

    // Režim: "albums" | "artists" | "genres".
    void showMode(const QString& mode);
    QString mode() const { return mode_; }
    void showAlbum(int album);
    void back();   // sa stranice albuma nazad na mrežu
    int shownAlbum() const { return shownAlbum_; }
    void selectGroup(const QString& name);
    void focusFilter();
    // Pesme za plejlistu, sa tagovima iz keša (bez ponovnog čitanja fajlova).
    TrackList tracksOf(const QList<int>& albums) const;
    TrackList tracksAt(const QList<int>& trackIndices) const;
    void refresh();   // posle izmene kataloga ili filtera

    // Delovi (javni zbog testova).
    QToolButton* albumsButton;
    QToolButton* artistsButton;
    QToolButton* genresButton;
    QLineEdit* filter;
    QComboBox* sort;
    QLabel* summary;
    QToolButton* rescanButton;
    QToolButton* foldersButton;
    QStackedWidget* pages;
    AlbumGrid* grid;             // svi albumi
    QListView* groupList;        // izvođači / žanrovi
    AlbumGrid* groupGrid;        // albumi izabranog izvođača / žanra
    QWidget* emptyPage;
    QLabel* emptyText;
    QPushButton* addFolderButton;
    QWidget* albumPage;
    QToolButton* backButton;
    QLabel* albumCover;
    QLabel* albumTitle;
    QLabel* albumArtist;
    QLabel* albumMeta;
    QPushButton* playButton;
    QPushButton* playNextButton;
    QPushButton* addButton;
    QTreeWidget* trackList;

signals:
    void playRequested(const aw::TrackList& tracks, int start);
    void playNextRequested(const aw::TrackList& tracks);
    void addRequested(const aw::TrackList& tracks);
    void newPlaylistRequested(const QString& name, const aw::TrackList& tracks);
    void editTagsRequested(const aw::TrackList& tracks);
    void showInFolderRequested(const QString& path);
    void addFolderRequested();
    void foldersRequested();
    void modeChanged(const QString& mode);

protected:
    void keyPressEvent(QKeyEvent* event) override;

private:
    QWidget* buildAlbumPage();
    void albumMenu(const QList<int>& albums, const QPoint& globalPos);
    void trackMenu(const QPoint& pos);
    void updateGroupAlbums();
    void updateSummary();
    void fillAlbumPage();
    void onCover(const QString& uri, const QImage& image);

    LibraryService* library_;
    CoverLoader* covers_;
    LibrarySettings* settings_;
    QList<int> sortedAlbums_;
    QString cachedSort_;
    CatalogPtr catalog_;
    QString mode_ = QStringLiteral("albums");
    GroupListModel* groupModel_;
    QButtonGroup* modeGroup_;
    int shownAlbum_ = -1;
    QWidget* returnPage_ = nullptr;
    QString scanText_;
};

}  // namespace aw
