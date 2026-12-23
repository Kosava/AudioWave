// cpp/engine/engine.h
// Public audio engine interface (used by aw_core through NativeAudioEngine).
//
// Threading model:
//   * Calling thread (GUI/core): every control method only enqueues a
//     command and returns immediately; getters read atomics or take a short
//     mutex that the audio callback never touches.
//   * Worker thread: owns the decoder, executes commands, fills the ring.
//   * Audio callback (miniaudio): reads the ring, applies gain. It never
//     locks, allocates, logs or calls back into the core.
// Results flow back as Events collected with poll_events().
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "decoder.h"
#include "dsp.h"
#include "equalizer.h"

namespace aw {

enum class PlaybackState : int { Stopped = 0, Opening = 1, Playing = 2, Paused = 3 };

enum class EventType : int {
    StateChanged = 0,   // value = PlaybackState
    TrackStarted = 1,   // request_id = track, value = duration ms (-1 unknown)
    TrackEnded = 2,     // request_id = track, value = EndReason
    DurationKnown = 3,  // value = duration ms
    Seeked = 4,         // value = new position ms
    Error = 5,          // request_id = track (0 = engine), text = message
    DeviceChanged = 6,  // text = device name
    StreamTitle = 7,    // request_id = track, text = "now playing" of an internet radio stream
    Reconnecting = 8,   // request_id = track, value = attempt (0 = connected again), text = reason
};

enum class EndReason : int { Finished = 0, Error = 1 };

struct Event {
    EventType type = EventType::StateChanged;
    std::uint64_t request_id = 0;
    std::int64_t value = 0;
    std::string text;
};

struct EngineConfig {
    std::string backend = "auto";  // "auto" or "null" (silent, for tests/CI)
    std::string device;            // empty = system default
    int buffer_ms = 500;
    int output_rate = 0;
    int period_ms = 0;
    bool direct = false;
    std::string alsa_hw = "hw:0,0";
    int open_timeout_ms = 10000;
    int read_timeout_ms = 15000;
    // Internet radio: when a live stream drops, reopen it up to this many times,
    // waiting reconnect_delay_ms, then twice as long each attempt (max 15 s).
    int reconnect_attempts = 5;
    int reconnect_delay_ms = 1000;
    int http_retry_max_s = 5;      // FFmpeg's own quick HTTP retry before the engine's reconnect
};

// Peak level (0..1, before the volume control) of what reached the output since
// the previous call. Used for level meters and the "pulse" seek bar.
struct OutputLevel {
    float left = 0.0f;
    float right = 0.0f;
};

struct DeviceInfo {
    std::string name;
    bool is_default = false;
};

struct TrackInfo {
    std::uint64_t request_id = 0;
    std::string uri;
    std::int64_t duration_ms = -1;
    bool seekable = false;
    TrackFormat format;
    std::string stream_title;  // last StreamTitle of an internet radio stream
    AppliedGain replaygain;    // gain the engine applies to this track
};

class Engine {
public:
    explicit Engine(EngineConfig config = {});  // throws std::runtime_error if no output
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    void open(const std::string& uri, std::uint64_t request_id, bool autoplay = true);
    // Prepares the next track: gapless, or crossfaded when crossfade is on and
    // `allow_crossfade` is true (the core turns it off e.g. inside an album).
    void enqueue_next(const std::string& uri, std::uint64_t request_id, bool allow_crossfade = true);
    void clear_next();
    void play();
    void pause();
    void stop();
    void seek(std::int64_t ms);
    void set_volume(float linear_gain);  // 0..1
    void set_muted(bool muted);
    void set_device(const std::string& name);  // empty = default
    void set_equalizer(const EqSettings& settings);  // applied within one audio period
    EqSettings equalizer() const;
    // ReplayGain applies to audio decoded from now on (the current track within
    // one buffer length, with a short ramp).
    void set_replaygain(const ReplayGainSettings& settings);
    ReplayGainSettings replaygain() const;
    void set_crossfade(const CrossfadeSettings& settings);
    CrossfadeSettings crossfade() const;
    // 1 = unchanged, 0 = mono, up to 3 = wider ("ExtraStereo"); applied within one audio period.
    void set_stereo_width(float width);
    float stereo_width() const;
    OutputLevel output_level();
    void set_parametric(const EqSettings& settings);
    void enable_analyzer(bool enabled);
    std::size_t read_analyzer(float* dst, std::size_t frames);
    bool direct_output() const;

    float volume() const;
    bool muted() const;
    PlaybackState state() const;
    std::int64_t position_ms() const;
    std::int64_t duration_ms() const;
    bool seekable() const;
    std::optional<TrackInfo> current_track() const;
    std::vector<Event> poll_events();
    std::vector<DeviceInfo> devices() const;
    std::string device_name() const;
    std::string backend_name() const;
    int sample_rate() const;
    // One consumer on the control thread. The device callback only copies frames.
    int start_capture(std::uint64_t request);
    void stop_capture();
    std::size_t read_capture(float* dst, std::size_t frames);
    bool capture_overflow() const;

    void shutdown();  // idempotent; also called by the destructor

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace aw
