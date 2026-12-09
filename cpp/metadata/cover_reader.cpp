// cpp/metadata/cover_reader.cpp
// Embedded cover art via FFmpeg: ID3v2 APIC, FLAC/Ogg pictures and MP4 "covr"
// are all exported by the demuxers as an "attached picture" stream on open,
// so no audio needs to be decoded.
#include <cstdlib>
#include <cstring>
#include <mutex>

extern "C" {
#include <libavformat/avformat.h>
#include <libavutil/log.h>
}

#include "metadata.h"

namespace aw {

namespace {

void quiet_ffmpeg() {
    static std::once_flag once;
    std::call_once(once, [] {
        const char* env = std::getenv("AUDIOWAVE_FFMPEG_LOG");
        if (!(env && *env && std::strcmp(env, "0") != 0)) av_log_set_level(AV_LOG_FATAL);
    });
}

}  // namespace

std::optional<std::string> read_cover(const std::string& path, std::size_t max_bytes) {
    quiet_ffmpeg();
    AVFormatContext* fmt = nullptr;
    if (avformat_open_input(&fmt, path.c_str(), nullptr, nullptr) < 0) return std::nullopt;

    std::optional<std::string> result;
    const AVPacket* best = nullptr;
    for (unsigned i = 0; i < fmt->nb_streams; ++i) {
        const AVStream* st = fmt->streams[i];
        if (!(st->disposition & AV_DISPOSITION_ATTACHED_PIC) || st->attached_pic.size <= 0) continue;
        // Prefer the stream tagged as front cover; otherwise the first picture.
        const AVDictionaryEntry* comment = av_dict_get(st->metadata, "comment", nullptr, 0);
        const bool front = comment && std::string(comment->value).find("front") != std::string::npos;
        if (best == nullptr || front) best = &st->attached_pic;
        if (front) break;
    }
    if (best != nullptr && static_cast<std::size_t>(best->size) <= max_bytes) {
        result = std::string(reinterpret_cast<const char*>(best->data), static_cast<std::size_t>(best->size));
    }
    avformat_close_input(&fmt);
    return result;
}

}  // namespace aw
