// cpp/engine/equalizer.cpp
#include "equalizer.h"

#include <algorithm>
#include <cmath>
#include <complex>

namespace aw {

namespace {

constexpr float kMaxDb = 24.0f;
constexpr float kDenormal = 1e-20f;

float clamp_db(float v) { return std::isfinite(v) ? std::clamp(v, -kMaxDb, kMaxDb) : 0.0f; }

}  // namespace

Equalizer::Equalizer() {
    std::lock_guard lk(mtx_);
    publish_locked();
}

Equalizer::Biquad Equalizer::peaking(float freq, float gain_db, float rate, float quality) {
    Biquad q;
    if (!std::isfinite(freq) || freq < 10 || !std::isfinite(quality)) return q;
    quality = std::clamp(quality, 0.2f, 12.f);
    // Bands above Nyquist (e.g. 16 kHz at 22.05 kHz output) are left flat.
    if (gain_db == 0.0f || freq >= rate * 0.49f) return q;
    const double a = std::pow(10.0, gain_db / 40.0);
    const double w0 = 2.0 * M_PI * freq / rate;
    const double alpha = std::sin(w0) / (2.0 * quality);
    const double cosw = std::cos(w0);
    const double a0 = 1.0 + alpha / a;
    q.b0 = static_cast<float>((1.0 + alpha * a) / a0);
    q.b1 = static_cast<float>((-2.0 * cosw) / a0);
    q.b2 = static_cast<float>((1.0 - alpha * a) / a0);
    q.a1 = static_cast<float>((-2.0 * cosw) / a0);
    q.a2 = static_cast<float>((1.0 - alpha / a) / a0);
    return q;
}

float Equalizer::response_db(const EqSettings& s, float freq, float rate) {
    if (!s.enabled) return 0.0f;
    const double w = 2.0 * M_PI * freq / rate;
    const std::complex<double> z1 = std::polar(1.0, -w);
    const std::complex<double> z2 = z1 * z1;
    double db = clamp_db(s.preamp_db);
    for (int i = 0; i < EqSettings::kBands; ++i) {
        const Biquad q = peaking(s.frequencies[i], clamp_db(s.gains_db[i]), rate, s.quality[i]);
        const double b0 = q.b0, b1 = q.b1, b2 = q.b2, a1 = q.a1, a2 = q.a2;
        const std::complex<double> h = (b0 + b1 * z1 + b2 * z2) / (1.0 + a1 * z1 + a2 * z2);
        db += 20.0 * std::log10(std::max(std::abs(h), 1e-9));
    }
    return static_cast<float>(db);
}

void Equalizer::set(const EqSettings& settings) {
    std::lock_guard lk(mtx_);
    settings_ = settings;
    settings_.preamp_db = clamp_db(settings_.preamp_db);
    for (auto& g : settings_.gains_db) g = clamp_db(g);
    publish_locked();
}

void Equalizer::set_sample_rate(int rate) {
    std::lock_guard lk(mtx_);
    if (rate > 0 && rate != rate_) {
        rate_ = rate;
        publish_locked();
    }
}

EqSettings Equalizer::settings() const {
    std::lock_guard lk(mtx_);
    return settings_;
}

void Equalizer::publish_locked() {
    Params p;
    p.enabled = settings_.enabled;
    p.preamp = std::pow(10.0f, settings_.preamp_db / 20.0f);
    p.flat = true;
    for (int i = 0; i < EqSettings::kBands; ++i) {
        p.bands[i] = peaking(settings_.frequencies[i], settings_.gains_db[i], static_cast<float>(rate_), settings_.quality[i]);
        if (settings_.gains_db[i] != 0.0f) p.flat = false;
    }
    params_.write(p);
}

void Equalizer::filter(const Params& p, State& st, float& l, float& r) noexcept {
    for (int b = 0; b < EqSettings::kBands; ++b) {
        const Biquad& q = p.bands[b];
        auto& z = st[b];
        // Transposed direct form II, per channel.
        const float yl = q.b0 * l + z[0];
        z[0] = q.b1 * l - q.a1 * yl + z[1];
        z[1] = q.b2 * l - q.a2 * yl + kDenormal;
        const float yr = q.b0 * r + z[2];
        z[2] = q.b1 * r - q.a1 * yr + z[3];
        z[3] = q.b2 * r - q.a2 * yr + kDenormal;
        l = yl;
        r = yr;
    }
}

void Equalizer::process(float* frames, std::size_t count) noexcept {
    bool changed = false;
    if (const Params* fresh = params_.read()) {
        // New band gains while the EQ is audible: run old and new filters side by side for
        // this period and cross-fade, so even a jump from +12 to -12 dB is smooth.
        changed = mix_ > 0.0f;
        if (changed) {
            previous_ = active_;
            previous_state_ = state_;
        }
        active_ = *fresh;
    }
    const float target_mix = active_.enabled ? 1.0f : 0.0f;
    if (target_mix == 0.0f && mix_ == 0.0f) {
        // Off: nothing to do. Filter memory is cleared so switching on starts clean.
        if (state_dirty_) {
            state_ = {};
            state_dirty_ = false;
        }
        preamp_ = active_.preamp;
        return;
    }
    if (count == 0) return;

    const float mix0 = mix_;
    const float mix_step = (target_mix - mix0) / static_cast<float>(count);
    const float pre0 = preamp_;
    const float pre_step = (active_.preamp - pre0) / static_cast<float>(count);
    const bool filters = !active_.flat;
    const bool old_filters = changed && !previous_.flat;
    state_dirty_ = state_dirty_ || filters;

    for (std::size_t n = 0; n < count; ++n) {
        float* frame = frames + n * 2;
        const float dry_l = frame[0];
        const float dry_r = frame[1];
        const float t = static_cast<float>(n + 1) / static_cast<float>(count);
        const float pre = pre0 + pre_step * static_cast<float>(n + 1);
        float l = dry_l * pre;
        float r = dry_r * pre;
        if (changed) {
            float ol = l, or_ = r;
            if (old_filters) filter(previous_, previous_state_, ol, or_);
            if (filters) filter(active_, state_, l, r);
            l = ol + (l - ol) * t;
            r = or_ + (r - or_) * t;
        } else if (filters) {
            filter(active_, state_, l, r);
        }
        const float m = mix0 + mix_step * static_cast<float>(n + 1);
        frame[0] = dry_l + (l - dry_l) * m;
        frame[1] = dry_r + (r - dry_r) * m;
    }
    mix_ = target_mix;
    preamp_ = active_.preamp;
}

}  // namespace aw
