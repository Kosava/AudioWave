// cpp/gui/playlist/playlist_view.h
// Prikaz plejliste: selekcija, Drag & Drop sa linijom ciljne pozicije, tastatura i kontekstni meni.
//
// View ne menja plejlistu sam: emituje namere (premesti, dodaj fajlove, ukloni, pusti), a glavni
// prozor ih izvršava kroz komande, pa je sve poništivo. Raspored kolona (vidljive kolone redom i
// širine) je isti za sve plejliste i čuva se u podešavanjima.
//
// Dva rasporeda (Preferences → Playlist): u jednom redu („12. Artist - Naslov … 3:58“, kao u PyQt6
// verziji, podrazumevano) ili u kolonama sa zaglavljem. U jednom redu se vidi samo kolona naslova,
// koju crta CompactRowDelegate; izbor kolona se pamti za raspored u kolonama.
#pragma once

#include <optional>

#include <QAction>
#include <QList>
#include <QMap>
#include <QPointer>
#include <QSet>
#include <QTableView>
#include <QTimer>
#include <QUuid>

#include "playlist/compact_row_delegate.h"
#include "playlist/playlist_filter.h"
#include "playlist/playlist_mime.h"
#include "playlist/playlist_model.h"

namespace aw {

using BeforeId = std::optional<int>;   // entryId ispred kog se ubacuje; nullopt = kraj plejliste
using ColumnWidths = QMap<Column, int>;

inline const QString kEmptyPlaylistHint =
    QStringLiteral("Drop audio files or folders here\nor use File → Add Files (Ctrl+O)");

class PlaylistView : public QTableView {
    Q_OBJECT

public:
    explicit PlaylistView(QWidget* parent = nullptr);

    // ---- model i kolone ---------------------------------------------------
    // Model koji prikaz koristi (filter nad modelom plejliste) ili nullptr.
    PlaylistFilterModel* rowsModel() const;
    PlaylistModel* playlistModel() const;
    void setModel(QAbstractItemModel* model) override;

    // Vidljive kolone u redosledu prikaza i njihove širine (u pikselima).
    std::pair<QList<Column>, ColumnWidths> columnLayout();
    // Primenjuje raspored; naslov je uvek vidljiv, duple kolone se preskaču.
    void setColumnLayout(const QList<Column>& columns, const std::optional<ColumnWidths>& widths = std::nullopt);
    int defaultWidth(Column column) const;
    // Raspored u jednom redu (true) ili u kolonama.
    void setCompact(bool compact);
    bool compact() const { return compact_; }
    CompactRowDelegate* compactDelegate() const { return compactDelegate_; }
    // Boja oznake LIVE i ikonica radija za stanice bez logotipa.
    void setRadioStyle(const QColor& color, const QIcon& icon);
    void resetColumns();
    // Uključena kolona dolazi na kraj; isključena nestaje (naslov se ne može isključiti).
    void setColumnVisible(Column column, bool visible);
    void fitColumns();
    // Stavka „Choose Columns…“ u meniju zaglavlja otvara Preferences → Playlist.
    void setPreferencesAction(QAction* action) { preferencesAction_ = action; }
    QMenu* buildHeaderMenu();

    // ---- selekcija ----------------------------------------------------------
    // Selektovani (vidljivi) unosi, u redosledu plejliste.
    QList<int> selectedEntryIds() const;
    std::optional<int> currentEntryId() const;
    void selectEntries(const QSet<int>& entryIds, bool scroll = true);
    // Pomera listu da se red vidi, bez menjanja selekcije (praćenje pesme koja svira).
    void scrollToEntry(int entryId);
    // Veličina slova u listi (Preferences → Appearance); visina redova je prati.
    void setListFont(const QFont& font);
    // Selektuje red prikaza (ograničen na postojeće redove).
    void selectRow(int row);
    // Posle izmene: selekcija koju je komanda odredila; posle uklanjanja — red koji je zauzeo mesto.
    // Dodavanje (npr. skeniranje foldera) ne menja selekciju korisnika; undo/redo je vraća.
    void restoreSelection(const PlaylistChange& change);
    // Pamti prvi selektovani red pre uklanjanja, da se posle selektuje red koji ga zameni.
    void rememberRemovalRow();

    // ---- prevlačenje ----------------------------------------------------------
    // entryId ispred kog se spušta (nullopt = kraj). Ista pravila kao Qt linija pozicije.
    BeforeId dropTarget(const QPointF& pos) const;
    QUuid playlistId() const;

signals:
    void ratingRequested(int entryId, int stars);
    void entryActivated(int entryId);   // dvoklik, Enter
    void entriesDropped(const QUuid& sourcePlaylist, const QList<int>& entryIds, aw::BeforeId beforeId, bool copy);
    void sourcesDropped(const QStringList& sources, aw::BeforeId beforeId);
    void tracksDropped(const QList<aw::DraggedTrack>& tracks, aw::BeforeId beforeId);
    void removeRequested();
    void moveRequested(int direction);   // -1 gore, +1 dole
    void columnsChanged();               // korisnik je promenio kolone (redosled, širina, izbor)

protected:
    void resizeEvent(QResizeEvent* event) override;
    void startDrag(Qt::DropActions supportedActions) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    void applyColumns();
    void fitTitle();
    void rememberWidths();
    void onHeaderMoved();
    void onHeaderResized(int logical, int oldSize, int newSize);
    void showHeaderMenu(const QPoint& pos);
    bool accepts(const QMimeData* mime) const;
    Qt::DropAction dropAction(const QMimeData* mime, Qt::KeyboardModifiers modifiers) const;

    int lineHeight(const QFont& font) const;   // visina reda za slova `font`
    std::optional<int> removalRow_;
    bool compact_ = false;
    CompactRowDelegate* compactDelegate_ = nullptr;
    QList<Column> columns_;   // vidljive kolone, redom
    ColumnWidths widths_;
    bool titleAuto_ = true;   // naslov popunjava slobodan prostor dok korisnik sam ne promeni širine
    bool applying_ = false;
    QPointer<QAction> preferencesAction_;
    QTimer resizeTimer_;
};

}  // namespace aw
