// cpp/core/playlist/changes.h
// Opis promena sadržaja plejliste.
//
// Plejlista posle svake komande emituje `PlaylistChange` sa nizom operacija. Operacije važe
// redom kojim su navedene (svaka nad stanjem posle prethodne), pa ih Qt model može direktno
// prevesti u beginInsertRows/beginRemoveRows i slično, bez resetovanja celog prikaza.
#pragma once

#include <variant>

#include <QList>
#include <QMetaType>
#include <QSet>
#include <QString>
#include <QUuid>

namespace aw {

struct RowsInserted {
    int start = 0;
    int count = 0;
    bool operator==(const RowsInserted&) const = default;
};

struct RowsRemoved {
    int start = 0;
    int count = 0;
    bool operator==(const RowsRemoved&) const = default;
};

// Isti unosi, drugačiji redosled (sort, shuffle, vraćanje redosleda).
struct LayoutChanged {
    bool operator==(const LayoutChanged&) const = default;
};

// Sadržaj je zamenjen u celini.
struct ContentReset {
    bool operator==(const ContentReset&) const = default;
};

using ChangeOp = std::variant<RowsInserted, RowsRemoved, LayoutChanged, ContentReset>;
using ChangeOps = QList<ChangeOp>;

enum class ChangeReason { Do, Undo, Redo };

struct PlaylistChange {
    QUuid playlistId;
    ChangeOps ops;
    ChangeReason reason = ChangeReason::Do;
    QString label;
    QSet<int> selection;   // entry_id-jevi za selekciju posle promene
};

}  // namespace aw

Q_DECLARE_METATYPE(aw::PlaylistChange)
