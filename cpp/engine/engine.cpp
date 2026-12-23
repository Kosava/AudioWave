// cpp/engine/engine.cpp
// Audio engine: miniaudio output + FFmpeg decoding + lock-free ring buffer.
//
// Sound processing order:
//   worker:   decoder -> ReplayGain (per track) -> crossfade mix -> ring
//   callback: ring -> equalizer -> stereo width -> level meter -> volume -> device
#include "engine.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <stdexcept>
#include <thread>

#include "miniaudio.h"
#include "ring_buffer.h"

extern "C" {
#include <libavutil/log.h>
}

namespace aw {

namespace {

constexpr unsigned kChannels = 2;
constexpr std::size_t kChunkFrames = 4096;         // decoder -> ring transfer size
constexpr std::size_t kPumpBudgetFrames = 16384;   // max frames per worker iteration
constexpr std::size_t kMinWriteFrames = 256;
constexpr auto kIdleWait = std::chrono::milliseconds(10);
constexpr auto kQuietWait = std::chrono::milliseconds(500);
// With nothing audible for this long the output device is stopped, so neither this
// process nor the sound server wakes up while the player sits idle.
constexpr auto kDeviceIdleStop = std::chrono::seconds(3);
constexpr auto kFlushTimeout = std::chrono::milliseconds(500);
constexpr auto kFadeTimeout = std::chrono::milliseconds(80);
constexpr std::int64_t kMinCrossfadeMs = 100;   // shorter overlaps are not worth it: gapless instead

void configure_ffmpeg_logging() {
    static std::once_flag once;
    std::call_once(once, [] {
        const char* env = std::getenv("AUDIOWAVE_FFMPEG_LOG");
        av_log_set_level(env && *env && std::strcmp(env, "0") != 0 ? AV_LOG_INFO : AV_LOG_FATAL);
    });
}

enum class Cmd { Open, EnqueueNext, ClearNext, Play, Pause, Stop, Seek, SetDevice, Shutdown };

struct Command {
    Cmd kind = Cmd::Stop;
    std::string text;
    std::uint64_t id = 0;
    std::int64_t value = 0;
    bool flag = false;
};

Command make_cmd(Cmd kind, std::string text = {}, std::uint64_t id = 0, std::int64_t value = 0,
                 bool flag = false) {
    Command c;
    c.kind = kind;
    c.text = std::move(text);
    c.id = id;
    c.value = value;
    c.flag = flag;
    return c;
}

bool is_superseding(Cmd c) { return c == Cmd::Open || c == Cmd::Stop || c == Cmd::Shutdown; }

}  // namespace

struct Engine::Impl {
    explicit Impl(EngineConfig c);
    ~Impl() { shutdown(); }

    // ---- shared with the audio callback ------------------------------
    std::unique_ptr<FrameRing> ring;
    std::atomic<bool> playing{false};
    std::atomic<float> volume{1.0f};
    std::atomic<bool> muted{false};
    std::atomic<std::uint64_t> consumed_total{0};
    std::atomic<std::uint64_t> flush_req{0};
    std::atomic<std::uint64_t> flush_ack{0};
    std::atomic<std::uint64_t> flush_consumed{0};
    std::atomic<float> observed_gain{0.0f};
    float cb_gain = 0.0f;  // callback-only
    Equalizer eq;          // set() from control threads, process() in the callback
    std::atomic<float> stereo_width{1.0f};
    float cb_width = 1.0f;  // callback-only
    PeakMeter meter;
    Equalizer parametric;
    FrameRing analyzer{16384, kChannels};
    std::atomic_bool analyzing{false};

    // ---- settings: written by control threads, copied by the worker ----
    mutable std::mutex smtx;
    ReplayGainSettings rg_settings;
    CrossfadeSettings xf_settings;
    std::atomic<std::uint64_t> settings_version{0};

    // ---- device ------------------------------------------------------
    EngineConfig cfg;
    mutable std::mutex dev_mtx;
    ma_context context{};
    bool context_ok = false;
    ma_device device{};
    bool device_ok = false;
    std::atomic<bool> device_running{false};
    bool device_idle_stopped = false;   // worker-owned: stopped by idle logic, restart on demand
    std::chrono::steady_clock::time_point audible_at = std::chrono::steady_clock::now();
    int out_rate = 48000;
    std::unique_ptr<FrameRing> capture;
    std::atomic<std::uint64_t> audible_id{0}, capture_id{0};
    std::atomic_bool overrun{false};
    std::string current_device_name;
    std::string backend;

    // ---- command queue ----------------------------------------------
    std::mutex qmtx;
    std::condition_variable qcv;
    std::deque<Command> queue;
    std::atomic<int> superseding{0};
    std::atomic<bool> shutting_down{false};
    std::thread worker;

    // ---- events ------------------------------------------------------
    std::mutex emtx;
    std::vector<Event> events;

    // ---- worker-owned ------------------------------------------------
    struct Pending {
        std::string uri;
        std::uint64_t id = 0;
        bool crossfade = true;
    };
    struct Boundary {
        std::uint64_t at = 0;  // consumed-frame count where the next track begins
        std::uint64_t id = 0;
        std::string uri;
        std::int64_t duration_ms = -1;
        bool seekable = false;
        TrackFormat format;
        AppliedGain gain;
        bool crossfade = true;
    };
    // The track that fades out while `dec` fades in (automatic crossfade or a
    // manual track change). Its frames are mixed into the new track's frames
    // before they enter the ring.
    struct Fade {
        std::unique_ptr<Decoder> src;
        float gain = 1.0f;
        std::size_t total = 0;  // frames in the fade window
        std::size_t done = 0;
        bool src_done = false;
    };
    std::unique_ptr<Decoder> dec;
    std::unique_ptr<Decoder> prev_dec;  // previous track while its tail plays (gapless)
    std::optional<Pending> next;
    std::optional<Boundary> boundary;
    std::optional<Fade> fade;
    std::vector<float> fade_scratch;
    std::int64_t dec_frames = 0;    // output-rate frames read from `dec` (position in the track)
    float dec_gain = 1.0f;          // ReplayGain applied to `dec` so far
    float dec_gain_target = 1.0f;   // ... and the value it ramps to
    ReplayGainSettings rg;          // worker copies of the settings
    CrossfadeSettings xf;
    std::uint64_t seen_settings = 0;
    bool dec_eof = false;
    std::string pending_error;
    std::uint64_t cur_id = 0;
    std::uint64_t queued_end = 0;  // consumed-domain count of the last frame queued
    // Internet radio: titles are reported when their audio reaches the speakers,
    // not when the decoder (one ring buffer ahead) reads them.
    std::deque<std::pair<std::uint64_t, std::string>> pending_titles;
    int reconnect_attempt = 0;     // > 0 while a dropped live stream is being reopened
    std::chrono::steady_clock::time_point reconnect_at{};

    // ---- read by the calling thread (pmtx) ----------------------------
    mutable std::mutex pmtx;
    bool has_track = false;
    std::int64_t base_ms = 0;
    std::uint64_t track_start = 0;
    std::int64_t dur_ms = -1;
    bool track_seekable = false;
    std::optional<TrackInfo> info;
    std::atomic<int> state{static_cast<int>(PlaybackState::Stopped)};

    // ---- methods -----------------------------------------------------
    static void data_callback(ma_device* dev, void* out, const void* in, ma_uint32 frames);
    void render(float* out, ma_uint32 frames) noexcept;

    bool init_device_locked(const std::string& name, int sample_rate, std::string& err);
    void push(Command c);
    void emit(EventType t, std::uint64_t id, std::int64_t value = 0, std::string text = {});
    void set_state(PlaybackState s);
    bool interrupted() const;

    void run();
    bool needs_work() const;
    void handle(const Command& c);
    void do_open(const Command& c);
    void do_seek(std::int64_t ms);
    void do_enqueue_next(const Command& c);
    void do_clear_next();
    void do_set_device(const std::string& name);
    void pump(std::vector<float>& scratch);
    void on_decoder_eof();
    void check_boundary();
    void check_end();
    void check_titles();
    void start_reconnect(const std::string& reason);
    void check_reconnect();
    std::chrono::milliseconds reconnect_delay(int attempt) const;
    void begin_track(std::uint64_t id, const std::string& uri, std::int64_t duration,
                     bool seekable, const TrackFormat& fmt, const AppliedGain& gain, std::uint64_t start);
    void refresh_settings();
    AppliedGain gain_for(const Decoder& d) const { return replaygain_for(d.format().replaygain, rg); }
    void use_decoder(std::unique_ptr<Decoder> d);
    std::optional<std::int64_t> crossfade_start() const;
    bool start_crossfade();
    void mix_fade(float* frames, std::size_t count);
    bool open_manual_fade(const Command& c);
    void close_track();
    void fade_out();
    void flush_ring();
    void wake_device();
    void idle_device();
    void start_playing();
    std::int64_t position_ms() const;
    std::unique_ptr<Decoder> make_decoder() const {
        auto d = std::make_unique<Decoder>(out_rate, kChannels);
        d->require_pcm16(cfg.direct);
        d->set_http_retry_max_s(cfg.http_retry_max_s);
        return d;
    }

    void shutdown();
};

// ======================================================================
// construction / destruction
// ======================================================================

Engine::Impl::Impl(EngineConfig c) : cfg(std::move(c)) {
    configure_ffmpeg_logging();
    cfg.buffer_ms = std::clamp(cfg.buffer_ms, 100, 5000);

    ma_result r;
    if (cfg.backend == "null") {
        ma_backend b = ma_backend_null;
        r = ma_context_init(&b, 1, nullptr, &context);
    } else if (cfg.direct) {
#ifdef _WIN32
        ma_backend b = ma_backend_wasapi;
#else
        ma_backend b = ma_backend_alsa;
#endif
        r = ma_context_init(&b, 1, nullptr, &context);
    } else if (cfg.backend.empty() || cfg.backend == "auto") {
        r = ma_context_init(nullptr, 0, nullptr, &context);
    } else {
        throw std::invalid_argument("unknown audio backend: " + cfg.backend);
    }
    if (r != MA_SUCCESS) {
        throw std::runtime_error(std::string("cannot initialise audio context: ") + ma_result_description(r));
    }
    context_ok = true;
    backend = ma_get_backend_name(context.backend);

    std::string err;
    bool ok = init_device_locked(cfg.device, cfg.output_rate, err);
    if (!ok && !cfg.direct && !cfg.device.empty()) ok = init_device_locked("", cfg.output_rate, err);
    if (!ok) {
        ma_context_uninit(&context);
        context_ok = false;
        throw std::runtime_error("cannot open audio output: " + err);
    }

    const std::size_t cap = std::max<std::size_t>(
        static_cast<std::size_t>(out_rate) * static_cast<std::size_t>(cfg.buffer_ms) / 1000, kChunkFrames);
    ring = std::make_unique<FrameRing>(cap, kChannels);

    r = ma_device_start(&device);
    if (r != MA_SUCCESS) {
        ma_device_uninit(&device);
        device_ok = false;
        ma_context_uninit(&context);
        context_ok = false;
        throw std::runtime_error(std::string("cannot start audio output: ") + ma_result_description(r));
    }
    device_running.store(true);
    worker = std::thread([this] { run(); });
}

bool Engine::Impl::init_device_locked(const std::string& name, int sample_rate, std::string& err) {
    ma_device_config dc = ma_device_config_init(ma_device_type_playback);
    dc.playback.format = cfg.direct ? ma_format_s16 : ma_format_f32;
    if (cfg.period_ms > 0) dc.periodSizeInMilliseconds = std::clamp(cfg.period_ms, 5, 100);
    if (cfg.direct) {
        dc.playback.shareMode = ma_share_mode_exclusive;
        dc.alsa.noAutoResample = dc.alsa.noAutoChannels = dc.alsa.noAutoFormat = MA_TRUE;
        dc.wasapi.noAutoConvertSRC = MA_TRUE;
    }
    dc.playback.channels = kChannels;
    dc.sampleRate = static_cast<ma_uint32>(sample_rate);  // 0 = device native
    dc.dataCallback = &Impl::data_callback;
    dc.pUserData = this;

    ma_device_id id{};
    bool have_id = false;
    if (cfg.direct && context.backend == ma_backend_alsa) {
        if (!cfg.alsa_hw.starts_with("hw:") || cfg.alsa_hw.size() >= sizeof(id.alsa)) {
            err = "Expected ALSA hardware ID, e.g. hw:0,0";
            return false;
        }
        std::memcpy(id.alsa, cfg.alsa_hw.c_str(), cfg.alsa_hw.size() + 1);
        dc.playback.pDeviceID = &id;
    } else if (!name.empty()) {
        ma_device_info* infos = nullptr;
        ma_uint32 count = 0;
        if (ma_context_get_devices(&context, &infos, &count, nullptr, nullptr) == MA_SUCCESS) {
            for (ma_uint32 i = 0; i < count; ++i) {
                if (name == infos[i].name) {
                    id = infos[i].id;
                    have_id = true;
                    break;
                }
            }
        }
        if (!have_id) {
            err = "output device not found: " + name;
            return false;
        }
        dc.playback.pDeviceID = &id;
    }

    const ma_result r = ma_device_init(&context, &dc, &device);
    if (r != MA_SUCCESS) {
        err = ma_result_description(r);
        return false;
    }
    if (cfg.direct && (device.playback.internalFormat != ma_format_s16 || device.playback.internalChannels != 2 ||
                       device.playback.internalSampleRate != device.sampleRate ||
                       (sample_rate && device.sampleRate != static_cast<ma_uint32>(sample_rate)))) {
        ma_device_uninit(&device);
        err = "Device cannot deliver the selected direct 16-bit stereo format";
        return false;
    }
    device_ok = true;
    out_rate = static_cast<int>(device.sampleRate);
    parametric.set_sample_rate(out_rate);
    eq.set_sample_rate(out_rate);
    current_device_name = device.playback.name;
    return true;
}

void Engine::Impl::shutdown() {
    if (shutting_down.exchange(true)) return;
    push(make_cmd(Cmd::Shutdown));
    if (worker.joinable()) worker.join();
    std::lock_guard lk(dev_mtx);
    device_running.store(false);
    if (device_ok) {
        ma_device_uninit(&device);
        device_ok = false;
    }
    if (context_ok) {
        ma_context_uninit(&context);
        context_ok = false;
    }
}

// ======================================================================
// real-time audio callback
// ======================================================================

void Engine::Impl::data_callback(ma_device* dev, void* out, const void*, ma_uint32 frames) {
    auto* self = static_cast<Impl*>(dev->pUserData);
    if (!self->cfg.direct) return self->render(static_cast<float*>(out), frames);
    auto* samples = static_cast<std::int16_t*>(out);
    float buffer[1024];
    while (frames) {
        const auto n = std::min<ma_uint32>(frames, 512);
        self->render(buffer, n);
        for (ma_uint32 i = 0; i < 2 * n; ++i) samples[i] = pcm16_sample(buffer[i]);
        samples += n * 2;
        frames -= n;
    }
}

void Engine::Impl::render(float* out, ma_uint32 frames) noexcept {
    const std::uint64_t req = flush_req.load(std::memory_order_acquire);
    if (req != flush_ack.load(std::memory_order_relaxed)) {
        ring->consumer_discard_all();
        flush_consumed.store(consumed_total.load(std::memory_order_relaxed), std::memory_order_relaxed);
        flush_ack.store(req, std::memory_order_release);
    }

    const bool play = playing.load(std::memory_order_acquire);
    const float target = (play && !muted.load(std::memory_order_relaxed))
                             ? volume.load(std::memory_order_relaxed)
                             : 0.0f;

    if (!play && (cfg.direct || cb_gain <= 1e-4f)) {
        std::memset(out, 0, sizeof(float) * frames * kChannels);
        cb_gain = 0.0f;
        observed_gain.store(0.0f, std::memory_order_relaxed);
        return;
    }

    const std::size_t got = ring->read(out, frames);
    const auto recording = capture_id.load(std::memory_order_acquire);
    if (got && recording && recording == audible_id.load(std::memory_order_acquire)) {
        if (capture->write(out, got) != got) overrun.store(true, std::memory_order_release);
    }
    consumed_total.store(consumed_total.load(std::memory_order_relaxed) + got, std::memory_order_release);
    if (got < frames) {
        std::memset(out + got * kChannels, 0, sizeof(float) * (frames - got) * kChannels);
    }
    if (!cfg.direct) {
        eq.process(out, frames);
        parametric.process(out, frames);
        const float width = stereo_width.load(std::memory_order_relaxed);
        apply_stereo_width(out, frames, cb_width, width);
        cb_width = width;
    }
    if (analyzing.load(std::memory_order_relaxed)) analyzer.write(out, frames);
    meter.measure(out, frames);

    // Linear gain ramp across the period avoids zipper noise and clicks.
    const float g0 = cfg.direct ? target : cb_gain;
    const float step = (target - g0) / static_cast<float>(frames);
    for (ma_uint32 i = 0; i < frames; ++i) {
        const float g = g0 + step * static_cast<float>(i + 1);
        out[i * kChannels] *= g;
        out[i * kChannels + 1] *= g;
    }
    cb_gain = target;
    observed_gain.store(target, std::memory_order_relaxed);
}

// ======================================================================
// helpers
// ======================================================================

void Engine::Impl::push(Command c) {
    {
        std::lock_guard lk(qmtx);
        if (is_superseding(c.kind)) superseding.fetch_add(1, std::memory_order_acq_rel);
        queue.push_back(std::move(c));
    }
    qcv.notify_one();
}

void Engine::Impl::emit(EventType t, std::uint64_t id, std::int64_t value, std::string text) {
    std::lock_guard lk(emtx);
    events.push_back(Event{t, id, value, std::move(text)});
}

void Engine::Impl::set_state(PlaybackState s) {
    const int prev = state.exchange(static_cast<int>(s));
    if (prev != static_cast<int>(s)) emit(EventType::StateChanged, cur_id, static_cast<int>(s));
}

bool Engine::Impl::interrupted() const {
    return superseding.load(std::memory_order_acquire) > 0 || shutting_down.load(std::memory_order_acquire);
}

std::int64_t Engine::Impl::position_ms() const {
    std::lock_guard lk(pmtx);
    if (!has_track) return 0;
    const std::uint64_t consumed = consumed_total.load(std::memory_order_acquire);
    const std::uint64_t played = consumed > track_start ? consumed - track_start : 0;
    std::int64_t pos = base_ms + static_cast<std::int64_t>(played * 1000 / static_cast<std::uint64_t>(out_rate));
    if (dur_ms > 0) pos = std::min(pos, dur_ms);
    return pos;
}

void Engine::Impl::begin_track(std::uint64_t id, const std::string& uri, std::int64_t duration,
                               bool seekable, const TrackFormat& fmt, const AppliedGain& gain,
                               std::uint64_t start) {
    {
        std::lock_guard lk(pmtx);
        audible_id.store(id, std::memory_order_release);
        has_track = true;
        base_ms = 0;
        track_start = start;
        dur_ms = duration;
        track_seekable = seekable;
        TrackInfo track;
        track.request_id = id;
        track.uri = uri;
        track.duration_ms = duration;
        track.seekable = seekable;
        track.format = fmt;
        track.replaygain = gain;
        info = std::move(track);
    }
    emit(EventType::TrackStarted, id, duration);
    if (duration > 0) emit(EventType::DurationKnown, id, duration);
}

void Engine::Impl::fade_out() {
    if (!playing.exchange(false) || !device_running.load()) return;
    const auto deadline = std::chrono::steady_clock::now() + kFadeTimeout;
    while (observed_gain.load(std::memory_order_relaxed) > 1e-4f &&
           std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

void Engine::Impl::flush_ring() {
    if (device_running.load()) {
        const std::uint64_t req = flush_req.load(std::memory_order_relaxed) + 1;
        flush_req.store(req, std::memory_order_release);
        const auto deadline = std::chrono::steady_clock::now() + kFlushTimeout;
        while (flush_ack.load(std::memory_order_acquire) != req &&
               std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        if (flush_ack.load(std::memory_order_acquire) != req) {
            // The callback is stalled (device suspended); flush from here.
            ring->reset_without_consumer();
            flush_consumed.store(consumed_total.load(std::memory_order_acquire));
            flush_ack.store(req, std::memory_order_release);
        }
    } else {
        ring->reset_without_consumer();
        flush_consumed.store(consumed_total.load(std::memory_order_acquire));
        flush_ack.store(flush_req.load());
    }
    queued_end = flush_consumed.load(std::memory_order_acquire);
}

void Engine::Impl::start_playing() {
    wake_device();
    audible_at = std::chrono::steady_clock::now();
    playing.store(true);
}

void Engine::Impl::wake_device() {
    if (!device_idle_stopped) return;
    std::lock_guard lk(dev_mtx);
    device_idle_stopped = false;
    if (device_ok && !device_running.load() && ma_device_start(&device) == MA_SUCCESS) {
        device_running.store(true);
    }
}

void Engine::Impl::idle_device() {
    const auto now = std::chrono::steady_clock::now();
    if (playing.load() || observed_gain.load(std::memory_order_relaxed) > 1e-4f || reconnect_attempt > 0) {
        audible_at = now;
        return;
    }
    if (device_idle_stopped || !device_running.load() || now - audible_at < kDeviceIdleStop) return;
    std::lock_guard lk(dev_mtx);
    if (!device_ok || shutting_down.load()) return;
    if (ma_device_stop(&device) == MA_SUCCESS) {
        device_running.store(false);
        device_idle_stopped = true;
    }
}

void Engine::Impl::close_track() {
    audible_id.store(0, std::memory_order_release);
    fade_out();
    playing.store(false);
    dec.reset();
    prev_dec.reset();
    boundary.reset();
    next.reset();
    fade.reset();
    dec_frames = 0;
    dec_eof = false;
    pending_error.clear();
    pending_titles.clear();
    reconnect_attempt = 0;
    flush_ring();
    std::lock_guard lk(pmtx);
    has_track = false;
    info.reset();
    dur_ms = -1;
    track_seekable = false;
    base_ms = 0;
    track_start = queued_end;
}

// ======================================================================
// worker thread
// ======================================================================

bool Engine::Impl::needs_work() const {
    return dec && !dec_eof && ring->free_frames() >= kMinWriteFrames;
}

void Engine::Impl::run() {
    std::vector<float> scratch(kChunkFrames * kChannels);
    for (;;) {
        std::deque<Command> batch;
        {
            std::unique_lock lk(qmtx);
            if (queue.empty() && !needs_work()) {
                const bool active = playing.load() || reconnect_attempt > 0;
                if (active) {
                    qcv.wait_for(lk, kIdleWait);           // playback: track boundaries, end, titles
                } else if (device_running.load()) {
                    qcv.wait_for(lk, kQuietWait);          // silent: only the idle device stop is due
                } else {
                    qcv.wait(lk, [this] { return !queue.empty(); });  // fully idle: sleep until a command
                }
            }
            batch.swap(queue);
        }
        refresh_settings();
        for (std::size_t i = 0; i < batch.size(); ++i) {
            const Command& c = batch[i];
            if (is_superseding(c.kind)) superseding.fetch_sub(1, std::memory_order_acq_rel);
            if (c.kind == Cmd::Seek && i + 1 < batch.size() && batch[i + 1].kind == Cmd::Seek) continue;
            if (c.kind == Cmd::Shutdown) {
                close_track();
                set_state(PlaybackState::Stopped);
                return;
            }
            handle(c);
        }
        pump(scratch);
        check_reconnect();
        check_boundary();
        check_titles();
        check_end();
        idle_device();
    }
}

void Engine::Impl::handle(const Command& c) {
    switch (c.kind) {
        case Cmd::Open:
            do_open(c);
            break;
        case Cmd::EnqueueNext:
            do_enqueue_next(c);
            break;
        case Cmd::ClearNext:
            do_clear_next();
            break;
        case Cmd::Play:
            if (dec) {
                start_playing();
                set_state(PlaybackState::Playing);
            }
            break;
        case Cmd::Pause:
            if (dec && playing.load()) {
                fade_out();
                set_state(PlaybackState::Paused);
            }
            break;
        case Cmd::Stop:
            close_track();
            set_state(PlaybackState::Stopped);
            break;
        case Cmd::Seek:
            do_seek(c.value);
            break;
        case Cmd::SetDevice:
            do_set_device(c.text);
            break;
        case Cmd::Shutdown:
            break;  // handled in run()
    }
}

void Engine::Impl::do_open(const Command& c) {
    if (superseding.load(std::memory_order_acquire) > 0) return;  // a newer Open/Stop is queued
    if (open_manual_fade(c)) return;
    close_track();
    cur_id = c.id;
    set_state(PlaybackState::Opening);

    auto d = make_decoder();
    const std::string err = d->open(c.text, [this] { return interrupted(); },
                                    cfg.open_timeout_ms, cfg.read_timeout_ms);
    if (!err.empty()) {
        if (!interrupted()) {
            emit(EventType::Error, c.id, 0, err);
            emit(EventType::TrackEnded, c.id, static_cast<int>(EndReason::Error));
        }
        set_state(PlaybackState::Stopped);
        return;
    }
    use_decoder(std::move(d));
    begin_track(c.id, c.text, dec->duration_ms(), dec->seekable(), dec->format(), gain_for(*dec), queued_end);
    if (c.flag) {
        start_playing();
        set_state(PlaybackState::Playing);
    } else {
        playing.store(false);
        set_state(PlaybackState::Paused);
    }
}

void Engine::Impl::do_seek(std::int64_t ms) {
    std::int64_t duration;
    bool can_seek;
    {
        std::lock_guard lk(pmtx);
        if (!has_track) return;
        duration = dur_ms;
        can_seek = track_seekable;
    }
    if (!can_seek || !dec) return;
    ms = std::clamp<std::int64_t>(ms, 0, std::max<std::int64_t>(duration - 1, 0));

    if (boundary && (prev_dec || (fade && fade->src))) {
        // Still playing the previous track's tail (gapless) or the start of a
        // crossfade that is not audible yet: go back to the previous decoder and
        // re-queue the next track.
        next = Pending{boundary->uri, boundary->id, boundary->crossfade};
        use_decoder(prev_dec ? std::move(prev_dec) : std::move(fade->src));
        boundary.reset();
    }
    fade.reset();  // seeking ends any fade: the current track plays at full level
    flush_ring();
    pending_error.clear();
    if (!dec->seek(ms)) emit(EventType::Error, cur_id, 0, dec->last_error());
    dec_frames = ms * out_rate / 1000;
    dec_eof = false;
    {
        std::lock_guard lk(pmtx);
        base_ms = ms;
        track_start = queued_end;
    }
    emit(EventType::Seeked, cur_id, ms);
}

void Engine::Impl::do_enqueue_next(const Command& c) {
    next = Pending{c.text, c.id, c.flag};
    if (dec && dec_eof && !boundary && pending_error.empty()) {
        dec_eof = false;
        on_decoder_eof();  // current track already fully decoded: open the next one now
    }
}

void Engine::Impl::do_clear_next() {
    if (boundary && (prev_dec || fade)) {
        do_seek(position_ms());  // drops the queued audio of the next track
    }
    next.reset();
}

void Engine::Impl::do_set_device(const std::string& name) {
    if (cfg.direct) {
        emit(EventType::Error, 0, 0, "Changing a direct device requires restart");
        return;
    }
    std::string err;
    std::string fatal;
    {
        std::lock_guard lk(dev_mtx);
        if (!context_ok) return;
        device_running.store(false);
        if (device_ok) {
            ma_device_uninit(&device);
            device_ok = false;
        }
        if (!init_device_locked(name, out_rate, err)) {
            std::string err2;
            if (!init_device_locked("", out_rate, err2)) fatal = err2;
        }
        if (fatal.empty()) {
            if (ma_device_start(&device) == MA_SUCCESS) {
                device_running.store(true);
                device_idle_stopped = false;
            } else {
                fatal = "cannot start audio output";
            }
        }
    }
    if (!fatal.empty()) {
        emit(EventType::Error, 0, 0, "no audio output: " + fatal);
        return;
    }
    emit(EventType::DeviceChanged, 0, 0, current_device_name);
    if (!err.empty()) emit(EventType::Error, 0, 0, err);
}

void Engine::Impl::pump(std::vector<float>& scratch) {
    if (!dec || dec_eof) return;
    std::size_t budget = kPumpBudgetFrames;
    while (budget > 0) {
        const std::size_t free = ring->free_frames();
        if (free < kMinWriteFrames) break;
        std::size_t want = std::min({free, budget, scratch.size() / kChannels});
        if (!fade) {
            // Automatic crossfade: read exactly up to the point where it begins.
            if (const auto start = crossfade_start()) {
                if (dec_frames >= *start) {
                    if (start_crossfade()) continue;
                } else {
                    want = std::min<std::size_t>(want, static_cast<std::size_t>(*start - dec_frames));
                }
            }
        }
        const long n = dec->read(scratch.data(), want);
        if (n > 0) {
            const auto frames = static_cast<std::size_t>(n);
            dec_frames += n;
            apply_gain_ramp(scratch.data(), frames, dec_gain, dec_gain_target);
            dec_gain = dec_gain_target;
            if (fade) mix_fade(scratch.data(), frames);
            const std::size_t written = ring->write(scratch.data(), frames);
            queued_end += written;
            budget -= std::min(budget, written);
            continue;
        }
        fade.reset();  // the new track ended inside the fade window
        if (dec->is_live() && !boundary) {
            // A radio stream has no end: EOF or an error means the connection dropped.
            start_reconnect(n == 0 ? "the station closed the connection" : dec->last_error());
            break;
        }
        if (n == 0) {
            on_decoder_eof();
            if (!dec || dec_eof) break;
            continue;
        }
        pending_error = dec->last_error();
        dec_eof = true;
        break;
    }
    if (dec && dec->is_network()) {
        if (auto title = dec->poll_stream_title()) pending_titles.emplace_back(queued_end, std::move(*title));
    }
}

std::chrono::milliseconds Engine::Impl::reconnect_delay(int attempt) const {
    const std::int64_t base = std::max(cfg.reconnect_delay_ms, 1);
    const std::int64_t delay = base << std::min(attempt - 1, 10);
    return std::chrono::milliseconds(std::min<std::int64_t>(delay, std::max<std::int64_t>(base, 15000)));
}

void Engine::Impl::start_reconnect(const std::string& reason) {
    dec_eof = true;  // stop pumping the dead decoder; check_end waits while reconnecting
    if (cfg.reconnect_attempts <= 0) {
        pending_error = "connection lost: " + reason;
        return;
    }
    reconnect_attempt = 1;
    reconnect_at = std::chrono::steady_clock::now() + reconnect_delay(1);
    emit(EventType::Reconnecting, cur_id, 1, reason);
}

void Engine::Impl::check_reconnect() {
    if (reconnect_attempt == 0 || interrupted()) return;
    if (std::chrono::steady_clock::now() < reconnect_at) return;
    std::string uri;
    {
        std::lock_guard lk(pmtx);
        if (!info) return;
        uri = info->uri;
    }
    auto d = make_decoder();
    const std::string err = d->open(uri, [this] { return interrupted(); }, cfg.open_timeout_ms, cfg.read_timeout_ms);
    if (interrupted()) return;  // a newer Open/Stop will close the track
    if (err.empty()) {
        use_decoder(std::move(d));
        pending_error.clear();
        reconnect_attempt = 0;
        {
            std::lock_guard lk(pmtx);
            if (info) info->format = dec->format();
        }
        emit(EventType::Reconnecting, cur_id, 0, {});
        return;
    }
    if (reconnect_attempt >= cfg.reconnect_attempts) {
        reconnect_attempt = 0;
        pending_error = "connection lost: " + err;  // check_end ends the track
        return;
    }
    ++reconnect_attempt;
    reconnect_at = std::chrono::steady_clock::now() + reconnect_delay(reconnect_attempt);
    emit(EventType::Reconnecting, cur_id, reconnect_attempt, err);
}

void Engine::Impl::check_titles() {
    if (pending_titles.empty()) return;
    const std::uint64_t consumed = consumed_total.load(std::memory_order_acquire);
    while (!pending_titles.empty() &&
           (pending_titles.front().first <= consumed || reconnect_attempt > 0 || !playing.load())) {
        std::string title = std::move(pending_titles.front().second);
        pending_titles.pop_front();
        {
            std::lock_guard lk(pmtx);
            if (info) info->stream_title = title;
        }
        emit(EventType::StreamTitle, cur_id, 0, std::move(title));
    }
}

void Engine::Impl::on_decoder_eof() {
    if (next && !boundary) {
        const Pending p = *next;
        next.reset();
        auto nd = make_decoder();
        const std::string err = nd->open(p.uri, [this] { return interrupted(); },
                                         cfg.open_timeout_ms, cfg.read_timeout_ms);
        if (err.empty()) {
            boundary = Boundary{queued_end,     p.id,           p.uri, nd->duration_ms(), nd->seekable(),
                                nd->format(),   gain_for(*nd), p.crossfade};
            prev_dec = std::move(dec);
            use_decoder(std::move(nd));
            return;
        }
        if (!interrupted()) {
            emit(EventType::Error, p.id, 0, err);
            emit(EventType::TrackEnded, p.id, static_cast<int>(EndReason::Error));
        }
    }
    dec_eof = true;
}

void Engine::Impl::check_boundary() {
    if (!boundary) return;
    if (consumed_total.load(std::memory_order_acquire) < boundary->at) return;
    emit(EventType::TrackEnded, cur_id, static_cast<int>(EndReason::Finished));
    const Boundary b = *boundary;
    boundary.reset();
    prev_dec.reset();
    cur_id = b.id;
    begin_track(b.id, b.uri, b.duration_ms, b.seekable, b.format, b.gain, b.at);
}

void Engine::Impl::check_end() {
    if (!dec || !dec_eof || boundary || reconnect_attempt > 0) return;
    if (ring->used_frames() != 0) return;
    const std::uint64_t id = cur_id;
    const std::string err = pending_error;
    close_track();
    if (!err.empty()) {
        emit(EventType::Error, id, 0, err);
        emit(EventType::TrackEnded, id, static_cast<int>(EndReason::Error));
    } else {
        emit(EventType::TrackEnded, id, static_cast<int>(EndReason::Finished));
    }
    set_state(PlaybackState::Stopped);
}

// ======================================================================
// ReplayGain and crossfade (worker)
// ======================================================================

void Engine::Impl::refresh_settings() {
    const std::uint64_t version = settings_version.load(std::memory_order_acquire);
    if (version == seen_settings) return;
    seen_settings = version;
    {
        std::lock_guard lk(smtx);
        rg = cfg.direct ? ReplayGainSettings{} : rg_settings;
        xf = cfg.direct ? CrossfadeSettings{} : xf_settings;
    }
    if (!dec) return;
    const AppliedGain gain = gain_for(*dec);
    dec_gain_target = gain.linear;  // ramps in during the next block
    if (!boundary) {
        std::lock_guard lk(pmtx);
        if (info) info->replaygain = gain;
    }
}

void Engine::Impl::use_decoder(std::unique_ptr<Decoder> d) {
    dec = std::move(d);
    dec_eof = false;
    dec_frames = 0;
    dec_gain = dec_gain_target = dec ? gain_for(*dec).linear : 1.0f;
}

// Frame position in the current track where an automatic crossfade into the
// queued next track begins, or nullopt when there will be none.
std::optional<std::int64_t> Engine::Impl::crossfade_start() const {
    if (xf.auto_ms <= 0 || !next || !next->crossfade || boundary || !dec || dec->is_live()) return std::nullopt;
    if (reconnect_attempt > 0 || !pending_error.empty()) return std::nullopt;
    const std::int64_t duration = dec->duration_ms();
    if (duration <= 0) return std::nullopt;
    const std::int64_t total = duration * out_rate / 1000;
    const std::int64_t window = static_cast<std::int64_t>(xf.auto_ms) * out_rate / 1000;
    // A short track never fades over more than its second half.
    return std::max(total - window, total / 2);
}

bool Engine::Impl::start_crossfade() {
    const std::int64_t total = dec->duration_ms() * out_rate / 1000;
    const std::int64_t remaining = total - dec_frames;
    if (remaining < kMinCrossfadeMs * out_rate / 1000) {
        next->crossfade = false;  // too late for an overlap: plain gapless transition
        return false;
    }
    const Pending p = *next;
    next.reset();
    auto nd = make_decoder();
    const std::string err = nd->open(p.uri, [this] { return interrupted(); }, cfg.open_timeout_ms,
                                     cfg.read_timeout_ms);
    if (!err.empty()) {
        if (!interrupted()) {
            emit(EventType::Error, p.id, 0, err);
            emit(EventType::TrackEnded, p.id, static_cast<int>(EndReason::Error));
        }
        return false;  // the current track simply plays to its end
    }
    boundary = Boundary{queued_end, p.id, p.uri, nd->duration_ms(), nd->seekable(), nd->format(), gain_for(*nd), true};
    Fade f;
    f.gain = dec_gain_target;
    f.total = static_cast<std::size_t>(remaining);
    f.src = std::move(dec);
    fade = std::move(f);
    use_decoder(std::move(nd));
    return true;
}

void Engine::Impl::mix_fade(float* frames, std::size_t count) {
    if (fade_scratch.size() < count * kChannels) fade_scratch.resize(count * kChannels);
    std::size_t got = 0;
    while (!fade->src_done && got < count) {
        const long m = fade->src->read(fade_scratch.data() + got * kChannels, count - got);
        if (m > 0) {
            got += static_cast<std::size_t>(m);
        } else {
            fade->src_done = true;  // the old track ended (or failed) a little early: silence
        }
    }
    std::fill(fade_scratch.begin() + static_cast<std::ptrdiff_t>(got * kChannels),
              fade_scratch.begin() + static_cast<std::ptrdiff_t>(count * kChannels), 0.0f);
    apply_gain_ramp(fade_scratch.data(), got, fade->gain, fade->gain);
    mix_crossfade(frames, fade_scratch.data(), count, fade->done, fade->total);
    fade->done += count;
    if (fade->done >= fade->total) fade.reset();
}

// The user picked another track while one is playing: open it first, then fade
// the old one out over the next `manual_ms` while the new one fades in. Returns
// false when the normal open path should run instead.
bool Engine::Impl::open_manual_fade(const Command& c) {
    if (xf.manual_ms <= 0 || !c.flag || !dec || !playing.load() || dec->is_live() || reconnect_attempt > 0 ||
        static_cast<PlaybackState>(state.load()) != PlaybackState::Playing) {
        return false;
    }
    auto d = make_decoder();
    const std::string err = d->open(c.text, [this] { return interrupted(); }, cfg.open_timeout_ms, cfg.read_timeout_ms);
    if (interrupted()) return true;  // a newer Open/Stop follows and replaces everything
    if (!err.empty()) {
        close_track();
        cur_id = c.id;
        emit(EventType::Error, c.id, 0, err);
        emit(EventType::TrackEnded, c.id, static_cast<int>(EndReason::Error));
        set_state(PlaybackState::Stopped);
        return true;
    }
    const std::int64_t heard = position_ms();
    std::unique_ptr<Decoder> old = std::move(dec);
    const float old_gain = dec_gain_target;
    fade.reset();
    prev_dec.reset();
    boundary.reset();
    next.reset();
    pending_error.clear();
    pending_titles.clear();
    // The ring holds audio the speakers have not played yet. A quick dip to
    // silence makes dropping it inaudible, then the old track continues from
    // exactly what was heard, fading out.
    fade_out();
    flush_ring();
    if (old->seekable()) old->seek(heard);
    cur_id = c.id;
    use_decoder(std::move(d));
    begin_track(c.id, c.text, dec->duration_ms(), dec->seekable(), dec->format(), gain_for(*dec), queued_end);
    Fade f;
    f.src = std::move(old);
    f.gain = old_gain;
    f.total = static_cast<std::size_t>(std::max<std::int64_t>(static_cast<std::int64_t>(xf.manual_ms) * out_rate / 1000, 1));
    fade = std::move(f);
    start_playing();
    set_state(PlaybackState::Playing);
    return true;
}

// ======================================================================
// public API
// ======================================================================

Engine::Engine(EngineConfig config) : impl_(std::make_unique<Impl>(std::move(config))) {}

Engine::~Engine() {
    if (impl_) impl_->shutdown();
}

void Engine::open(const std::string& uri, std::uint64_t request_id, bool autoplay) {
    impl_->push(make_cmd(Cmd::Open, uri, request_id, 0, autoplay));
}

void Engine::enqueue_next(const std::string& uri, std::uint64_t request_id, bool allow_crossfade) {
    impl_->push(make_cmd(Cmd::EnqueueNext, uri, request_id, 0, allow_crossfade));
}

void Engine::clear_next() { impl_->push(make_cmd(Cmd::ClearNext)); }
void Engine::play() { impl_->push(make_cmd(Cmd::Play)); }
void Engine::pause() { impl_->push(make_cmd(Cmd::Pause)); }
void Engine::stop() { impl_->push(make_cmd(Cmd::Stop)); }
void Engine::seek(std::int64_t ms) { impl_->push(make_cmd(Cmd::Seek, {}, 0, ms)); }
void Engine::set_device(const std::string& name) { impl_->push(make_cmd(Cmd::SetDevice, name)); }

void Engine::set_volume(float linear_gain) {
    impl_->volume.store(std::clamp(linear_gain, 0.0f, 1.0f), std::memory_order_relaxed);
}

void Engine::set_muted(bool m) { impl_->muted.store(m, std::memory_order_relaxed); }
float Engine::volume() const { return impl_->volume.load(std::memory_order_relaxed); }
bool Engine::muted() const { return impl_->muted.load(std::memory_order_relaxed); }
PlaybackState Engine::state() const { return static_cast<PlaybackState>(impl_->state.load()); }
std::int64_t Engine::position_ms() const { return impl_->position_ms(); }

std::int64_t Engine::duration_ms() const {
    std::lock_guard lk(impl_->pmtx);
    return impl_->has_track ? impl_->dur_ms : -1;
}

bool Engine::seekable() const {
    std::lock_guard lk(impl_->pmtx);
    return impl_->has_track && impl_->track_seekable;
}

std::optional<TrackInfo> Engine::current_track() const {
    std::lock_guard lk(impl_->pmtx);
    return impl_->has_track ? impl_->info : std::nullopt;
}

std::vector<Event> Engine::poll_events() {
    std::vector<Event> out;
    std::lock_guard lk(impl_->emtx);
    out.swap(impl_->events);
    return out;
}

std::vector<DeviceInfo> Engine::devices() const {
    std::vector<DeviceInfo> out;
    std::lock_guard lk(impl_->dev_mtx);
    if (!impl_->context_ok) return out;
    ma_device_info* infos = nullptr;
    ma_uint32 count = 0;
    if (ma_context_get_devices(&impl_->context, &infos, &count, nullptr, nullptr) != MA_SUCCESS) return out;
    out.reserve(count);
    for (ma_uint32 i = 0; i < count; ++i) out.push_back(DeviceInfo{infos[i].name, infos[i].isDefault != 0});
    return out;
}

std::string Engine::device_name() const {
    std::lock_guard lk(impl_->dev_mtx);
    return impl_->current_device_name;
}

std::string Engine::backend_name() const { return impl_->backend; }
int Engine::start_capture(std::uint64_t request) {
    if (!request || request != impl_->audible_id.load() || impl_->capture_id.load()) return 0;
    const int rate = sample_rate();
    if (!impl_->capture) impl_->capture = std::make_unique<FrameRing>(rate * 4, kChannels);
    impl_->capture->consumer_discard_all();
    impl_->overrun.store(false);
    impl_->capture_id.store(request, std::memory_order_release);
    return rate;
}

void Engine::stop_capture() { impl_->capture_id.store(0, std::memory_order_release); }
std::size_t Engine::read_capture(float* dst, std::size_t frames) {
    return impl_->capture ? impl_->capture->read(dst, frames) : 0;
}
bool Engine::capture_overflow() const { return impl_->overrun.load(); }

bool Engine::direct_output() const { return impl_->cfg.direct; }
void Engine::set_parametric(const EqSettings& settings) { impl_->parametric.set(settings); }
void Engine::enable_analyzer(bool enabled) {
    if (enabled) impl_->analyzer.consumer_discard_all();
    impl_->analyzing.store(enabled, std::memory_order_relaxed);
}
std::size_t Engine::read_analyzer(float* dst, std::size_t frames) { return impl_->analyzer.read(dst, frames); }

int Engine::sample_rate() const {
    std::lock_guard lk(impl_->dev_mtx);
    return impl_->out_rate;
}

void Engine::set_equalizer(const EqSettings& settings) { impl_->eq.set(settings); }

EqSettings Engine::equalizer() const { return impl_->eq.settings(); }

void Engine::set_replaygain(const ReplayGainSettings& settings) {
    ReplayGainSettings s = settings;
    s.preamp_db = std::isfinite(s.preamp_db) ? std::clamp(s.preamp_db, -15.0f, 15.0f) : 0.0f;
    s.untagged_db = std::isfinite(s.untagged_db) ? std::clamp(s.untagged_db, -15.0f, 15.0f) : 0.0f;
    {
        std::lock_guard lk(impl_->smtx);
        impl_->rg_settings = s;
    }
    impl_->settings_version.fetch_add(1, std::memory_order_acq_rel);
    impl_->qcv.notify_one();
}

ReplayGainSettings Engine::replaygain() const {
    std::lock_guard lk(impl_->smtx);
    return impl_->rg_settings;
}

void Engine::set_crossfade(const CrossfadeSettings& settings) {
    CrossfadeSettings s = settings;
    s.auto_ms = std::clamp(s.auto_ms, 0, kMaxCrossfadeMs);
    s.manual_ms = std::clamp(s.manual_ms, 0, kMaxManualFadeMs);
    {
        std::lock_guard lk(impl_->smtx);
        impl_->xf_settings = s;
    }
    impl_->settings_version.fetch_add(1, std::memory_order_acq_rel);
    impl_->qcv.notify_one();
}

CrossfadeSettings Engine::crossfade() const {
    std::lock_guard lk(impl_->smtx);
    return impl_->xf_settings;
}

void Engine::set_stereo_width(float width) {
    if (!std::isfinite(width)) width = 1.0f;
    impl_->stereo_width.store(std::clamp(width, kMinStereoWidth, kMaxStereoWidth), std::memory_order_relaxed);
}

float Engine::stereo_width() const { return impl_->stereo_width.load(std::memory_order_relaxed); }

OutputLevel Engine::output_level() {
    const auto [l, r] = impl_->meter.take();
    return OutputLevel{l, r};
}
void Engine::shutdown() { impl_->shutdown(); }

}  // namespace aw
