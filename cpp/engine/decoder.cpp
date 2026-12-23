// cpp/engine/decoder.cpp
// FFmpeg decoder implementation. See decoder.h for the contract.
#include "decoder.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/dict.h>
#include <libavutil/error.h>
#include <libavutil/mem.h>
#include <libavutil/opt.h>
#include <libavutil/replaygain.h>
#include <libswresample/swresample.h>
}

namespace aw {

namespace {

constexpr int kMaxBadPackets = 64;
constexpr std::size_t kFlushChunkFrames = 8192;

bool starts_with(const std::string& s, const char* prefix) {
    return s.rfind(prefix, 0) == 0;
}

}  // namespace

Decoder::Decoder(int out_rate, int out_channels)
    : out_rate_(out_rate), out_channels_(out_channels) {}

Decoder::~Decoder() { close(); }

int Decoder::interrupt_cb(void* opaque) {
    auto* self = static_cast<Decoder*>(opaque);
    if (self->interrupt_ && self->interrupt_()) return 1;
    if (self->deadline_armed_ && std::chrono::steady_clock::now() > self->deadline_) return 1;
    return 0;
}

void Decoder::arm_deadline(int timeout_ms) {
    deadline_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    deadline_armed_ = true;
}

std::string Decoder::describe(int av_error) const {
    if (av_error == AVERROR_EXIT) {
        if (interrupt_ && interrupt_()) return "aborted";
        return "connection timed out";
    }
    char buf[AV_ERROR_MAX_STRING_SIZE] = {0};
    av_strerror(av_error, buf, sizeof(buf));
    return buf;
}

std::string Decoder::tag(const char* key) const {
    if (!fmt_) return {};
    const AVDictionaryEntry* e = nullptr;
    if (stream_index_ >= 0) {
        // Stream tags first: Ogg updates them when a chained stream changes title.
        e = av_dict_get(fmt_->streams[stream_index_]->metadata, key, nullptr, 0);
    }
    if (!e) e = av_dict_get(fmt_->metadata, key, nullptr, 0);
    return e && e->value ? to_utf8(e->value) : std::string();
}

std::string Decoder::avio_option(const char* name) const {
    if (!fmt_ || !fmt_->pb) return {};
    uint8_t* value = nullptr;
    if (av_opt_get(fmt_->pb, name, AV_OPT_SEARCH_CHILDREN, &value) < 0 || !value) return {};
    std::string result(reinterpret_cast<const char*>(value));
    av_free(value);
    return result;
}

std::optional<std::string> Decoder::poll_stream_title() {
    if (!fmt_ || !network_) return std::nullopt;
    std::string title;
    bool changed = false;

    std::string packet = avio_option("icy_metadata_packet");
    if (!packet.empty() && packet != last_icy_packet_) {
        last_icy_packet_ = packet;
        title = to_utf8(parse_icy_title(packet));
        changed = true;
    }
    if (stream_index_ >= 0) {
        AVStream* st = fmt_->streams[stream_index_];
        const bool stream_update = (st->event_flags & AVSTREAM_EVENT_FLAG_METADATA_UPDATED) != 0;
        const bool format_update = (fmt_->event_flags & AVFMT_EVENT_FLAG_METADATA_UPDATED) != 0;
        if (stream_update || format_update) {
            st->event_flags &= ~AVSTREAM_EVENT_FLAG_METADATA_UPDATED;
            fmt_->event_flags &= ~AVFMT_EVENT_FLAG_METADATA_UPDATED;
            const std::string artist = tag("artist");
            const std::string name = tag("title");
            if (!name.empty()) {
                title = artist.empty() ? name : artist + " - " + name;
                changed = true;
            }
        }
    }
    if (!changed || title == last_stream_title_) return std::nullopt;
    last_stream_title_ = title;
    return title;
}

namespace {

// "-6.54 dB", "+1.2dB", "0.988" -> number; empty or invalid -> nullopt.
std::optional<float> parse_number(const std::string& text) {
    std::size_t i = 0;
    while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i]))) ++i;
    if (i == text.size()) return std::nullopt;
    const char* begin = text.c_str() + i;
    char* end = nullptr;
    const double value = std::strtod(begin, &end);
    if (end == begin || !std::isfinite(value)) return std::nullopt;
    return static_cast<float>(value);
}

std::optional<float> parse_gain(const std::string& text) {
    auto v = parse_number(text);
    if (v && (*v < -60.0f || *v > 60.0f)) return std::nullopt;   // nonsense values
    return v;
}

std::optional<float> parse_peak(const std::string& text) {
    auto v = parse_number(text);
    if (v && (*v <= 0.0f || *v > 100.0f)) return std::nullopt;
    return v;
}

// Opus R128_*_GAIN: Q7.8 integer (dB x 256) relative to -23 LUFS; ReplayGain's reference is -18 LUFS.
std::optional<float> parse_r128(const std::string& text) {
    auto v = parse_number(text);
    if (!v || std::fabs(*v) > 32768.0f) return std::nullopt;
    return *v / 256.0f + 5.0f;
}

}  // namespace

ReplayGainInfo replaygain_from_tags(const std::function<std::string(const char*)>& tag) {
    ReplayGainInfo out;
    out.track_gain_db = parse_gain(tag("REPLAYGAIN_TRACK_GAIN"));
    out.track_peak = parse_peak(tag("REPLAYGAIN_TRACK_PEAK"));
    out.album_gain_db = parse_gain(tag("REPLAYGAIN_ALBUM_GAIN"));
    out.album_peak = parse_peak(tag("REPLAYGAIN_ALBUM_PEAK"));
    if (!out.track_gain_db) out.track_gain_db = parse_r128(tag("R128_TRACK_GAIN"));
    if (!out.album_gain_db) out.album_gain_db = parse_r128(tag("R128_ALBUM_GAIN"));
    return out;
}

std::string parse_icy_title(const std::string& packet) {
    static const std::string key = "StreamTitle='";
    const std::size_t start = packet.find(key);
    if (start == std::string::npos) return {};
    const std::size_t begin = start + key.size();
    std::size_t end = packet.find("';", begin);        // titles may contain apostrophes
    if (end == std::string::npos) end = packet.rfind('\'');
    if (end == std::string::npos || end < begin) end = packet.size();
    std::string title = packet.substr(begin, end - begin);
    const auto not_space = [](unsigned char ch) { return !std::isspace(ch); };
    title.erase(title.begin(), std::find_if(title.begin(), title.end(), not_space));
    title.erase(std::find_if(title.rbegin(), title.rend(), not_space).base(), title.end());
    return title;
}

namespace {

bool valid_utf8(const std::string& s) {
    // Strict, like Python's decoder: no overlong forms, no surrogates, nothing above U+10FFFF.
    const auto* p = reinterpret_cast<const unsigned char*>(s.data());
    const std::size_t n = s.size();
    std::size_t i = 0;
    while (i < n) {
        const unsigned char c = p[i];
        if (c < 0x80) {
            ++i;
            continue;
        }
        std::size_t extra = 0;
        unsigned char lo = 0x80, hi = 0xBF;  // allowed range of the first continuation byte
        if (c >= 0xC2 && c <= 0xDF) {
            extra = 1;
        } else if (c >= 0xE0 && c <= 0xEF) {
            extra = 2;
            if (c == 0xE0) lo = 0xA0;
            if (c == 0xED) hi = 0x9F;
        } else if (c >= 0xF0 && c <= 0xF4) {
            extra = 3;
            if (c == 0xF0) lo = 0x90;
            if (c == 0xF4) hi = 0x8F;
        } else {
            return false;
        }
        if (i + extra >= n) return false;
        if (p[i + 1] < lo || p[i + 1] > hi) return false;
        for (std::size_t k = 2; k <= extra; ++k) {
            if ((p[i + k] & 0xC0) != 0x80) return false;
        }
        i += extra + 1;
    }
    return true;
}

// Windows-1252 code points for bytes 0x80..0x9F (0 = undefined, kept as U+FFFD).
constexpr char16_t kCp1252High[32] = {
    0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017D, 0,
    0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E,
    0x0178};

void append_utf8(std::string& out, char32_t cp) {
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

}  // namespace

std::string to_utf8(const std::string& text) {
    if (valid_utf8(text)) return text;
    std::string out;
    out.reserve(text.size() * 2);
    for (const char ch : text) {
        const unsigned char c = static_cast<unsigned char>(ch);
        char32_t cp = c;
        if (c >= 0x80 && c < 0xA0) cp = kCp1252High[c - 0x80] ? kCp1252High[c - 0x80] : 0xFFFD;
        append_utf8(out, cp);
    }
    return out;
}

std::string Decoder::open(const std::string& uri, InterruptFn interrupt,
                          int open_timeout_ms, int read_timeout_ms) {
    close();
    interrupt_ = std::move(interrupt);
    read_timeout_ms_ = read_timeout_ms;

    std::string path = uri;
    if (starts_with(uri, "file://")) path = uri.substr(7);
    network_ = path.find("://") != std::string::npos;

    fmt_ = avformat_alloc_context();
    if (!fmt_) return last_error_ = "out of memory";
    fmt_->interrupt_callback.callback = &Decoder::interrupt_cb;
    fmt_->interrupt_callback.opaque = this;

    AVDictionary* opts = nullptr;
    if (network_) {
        av_dict_set(&opts, "reconnect", "1", 0);
        av_dict_set(&opts, "reconnect_streamed", "1", 0);
        av_dict_set(&opts, "reconnect_on_network_error", "1", 0);
        av_dict_set(&opts, "reconnect_delay_max", std::to_string(std::max(http_retry_max_s_, 0)).c_str(), 0);
        av_dict_set(&opts, "user_agent", "AudioWaveNext/0.1", 0);
        av_dict_set(&opts, "icy", "1", 0);
    }

    arm_deadline(open_timeout_ms);
    int rc = avformat_open_input(&fmt_, path.c_str(), nullptr, &opts);
    av_dict_free(&opts);
    if (rc < 0) {
        std::string err = describe(rc);
        fmt_ = nullptr;  // freed by avformat_open_input on failure
        close();
        return last_error_ = err;
    }

    rc = avformat_find_stream_info(fmt_, nullptr);
    if (rc < 0) {
        std::string err = "cannot read stream info: " + describe(rc);
        close();
        return last_error_ = err;
    }

    const AVCodec* codec = nullptr;
    rc = av_find_best_stream(fmt_, AVMEDIA_TYPE_AUDIO, -1, -1, &codec, 0);
    if (rc < 0 || !codec) {
        close();
        return last_error_ = "no decodable audio stream";
    }
    stream_index_ = rc;
    for (unsigned i = 0; i < fmt_->nb_streams; ++i) {
        if (static_cast<int>(i) != stream_index_) fmt_->streams[i]->discard = AVDISCARD_ALL;
    }
    AVStream* st = fmt_->streams[stream_index_];

    codec_ = avcodec_alloc_context3(codec);
    if (!codec_) {
        close();
        return last_error_ = "out of memory";
    }
    rc = avcodec_parameters_to_context(codec_, st->codecpar);
    if (rc >= 0) {
        codec_->pkt_timebase = st->time_base;
        rc = avcodec_open2(codec_, codec, nullptr);
    }
    if (rc < 0) {
        std::string err = "cannot open decoder: " + describe(rc);
        close();
        return last_error_ = err;
    }

    frame_ = av_frame_alloc();
    packet_ = av_packet_alloc();
    if (!frame_ || !packet_) {
        close();
        return last_error_ = "out of memory";
    }
    if (!setup_resampler(&codec_->ch_layout, codec_->sample_fmt, codec_->sample_rate)) {
        std::string err = last_error_;
        close();
        return last_error_ = err;
    }

    start_pts_ = st->start_time != AV_NOPTS_VALUE ? st->start_time : 0;
    if (fmt_->duration != AV_NOPTS_VALUE && fmt_->duration > 0) {
        duration_ms_ = fmt_->duration / 1000;  // AV_TIME_BASE is microseconds
    } else if (st->duration != AV_NOPTS_VALUE && st->duration > 0) {
        duration_ms_ = av_rescale_q(st->duration, st->time_base, AVRational{1, 1000});
    } else {
        duration_ms_ = -1;
    }
    seekable_ = duration_ms_ > 0 &&
                (fmt_->pb == nullptr || (fmt_->pb->seekable & AVIO_SEEKABLE_NORMAL));

    format_.codec = codec->name ? codec->name : "";
    format_.sample_rate = codec_->sample_rate;
    format_.channels = codec_->ch_layout.nb_channels;
    format_.bitrate = codec_->bit_rate > 0 ? codec_->bit_rate : fmt_->bit_rate;
    int bits = codec_->bits_per_raw_sample;
    if (bits <= 0 && starts_with(format_.codec, "pcm_")) bits = st->codecpar->bits_per_coded_sample;
    format_.bits_per_sample = std::max(bits, 0);
    if (direct_ && (format_.sample_rate != out_rate_ || format_.channels != 2 || bits != 16 ||
            (format_.codec != "pcm_s16le" && format_.codec != "pcm_s16be" && format_.codec != "flac"))) {
        close();
        return last_error_ = "Direct PCM needs 16-bit stereo WAV/FLAC at " + std::to_string(out_rate_) + " Hz";
    }
    format_.title = tag("title");
    format_.artist = tag("artist");
    format_.album = tag("album");
    format_.replaygain = replaygain_from_tags([this](const char* key) { return tag(key); });
    if (format_.replaygain.empty()) {
        // Some demuxers (e.g. MP3 with a LAME header) only export ReplayGain as side data.
        const AVPacketSideData* sd = av_packet_side_data_get(st->codecpar->coded_side_data,
                                                             st->codecpar->nb_coded_side_data,
                                                             AV_PKT_DATA_REPLAYGAIN);
        if (sd && sd->size >= static_cast<int>(sizeof(AVReplayGain))) {
            const auto* rg = reinterpret_cast<const AVReplayGain*>(sd->data);
            ReplayGainInfo& out = format_.replaygain;
            if (rg->track_gain != INT32_MIN) out.track_gain_db = static_cast<float>(rg->track_gain) / 100000.0f;
            if (rg->track_peak > 0) out.track_peak = static_cast<float>(rg->track_peak) / 100000.0f;
            if (rg->album_gain != INT32_MIN) out.album_gain_db = static_cast<float>(rg->album_gain) / 100000.0f;
            if (rg->album_peak > 0) out.album_peak = static_cast<float>(rg->album_peak) / 100000.0f;
        }
    }
    if (network_) {
        // "icy-name: Radio X\nicy-genre: Jazz\n…" from the HTTP response.
        const std::string headers = avio_option("icy_metadata_headers");
        const std::string key = "icy-name:";
        std::size_t pos = 0;
        while (pos < headers.size()) {
            std::size_t end = headers.find('\n', pos);
            if (end == std::string::npos) end = headers.size();
            std::string line = headers.substr(pos, end - pos);
            if (line.size() > key.size() && line.compare(0, key.size(), key) == 0) {
                std::string value = line.substr(key.size());
                while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front()))) value.erase(0, 1);
                while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back()))) value.pop_back();
                format_.station = to_utf8(value);
            }
            pos = end + 1;
        }
    }

    deadline_armed_ = false;
    last_error_.clear();
    return {};
}

bool Decoder::setup_resampler(const AVChannelLayout* in_layout, int in_format, int in_rate) {
    if (direct_ && (in_rate != out_rate_ || in_layout->nb_channels != 2 ||
                    (in_format != AV_SAMPLE_FMT_S16 && in_format != AV_SAMPLE_FMT_S16P))) {
        last_error_ = "Direct PCM requires stereo 16-bit samples at " + std::to_string(out_rate_) + " Hz";
        return false;
    }
    // Copy first: `in_layout` may point at in_layout_ itself.
    AVChannelLayout raw{};
    if (av_channel_layout_copy(&raw, in_layout) < 0) {
        last_error_ = "invalid channel layout";
        return false;
    }
    swr_free(&swr_);
    av_channel_layout_uninit(&in_layout_);
    in_layout_ = raw;  // takes ownership

    AVChannelLayout normalized{};
    if (raw.order == AV_CHANNEL_ORDER_UNSPEC || raw.nb_channels <= 0) {
        av_channel_layout_default(&normalized, raw.nb_channels > 0 ? raw.nb_channels : 2);
    } else {
        av_channel_layout_copy(&normalized, &raw);
    }
    AVChannelLayout out{};
    av_channel_layout_default(&out, out_channels_);

    int rc = swr_alloc_set_opts2(&swr_, &out, AV_SAMPLE_FMT_FLT, out_rate_, &normalized,
                                 static_cast<AVSampleFormat>(in_format), in_rate, 0, nullptr);
    av_channel_layout_uninit(&normalized);
    av_channel_layout_uninit(&out);
    if (rc < 0 || !swr_ || swr_init(swr_) < 0) {
        swr_free(&swr_);
        last_error_ = "cannot initialise resampler";
        return false;
    }
    in_format_ = in_format;
    in_rate_ = in_rate;
    return true;
}

int Decoder::convert_current_frame() {
    if (frame_->format != in_format_ || frame_->sample_rate != in_rate_ ||
        av_channel_layout_compare(&frame_->ch_layout, &in_layout_) != 0) {
        if (!setup_resampler(&frame_->ch_layout, frame_->format, frame_->sample_rate)) return -1;
    }
    const int max_out = swr_get_out_samples(swr_, frame_->nb_samples);
    if (max_out < 0) {
        last_error_ = "resampler error";
        return -1;
    }
    const std::size_t needed = static_cast<std::size_t>(max_out) * out_channels_;
    if (pending_.size() < needed) pending_.resize(needed);

    uint8_t* out_planes[1] = {reinterpret_cast<uint8_t*>(pending_.data())};
    const int n = swr_convert(swr_, out_planes, max_out,
                              const_cast<const uint8_t**>(frame_->extended_data),
                              frame_->nb_samples);
    if (n < 0) {
        last_error_ = "resampler error: " + describe(n);
        return -1;
    }
    pending_frames_ = static_cast<std::size_t>(n);
    pending_offset_ = 0;

    if (skip_until_ms_ >= 0) {
        const std::int64_t pts = frame_->best_effort_timestamp;
        if (pts == AV_NOPTS_VALUE) {
            skip_until_ms_ = -1;
        } else {
            const AVRational tb = fmt_->streams[stream_index_]->time_base;
            const double start_ms = static_cast<double>(pts - start_pts_) * av_q2d(tb) * 1000.0;
            const double end_ms = start_ms + frame_->nb_samples * 1000.0 / frame_->sample_rate;
            if (end_ms <= static_cast<double>(skip_until_ms_)) {
                pending_frames_ = 0;  // entirely before the seek target
            } else {
                const double drop = (static_cast<double>(skip_until_ms_) - start_ms) * out_rate_ / 1000.0;
                if (drop > 0) {
                    pending_offset_ = std::min(static_cast<std::size_t>(std::llround(drop)), pending_frames_);
                }
                skip_until_ms_ = -1;
            }
        }
    }
    return 1;
}

int Decoder::decode_next() {
    for (;;) {
        int rc = avcodec_receive_frame(codec_, frame_);
        if (rc == 0) {
            const int c = convert_current_frame();
            av_frame_unref(frame_);
            if (c < 0) return -1;
            if (pending_frames_ > pending_offset_) return 1;
            continue;
        }
        if (rc == AVERROR_EOF) {
            if (!swr_flushed_) {
                swr_flushed_ = true;
                const std::size_t needed = kFlushChunkFrames * out_channels_;
                if (pending_.size() < needed) pending_.resize(needed);
                uint8_t* out_planes[1] = {reinterpret_cast<uint8_t*>(pending_.data())};
                const int n = swr_convert(swr_, out_planes, static_cast<int>(kFlushChunkFrames), nullptr, 0);
                if (n > 0) {
                    pending_frames_ = static_cast<std::size_t>(n);
                    pending_offset_ = 0;
                    return 1;
                }
            }
            return 0;
        }
        if (rc != AVERROR(EAGAIN)) {
            last_error_ = "decode error: " + describe(rc);
            return -1;
        }
        if (input_eof_) return 0;

        arm_deadline(read_timeout_ms_);
        rc = av_read_frame(fmt_, packet_);
        deadline_armed_ = false;
        if (rc == AVERROR_EOF) {
            avcodec_send_packet(codec_, nullptr);  // enter draining mode
            input_eof_ = true;
            continue;
        }
        if (rc == AVERROR(EAGAIN)) continue;
        if (rc == AVERROR_INVALIDDATA) {
            if (++consecutive_bad_packets_ > kMaxBadPackets) {
                last_error_ = "corrupt stream";
                return -1;
            }
            continue;
        }
        if (rc < 0) {
            last_error_ = "read error: " + describe(rc);
            return -1;
        }
        if (packet_->stream_index != stream_index_) {
            av_packet_unref(packet_);
            continue;
        }
        rc = avcodec_send_packet(codec_, packet_);
        av_packet_unref(packet_);
        if (rc < 0 && rc != AVERROR(EAGAIN)) {
            if (++consecutive_bad_packets_ > kMaxBadPackets) {
                last_error_ = "too many corrupt packets: " + describe(rc);
                return -1;
            }
            continue;
        }
        consecutive_bad_packets_ = 0;
    }
}

long Decoder::read(float* out, std::size_t max_frames) {
    if (!fmt_) {
        last_error_ = "decoder is not open";
        return -1;
    }
    std::size_t produced = 0;
    while (produced < max_frames) {
        if (pending_offset_ < pending_frames_) {
            const std::size_t n = std::min(max_frames - produced, pending_frames_ - pending_offset_);
            std::copy_n(pending_.data() + pending_offset_ * out_channels_, n * out_channels_,
                        out + produced * out_channels_);
            pending_offset_ += n;
            produced += n;
            continue;
        }
        if (eof_) break;
        const int r = decode_next();
        if (r == 0) {
            eof_ = true;
            break;
        }
        if (r < 0) {
            // Deliver what we already have; the error surfaces on the next call.
            if (produced > 0) {
                eof_ = false;
                pending_frames_ = pending_offset_ = 0;
                break;
            }
            return -1;
        }
    }
    return static_cast<long>(produced);
}

bool Decoder::seek(std::int64_t ms) {
    if (!fmt_ || !seekable_) return false;
    ms = std::max<std::int64_t>(ms, 0);
    const AVStream* st = fmt_->streams[stream_index_];
    const std::int64_t ts = av_rescale_q(ms, AVRational{1, 1000}, st->time_base) + start_pts_;

    arm_deadline(read_timeout_ms_);
    const int rc = av_seek_frame(fmt_, stream_index_, ts, AVSEEK_FLAG_BACKWARD);
    deadline_armed_ = false;
    if (rc < 0) {
        last_error_ = "seek failed: " + describe(rc);
        return false;
    }
    avcodec_flush_buffers(codec_);
    if (!setup_resampler(&in_layout_, in_format_, in_rate_)) return false;  // drops resampler history
    pending_frames_ = pending_offset_ = 0;
    input_eof_ = swr_flushed_ = eof_ = false;
    consecutive_bad_packets_ = 0;
    skip_until_ms_ = ms;
    return true;
}

void Decoder::close() {
    swr_free(&swr_);
    av_packet_free(&packet_);
    av_frame_free(&frame_);
    avcodec_free_context(&codec_);
    if (fmt_) avformat_close_input(&fmt_);
    fmt_ = nullptr;
    av_channel_layout_uninit(&in_layout_);
    in_format_ = -1;
    in_rate_ = 0;
    stream_index_ = -1;
    pending_frames_ = pending_offset_ = 0;
    input_eof_ = swr_flushed_ = eof_ = false;
    consecutive_bad_packets_ = 0;
    start_pts_ = 0;
    skip_until_ms_ = -1;
    duration_ms_ = -1;
    seekable_ = false;
    format_ = TrackFormat{};
    last_icy_packet_.clear();
    last_stream_title_.clear();
    deadline_armed_ = false;
}

}  // namespace aw
