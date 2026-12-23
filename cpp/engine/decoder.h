// cpp/engine/decoder.h
// FFmpeg-based decoder: opens a local file or network URL, decodes the best
// audio stream and converts it to interleaved float32 at a fixed output rate
// and channel count (libswresample). Used only from the engine worker thread.
#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

extern "C" {
#include <libavutil/channel_layout.h>
#include <libavutil/samplefmt.h>
}

struct AVFormatContext;
struct AVCodecContext;
struct AVFrame;
struct AVPacket;
struct SwrContext;

namespace aw {

// ReplayGain values read from the file's tags (dB relative to the ReplayGain
// reference loudness, peaks as linear sample values; nullopt = tag missing).
struct ReplayGainInfo {
    std::optional<float> track_gain_db;
    std::optional<float> track_peak;
    std::optional<float> album_gain_db;
    std::optional<float> album_peak;
    bool empty() const noexcept { return !track_gain_db && !album_gain_db; }
};

// Parses REPLAYGAIN_* (Vorbis comments, ID3v2 TXXX, APE, MP4 freeform) and Opus
// R128_*_GAIN tags. `tag` returns the value of a tag (case-insensitive) or "".
ReplayGainInfo replaygain_from_tags(const std::function<std::string(const char*)>& tag);

struct TrackFormat {
    std::string codec;          // FFmpeg short codec name, e.g. "flac", "mp3"
    int sample_rate = 0;        // source sample rate
    int channels = 0;           // source channel count
    std::int64_t bitrate = 0;   // bits per second, 0 if unknown
    int bits_per_sample = 0;    // 0 if not meaningful (lossy codecs)
    std::string title;
    std::string artist;
    std::string album;
    std::string station;        // internet radio: station name (icy-name header)
    ReplayGainInfo replaygain;
};

// Returns `text` unchanged when it is valid UTF-8, otherwise decodes it as
// Windows-1252 (what most ICY servers actually send) and returns UTF-8.
std::string to_utf8(const std::string& text);

// Extracts StreamTitle from an ICY metadata packet ("StreamTitle='A - B';StreamUrl='';").
std::string parse_icy_title(const std::string& packet);

class Decoder {
public:
    // Returns true when the current blocking operation must be aborted.
    using InterruptFn = std::function<bool()>;

    Decoder(int out_rate, int out_channels);
    ~Decoder();
    Decoder(const Decoder&) = delete;
    Decoder& operator=(const Decoder&) = delete;

    // Opens `uri`. Returns an empty string on success, otherwise an error message.
    std::string open(const std::string& uri, InterruptFn interrupt,
                     int open_timeout_ms, int read_timeout_ms);

    // Decodes up to `max_frames` interleaved frames into `out`.
    // Returns > 0 frames produced, 0 at end of stream, < 0 on error (see last_error()).
    long read(float* out, std::size_t max_frames);

    // Sample-accurate seek (decode-and-discard after a keyframe seek).
    bool seek(std::int64_t ms);

    void close();

    // How long FFmpeg itself keeps retrying a dropped HTTP connection before read()
    // reports an error (seconds, applied by the next open()). The engine adds its own,
    // slower reconnect on top for internet radio.
    void require_pcm16(bool enabled) noexcept { direct_ = enabled; }
    void set_http_retry_max_s(int seconds) noexcept { http_retry_max_s_ = seconds; }

    // Network streams only: the "now playing" title when it changed since the last
    // call (ICY StreamTitle or an Ogg metadata update), otherwise nullopt. Cheap; call often.
    std::optional<std::string> poll_stream_title();

    bool is_open() const noexcept { return fmt_ != nullptr; }
    std::int64_t duration_ms() const noexcept { return duration_ms_; }
    bool seekable() const noexcept { return seekable_; }
    bool is_network() const noexcept { return network_; }
    // Endless network stream (internet radio): no known duration.
    bool is_live() const noexcept { return network_ && duration_ms_ <= 0; }
    const TrackFormat& format() const noexcept { return format_; }
    const std::string& last_error() const noexcept { return last_error_; }

private:
    static int interrupt_cb(void* opaque);
    bool setup_resampler(const AVChannelLayout* in_layout, int in_format, int in_rate);
    int decode_next();             // 1 = pending data ready, 0 = EOF, < 0 = error
    int convert_current_frame();   // 1 = ok, < 0 = error
    void arm_deadline(int timeout_ms);
    std::string describe(int av_error) const;
    std::string tag(const char* key) const;
    std::string avio_option(const char* name) const;

    bool direct_ = false;
    const int out_rate_;
    const int out_channels_;

    AVFormatContext* fmt_ = nullptr;
    AVCodecContext* codec_ = nullptr;
    AVFrame* frame_ = nullptr;
    AVPacket* packet_ = nullptr;
    SwrContext* swr_ = nullptr;
    int stream_index_ = -1;

    AVChannelLayout in_layout_{};
    int in_format_ = -1;
    int in_rate_ = 0;

    std::vector<float> pending_;
    std::size_t pending_frames_ = 0;
    std::size_t pending_offset_ = 0;

    bool input_eof_ = false;
    bool swr_flushed_ = false;
    bool eof_ = false;
    int consecutive_bad_packets_ = 0;

    std::int64_t start_pts_ = 0;
    std::int64_t skip_until_ms_ = -1;

    std::int64_t duration_ms_ = -1;
    bool seekable_ = false;
    bool network_ = false;
    TrackFormat format_;
    std::string last_error_;
    std::string last_icy_packet_;
    std::string last_stream_title_;

    InterruptFn interrupt_;
    int read_timeout_ms_ = 15000;
    int http_retry_max_s_ = 5;
    std::chrono::steady_clock::time_point deadline_{};
    bool deadline_armed_ = false;
};

}  // namespace aw
