// cpp/tests/test_dsp.cpp
// ReplayGain, crossfade curves, stereo width and the level meter (pure DSP, no device),
// plus ReplayGain tags read by the decoder.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <map>
#include <vector>

#include "decoder.h"
#include "dsp.h"
#include "test_support.h"

using namespace aw;
using Catch::Approx;

namespace {

ReplayGainInfo tags(const std::map<std::string, std::string>& values) {
    return replaygain_from_tags([&values](const char* key) {
        const auto it = values.find(key);
        return it == values.end() ? std::string() : it->second;
    });
}

}  // namespace

TEST_CASE("ReplayGain tags are parsed in their usual spellings", "[dsp][replaygain]") {
    const auto info = tags({{"REPLAYGAIN_TRACK_GAIN", "-6.54 dB"},
                            {"REPLAYGAIN_TRACK_PEAK", "0.988312"},
                            {"REPLAYGAIN_ALBUM_GAIN", "+1.2dB"},
                            {"REPLAYGAIN_ALBUM_PEAK", " 1.05 "}});
    REQUIRE(info.track_gain_db);
    CHECK(*info.track_gain_db == Approx(-6.54f));
    CHECK(*info.track_peak == Approx(0.988312f));
    CHECK(*info.album_gain_db == Approx(1.2f));
    CHECK(*info.album_peak == Approx(1.05f));
    CHECK_FALSE(info.empty());
}

TEST_CASE("Opus R128 gains are converted to the ReplayGain reference", "[dsp][replaygain]") {
    // -1280 / 256 = -5 dB relative to -23 LUFS = 0 dB relative to -18 LUFS.
    const auto info = tags({{"R128_TRACK_GAIN", "-1280"}, {"R128_ALBUM_GAIN", "256"}});
    CHECK(*info.track_gain_db == Approx(0.0f));
    CHECK(*info.album_gain_db == Approx(6.0f));
}

TEST_CASE("broken ReplayGain tags are ignored", "[dsp][replaygain]") {
    const auto info = tags({{"REPLAYGAIN_TRACK_GAIN", "loud"}, {"REPLAYGAIN_TRACK_PEAK", "-1"},
                            {"REPLAYGAIN_ALBUM_GAIN", "999 dB"}});
    CHECK(info.empty());
    CHECK_FALSE(info.track_peak);
}

TEST_CASE("ReplayGain picks album or track gain and falls back to the other", "[dsp][replaygain]") {
    ReplayGainInfo info;
    info.track_gain_db = -6.0f;
    info.album_gain_db = -3.0f;
    ReplayGainSettings s;
    CHECK(replaygain_for(info, s).linear == 1.0f);   // off
    CHECK(replaygain_for(info, s).source.empty());

    s.mode = ReplayGainMode::Track;
    CHECK(replaygain_for(info, s).db == Approx(-6.0f).margin(0.01));
    CHECK(replaygain_for(info, s).source == "track");
    s.mode = ReplayGainMode::Album;
    CHECK(replaygain_for(info, s).db == Approx(-3.0f).margin(0.01));
    CHECK(replaygain_for(info, s).source == "album");

    ReplayGainInfo only_track;
    only_track.track_gain_db = -2.0f;
    CHECK(replaygain_for(only_track, s).db == Approx(-2.0f).margin(0.01));   // album mode, no album tag
    CHECK(replaygain_for(only_track, s).source == "track");

    s.preamp_db = 4.0f;
    CHECK(replaygain_for(only_track, s).db == Approx(2.0f).margin(0.01));
    s.untagged_db = -5.0f;
    const AppliedGain untagged = replaygain_for(ReplayGainInfo{}, s);
    CHECK(untagged.db == Approx(-5.0f).margin(0.01));   // the preamp is not added to untagged files
    CHECK(untagged.source == "untagged");
}

TEST_CASE("ReplayGain never raises a track above its peak", "[dsp][replaygain]") {
    ReplayGainInfo info;
    info.track_gain_db = 6.0f;   // x2
    info.track_peak = 0.8f;      // 0.8 x 2 would clip
    ReplayGainSettings s;
    s.mode = ReplayGainMode::Track;
    CHECK(replaygain_for(info, s).linear == Approx(1.25f));
    s.prevent_clipping = false;
    CHECK(replaygain_for(info, s).linear == Approx(1.9953f).epsilon(0.001));
    info.track_gain_db = 40.0f;   // absurd values are limited
    CHECK(replaygain_for(info, s).db == Approx(kMaxReplayGainDb).margin(0.01));
}

TEST_CASE("crossfade curves keep the power constant", "[dsp][crossfade]") {
    for (float t = 0.0f; t <= 1.0f; t += 0.05f) {
        const float in = fade_in_gain(t);
        const float out = fade_out_gain(t);
        CHECK(in * in + out * out == Approx(1.0f).margin(1e-5));
    }
    CHECK(fade_in_gain(0.0f) == 0.0f);
    CHECK(fade_out_gain(1.0f) == Approx(0.0f).margin(1e-6));
    CHECK(fade_in_gain(2.0f) == 1.0f);   // past the window: new track only
}

TEST_CASE("mixing a crossfade blends from the old to the new track", "[dsp][crossfade]") {
    const std::size_t n = 100;
    std::vector<float> fresh(n * 2, 0.5f);
    std::vector<float> old(n * 2, -0.5f);
    mix_crossfade(fresh.data(), old.data(), n, 0, n);
    CHECK(fresh[0] == Approx(-0.5f).margin(0.02));           // starts with the old track
    CHECK(fresh[(n - 1) * 2] == Approx(0.5f).margin(0.02));   // ends with the new one
    CHECK(std::fabs(fresh[n]) < 0.05f);                       // middle: both at 0.707, opposite signs
}

TEST_CASE("gain ramps move smoothly to the target", "[dsp]") {
    std::vector<float> frames(8 * 2, 1.0f);
    apply_gain_ramp(frames.data(), 8, 1.0f, 0.0f);
    CHECK(frames[0] == Approx(0.875f));
    CHECK(frames[14] == Approx(0.0f).margin(1e-6));
    for (std::size_t i = 2; i < frames.size(); i += 2) CHECK(frames[i] <= frames[i - 2]);
}

TEST_CASE("stereo width: 1 leaves the sound alone, 0 is mono, more is wider", "[dsp][stereo]") {
    std::vector<float> frames{0.6f, 0.2f, 0.6f, 0.2f};
    apply_stereo_width(frames.data(), 2, 1.0f, 1.0f);
    CHECK(frames == std::vector<float>{0.6f, 0.2f, 0.6f, 0.2f});

    apply_stereo_width(frames.data(), 2, 0.0f, 0.0f);
    CHECK(frames[2] == Approx(0.4f));
    CHECK(frames[3] == Approx(0.4f));

    std::vector<float> wide{0.6f, 0.2f};
    apply_stereo_width(wide.data(), 1, 2.0f, 2.0f);
    const float side = wide[0] - wide[1];
    CHECK(side > 0.4f);   // L - R grew
    CHECK((wide[0] + wide[1]) / 2 == Approx(0.4f * 2.0f / 3.0f));   // centre scaled by 2 / (1 + w)
}

TEST_CASE("the peak meter keeps the loudest sample until it is read", "[dsp][meter]") {
    PeakMeter meter;
    std::vector<float> a{0.1f, -0.3f, 0.2f, 0.1f};
    std::vector<float> b{-0.5f, 0.05f};
    meter.measure(a.data(), 2);
    meter.measure(b.data(), 1);
    const auto [l, r] = meter.take();
    CHECK(l == Approx(0.5f));
    CHECK(r == Approx(0.3f));
    const auto [l2, r2] = meter.take();
    CHECK(l2 == 0.0f);
    CHECK(r2 == 0.0f);
}

TEST_CASE("the decoder reads ReplayGain tags from a file", "[decoder][replaygain]") {
    const auto path = test::write_wav("rg_tags.wav", 0.2, 44100, 440.0, 0.3,
                                      {{"REPLAYGAIN_TRACK_GAIN", "-6.02 dB"},
                                       {"REPLAYGAIN_TRACK_PEAK", "0.30"},
                                       {"REPLAYGAIN_ALBUM_GAIN", "-4.50 dB"}});
    Decoder d(48000, 2);
    REQUIRE(d.open(path, {}, 5000, 5000).empty());
    const ReplayGainInfo& rg = d.format().replaygain;
    REQUIRE(rg.track_gain_db);
    CHECK(*rg.track_gain_db == Approx(-6.02f));
    CHECK(*rg.track_peak == Approx(0.30f));
    CHECK(*rg.album_gain_db == Approx(-4.5f));
    CHECK_FALSE(rg.album_peak);

    Decoder plain(48000, 2);
    REQUIRE(plain.open(test::write_wav("rg_none.wav", 0.1), {}, 5000, 5000).empty());
    CHECK(plain.format().replaygain.empty());
}
