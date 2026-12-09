// cpp/core/playlist/playlist.h
// Playlist: uređena lista unosa sa sopstvenom Undo/Redo istorijom i stanjem čuvanja.
//
// Spolja se menja isključivo kroz komande (direktno `execute()` ili pomoćne metode kao
// `addTracks()`, `moveEntries()`…), pa je svaka izmena poništiva. Metode `insertAt`,
// `removeIndices`… su primitivne operacije koje koriste samo komande iz commands.h.
//
// Plejliste se dele preko PlaylistPtr (std::shared_ptr): red reprodukcije i „Up Next“
// drže plejlistu živom i kad se njen tab zatvori, isto kao u Python verziji.
#pragma once

#include <memory>
#include <optional>
#include <random>
#include <utility>

#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <QUuid>

#include "playlist/changes.h"
#include "playlist/commands.h"
#include "playlist/entry.h"
#include "playlist/history.h"
#include "playlist/sorting.h"

namespace aw {

inline const QString kDefaultPlaylistName = QStringLiteral("Playlist");

struct PlaylistStats {
    int trackCount = 0;
    qint64 durationMs = 0;      // zbir poznatih trajanja
    int unknownDurations = 0;   // unosi bez poznatog trajanja (streamovi, još nepročitani fajlovi)
};

struct PlaylistOptions {
    QString filePath;            // prazno = nije povezana sa fajlom
    QString fileFormat;          // "m3u8", "m3u", "pls", "awpl" ili prazno
    int historyLimit = 500;
    QUuid id;                    // null = novi
    // Privremena plejlista (npr. rezultati pretrage biblioteke): ne čuva se u sesiji
    // i zatvara se bez pitanja o nesačuvanim izmenama.
    bool transient = false;
};

class Playlist;
using PlaylistPtr = std::shared_ptr<Playlist>;

class Playlist : public QObject {
    Q_OBJECT

public:
    static constexpr int kDefaultHistoryLimit = 500;

    explicit Playlist(const QString& name = kDefaultPlaylistName, const PlaylistOptions& options = {});
    ~Playlist() override;

    static PlaylistPtr create(const QString& name = kDefaultPlaylistName, const PlaylistOptions& options = {});
    // Sadržaj je početno stanje (npr. učitana iz fajla): bez istorije, nije izmenjena.
    static PlaylistPtr fromTracks(const QString& name, const TrackList& tracks, const PlaylistOptions& options = {});

    // ---- osnovni pristup ------------------------------------------------
    QUuid id() const { return id_; }
    bool transient() const { return transient_; }
    QString name() const { return name_; }
    QString filePath() const { return filePath_; }
    QString fileFormat() const { return fileFormat_; }
    const EntryList& entries() const { return entries_; }
    quint64 revision() const { return revision_; }
    bool dirty() const;
    int size() const { return static_cast<int>(entries_.size()); }
    bool isEmpty() const { return entries_.isEmpty(); }
    const PlaylistEntry& at(int index) const { return entries_.at(index); }
    bool contains(int entryId) const { return index().contains(entryId); }
    // Indeks unosa; baca std::out_of_range ako ga nema.
    int indexOf(int entryId) const;
    std::optional<int> findIndex(int entryId) const;
    const PlaylistEntry& entry(int entryId) const { return entries_.at(indexOf(entryId)); }
    // Postojeći unosi iz `entryIds`, u redosledu plejliste (nepoznati ID-jevi se preskaču).
    EntryList entriesByIds(const QList<int>& entryIds) const;
    // Novi unosi sa jedinstvenim ID-jevima ove plejliste (još nisu dodati).
    EntryList makeEntries(const TrackList& tracks);
    PlaylistStats stats() const;
    PlaylistHistory& history() { return history_; }
    const PlaylistHistory& history() const { return history_; }

    // ---- komande i istorija ----------------------------------------------
    // Izvršava komandu i beleži je u istoriju. Vraća false ako ništa nije promenjeno.
    // Baca std::invalid_argument ako komanda pripada drugoj plejlisti.
    bool execute(std::unique_ptr<PlaylistCommand> command, const QSet<int>& selection = {});
    bool undo();
    bool redo();
    bool canUndo() const { return history_.canUndo(); }
    bool canRedo() const { return history_.canRedo(); }

    // ---- operacije visokog nivoa (sve prolaze kroz komande) ----------------
    // Dodaje pesme na `index` (nullopt = na kraj). Vraća nove unose.
    EntryList addTracks(const TrackList& tracks, std::optional<int> index = std::nullopt,
                        const QString& mergeKey = {}, const QSet<int>& selection = {});
    int removeEntries(const QList<int>& entryIds);
    bool moveEntries(const QList<int>& entryIds, std::optional<int> beforeId, const QSet<int>& selection = {});
    bool sort(SortField field, bool descending = false, const QSet<int>& selection = {});
    bool reverse(const QSet<int>& selection = {});
    bool shuffle(std::mt19937* rng = nullptr, const QSet<int>& selection = {});
    bool clear();
    bool replaceTracks(const TrackList& tracks, const QString& label = QStringLiteral("Replace Contents"));
    // Uklanja ponovljena pojavljivanja istog izvora; prvo pojavljivanje ostaje.
    int removeDuplicates();
    int removeUnavailable();

    // ---- ime, fajl, čuvanje ----------------------------------------------
    bool rename(const QString& name);
    // Poziva se posle uspešnog upisa na disk (prazan argument = bez promene).
    void markSaved(const QString& filePath = {}, const QString& fileFormat = {});
    // Označava plejlistu kao nesačuvanu i bez komande (npr. duplikat koji još nije snimljen).
    void markModified();
    // Nova, nesačuvana plejlista sa istim pesmama i novim unosima; istorija se ne kopira.
    PlaylistPtr duplicate(const QString& name = {}) const;

    // ---- primitivne operacije (samo za komande) ---------------------------
    RowsInserted insertAt(int index, const EntryList& entries);
    // Uklanja unose na datim indeksima. Vraća (indeks, unos) parove rastuće i promene, od kraja ka početku.
    std::pair<QList<std::pair<int, PlaylistEntry>>, ChangeOps> removeIndices(QList<int> indices);
    // Vraća unose na originalne indekse (rastuće), uz grupisanje uzastopnih u jednu operaciju.
    ChangeOps restore(const QList<std::pair<int, PlaylistEntry>>& removed);
    ChangeOps applyOrder(const QList<int>& entryIds);
    ChangeOps replaceAll(const EntryList& entries);

signals:
    void contentChanged(const aw::PlaylistChange& change);
    void stateChanged();   // ime, putanja, dirty, undo/redo dostupnost

private:
    const QHash<int, int>& index() const;
    void invalidate() { positionsValid_ = false; }
    void notify(const ChangeOps& ops, ChangeReason reason, const QString& label, const QSet<int>& selection);

    QUuid id_;
    bool transient_;
    QString name_;
    EntryList entries_;
    mutable QHash<int, int> positions_;
    mutable bool positionsValid_ = false;
    int nextId_ = 1;
    QString filePath_;
    QString fileFormat_;
    bool metaDirty_ = false;
    quint64 revision_ = 0;   // raste pri svakoj promeni sadržaja ili stanja (za autosave sesije)
    PlaylistHistory history_;
};

}  // namespace aw

Q_DECLARE_METATYPE(aw::PlaylistPtr)
