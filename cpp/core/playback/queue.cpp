// cpp/core/playback/queue.cpp
#include "queue.h"

#include <algorithm>

namespace aw {

QString repeatModeName(RepeatMode mode) {
    switch (mode) {
    case RepeatMode::Off: return QStringLiteral("off");
    case RepeatMode::Track: return QStringLiteral("track");
    case RepeatMode::Playlist: return QStringLiteral("playlist");
    }
    return QStringLiteral("off");
}

RepeatMode repeatModeFromName(const QString& name) {
    if (name == u"track") return RepeatMode::Track;
    if (name == u"playlist") return RepeatMode::Playlist;
    return RepeatMode::Off;
}

RepeatMode cycled(RepeatMode mode) {
    switch (mode) {
    case RepeatMode::Off: return RepeatMode::Playlist;
    case RepeatMode::Playlist: return RepeatMode::Track;
    case RepeatMode::Track: return RepeatMode::Off;
    }
    return RepeatMode::Off;
}

PlaybackQueue::PlaybackQueue(std::optional<unsigned> seed, QObject* parent)
    : QObject(parent), rng_(seed ? *seed : std::random_device{}()) {}

PlaybackQueue::~PlaybackQueue() { disconnect(subscription_); }

// ---- stanje -------------------------------------------------------------------

QList<Target> PlaybackQueue::upNext() const {
    QList<Target> out;
    for (const Target& t : upNext_) {
        if (t.valid()) out.append(t);
    }
    return out;
}

const PlaylistEntry* PlaybackQueue::currentEntry() const {
    if (!playlist_ || !currentId_ || !playlist_->contains(*currentId_)) return nullptr;
    return &playlist_->entry(*currentId_);
}

std::optional<Target> PlaybackQueue::currentTarget() const {
    if (!currentEntry()) return std::nullopt;
    return Target{playlist_, *currentId_};
}

// ---- kontekst -----------------------------------------------------------------

void PlaybackQueue::setContext(const PlaylistPtr& playlist) {
    if (playlist == playlist_) return;
    disconnect(subscription_);
    playlist_ = playlist;
    subscription_ = connect(playlist.get(), &Playlist::contentChanged, this, [this](const PlaylistChange&) { onChange(); });
    currentId_.reset();
    order_.clear();
    pos_ = -1;
}

void PlaybackQueue::jump(const PlaylistPtr& playlist, int entryId) {
    const auto previous = currentTarget();
    const Target target{playlist, entryId};
    if (previous && !(*previous == target)) {
        history_.append(*previous);
        if (history_.size() > kHistoryLimit) history_.remove(0, history_.size() - kHistoryLimit);
    }
    const bool contextChanged = playlist != playlist_;
    setContext(playlist);
    currentId_ = entryId;
    lastIndex_ = playlist->indexOf(entryId);
    if (shuffle_) {
        if (contextChanged || order_.isEmpty()) {
            newShuffle(entryId);
        } else if (const qsizetype index = orderIndex(entryId); index >= 0) {
            if (index > pos_) {   // izabrana „unapred“: postaje sledeća u nizu
                order_.move(index, pos_ + 1);
                ++pos_;
            } else {              // već puštena: postaje trenutna, ostatak niza ostaje
                pos_ = static_cast<int>(index);
            }
        } else {
            rebuildShuffle();
        }
    }
    emit changed();
}

void PlaybackQueue::apply(const NextStep& step) {
    if (step.fromUpNext) {
        for (qsizetype i = 0; i < upNext_.size(); ++i) {
            if (upNext_[i] == step.target) {
                upNext_.removeAt(i);
                break;
            }
        }
    }
    const bool wrapped = shuffle_ && step.target.playlist == playlist_ && pos_ >= order_.size() - 1 &&
                         !step.fromUpNext && repeat_ == RepeatMode::Playlist &&
                         (!currentId_ || step.target.entryId != *currentId_);
    jump(step.target.playlist, step.target.entryId);
    if (wrapped) newShuffle(step.target.entryId);
}

void PlaybackQueue::clear() {
    disconnect(subscription_);
    subscription_ = {};
    playlist_.reset();
    currentId_.reset();
    lastIndex_ = 0;
    upNext_.clear();
    history_.clear();
    order_.clear();
    pos_ = -1;
    emit changed();
}

// ---- sledeća / prethodna ------------------------------------------------------

std::optional<NextStep> PlaybackQueue::peekNext(bool automatic) const {
    // Pesme za koje se zna da fajl nedostaje preskaču se automatski.
    for (const Target& t : upNext_) {
        if (t.playable()) return NextStep{t, true};
    }
    const PlaylistPtr& playlist = playlist_;
    if (!playlist || playlist->isEmpty()) return std::nullopt;
    const auto current = currentTarget();
    if (automatic && repeat_ == RepeatMode::Track && current && current->playable()) return NextStep{*current, false};
    if (shuffle_) {
        for (qsizetype i = pos_ + 1; i < order_.size(); ++i) {
            const Target t{playlist, order_[i]};
            if (t.playable()) return NextStep{t, false};
        }
        if (repeat_ == RepeatMode::Playlist) {
            for (int id : order_) {
                const Target t{playlist, id};
                if (t.playable()) return NextStep{t, false};
            }
        }
        return std::nullopt;
    }
    const int index = current ? playlist->indexOf(current->entryId) + 1
                              : std::min(lastIndex_, playlist->size());   // unos koji je zauzeo mesto uklonjenog
    QList<int> candidates;
    for (int i = index; i < playlist->size(); ++i) candidates.append(i);
    if (repeat_ == RepeatMode::Playlist) {
        for (int i = 0; i < std::min(index, playlist->size()); ++i) candidates.append(i);
    }
    for (int i : candidates) {
        if (playlist->at(i).track->available) return NextStep{Target{playlist, playlist->at(i).entryId}, false};
    }
    return std::nullopt;
}

std::optional<NextStep> PlaybackQueue::takeNext(bool automatic) {
    auto step = peekNext(automatic);
    if (step) apply(*step);
    return step;
}

std::optional<Target> PlaybackQueue::peekPrevious() const {
    if (shuffle_) {
        for (auto it = history_.crbegin(); it != history_.crend(); ++it) {
            if (it->valid()) return *it;
        }
        return std::nullopt;
    }
    const PlaylistPtr& playlist = playlist_;
    if (!playlist || playlist->isEmpty()) return std::nullopt;
    const auto current = currentTarget();
    const int index = (current ? playlist->indexOf(current->entryId) : std::min(lastIndex_, playlist->size())) - 1;
    if (index >= 0) return Target{playlist, playlist->at(index).entryId};
    if (repeat_ == RepeatMode::Playlist) return Target{playlist, playlist->at(playlist->size() - 1).entryId};
    return std::nullopt;
}

std::optional<Target> PlaybackQueue::takePrevious() {
    const auto target = peekPrevious();
    if (!target) return currentTarget();
    if (shuffle_) {
        while (!history_.isEmpty() && !(history_.back() == *target)) history_.removeLast();
        if (!history_.isEmpty()) history_.removeLast();
        setContext(target->playlist);
        currentId_ = target->entryId;
        lastIndex_ = target->playlist->indexOf(target->entryId);
        if (const qsizetype index = orderIndex(target->entryId); index >= 0) pos_ = static_cast<int>(index);
        emit changed();
    } else {
        jump(target->playlist, target->entryId);
    }
    return target;
}

QList<NextStep> PlaybackQueue::upcoming(int limit) const {
    QList<NextStep> steps;
    for (const Target& t : upNext_) {
        if (steps.size() >= limit) break;
        if (t.valid()) steps.append(NextStep{t, true});
    }
    const PlaylistPtr& playlist = playlist_;
    if (!playlist || steps.size() >= limit) return steps;
    const int remaining = limit - static_cast<int>(steps.size());
    QList<int> ids;
    if (shuffle_) {
        for (qsizetype i = pos_ + 1; i < order_.size(); ++i) {
            if (playlist->contains(order_[i])) ids.append(order_[i]);
        }
    } else {
        const auto current = currentTarget();
        const int start = current ? playlist->indexOf(current->entryId) + 1 : std::min(lastIndex_, playlist->size());
        for (int i = start; i < std::min(start + remaining, playlist->size()); ++i) ids.append(playlist->at(i).entryId);
    }
    for (qsizetype i = 0; i < std::min<qsizetype>(ids.size(), remaining); ++i) {
        steps.append(NextStep{Target{playlist, ids[i]}, false});
    }
    return steps;
}

// ---- „Up Next“ red -------------------------------------------------------------

void PlaybackQueue::enqueue(const QList<Target>& targets, bool front) {
    QList<Target> items;
    for (const Target& t : targets) {
        if (t.valid()) items.append(t);
    }
    if (items.isEmpty()) return;
    upNext_ = upNext();
    if (front) {
        items.append(upNext_);
        upNext_ = items;
    } else {
        upNext_.append(items);
    }
    emit changed();
}

void PlaybackQueue::removeFromUpNext(int index) {
    const QList<Target> valid = upNext();
    if (index >= 0 && index < valid.size()) {
        upNext_.removeOne(valid[index]);
        emit changed();
    }
}

void PlaybackQueue::clearUpNext() {
    if (!upNext_.isEmpty()) {
        upNext_.clear();
        emit changed();
    }
}

QHash<QPair<QUuid, int>, int> PlaybackQueue::queuePositions() const {
    QHash<QPair<QUuid, int>, int> positions;
    int number = 1;
    for (const Target& t : upNext()) {
        const QPair<QUuid, int> key{t.playlist->id(), t.entryId};
        if (!positions.contains(key)) positions.insert(key, number);
        ++number;
    }
    return positions;
}

// ---- režimi ----------------------------------------------------------------------

void PlaybackQueue::setShuffle(bool enabled) {
    if (enabled == shuffle_) return;
    shuffle_ = enabled;
    if (enabled) {
        newShuffle(currentEntry() ? currentId_ : std::nullopt);
    } else {
        order_.clear();
        pos_ = -1;
    }
    emit changed();
}

void PlaybackQueue::setRepeat(RepeatMode mode) {
    if (mode != repeat_) {
        repeat_ = mode;
        emit changed();
    }
}

// ---- shuffle -----------------------------------------------------------------------

void PlaybackQueue::newShuffle(std::optional<int> first) {
    QList<int> ids;
    if (playlist_) {
        for (const PlaylistEntry& e : playlist_->entries()) ids.append(e.entryId);
    }
    QList<int> others;
    for (int id : ids) {
        if (!first || id != *first) others.append(id);
    }
    std::shuffle(others.begin(), others.end(), rng_);
    if (first && ids.contains(*first)) {
        others.prepend(*first);
        order_ = others;
        pos_ = 0;
    } else {
        order_ = others;
        pos_ = -1;
    }
}

void PlaybackQueue::rebuildShuffle() {
    if (!playlist_) return;
    QSet<int> existing;
    for (const PlaylistEntry& e : playlist_->entries()) existing.insert(e.entryId);
    QList<int> played;
    QList<int> remaining;
    for (qsizetype i = 0; i < order_.size(); ++i) {
        if (!existing.contains(order_[i])) continue;
        (i <= pos_ ? played : remaining).append(order_[i]);
    }
    QSet<int> known(played.begin(), played.end());
    known.unite(QSet<int>(remaining.begin(), remaining.end()));
    for (const PlaylistEntry& e : playlist_->entries()) {
        if (!known.contains(e.entryId)) {
            std::uniform_int_distribution<qsizetype> where(0, remaining.size());
            remaining.insert(where(rng_), e.entryId);
        }
    }
    order_ = played + remaining;
    pos_ = static_cast<int>(played.size()) - 1;
}

void PlaybackQueue::onChange() {
    if (playlist_ && currentId_) {
        if (const auto index = playlist_->findIndex(*currentId_)) lastIndex_ = *index;
    }
    if (shuffle_) rebuildShuffle();
    emit changed();
}

}  // namespace aw
