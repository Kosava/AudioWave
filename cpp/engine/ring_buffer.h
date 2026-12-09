// cpp/engine/ring_buffer.h
// Lock-free single-producer / single-consumer ring of interleaved float frames.
//
// Producer: the engine worker thread (decoder output).
// Consumer: the real-time audio callback.
// Indices grow monotonically (64-bit, never wrap in practice); the physical
// slot is index % capacity. No allocation happens after construction.
#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstring>
#include <vector>

namespace aw {

class FrameRing {
public:
    FrameRing(std::size_t capacity_frames, unsigned channels)
        : capacity_(capacity_frames), channels_(channels),
          data_(capacity_frames * channels, 0.0f) {}

    FrameRing(const FrameRing&) = delete;
    FrameRing& operator=(const FrameRing&) = delete;

    std::size_t capacity() const noexcept { return capacity_; }
    unsigned channels() const noexcept { return channels_; }

    // ---- producer side -------------------------------------------------

    std::size_t free_frames() const noexcept {
        const std::size_t w = write_.load(std::memory_order_relaxed);
        const std::size_t r = read_.load(std::memory_order_acquire);
        return capacity_ - (w - r);
    }

    std::size_t used_frames() const noexcept {
        const std::size_t w = write_.load(std::memory_order_relaxed);
        const std::size_t r = read_.load(std::memory_order_acquire);
        return w - r;
    }

    // Writes up to `frames` frames, returns how many were written.
    std::size_t write(const float* src, std::size_t frames) noexcept {
        const std::size_t w = write_.load(std::memory_order_relaxed);
        const std::size_t r = read_.load(std::memory_order_acquire);
        const std::size_t n = std::min(frames, capacity_ - (w - r));
        if (n == 0) return 0;
        const std::size_t idx = w % capacity_;
        const std::size_t first = std::min(n, capacity_ - idx);
        std::memcpy(&data_[idx * channels_], src, first * channels_ * sizeof(float));
        if (n > first) {
            std::memcpy(&data_[0], src + first * channels_,
                        (n - first) * channels_ * sizeof(float));
        }
        write_.store(w + n, std::memory_order_release);
        return n;
    }

    // ---- consumer side -------------------------------------------------

    std::size_t available() const noexcept {
        return write_.load(std::memory_order_acquire) - read_.load(std::memory_order_relaxed);
    }

    // Reads up to `frames` frames into dst, returns how many were read.
    std::size_t read(float* dst, std::size_t frames) noexcept {
        const std::size_t r = read_.load(std::memory_order_relaxed);
        const std::size_t w = write_.load(std::memory_order_acquire);
        const std::size_t n = std::min(frames, w - r);
        if (n == 0) return 0;
        const std::size_t idx = r % capacity_;
        const std::size_t first = std::min(n, capacity_ - idx);
        std::memcpy(dst, &data_[idx * channels_], first * channels_ * sizeof(float));
        if (n > first) {
            std::memcpy(dst + first * channels_, &data_[0],
                        (n - first) * channels_ * sizeof(float));
        }
        read_.store(r + n, std::memory_order_release);
        return n;
    }

    // Drops everything currently buffered. Consumer side only.
    void consumer_discard_all() noexcept {
        read_.store(write_.load(std::memory_order_acquire), std::memory_order_release);
    }

    // Drops everything currently buffered. Only valid while no consumer runs
    // (audio device stopped).
    void reset_without_consumer() noexcept {
        read_.store(write_.load(std::memory_order_acquire), std::memory_order_release);
    }

private:
    const std::size_t capacity_;
    const unsigned channels_;
    std::vector<float> data_;
    alignas(64) std::atomic<std::size_t> write_{0};
    alignas(64) std::atomic<std::size_t> read_{0};
};

}  // namespace aw
