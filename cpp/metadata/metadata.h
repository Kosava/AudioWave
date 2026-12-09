// cpp/metadata/metadata.h
// Reading tags and audio properties (TagLib) and embedded cover art (FFmpeg).
// Every function is thread-safe and independent; the core calls them
// with the GIL released so several worker threads read files in parallel.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace aw {

struct TagInfo {
    std::string path;
    bool ok = false;             // false: file missing or not readable as audio
    std::string error;
    std::string title;
    std::string artist;
    std::string album;
    std::string album_artist;
    std::string genre;
    int year = 0;                // 0 = unknown
    int track_no = 0;
    int disc_no = 0;
    std::int64_t duration_ms = -1;
    int bitrate = 0;             // kbps
    int sample_rate = 0;
    int channels = 0;
};

// Reads one file. Never throws.
TagInfo read_tags(const std::string& path);

// Reads several files in order (convenience for batch calls).
std::vector<TagInfo> read_tags_batch(const std::vector<std::string>& paths);

// Returns the embedded front cover (JPEG/PNG bytes) or nothing.
std::optional<std::string> read_cover(const std::string& path, std::size_t max_bytes = 16 * 1024 * 1024);

}  // namespace aw
