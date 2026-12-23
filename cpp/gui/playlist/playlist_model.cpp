// cpp/gui/playlist/playlist_model.cpp
#include "playlist/playlist_model.h"

#include <algorithm>
#include <cmath>

#include <QApplication>
#include <QFont>
#include <QDateTime>
#include "library/listening.h"
#include <QLoggingCategory>
#include <QPalette>

#include "model/formats.h"
#include "playlist/playlist_mime.h"
#include "util/time_format.h"

namespace aw {

Q_LOGGING_CATEGORY(lcPlaylistModel, "audiowave.gui.playlist.playlist_model")

namespace {

struct ColumnInfo {
    Column column;
    const char* header;
    const char* key;
};

constexpr ColumnInfo kColumns[kColumnCount] = {
    {Column::Number, "#", "number"},
    {Column::Title, "Title", "title"},
    {Column::Artist, "Artist", "artist"},
    {Column::Album, "Album", "album"},
    {Column::Duration, "Duration", "duration"},
    {Column::AlbumArtist, "Album Artist", "album_artist"},
    {Column::Genre, "Genre", "genre"},
    {Column::Year, "Year", "year"},
    {Column::TrackNumber, "Track", "track_number"},
    {Column::Format, "Format", "format"},
    {Column::FileName, "File Name", "file_name"},
    {Column::Path, "Folder", "path"},
    {Column::Rating, "Rating", "rating"},
    {Column::Plays, "Plays", "plays"},
    {Column::LastPlayed, "Last played", "last_played"},
};

}  // namespace

QList<Column> allColumns() {
    QList<Column> list;
    for (const ColumnInfo& info : kColumns) list.append(info.column);
    return list;
}

QList<Column> defaultColumns() { return {Column::Artist, Column::Title, Column::Duration}; }

QString columnHeader(Column column) { return QString::fromUtf8(kColumns[static_cast<int>(column)].header); }

QString columnKey(Column column) { return QString::fromLatin1(kColumns[static_cast<int>(column)].key); }

std::optional<Column> columnFromKey(const QString& key) {
    for (const ColumnInfo& info : kColumns) {
        if (key == QLatin1StringView(info.key)) return info.column;
    }
    return std::nullopt;
}

bool rightAligned(Column column) {
    return column == Column::Duration || column == Column::Year || column == Column::TrackNumber;
}

std::optional<SortField> sortFieldFor(Column column) {
    switch (column) {
        case Column::Title: return SortField::Title;
        case Column::Artist: return SortField::Artist;
        case Column::Album: return SortField::Album;
        case Column::Duration: return SortField::Duration;
        case Column::AlbumArtist: return SortField::AlbumArtist;
        case Column::Genre: return SortField::Genre;
        case Column::Year: return SortField::Year;
        case Column::TrackNumber: return SortField::TrackNumber;
        case Column::FileName: return SortField::FileName;
        case Column::Path: return SortField::Path;
        case Column::Number:
        case Column::Rating:
        case Column::Plays:
        case Column::LastPlayed:
        case Column::Format: return std::nullopt;
    }
    return std::nullopt;
}

QString formatText(const Track& track) {
    if (track.isStream()) return QStringLiteral("Stream");
    const QString codec = (track.codec.isEmpty() ? fileExtension(track.uri) : track.codec).toUpper();
    static const QStringList lossy{QStringLiteral("MP3"), QStringLiteral("AAC"), QStringLiteral("VORBIS"),
                                   QStringLiteral("OPUS"), QStringLiteral("WMA"), QStringLiteral("M4A"),
                                   QStringLiteral("OGG")};
    if (track.bitrate.value_or(0) != 0 && lossy.contains(codec)) {
        const int bitrate = *track.bitrate;
        const qint64 kbps = bitrate > 10'000 ? static_cast<qint64>(std::nearbyint(bitrate / 1000.0)) : bitrate;
        return QStringLiteral("%1 · %2 kbps").arg(codec).arg(kbps);
    }
    if (track.sampleRate.value_or(0) != 0) {
        return QStringLiteral("%1 · %2 kHz").arg(codec, QString::number(*track.sampleRate / 1000.0, 'g', 6));
    }
    return codec;
}

QString trackFolder(const Track& track) {
    if (track.isStream()) return track.uri;
    QString path = track.uri;
    while (path.size() > 1 && path.endsWith(u'/')) path.chop(1);
    const qsizetype slash = path.lastIndexOf(u'/');
    if (slash < 0) return QStringLiteral(".");
    if (slash == 0) return QStringLiteral("/");
    return path.left(slash);
}

PlaylistModel::PlaylistModel(PlaylistPtr playlist, IconProviderFn playingIcon, QObject* parent,
                             ColorProviderFn playingColor)
    : QAbstractTableModel(parent),
      playlist_(std::move(playlist)),
      rows_(playlist_->entries()),
      playingIcon_(std::move(playingIcon)),
      playingColor_(std::move(playingColor)) {
    subscription_ = connect(playlist_.get(), &Playlist::contentChanged, this, &PlaylistModel::applyChange);
}

PlaylistModel::~PlaylistModel() { detach(); }

void PlaylistModel::detach() { disconnect(subscription_); }

const PlaylistEntry* PlaylistModel::entryAt(int row) const {
    return row >= 0 && row < rows_.size() ? &rows_.at(row) : nullptr;
}

int PlaylistModel::rowOf(int entryId) const { return playlist_->findIndex(entryId).value_or(-1); }

void PlaylistModel::setPlaying(std::optional<int> entryId) {
    if (entryId == playingId_) return;
    const int oldRow = playingId_ ? rowOf(*playingId_) : -1;
    playingId_ = entryId;
    const int newRow = entryId ? rowOf(*entryId) : -1;
    for (int row : {oldRow, newRow}) {
        if (row >= 0) emit dataChanged(index(row, 0), index(row, kColumnCount - 1));
    }
}

void PlaylistModel::setQueuePositions(const QHash<int, int>& positions) {
    if (positions == queuePositions_) return;
    QSet<int> changed;
    for (auto it = positions.cbegin(); it != positions.cend(); ++it) {
        if (queuePositions_.value(it.key(), 0) != it.value()) changed.insert(it.key());
    }
    for (auto it = queuePositions_.cbegin(); it != queuePositions_.cend(); ++it) {
        if (!positions.contains(it.key())) changed.insert(it.key());
    }
    queuePositions_ = positions;
    const int number = static_cast<int>(Column::Number);
    for (int entryId : changed) {
        const int row = rowOf(entryId);
        if (row >= 0) emit dataChanged(index(row, number), index(row, number));
    }
}

void PlaylistModel::refreshAll() {
    if (!rows_.isEmpty()) emit dataChanged(index(0, 0), index(static_cast<int>(rows_.size()) - 1, kColumnCount - 1));
}

void PlaylistModel::refreshRows(const QList<int>& entryIds) {
    for (int entryId : entryIds) {
        const int row = rowOf(entryId);
        if (row >= 0) emit dataChanged(index(row, 0), index(row, kColumnCount - 1));
    }
}

void PlaylistModel::refreshUri(const QString& uri) {
    for (int row = 0; row < rows_.size(); ++row) {
        if (rows_.at(row).track->uri == uri) emit dataChanged(index(row, 0), index(row, kColumnCount - 1));
    }
}

void PlaylistModel::setStationIcons(StationIconFn provider) {
    stationIcon_ = std::move(provider);
    refreshAll();
}

void PlaylistModel::setNowPlayingText(const QString& text) {
    if (text == nowPlaying_) return;
    nowPlaying_ = text;
    if (playingId_) refreshRows({*playingId_});
}

bool PlaylistModel::streamsOnly() const {
    if (rows_.isEmpty()) return false;
    return std::all_of(rows_.cbegin(), rows_.cend(), [](const PlaylistEntry& entry) { return entry.track->isStream(); });
}

int PlaylistModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(rows_.size());
}

int PlaylistModel::columnCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : kColumnCount; }

QVariant PlaylistModel::headerData(int section, Qt::Orientation orientation, int role) const {
    if (orientation != Qt::Horizontal || section < 0 || section >= kColumnCount) return {};
    if (role == Qt::DisplayRole) return columnHeader(static_cast<Column>(section));
    if (role == Qt::TextAlignmentRole && rightAligned(static_cast<Column>(section))) {
        return static_cast<int>(Qt::AlignRight | Qt::AlignVCenter);
    }
    return {};
}

QString PlaylistModel::displayText(const PlaylistEntry& entry, int row, Column column) const {
    const Track& track = *entry.track;
    switch (column) {
        case Column::Number: {
            const int queued = queuePositions_.value(entry.entryId, 0);
            return queued ? QStringLiteral("%1 [%2]").arg(row + 1).arg(queued) : QString::number(row + 1);
        }
        case Column::Title: return track.displayTitle();
        case Column::Artist: return track.artist;
        case Column::Album: return track.album;
        case Column::Duration: return track.durationMs ? formatMs(track.durationMs) : QString();
        case Column::AlbumArtist: return track.albumArtist;
        case Column::Genre: return track.genre;
        case Column::Year: return track.year.value_or(0) ? QString::number(*track.year) : QString();
        case Column::TrackNumber: {
            if (!track.trackNo.value_or(0)) return {};
            if (track.discNo.value_or(0) > 1) {
                return QStringLiteral("%1.%2").arg(*track.discNo).arg(*track.trackNo, 2, 10, QChar(u'0'));
            }
            return QString::number(*track.trackNo);
        }
        case Column::Format: return formatText(track);
        case Column::FileName: return track.fileName();
        case Column::Path: return trackFolder(track);
        case Column::Rating:
        case Column::Plays:
        case Column::LastPlayed: {
            const auto stats = listening_ ? listening_->stats(track.uri) : ListeningStats{};
            if (column == Column::Plays) return QString::number(stats.plays);
            if (column == Column::Rating) return QString(stats.rating, u'★') + QString(5 - stats.rating, u'☆');
            return stats.last ? QDateTime::fromMSecsSinceEpoch(stats.last).toString(QStringLiteral("yyyy-MM-dd HH:mm")) : QString();
        }
    }
    return {};
}

QVariant PlaylistModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= rows_.size()) return {};
    const PlaylistEntry& entry = rows_.at(index.row());
    const Track& track = *entry.track;
    const auto column = static_cast<Column>(index.column());
    const bool playing = playingId_ && *playingId_ == entry.entryId;

    switch (role) {
        case Qt::DisplayRole: return displayText(entry, index.row(), column);
        case kEntryIdRole: return entry.entryId;
        case kStreamRole: return track.isStream();
        case kPlayingRole: return playing;
        case kStationIconRole:
            if (track.isStream() && stationIcon_) {
                const QIcon icon = stationIcon_(track.uri);
                if (!icon.isNull()) return icon;
            }
            return {};
        case kNowPlayingRole: return playing && track.isStream() ? nowPlaying_ : QString();
        case Qt::ToolTipRole: {
            QString tip = track.available ? track.uri : track.uri + QStringLiteral("\nFile not found");
            const int queued = queuePositions_.value(entry.entryId, 0);
            return queued ? tip + QStringLiteral("\nQueued: #%1").arg(queued) : tip;
        }
        case Qt::TextAlignmentRole:
            if (rightAligned(column)) return static_cast<int>(Qt::AlignRight | Qt::AlignVCenter);
            return {};
        case Qt::ForegroundRole:
            if (!track.available) return QApplication::palette().color(QPalette::Disabled, QPalette::Text);
            if (playing && playingColor_) return playingColor_();
            return {};
        case Qt::FontRole:
            if (playing) {
                QFont font = QApplication::font();
                font.setBold(true);
                return font;
            }
            return {};
        case Qt::DecorationRole:
            if (column != Column::Title) return {};
            if (playing && playingIcon_) return playingIcon_();
            if (track.isStream() && stationIcon_) {   // raspored u kolonama: logotip stanice pred imenom
                const QIcon icon = stationIcon_(track.uri);
                if (!icon.isNull()) return icon;
            }
            return {};
        default: return {};
    }
}

Qt::ItemFlags PlaylistModel::flags(const QModelIndex& index) const {
    if (!index.isValid()) return Qt::ItemIsDropEnabled;   // spuštanje samo između redova, nikad „na“ red
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled;
}

Qt::DropActions PlaylistModel::supportedDropActions() const { return Qt::MoveAction | Qt::CopyAction; }

Qt::DropActions PlaylistModel::supportedDragActions() const { return Qt::MoveAction | Qt::CopyAction; }

QStringList PlaylistModel::mimeTypes() const { return {kEntriesMime, QStringLiteral("text/uri-list")}; }

QMimeData* PlaylistModel::mimeData(const QModelIndexList& indexes) const {
    QList<int> rows;
    for (const QModelIndex& i : indexes) {
        if (i.isValid() && !rows.contains(i.row())) rows.append(i.row());
    }
    std::sort(rows.begin(), rows.end());
    QList<int> ids;
    for (int row : rows) ids.append(rows_.at(row).entryId);
    return encodeEntries(playlist_->id(), ids);
}

void PlaylistModel::applyChange(const PlaylistChange& change) {
    const EntryList& final = playlist_->entries();
    for (const ChangeOp& op : change.ops) {
        if (const auto* removed = std::get_if<RowsRemoved>(&op)) {
            if (removed->count <= 0) continue;
            beginRemoveRows({}, removed->start, removed->start + removed->count - 1);
            rows_.remove(removed->start, removed->count);
            endRemoveRows();
        } else if (const auto* inserted = std::get_if<RowsInserted>(&op)) {
            if (inserted->count <= 0) continue;
            // Plejlista emituje ubacivanja rastućim redom na kraju niza promena,
            // pa su njihove pozicije i u konačnom stanju iste.
            beginInsertRows({}, inserted->start, inserted->start + inserted->count - 1);
            rows_.insert(inserted->start, inserted->count, PlaylistEntry{});
            for (int i = 0; i < inserted->count; ++i) rows_[inserted->start + i] = final.at(inserted->start + i);
            endInsertRows();
        } else if (std::holds_alternative<LayoutChanged>(op)) {
            emit layoutAboutToBeChanged();
            // Trajni indeksi (selekcija, trenutni red) prate unos na novo mesto.
            const QModelIndexList persistent = persistentIndexList();
            QList<int> ids;
            ids.reserve(persistent.size());
            for (const QModelIndex& i : persistent) ids.append(rows_.at(i.row()).entryId);
            rows_ = final;
            QModelIndexList moved;
            moved.reserve(persistent.size());
            for (qsizetype k = 0; k < persistent.size(); ++k) {
                const int row = rowOf(ids.at(k));
                moved.append(row >= 0 ? index(row, persistent.at(k).column()) : QModelIndex());
            }
            changePersistentIndexList(persistent, moved);
            emit layoutChanged();
        } else if (std::holds_alternative<ContentReset>(op)) {
            beginResetModel();
            rows_ = final;
            endResetModel();
        }
    }
    bool same = rows_.size() == final.size();
    for (qsizetype i = 0; same && i < rows_.size(); ++i) {
        same = rows_.at(i).entryId == final.at(i).entryId && rows_.at(i).track == final.at(i).track;
    }
    if (!same) {
        qCWarning(lcPlaylistModel, "playlist model out of sync after %s; resetting", qUtf8Printable(change.label));
        beginResetModel();
        rows_ = final;
        endResetModel();
    }
    if (!rows_.isEmpty()) {   // brojevi redova (#) iza promene su se pomerili
        const int number = static_cast<int>(Column::Number);
        emit dataChanged(index(0, number), index(static_cast<int>(rows_.size()) - 1, number));
    }
}

}  // namespace aw
