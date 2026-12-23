// cpp/gui/playlist/playlist_model.h
// Qt tabelarni model jedne plejliste.
//
// Model drži sopstvenu kopiju liste unosa i menja je isključivo na osnovu promena koje plejlista
// emituje (RowsInserted, RowsRemoved, LayoutChanged), uz odgovarajuće begin/end pozive. Prikaz
// zato ažurira samo izmenjene redove, bez resetovanja, i čuva skrol. Nijedan red nema sopstveni QWidget.
#pragma once

#include <functional>
#include <optional>

#include <QAbstractTableModel>
#include <QColor>
#include <QHash>
#include <QIcon>
#include <QList>
#include <QString>

#include "playlist/playlist.h"

namespace aw {
class Listening;

enum class Column {
    Number = 0,
    Title = 1,
    Artist = 2,
    Album = 3,
    Duration = 4,
    // Dodatne kolone, podrazumevano skrivene (desni klik na zaglavlje).
    AlbumArtist = 5,
    Genre = 6,
    Year = 7,
    TrackNumber = 8,
    Format = 9,
    FileName = 10,
    Path = 11,
    Rating,
    Plays,
    LastPlayed,
};

inline constexpr int kColumnCount = 15;
inline constexpr int kEntryIdRole = Qt::UserRole + 1;
// Radio stanice (stream): da li je red stream, logotip stanice i trenutna pesma (samo red koji svira).
inline constexpr int kStreamRole = Qt::UserRole + 2;
inline constexpr int kStationIconRole = Qt::UserRole + 3;
inline constexpr int kNowPlayingRole = Qt::UserRole + 4;
inline constexpr int kPlayingRole = Qt::UserRole + 5;   // red koji svira

QList<Column> allColumns();
// Podrazumevane vidljive kolone, ovim redom.
QList<Column> defaultColumns();
QString columnHeader(Column column);
// Stabilni nazivi kolona za podešavanja (config.json): "artist", "title", "album_artist"…
QString columnKey(Column column);
std::optional<Column> columnFromKey(const QString& key);
bool rightAligned(Column column);
// Polje za sortiranje klikom na zaglavlje (nullopt: kolona se ne sortira).
std::optional<SortField> sortFieldFor(Column column);

// Kratak opis formata za kolonu: npr. „FLAC · 44.1 kHz“, „MP3 · 320 kbps“, „Stream“.
QString formatText(const Track& track);
// Folder pesme (PurePath(uri).parent) ili URL streama.
QString trackFolder(const Track& track);

class PlaylistModel : public QAbstractTableModel {
    Q_OBJECT

public:
    using IconProviderFn = std::function<QIcon()>;
    using ColorProviderFn = std::function<QColor()>;
    using StationIconFn = std::function<QIcon(const QString& uri)>;

    explicit PlaylistModel(PlaylistPtr playlist, IconProviderFn playingIcon = {}, QObject* parent = nullptr,
                           ColorProviderFn playingColor = {});
    ~PlaylistModel() override;

    const PlaylistPtr& playlist() const { return playlist_; }
    std::optional<int> playingEntryId() const { return playingId_; }
    // Prekida vezu sa plejlistom (pre nego što se model odbaci).
    void detach();

    // ---- pristup --------------------------------------------------------
    const PlaylistEntry* entryAt(int row) const;
    // Red unosa ili -1.
    int rowOf(int entryId) const;

    void setPlaying(std::optional<int> entryId);
    // Oznake reda reprodukcije u koloni # (npr. „7 [1]“): entryId → pozicija u redu.
    void setQueuePositions(const QHash<int, int>& positions);
    void refreshAll();
    void refreshRows(const QList<int>& entryIds);
    // Redovi sa datim URI-jem (npr. stigao je logotip stanice).
    void refreshUri(const QString& uri);

    // ---- radio stanice --------------------------------------------------
    void setListening(std::shared_ptr<const Listening> data) { listening_ = std::move(data); }
    void setStationIcons(StationIconFn provider);
    // Naslov koji stream trenutno javlja (ICY), za red koji svira; prazno = nema.
    void setNowPlayingText(const QString& text);
    QString nowPlayingText() const { return nowPlaying_; }
    // Plejlista nije prazna i u njoj su samo stream-ovi (radio tab).
    bool streamsOnly() const;

    // ---- Qt model -------------------------------------------------------
    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;
    Qt::DropActions supportedDropActions() const override;
    Qt::DropActions supportedDragActions() const override;
    QStringList mimeTypes() const override;
    QMimeData* mimeData(const QModelIndexList& indexes) const override;
    // Spuštanje obrađuje PlaylistView, preko komandi (zbog Undo/Redo).
    bool dropMimeData(const QMimeData*, Qt::DropAction, int, int, const QModelIndex&) override { return false; }

private:
    void applyChange(const PlaylistChange& change);
    QString displayText(const PlaylistEntry& entry, int row, Column column) const;

    PlaylistPtr playlist_;
    EntryList rows_;
    std::optional<int> playingId_;
    QHash<int, int> queuePositions_;   // entryId → pozicija u „Up Next“ redu
    IconProviderFn playingIcon_;
    ColorProviderFn playingColor_;
    std::shared_ptr<const Listening> listening_;
    StationIconFn stationIcon_;
    QString nowPlaying_;
    QMetaObject::Connection subscription_;
};

}  // namespace aw
