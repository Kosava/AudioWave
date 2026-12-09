// cpp/core/playlist/history.h
// Undo/Redo istorija jedne plejliste: dva steka komandi, ograničena dužina i oznaka sačuvanog stanja.
//
// Čuva već izvršene komande; komande izvršava plejlista, istorija samo vodi evidenciju.
// `cleanIndex` je dužina undo steka u trenutku poslednjeg čuvanja; plejlista je „čista“ kad je
// trenutna dužina jednaka njemu. Ako se sačuvano stanje izgubi (nova komanda posle undo-a, ili
// odsecanje najstarijih komandi), postaje nullopt i plejlista ostaje izmenjena dok se ne sačuva.
#pragma once

#include <deque>
#include <memory>
#include <optional>
#include <vector>

#include <QString>

#include "playlist/commands.h"

namespace aw {

class PlaylistHistory {
public:
    explicit PlaylistHistory(int limit = 500);   // baca std::invalid_argument za limit < 1

    int limit() const { return limit_; }
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    QString undoLabel() const;
    QString redoLabel() const;
    bool isClean() const { return clean_ && *clean_ == static_cast<int>(undo_.size()); }
    void markClean() { clean_ = static_cast<int>(undo_.size()); }
    int size() const { return static_cast<int>(undo_.size()); }

    // Beleži upravo izvršenu komandu; briše redo stek.
    void record(std::unique_ptr<PlaylistCommand> command);
    // Komanda ostaje u vlasništvu istorije (prelazi na drugi stek).
    PlaylistCommand* takeUndo();
    PlaylistCommand* takeRedo();
    void clear();

private:
    int limit_;
    std::deque<std::unique_ptr<PlaylistCommand>> undo_;
    std::vector<std::unique_ptr<PlaylistCommand>> redo_;
    std::optional<int> clean_ = 0;
};

}  // namespace aw
