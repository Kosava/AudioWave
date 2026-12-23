// cpp/engine/dsp.h
// Small, allocation-free sound processing used by the engine: ReplayGain gain
// selection, crossfade curves, stereo width ("ExtraStereo") and a peak meter.
// Everything here is a pure function or a tiny value type so it can be tested
// without an audio device.
#pragma once
#include <cstdint>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string>

#include "decoder.h"

namespace aw {

inline std::int16_t pcm16_sample(float sample) noexcept {
    if (!std::isfinite(sample)) return 0;
    return static_cast<std::int16_t>(std::clamp(std::lrint(sample * 32768.f), -32768L, 32767L));
}

// ---- ReplayGain ---------------------------------------------------------------

enum class ReplayGainMode : int { Off = 0, Track = 1, Album = 2 };

struct ReplayGainSettings {
    ReplayGainMode mode = ReplayGainMode::Off;
    float preamp_db = 0.0f;        // added to the tag gain (-15 .. +15)
    float untagged_db = 0.0f;      // gain for files without ReplayGain tags (-15 .. +15)
    bool prevent_clipping = true;  // never amplify above the tagged peak
    bool operator==(const ReplayGainSettings&) const = default;
};

// The gain the engine applies to one track.
struct AppliedGain {
    float linear = 1.0f;
    float db = 0.0f;
    std::string source;  // "track", "album", "untagged" or "" (ReplayGain off)
};

inline constexpr float kMaxReplayGainDb = 24.0f;

inline float db_to_linear(float db) { return std::pow(10.0f, db / 20.0f); }
inline float linear_to_db(float linear) { return linear > 0.0f ? 20.0f * std::log10(linear) : -144.0f; }

// Picks the album or track value (falling back to the other one), adds the preamp
// and limits the result so the tagged peak never exceeds full scale.
inline AppliedGain replaygain_for(const ReplayGainInfo& info, const ReplayGainSettings& s) {
    AppliedGain out;
    if (s.mode == ReplayGainMode::Off) return out;
    std::optional<float> gain;
    std::optional<float> peak;
    const bool album = s.mode == ReplayGainMode::Album;
    if (album && info.album_gain_db) {
        gain = info.album_gain_db;
        peak = info.album_peak ? info.album_peak : info.track_peak;
        out.source = "album";
    } else if (info.track_gain_db) {
        gain = info.track_gain_db;
        peak = info.track_peak ? info.track_peak : info.album_peak;
        out.source = "track";
    } else if (info.album_gain_db) {
        gain = info.album_gain_db;
        peak = info.album_peak;
        out.source = "album";
    }
    float db = gain ? *gain + s.preamp_db : s.untagged_db;
    if (!gain) out.source = "untagged";
    db = std::clamp(db, -kMaxReplayGainDb, kMaxReplayGainDb);
    float linear = db_to_linear(db);
    if (s.prevent_clipping && peak && *peak > 0.0f && linear * *peak > 1.0f) linear = 1.0f / *peak;
    out.linear = linear;
    out.db = linear_to_db(linear);
    return out;
}

// ---- crossfade -----------------------------------------------------------------

struct CrossfadeSettings {
    int auto_ms = 0;    // overlap between consecutive tracks, 0 = gapless (no crossfade)
    int manual_ms = 0;  // fade when the user switches tracks, 0 = quick fade out (as before)
    bool operator==(const CrossfadeSettings&) const = default;
};

inline constexpr int kMaxCrossfadeMs = 12000;
inline constexpr int kMaxManualFadeMs = 3000;

// Equal-power curves: for uncorrelated music the loudness stays constant across
// the overlap (a linear fade would dip by 3 dB in the middle). `t` runs 0 -> 1.
inline float fade_in_gain(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return std::sin(t * 1.5707963267948966f);
}
inline float fade_out_gain(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return std::cos(t * 1.5707963267948966f);
}

// Mixes `old_frames` (fading out) into `frames` (fading in) in place; both are
// interleaved stereo with `count` frames. `done` and `total` give the position
// inside the fade window. The track gains are already applied.
inline void mix_crossfade(float* frames, const float* old_frames, std::size_t count, std::size_t done,
                          std::size_t total) noexcept {
    const float denom = total > 0 ? static_cast<float>(total) : 1.0f;
    for (std::size_t i = 0; i < count; ++i) {
        const float t = static_cast<float>(done + i) / denom;
        const float in = fade_in_gain(t);
        const float out = fade_out_gain(t);
        frames[i * 2] = frames[i * 2] * in + old_frames[i * 2] * out;
        frames[i * 2 + 1] = frames[i * 2 + 1] * in + old_frames[i * 2 + 1] * out;
    }
}

// Multiplies interleaved stereo frames by a gain that moves linearly from `from`
// to `to` across the block (no zipper noise when ReplayGain settings change).
inline void apply_gain_ramp(float* frames, std::size_t count, float from, float to) noexcept {
    if (from == 1.0f && to == 1.0f) return;
    const float step = count > 0 ? (to - from) / static_cast<float>(count) : 0.0f;
    for (std::size_t i = 0; i < count; ++i) {
        const float g = from + step * static_cast<float>(i + 1);
        frames[i * 2] *= g;
        frames[i * 2 + 1] *= g;
    }
}

// ---- stereo width ("ExtraStereo") --------------------------------------------------

inline constexpr float kMinStereoWidth = 0.0f;   // mono
inline constexpr float kMaxStereoWidth = 3.0f;   // side signal x3

// Mid/side processing: the side (L - R) part is scaled by `width` (1 = unchanged,
// 0 = mono, > 1 wider). The width moves from `from` to `to` across the block.
// Widening raises the peaks, so above 1 the result is scaled by 2 / (1 + width):
// typical (mostly centred) music keeps roughly its loudness and rarely clips.
inline void apply_stereo_width(float* frames, std::size_t count, float from, float to) noexcept {
    if (from == 1.0f && to == 1.0f) return;
    const float step = count > 0 ? (to - from) / static_cast<float>(count) : 0.0f;
    for (std::size_t i = 0; i < count; ++i) {
        const float w = from + step * static_cast<float>(i + 1);
        const float l = frames[i * 2];
        const float r = frames[i * 2 + 1];
        const float mid = 0.5f * (l + r);
        const float side = 0.5f * (l - r) * w;
        const float norm = w > 1.0f ? 2.0f / (1.0f + w) : 1.0f;
        frames[i * 2] = (mid + side) * norm;
        frames[i * 2 + 1] = (mid - side) * norm;
    }
}

// ---- level meter -----------------------------------------------------------------

// Peak of each channel since the last read. The audio callback raises the values,
// a reader takes them with exchange(0). Both sides are lock-free.
struct PeakMeter {
    std::atomic<float> left{0.0f};
    std::atomic<float> right{0.0f};

    void measure(const float* frames, std::size_t count) noexcept {
        float l = 0.0f;
        float r = 0.0f;
        for (std::size_t i = 0; i < count; ++i) {
            l = std::max(l, std::fabs(frames[i * 2]));
            r = std::max(r, std::fabs(frames[i * 2 + 1]));
        }
        raise(left, l);
        raise(right, r);
    }
    std::pair<float, float> take() noexcept {
        return {left.exchange(0.0f, std::memory_order_relaxed), right.exchange(0.0f, std::memory_order_relaxed)};
    }

private:
    static void raise(std::atomic<float>& slot, float value) noexcept {
        float current = slot.load(std::memory_order_relaxed);
        while (value > current && !slot.compare_exchange_weak(current, value, std::memory_order_relaxed)) {
        }
    }
};

}  // namespace aw
