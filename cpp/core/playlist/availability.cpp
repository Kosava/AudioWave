// cpp/core/playlist/availability.cpp
#include "availability.h"

#include "util/file_stat.h"

namespace aw {

bool isRegularFile(const QString& path) {
    FileStat st;
    return statPath(path, st) && st.isFile;
}

TrackList refreshAvailability(const TrackList& tracks) {
    TrackList changed;
    for (const TrackPtr& track : tracks) {
        if (track->isStream()) continue;
        const bool exists = isRegularFile(track->uri);
        if (exists != track->available) {
            track->available = exists;
            changed.append(track);
        }
    }
    return changed;
}

}  // namespace aw
