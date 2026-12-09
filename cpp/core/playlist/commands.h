// cpp/core/playlist/commands.h
// Undo/Redo komande plejliste (Command pattern).
//
// Svaka komanda pripada tačno jednoj plejlisti (`playlistId`) i čuva samo ono što joj treba
// za poništavanje: unose koje je dodala ili uklonila i njihove indekse, a ne kopiju cele
// plejliste. Izuzetak su komande koje po prirodi menjaju ceo redosled (sort, shuffle, reverse,
// clear) i čuvaju prethodni redosled ID-jeva.
//
// `doIt()` i `undo()` vraćaju listu promena; prazna lista znači da komanda ništa nije
// promenila i neće se upisati u istoriju.
#pragma once

#include <optional>
#include <utility>

#include <QList>
#include <QSet>
#include <QString>
#include <QUuid>

#include "playlist/changes.h"
#include "playlist/entry.h"

namespace aw {

class Playlist;

QString tracksLabel(const QString& verb, qsizetype count);

class PlaylistCommand {
public:
    explicit PlaylistCommand(const QUuid& playlistId) : playlistId(playlistId) {}
    virtual ~PlaylistCommand() = default;
    PlaylistCommand(const PlaylistCommand&) = delete;
    PlaylistCommand& operator=(const PlaylistCommand&) = delete;

    virtual ChangeOps doIt(Playlist& playlist) = 0;
    virtual ChangeOps undo(Playlist& playlist) = 0;
    // Pokušava da upije `other` (već izvršenu) u ovu komandu. Podrazumevano: ne.
    virtual bool merge(PlaylistCommand& /*other*/) { return false; }

    QUuid playlistId;
    QString label;
    QSet<int> selectionBefore;   // vraća se posle undo
    QSet<int> selectionAfter;    // postavlja se posle do/redo
};

// Dodaje unose na indeks. Uzastopna dodavanja sa istim `mergeKey` (npr. jedno skeniranje
// foldera u serijama) spajaju se u jedan korak istorije. Prazan ključ = bez spajanja.
class InsertEntries : public PlaylistCommand {
public:
    InsertEntries(const QUuid& playlistId, EntryList entries, int index, QString mergeKey = {});
    ChangeOps doIt(Playlist& playlist) override;
    ChangeOps undo(Playlist& playlist) override;
    bool merge(PlaylistCommand& other) override;

    EntryList entries;
    int index;
    QString mergeKey;
};

class RemoveEntries : public PlaylistCommand {
public:
    RemoveEntries(const QUuid& playlistId, const QList<int>& entryIds);
    ChangeOps doIt(Playlist& playlist) override;
    ChangeOps undo(Playlist& playlist) override;

    QList<int> entryIds;

private:
    QList<std::pair<int, PlaylistEntry>> removed_;
};

// Premešta unose ispred unosa `beforeId` (nullopt = na kraj), čuvajući njihov međusobni redosled.
// Odredište je „ispred unosa X“, a ne indeks; ako je X i sam među premeštenima, koristi se
// prvi sledeći unos koji se ne premešta.
class MoveEntries : public PlaylistCommand {
public:
    MoveEntries(const QUuid& playlistId, const QList<int>& entryIds, std::optional<int> beforeId);
    ChangeOps doIt(Playlist& playlist) override;
    ChangeOps undo(Playlist& playlist) override;

    QList<int> entryIds;
    std::optional<int> beforeId;

private:
    std::optional<int> resolveAnchor(const Playlist& playlist, const QSet<int>& moved) const;
    QList<std::pair<int, PlaylistEntry>> original_;
};

// Postavlja potpuno nov redosled istih unosa (sort, shuffle, reverse).
class ReorderEntries : public PlaylistCommand {
public:
    ReorderEntries(const QUuid& playlistId, QList<int> newOrder, QString label);
    ChangeOps doIt(Playlist& playlist) override;   // baca std::invalid_argument za tuđe ID-jeve
    ChangeOps undo(Playlist& playlist) override;

    QList<int> newOrder;

private:
    std::optional<QList<int>> oldOrder_;
};

// Zamenjuje ceo sadržaj novim unosima (npr. rezultati pretrage biblioteke), kao jedan korak istorije.
class ReplaceEntries : public PlaylistCommand {
public:
    ReplaceEntries(const QUuid& playlistId, EntryList entries, QString label);
    ChangeOps doIt(Playlist& playlist) override;
    ChangeOps undo(Playlist& playlist) override;

    EntryList entries;

private:
    EntryList old_;
};

class ClearPlaylist : public PlaylistCommand {
public:
    explicit ClearPlaylist(const QUuid& playlistId);
    ChangeOps doIt(Playlist& playlist) override;
    ChangeOps undo(Playlist& playlist) override;

private:
    EntryList entries_;
};

}  // namespace aw
