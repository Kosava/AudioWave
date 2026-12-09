// cpp/core/playlist/manager.cpp
#include "manager.h"

#include <algorithm>
#include <stdexcept>

#include <QDir>
#include <QFileInfo>
#include <QSet>

namespace aw {

QString resolvePath(const QString& path) {
    QString absolute = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    // Najduži postojeći početak putanje se razrešava (simboličke veze), ostatak se dodaje.
    QString head = absolute;
    QString tail;
    while (!head.isEmpty() && head != u"/") {
        const QString canonical = QFileInfo(head).canonicalFilePath();
        if (!canonical.isEmpty()) return QDir::cleanPath(canonical + tail);
        const qsizetype slash = head.lastIndexOf(u'/');
        tail = head.mid(slash) + tail;
        head = slash <= 0 ? QStringLiteral("/") : head.left(slash);
    }
    return absolute;
}

PlaylistManager::PlaylistManager(const QList<PlaylistPtr>& playlists, int activeIndex, QObject* parent)
    : QObject(parent), playlists_(playlists) {
    if (!playlists_.isEmpty()) active_ = playlists_.at(std::clamp(activeIndex, 0, size() - 1));
}

int PlaylistManager::activeIndex() const {
    return active_ ? static_cast<int>(playlists_.indexOf(active_)) : -1;
}

PlaylistPtr PlaylistManager::find(const QUuid& id) const {
    for (const PlaylistPtr& p : playlists_) {
        if (p->id() == id) return p;
    }
    return nullptr;
}

PlaylistPtr PlaylistManager::findByPath(const QString& path) const {
    const QString target = resolvePath(path);
    for (const PlaylistPtr& p : playlists_) {
        if (!p->filePath().isEmpty() && resolvePath(p->filePath()) == target) return p;
    }
    return nullptr;
}

QString PlaylistManager::uniqueName(const QString& base) const {
    QSet<QString> names;
    for (const PlaylistPtr& p : playlists_) names.insert(p->name());
    if (!names.contains(base)) return base;
    int number = 2;
    while (names.contains(QStringLiteral("%1 %2").arg(base).arg(number))) ++number;
    return QStringLiteral("%1 %2").arg(base).arg(number);
}

PlaylistPtr PlaylistManager::add(const PlaylistPtr& playlist, std::optional<int> index, bool activate) {
    if (playlists_.contains(playlist)) throw std::invalid_argument("playlist is already open");
    const int position = index ? std::clamp(*index, 0, size()) : size();
    playlists_.insert(position, playlist);
    emit added(playlist, position);
    if (activate || !active_) setActive(playlist);
    return playlist;
}

PlaylistPtr PlaylistManager::newPlaylist(const QString& name, std::optional<int> index, bool activate) {
    auto playlist = Playlist::create(uniqueName(name.isEmpty() ? kDefaultPlaylistName : name));
    if (!index && active_) index = activeIndex() + 1;
    return add(playlist, index, activate);
}

void PlaylistManager::remove(const PlaylistPtr& playlist) {
    const int index = indexOf(playlist);
    if (index < 0) throw std::invalid_argument("playlist is not open");
    const bool wasActive = playlist == active_;
    const PlaylistPtr keep = playlist;   // ostaje živa dok se signal obrađuje
    playlists_.removeAt(index);
    emit removed(keep, index);
    if (wasActive) {
        if (!playlists_.isEmpty()) {
            setActive(playlists_.at(std::min(index, size() - 1)));
        } else {
            active_.reset();
            emit activeChanged(nullptr);
        }
    }
}

void PlaylistManager::move(int fromIndex, int toIndex) {
    if (fromIndex == toIndex) return;
    playlists_.move(fromIndex, toIndex);
    emit moved(fromIndex, toIndex);
}

void PlaylistManager::setActive(const PlaylistPtr& playlist) {
    if (!playlists_.contains(playlist)) throw std::invalid_argument("playlist is not open");
    if (playlist != active_) {
        active_ = playlist;
        emit activeChanged(playlist);
    }
}

}  // namespace aw
