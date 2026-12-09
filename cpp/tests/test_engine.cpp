// cpp/tests/test_engine.cpp
// Engine tests run on miniaudio's null backend (real-time pacing, no sound card).
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <optional>
#include <functional>
#include <thread>
#include <vector>

#include "engine.h"
#include "test_support.h"

using namespace aw;
using namespace std::chrono_literals;
using Catch::Approx;

namespace {

EngineConfig null_config() {
    EngineConfig c;
    c.backend = "null";
    c.buffer_ms = 200;
    return c;
}

struct Recorder {
    Engine& engine;
    std::vector<Event> all;
    Event last_match{};
    std::size_t cursor = 0;  // events before the cursor were already matched against

    bool wait(const std::function<bool(const Event&)>& pred, std::chrono::milliseconds timeout = 5000ms) {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        while (std::chrono::steady_clock::now() < deadline) {
            for (auto& e : engine.poll_events()) all.push_back(e);
            for (; cursor < all.size(); ++cursor) {
                if (pred(all[cursor])) {
                    last_match = all[cursor++];
                    return true;
                }
            }
            std::this_thread::sleep_for(5ms);
        }
        return false;
    }

    bool wait_state(PlaybackState s) {
        return wait([s](const Event& e) {
            return e.type == EventType::StateChanged && e.value == static_cast<int>(s);
        });
    }
};

auto is(EventType t, std::uint64_t id) {
    return [t, id](const Event& e) { return e.type == t && e.request_id == id; };
}

}  // namespace

TEST_CASE("engine plays a file to the end", "[engine]") {
    const auto wav = test::write_wav("e_end.wav", 0.4);
    Engine engine(null_config());
    Recorder rec{engine};
    engine.open(wav, 1);
    REQUIRE(rec.wait(is(EventType::TrackStarted, 1)));
    REQUIRE(rec.wait(is(EventType::TrackEnded, 1)));
    CHECK(rec.last_match.value == static_cast<int>(EndReason::Finished));
    REQUIRE(rec.wait_state(PlaybackState::Stopped));
    CHECK_FALSE(engine.current_track().has_value());
}

TEST_CASE("engine reports a missing file", "[engine]") {
    Engine engine(null_config());
    Recorder rec{engine};
    engine.open((test::temp_dir() / "nope.mp3").string(), 7);
    REQUIRE(rec.wait(is(EventType::Error, 7)));
    REQUIRE(rec.wait(is(EventType::TrackEnded, 7)));
    CHECK(rec.last_match.value == static_cast<int>(EndReason::Error));
}

TEST_CASE("engine seeks while paused", "[engine]") {
    const auto wav = test::write_wav("e_seek.wav", 3.0);
    Engine engine(null_config());
    Recorder rec{engine};
    engine.open(wav, 2, /*autoplay=*/false);
    REQUIRE(rec.wait_state(PlaybackState::Paused));
    CHECK(engine.seekable());
    engine.seek(1500);
    REQUIRE(rec.wait(is(EventType::Seeked, 2)));
    CHECK(engine.position_ms() == 1500);
}

TEST_CASE("engine coalesces rapid seeks", "[engine]") {
    const auto wav = test::write_wav("e_seek_many.wav", 3.0);
    Engine engine(null_config());
    Recorder rec{engine};
    engine.open(wav, 3, false);
    REQUIRE(rec.wait_state(PlaybackState::Paused));
    for (int ms = 100; ms <= 2000; ms += 100) engine.seek(ms);
    REQUIRE(rec.wait([](const Event& e) { return e.type == EventType::Seeked && e.value == 2000; }));
    CHECK(engine.position_ms() == 2000);
}

TEST_CASE("pause freezes the position, play resumes", "[engine]") {
    const auto wav = test::write_wav("e_pause.wav", 3.0);
    Engine engine(null_config());
    Recorder rec{engine};
    engine.open(wav, 4);
    REQUIRE(rec.wait_state(PlaybackState::Playing));
    std::this_thread::sleep_for(300ms);
    engine.pause();
    REQUIRE(rec.wait_state(PlaybackState::Paused));
    const auto p1 = engine.position_ms();
    CHECK(p1 > 100);
    std::this_thread::sleep_for(200ms);
    CHECK(engine.position_ms() == p1);
    engine.play();
    REQUIRE(rec.wait_state(PlaybackState::Playing));
    std::this_thread::sleep_for(200ms);
    CHECK(engine.position_ms() > p1);
}

TEST_CASE("stop clears the current track", "[engine]") {
    const auto wav = test::write_wav("e_stop.wav", 3.0);
    Engine engine(null_config());
    Recorder rec{engine};
    engine.open(wav, 5);
    REQUIRE(rec.wait_state(PlaybackState::Playing));
    engine.stop();
    REQUIRE(rec.wait_state(PlaybackState::Stopped));
    CHECK(engine.position_ms() == 0);
    CHECK_FALSE(engine.current_track().has_value());
}

TEST_CASE("gapless transition to an enqueued track", "[engine]") {
    const auto a = test::write_wav("e_gap_a.wav", 0.4, 44100, 440.0);
    const auto b = test::write_wav("e_gap_b.wav", 0.4, 44100, 660.0);
    Engine engine(null_config());
    Recorder rec{engine};
    engine.open(a, 10);
    engine.enqueue_next(b, 11);
    REQUIRE(rec.wait(is(EventType::TrackEnded, 11)));

    std::vector<std::pair<EventType, std::uint64_t>> seq;
    bool stopped_between = false;
    bool a_ended = false;
    for (const auto& e : rec.all) {
        if (e.type == EventType::TrackStarted || e.type == EventType::TrackEnded) seq.emplace_back(e.type, e.request_id);
        if (e.type == EventType::TrackEnded && e.request_id == 10) a_ended = true;
        if (a_ended && e.type == EventType::StateChanged && e.value == static_cast<int>(PlaybackState::Stopped)) {
            const bool b_started = std::find(seq.begin(), seq.end(),
                                             std::make_pair(EventType::TrackStarted, std::uint64_t{11})) != seq.end();
            if (!b_started) stopped_between = true;
        }
    }
    const std::vector<std::pair<EventType, std::uint64_t>> expected = {
        {EventType::TrackStarted, 10}, {EventType::TrackEnded, 10},
        {EventType::TrackStarted, 11}, {EventType::TrackEnded, 11}};
    CHECK(seq == expected);
    CHECK_FALSE(stopped_between);
}

TEST_CASE("a newer open supersedes an older one", "[engine]") {
    const auto a = test::write_wav("e_sup_a.wav", 2.0);
    const auto b = test::write_wav("e_sup_b.wav", 2.0);
    Engine engine(null_config());
    Recorder rec{engine};
    engine.open(a, 20);
    engine.open(b, 21);
    REQUIRE(rec.wait(is(EventType::TrackStarted, 21)));
    std::this_thread::sleep_for(100ms);
    for (auto& e : engine.poll_events()) rec.all.push_back(e);
    REQUIRE(engine.current_track().has_value());
    CHECK(engine.current_track()->request_id == 21);
}

TEST_CASE("volume and mute are stored", "[engine]") {
    Engine engine(null_config());
    engine.set_volume(0.25f);
    engine.set_muted(true);
    CHECK(engine.volume() == 0.25f);
    CHECK(engine.muted());
    engine.set_volume(3.0f);
    CHECK(engine.volume() == 1.0f);
}

TEST_CASE("shutdown is idempotent and safe while playing", "[engine]") {
    const auto wav = test::write_wav("e_shutdown.wav", 3.0);
    Engine engine(null_config());
    Recorder rec{engine};
    engine.open(wav, 30);
    REQUIRE(rec.wait_state(PlaybackState::Playing));
    engine.shutdown();
    engine.shutdown();
    CHECK(engine.state() == PlaybackState::Stopped);
}

TEST_CASE("output device sleeps while idle and wakes for playback", "[engine][idle]") {
    const auto wav = test::write_wav("e_idle.wav", 2.0);
    Engine engine(null_config());
    Recorder rec{engine};
    engine.open(wav, 1);
    REQUIRE(rec.wait(is(EventType::TrackStarted, 1)));
    std::this_thread::sleep_for(300ms);
    engine.pause();
    REQUIRE(rec.wait_state(PlaybackState::Paused));
    const auto paused_at = engine.position_ms();
    std::this_thread::sleep_for(3600ms);  // > idle stop delay: device is stopped now
    CHECK(engine.position_ms() == paused_at);
    engine.play();  // resume must restart the device and continue where it stopped
    REQUIRE(rec.wait_state(PlaybackState::Playing));
    std::this_thread::sleep_for(400ms);
    CHECK(engine.position_ms() > paused_at + 200);
    REQUIRE(rec.wait(is(EventType::TrackEnded, 1), 5000ms));
    CHECK(rec.last_match.value == static_cast<int>(EndReason::Finished));

    std::this_thread::sleep_for(3600ms);  // stopped and idle again
    engine.open(wav, 2);
    REQUIRE(rec.wait(is(EventType::TrackStarted, 2)));
    std::this_thread::sleep_for(300ms);
    CHECK(engine.position_ms() >= 200);
}

// ---- ReplayGain, crossfade, ExtraStereo -----------------------------------------------
// Tests tagged [realtime] measure the sound that reaches the (null) device over time; ctest runs
// them one at a time, because a machine busy with other tests can miss audio periods.

namespace {

// Records events (with the time they were seen) and the output level every ~10 ms.
struct Probe {
    using Clock = std::chrono::steady_clock;
    Engine& engine;
    Clock::time_point t0 = Clock::now();
    std::vector<std::pair<double, Event>> events;    // seconds since t0
    std::vector<std::pair<double, float>> levels;

    double now() const { return std::chrono::duration<double>(Clock::now() - t0).count(); }

    // Runs until `done` returns true for an event (true) or the timeout passes (false).
    bool run(const std::function<bool(const Event&)>& done, std::chrono::milliseconds timeout = 8000ms) {
        const auto deadline = Clock::now() + timeout;
        while (Clock::now() < deadline) {
            const OutputLevel l = engine.output_level();
            levels.emplace_back(now(), std::max(l.left, l.right));
            bool finished = false;
            for (auto& e : engine.poll_events()) {
                events.emplace_back(now(), e);
                if (done(e)) finished = true;
            }
            if (finished) return true;
            std::this_thread::sleep_for(10ms);
        }
        return false;
    }
    std::optional<double> when(EventType t, std::uint64_t id) const {
        for (const auto& [at, e] : events) {
            if (e.type == t && e.request_id == id) return at;
        }
        return std::nullopt;
    }
    // Highest level between two times.
    float peak(double from, double to) const {
        float p = 0.0f;
        for (const auto& [at, v] : levels) {
            if (at >= from && at <= to) p = std::max(p, v);
        }
        return p;
    }
    // Longest stretch (seconds) between two times where every level sample is at or below `threshold`.
    double longestSilence(double from, double to, float threshold) const {
        double longest = 0.0;
        std::optional<double> silentSince;
        for (const auto& [at, v] : levels) {
            if (at < from || at > to) continue;
            if (v <= threshold) {
                if (!silentSince) silentSince = at;
                longest = std::max(longest, at - *silentSince);
            } else {
                silentSince.reset();
            }
        }
        return longest;
    }
    // Share of level samples between two times that are above `threshold`.
    double audible(double from, double to, float threshold) const {
        int all = 0;
        int loud = 0;
        for (const auto& [at, v] : levels) {
            if (at < from || at > to) continue;
            ++all;
            loud += v > threshold;
        }
        return all ? static_cast<double>(loud) / all : 0.0;
    }
};

}  // namespace

TEST_CASE("ReplayGain lowers a tagged track and can change while it plays", "[engine][replaygain][realtime]") {
    const auto wav = test::write_wav("e_rg.wav", 3.0, 44100, 440.0, 0.5,
                                     {{"REPLAYGAIN_TRACK_GAIN", "-6.02 dB"}, {"REPLAYGAIN_TRACK_PEAK", "0.5"}});
    Engine engine(null_config());
    ReplayGainSettings rg;
    rg.mode = ReplayGainMode::Track;
    engine.set_replaygain(rg);
    Probe probe{engine};
    engine.open(wav, 1);
    REQUIRE(probe.run(is(EventType::TrackStarted, 1)));
    REQUIRE(engine.current_track().has_value());
    CHECK(engine.current_track()->replaygain.source == "track");
    CHECK(engine.current_track()->replaygain.db == Approx(-6.02f).margin(0.05));
    const double started = probe.now();
    probe.run([](const Event&) { return false; }, 600ms);
    CHECK(probe.peak(started + 0.1, started + 0.6) == Approx(0.25f).margin(0.03));

    rg.mode = ReplayGainMode::Off;   // takes effect after the buffered audio (200 ms) has played
    engine.set_replaygain(rg);
    const double changed = probe.now();
    probe.run([](const Event&) { return false; }, 900ms);
    CHECK(probe.peak(changed + 0.5, changed + 0.9) == Approx(0.5f).margin(0.03));
    CHECK(engine.current_track()->replaygain.source.empty());
}

TEST_CASE("ReplayGain uses the preset gain for files without tags", "[engine][replaygain][realtime]") {
    const auto wav = test::write_wav("e_rg_none.wav", 1.5, 44100, 440.0, 0.4);
    Engine engine(null_config());
    ReplayGainSettings rg;
    rg.mode = ReplayGainMode::Album;
    rg.untagged_db = -6.02f;
    engine.set_replaygain(rg);
    Probe probe{engine};
    engine.open(wav, 1);
    REQUIRE(probe.run(is(EventType::TrackStarted, 1)));
    CHECK(engine.current_track()->replaygain.source == "untagged");
    const double started = probe.now();
    probe.run([](const Event&) { return false; }, 600ms);
    CHECK(probe.peak(started + 0.1, started + 0.6) == Approx(0.2f).margin(0.03));
}

TEST_CASE("crossfade overlaps consecutive tracks without a gap", "[engine][crossfade][realtime]") {
    const auto a = test::write_wav("e_xf_a.wav", 2.0, 44100, 440.0);
    const auto b = test::write_wav("e_xf_b.wav", 1.0, 44100, 660.0);
    Engine engine(null_config());
    engine.set_crossfade(CrossfadeSettings{1000, 0});
    Probe probe{engine};
    engine.open(a, 1);
    engine.enqueue_next(b, 2);
    REQUIRE(probe.run(is(EventType::TrackEnded, 2)));
    const auto start = probe.when(EventType::TrackStarted, 1);
    const auto b_start = probe.when(EventType::TrackStarted, 2);
    const auto a_end = probe.when(EventType::TrackEnded, 1);
    const auto end = probe.when(EventType::TrackEnded, 2);
    REQUIRE(start);
    REQUIRE(b_start);
    REQUIRE(a_end);
    // 2 s + 1 s with a 1 s overlap: about 2 s instead of 3 s gapless.
    const double total = *end - *start;
    CHECK(total > 1.6);
    CHECK(total < 2.6);
    CHECK(*b_start - *start == Approx(1.0).margin(0.3));   // B begins when the overlap begins
    CHECK(*a_end <= *b_start + 0.05);
    // Sound all the way through the transition: no silence like a gap between tracks. (Under a
    // heavily loaded machine the silent null device may miss a period now and then, so short
    // dropouts are tolerated; a gap would be one long silent stretch.)
    CHECK(probe.audible(*start + 0.1, *end - 0.15, 0.1f) > 0.75);
    CHECK(probe.longestSilence(*b_start - 0.3, *b_start + 0.6, 0.05f) < 0.15);
    bool stopped = false;
    for (const auto& [at, e] : probe.events) {
        if (at < *end && e.type == EventType::StateChanged && e.value == static_cast<int>(PlaybackState::Stopped)) {
            stopped = true;
        }
    }
    CHECK_FALSE(stopped);
}

TEST_CASE("a track can refuse the crossfade (e.g. inside an album)", "[engine][crossfade][realtime]") {
    const auto a = test::write_wav("e_xf_no_a.wav", 1.2, 44100, 440.0);
    const auto b = test::write_wav("e_xf_no_b.wav", 0.6, 44100, 660.0);
    Engine engine(null_config());
    engine.set_crossfade(CrossfadeSettings{1000, 0});
    Probe probe{engine};
    engine.open(a, 1);
    engine.enqueue_next(b, 2, /*allow_crossfade=*/false);
    REQUIRE(probe.run(is(EventType::TrackEnded, 2)));
    const double total = *probe.when(EventType::TrackEnded, 2) - *probe.when(EventType::TrackStarted, 1);
    CHECK(total > 1.6);   // gapless: 1.2 + 0.6 s
    CHECK(*probe.when(EventType::TrackStarted, 2) - *probe.when(EventType::TrackStarted, 1) == Approx(1.2).margin(0.3));
}

TEST_CASE("seeking during a crossfade plays the new track on its own", "[engine][crossfade][realtime]") {
    const auto a = test::write_wav("e_xf_seek_a.wav", 1.5, 44100, 440.0);
    const auto b = test::write_wav("e_xf_seek_b.wav", 3.0, 44100, 660.0);
    Engine engine(null_config());
    engine.set_crossfade(CrossfadeSettings{1000, 0});
    Probe probe{engine};
    engine.open(a, 1);
    engine.enqueue_next(b, 2);
    REQUIRE(probe.run(is(EventType::TrackStarted, 2)));
    engine.seek(2000);
    REQUIRE(probe.run(is(EventType::Seeked, 2)));
    CHECK(engine.position_ms() >= 2000);
    REQUIRE(probe.run(is(EventType::TrackEnded, 2)));
    CHECK(probe.events.back().second.value == static_cast<int>(EndReason::Finished));
}

TEST_CASE("changing tracks by hand fades instead of cutting", "[engine][crossfade][realtime]") {
    const auto a = test::write_wav("e_manual_a.wav", 3.0, 44100, 440.0);
    const auto b = test::write_wav("e_manual_b.wav", 3.0, 44100, 660.0);
    Engine engine(null_config());
    engine.set_crossfade(CrossfadeSettings{0, 500});
    Probe probe{engine};
    engine.open(a, 1);
    REQUIRE(probe.run([](const Event& e) {
        return e.type == EventType::StateChanged && e.value == static_cast<int>(PlaybackState::Playing);
    }));
    probe.run([](const Event&) { return false; }, 400ms);
    const double switched = probe.now();
    engine.open(b, 2);
    REQUIRE(probe.run(is(EventType::TrackStarted, 2)));
    probe.run([](const Event&) { return false; }, 600ms);
    for (const auto& [at, e] : probe.events) {
        if (at >= switched && e.type == EventType::StateChanged) {
            CHECK(e.value == static_cast<int>(PlaybackState::Playing));   // no Opening/Stopped in between
        }
    }
    CHECK(probe.audible(switched, switched + 0.6, 0.05f) > 0.8);
    REQUIRE(engine.current_track().has_value());
    CHECK(engine.current_track()->request_id == 2);
    CHECK(engine.position_ms() < 1500);
}

TEST_CASE("crossfade and stereo width settings are limited", "[engine][crossfade][stereo]") {
    Engine engine(null_config());
    engine.set_crossfade(CrossfadeSettings{60000, -5});
    CHECK(engine.crossfade().auto_ms == kMaxCrossfadeMs);
    CHECK(engine.crossfade().manual_ms == 0);
    engine.set_stereo_width(7.0f);
    CHECK(engine.stereo_width() == kMaxStereoWidth);
    engine.set_stereo_width(std::nanf(""));
    CHECK(engine.stereo_width() == 1.0f);
    ReplayGainSettings rg;
    rg.preamp_db = 40.0f;
    engine.set_replaygain(rg);
    CHECK(engine.replaygain().preamp_db == 15.0f);
}

TEST_CASE("the output level follows the music and is silent when paused", "[engine][meter][realtime]") {
    const auto wav = test::write_wav("e_meter.wav", 3.0, 44100, 440.0, 0.6);
    Engine engine(null_config());
    engine.set_volume(0.1f);   // the meter is before the volume control
    Probe probe{engine};
    engine.open(wav, 1);
    REQUIRE(probe.run(is(EventType::TrackStarted, 1)));
    const double started = probe.now();
    probe.run([](const Event&) { return false; }, 400ms);
    CHECK(probe.peak(started + 0.1, started + 0.4) == Approx(0.6f).margin(0.03));
    engine.pause();
    REQUIRE(probe.run([](const Event& e) {
        return e.type == EventType::StateChanged && e.value == static_cast<int>(PlaybackState::Paused);
    }));
    const double paused = probe.now();
    probe.run([](const Event&) { return false; }, 300ms);
    CHECK(probe.peak(paused + 0.1, paused + 0.3) == 0.0f);
}
