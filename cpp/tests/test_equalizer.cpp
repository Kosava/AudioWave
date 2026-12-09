// cpp/tests/test_equalizer.cpp
// Equalizer: filter response, preamp, smooth on/off switching, lock-free parameter
// hand-over between threads, and the Engine API.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <cmath>
#include <thread>
#include <vector>

#include "engine.h"
#include "equalizer.h"
#include "test_support.h"

using namespace aw;
using Catch::Approx;

namespace {

constexpr int kRate = 48000;

std::vector<float> sine(float freq, float amplitude, int frames, int rate = kRate) {
    std::vector<float> out(static_cast<std::size_t>(frames) * 2);
    for (int i = 0; i < frames; ++i) {
        const float v = amplitude * static_cast<float>(std::sin(2.0 * M_PI * freq * i / rate));
        out[i * 2] = v;
        out[i * 2 + 1] = v;
    }
    return out;
}

// Runs the signal through the equalizer in 512-frame periods, like the audio callback.
void run(Equalizer& eq, std::vector<float>& buf) {
    const std::size_t frames = buf.size() / 2;
    for (std::size_t at = 0; at < frames; at += 512) {
        eq.process(buf.data() + at * 2, std::min<std::size_t>(512, frames - at));
    }
}

// Peak amplitude of the left channel over the last `frames` frames (after the filters settle).
float tail_peak(const std::vector<float>& buf, int frames) {
    float peak = 0.0f;
    for (std::size_t i = buf.size() / 2 - static_cast<std::size_t>(frames); i < buf.size() / 2; ++i) {
        peak = std::max(peak, std::abs(buf[i * 2]));
    }
    return peak;
}

float db(float ratio) { return 20.0f * std::log10(ratio); }

EqSettings boost(int band, float gain_db) {
    EqSettings s;
    s.enabled = true;
    s.gains_db[band] = gain_db;
    return s;
}

}  // namespace

TEST_CASE("disabled or flat equalizer leaves the signal untouched", "[eq]") {
    Equalizer eq;
    eq.set_sample_rate(kRate);
    auto buf = sine(440.0f, 0.5f, 4800);
    const auto original = buf;
    run(eq, buf);
    REQUIRE(buf == original);

    EqSettings flat;
    flat.enabled = true;
    eq.set(flat);
    run(eq, buf);
    for (std::size_t i = 0; i < buf.size(); ++i) REQUIRE(buf[i] == Approx(original[i]).margin(1e-6));
}

TEST_CASE("a band boost raises its frequency and leaves far ones alone", "[eq]") {
    Equalizer eq;
    eq.set_sample_rate(kRate);
    eq.set(boost(5, 12.0f));  // 1 kHz +12 dB

    auto at_band = sine(1000.0f, 0.05f, kRate);
    run(eq, at_band);
    CHECK(db(tail_peak(at_band, 4800) / 0.05f) == Approx(12.0f).margin(0.3f));

    Equalizer eq2;
    eq2.set_sample_rate(kRate);
    eq2.set(boost(5, 12.0f));
    auto far = sine(62.5f, 0.05f, kRate);
    run(eq2, far);
    CHECK(std::abs(db(tail_peak(far, 4800) / 0.05f)) < 0.3f);

    CHECK(Equalizer::response_db(boost(5, 12.0f), 1000.0f, kRate) == Approx(12.0f).margin(0.05f));
    CHECK(std::abs(Equalizer::response_db(boost(5, 12.0f), 62.5f, kRate)) < 0.2f);
    CHECK(Equalizer::response_db(boost(0, -9.0f), 31.25f, kRate) == Approx(-9.0f).margin(0.05f));
    EqSettings off = boost(5, 12.0f);
    off.enabled = false;
    CHECK(Equalizer::response_db(off, 1000.0f, kRate) == 0.0f);
}

TEST_CASE("preamp scales the whole signal", "[eq]") {
    Equalizer eq;
    eq.set_sample_rate(kRate);
    EqSettings s;
    s.enabled = true;
    s.preamp_db = -6.0f;
    eq.set(s);
    auto buf = sine(300.0f, 0.4f, 9600);
    run(eq, buf);
    CHECK(tail_peak(buf, 4800) == Approx(0.4f * 0.501187f).margin(0.002f));
}

TEST_CASE("switching on, changing and switching off never clicks", "[eq]") {
    Equalizer eq;
    eq.set_sample_rate(kRate);
    auto buf = sine(1000.0f, 0.2f, kRate);
    const std::size_t frames = buf.size() / 2;
    // Toggle every 0.1 s between off, +12 dB and -12 dB while audio plays.
    for (std::size_t at = 0, period = 0; at < frames; at += 512, ++period) {
        if (period % 10 == 0) {
            const std::size_t step = period / 10;
            EqSettings s = boost(5, step % 4 == 3 ? 0.0f : (step % 2 ? 12.0f : -12.0f));   // incl. flat ↔ boost
            s.preamp_db = step % 2 ? -6.0f : 0.0f;
            s.enabled = step % 5 != 4;
            eq.set(s);
        }
        eq.process(buf.data() + at * 2, std::min<std::size_t>(512, frames - at));
    }
    // A 1 kHz sine at 0.8 peak moves at most ~0.105 per sample; a click would be a far bigger jump.
    float max_step = 0.0f;
    for (std::size_t i = 1; i < frames; ++i) max_step = std::max(max_step, std::abs(buf[i * 2] - buf[(i - 1) * 2]));
    CHECK(max_step < 0.12f);
    for (float v : buf) REQUIRE(std::isfinite(v));
}

TEST_CASE("bands above Nyquist and invalid values are safe", "[eq]") {
    Equalizer eq;
    eq.set_sample_rate(22050);  // 16 kHz band cannot exist here
    EqSettings s;
    s.enabled = true;
    s.gains_db.fill(100.0f);
    s.gains_db[3] = std::nanf("");
    s.preamp_db = -1000.0f;
    eq.set(s);
    const EqSettings stored = eq.settings();
    CHECK(stored.gains_db[0] == 24.0f);
    CHECK(stored.gains_db[3] == 0.0f);
    CHECK(stored.preamp_db == -24.0f);
    auto buf = sine(10000.0f, 0.1f, 22050, 22050);
    run(eq, buf);
    for (float v : buf) REQUIRE(std::isfinite(v));
    CHECK(Equalizer::peaking(16000.0f, 12.0f, 22050.0f).b0 == 1.0f);
}

TEST_CASE("triple buffer hands over complete values between threads", "[eq]") {
    struct Value {
        int a = 0, b = 0, c = 0;
    };
    TripleBuffer<Value> tb;
    std::atomic<bool> done{false};
    std::atomic<int> torn{0};
    std::atomic<int> last_seen{0};
    std::thread reader([&] {
        int previous = 0;
        while (!done.load()) {
            if (const Value* v = tb.read()) {
                if (v->a != v->b || v->b != v->c) torn.fetch_add(1);
                if (v->a < previous) torn.fetch_add(1);  // never goes back in time
                previous = v->a;
                last_seen.store(v->a);
            }
        }
        if (const Value* v = tb.read()) last_seen.store(v->a);
    });
    for (int i = 1; i <= 200000; ++i) tb.write(Value{i, i, i});
    done.store(true);
    reader.join();
    CHECK(torn.load() == 0);
    CHECK(last_seen.load() == 200000);
}

TEST_CASE("engine keeps the equalizer settings", "[eq][engine]") {
    EngineConfig cfg;
    cfg.backend = "null";
    Engine engine(cfg);
    EqSettings s = boost(2, 6.0f);
    s.preamp_db = -3.0f;
    engine.set_equalizer(s);
    const EqSettings got = engine.equalizer();
    CHECK(got.enabled);
    CHECK(got.gains_db[2] == 6.0f);
    CHECK(got.preamp_db == -3.0f);
}

TEST_CASE("changing the equalizer while audio plays is safe", "[eq][engine]") {
    EngineConfig cfg;
    cfg.backend = "null";
    cfg.buffer_ms = 200;
    Engine engine(cfg);
    const std::string path = aw::test::write_wav("eq_live.wav", 1.5);
    engine.open(path, 1);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(800);
    int changes = 0;
    while (std::chrono::steady_clock::now() < deadline) {
        EqSettings s = boost(changes % EqSettings::kBands, (changes % 2) ? 9.0f : -9.0f);
        s.enabled = changes % 7 != 0;
        s.preamp_db = -static_cast<float>(changes % 6);
        engine.set_equalizer(s);   // control thread vs. audio callback
        ++changes;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    CHECK(changes > 50);
    CHECK(engine.position_ms() > 0);
    engine.shutdown();
}
