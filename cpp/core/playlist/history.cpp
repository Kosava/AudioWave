// cpp/core/playlist/history.cpp
#include "history.h"

#include <stdexcept>

namespace aw {

PlaylistHistory::PlaylistHistory(int limit) : limit_(limit) {
    if (limit < 1) throw std::invalid_argument("history limit must be positive");
}

QString PlaylistHistory::undoLabel() const { return undo_.empty() ? QString() : undo_.back()->label; }

QString PlaylistHistory::redoLabel() const { return redo_.empty() ? QString() : redo_.back()->label; }

void PlaylistHistory::record(std::unique_ptr<PlaylistCommand> command) {
    const int size = static_cast<int>(undo_.size());
    if (clean_ && *clean_ > size) clean_.reset();   // sačuvano stanje je bilo u redo grani koja se sada briše
    redo_.clear();

    const bool atCleanPoint = clean_ && *clean_ == size;
    if (!undo_.empty() && !atCleanPoint && undo_.back()->merge(*command)) return;

    undo_.push_back(std::move(command));
    if (static_cast<int>(undo_.size()) > limit_) {
        undo_.pop_front();
        if (clean_) {
            *clean_ -= 1;
            if (*clean_ < 0) clean_.reset();
        }
    }
}

PlaylistCommand* PlaylistHistory::takeUndo() {
    if (undo_.empty()) return nullptr;
    redo_.push_back(std::move(undo_.back()));
    undo_.pop_back();
    return redo_.back().get();
}

PlaylistCommand* PlaylistHistory::takeRedo() {
    if (redo_.empty()) return nullptr;
    undo_.push_back(std::move(redo_.back()));
    redo_.pop_back();
    return undo_.back().get();
}

void PlaylistHistory::clear() {
    undo_.clear();
    redo_.clear();
    clean_ = 0;
}

}  // namespace aw
