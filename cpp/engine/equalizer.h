// cpp/engine/equalizer.h
// 10-band graphic equalizer (ISO octave centres 31 Hz .. 16 kHz) plus preamp.
//
// Threading:
//   * set() is called from control threads (GUI, device change); writers are
//     serialised by a mutex the audio thread never touches. Coefficients are
//     computed there and published through a lock-free triple buffer.
//   * process() runs in the real-time audio callback: no locks, no allocation.
//     It picks up new coefficients at the start of a period, ramps the preamp and
//     cross-fades between processed and dry signal when the EQ is switched on or
//     off, so changes never click.
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <mutex>

namespace aw {

struct EqSettings {
    static constexpr int kBands = 10;
    bool enabled = false;
    std::array<float, kBands> frequencies{31.25f, 62.5f, 125, 250, 500, 1000, 2000, 4000, 8000, 16000};
    std::array<float, kBands> quality = [] {
        std::array<float, kBands> q;
        q.fill(1.41421356f);
        return q;
    }();
    float preamp_db = 0.0f;                  // -24 .. +24
    std::array<float, kBands> gains_db{};    // -24 .. +24 per band
};

inline constexpr std::array<float, EqSettings::kBands> kEqFrequencies{
    31.25f, 62.5f, 125.0f, 250.0f, 500.0f, 1000.0f, 2000.0f, 4000.0f, 8000.0f, 16000.0f};

// Single-producer / single-consumer triple buffer: the writer never waits for
// the reader and the reader always gets the newest complete value.
template <class T>
class TripleBuffer {
public:
    void write(const T& value) {
        slots_[back_] = value;
        const int old = middle_.exchange(back_ | kFresh, std::memory_order_acq_rel);
        back_ = old & kIndex;
    }
    // Returns a pointer to the newest value if one arrived since the last read.
    const T* read() {
        if ((middle_.load(std::memory_order_acquire) & kFresh) == 0) return nullptr;
        const int old = middle_.exchange(front_, std::memory_order_acq_rel);
        front_ = old & kIndex;
        return &slots_[front_];
    }

private:
    static constexpr int kIndex = 3;
    static constexpr int kFresh = 4;
    std::array<T, 3> slots_{};
    std::atomic<int> middle_{1};
    int front_ = 0;  // reader-owned
    int back_ = 2;   // writer-owned
};

class Equalizer {
public:
    struct Biquad {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    };
    struct Params {
        bool enabled = false;
        bool flat = true;              // all bands 0 dB: filters are skipped
        float preamp = 1.0f;           // linear
        std::array<Biquad, EqSettings::kBands> bands{};
    };

    Equalizer();

    // Control side. Thread-safe against other set()/sample-rate calls.
    void set(const EqSettings& settings);
    void set_sample_rate(int rate);
    EqSettings settings() const;

    // Audio side: interleaved stereo float frames, processed in place.
    void process(float* frames, std::size_t count) noexcept;

    // Peaking filter for one band (RBJ cookbook, constant Q of one octave).
    static Biquad peaking(float freq, float gain_db, float rate, float quality = 1.41421356f);
    // Magnitude response in dB of the given settings at `freq` (for tests and UI).
    static float response_db(const EqSettings& settings, float freq, float rate);

private:
    void publish_locked();

    mutable std::mutex mtx_;           // writers only
    EqSettings settings_;
    int rate_ = 48000;
    TripleBuffer<Params> params_;

    using State = std::array<std::array<float, 4>, EqSettings::kBands>;  // z1, z2 for L and R per band
    static void filter(const Params& p, State& st, float& l, float& r) noexcept;

    // ---- audio-thread state --------------------------------------------
    Params active_;
    State state_{};
    Params previous_;                  // coefficients before a change; faded out over one period
    State previous_state_{};
    float mix_ = 0.0f;                 // 0 = dry, 1 = equalized
    float preamp_ = 1.0f;
    bool state_dirty_ = false;
};

}  // namespace aw
