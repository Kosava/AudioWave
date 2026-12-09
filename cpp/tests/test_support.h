// cpp/tests/test_support.h
// Helpers for C++ tests: temporary directory and a minimal PCM WAV writer.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace aw::test {

inline std::filesystem::path temp_dir() {
    static const std::filesystem::path dir = [] {
        std::random_device rd;
        auto p = std::filesystem::temp_directory_path() / ("aw_tests_" + std::to_string(rd()));
        std::filesystem::create_directories(p);
        return p;
    }();
    return dir;
}

// Writes a 16-bit stereo sine wave WAV file and returns its path.
// `amplitude` is the peak as a fraction of full scale; `tags` are written as an
// ID3v2.4 chunk ("id3 ", TXXX frames), which FFmpeg reads as file metadata.
// `right_sign` = -1 makes the right channel the inverted left one (pure side signal).
inline std::string write_wav(const std::string& name, double seconds, int rate = 44100,
                             double freq = 440.0, double amplitude = 12000.0 / 32768.0,
                             const std::vector<std::pair<std::string, std::string>>& tags = {},
                             int right_sign = 1) {
    const auto path = temp_dir() / name;
    const std::uint32_t frames = static_cast<std::uint32_t>(seconds * rate);
    const std::uint16_t channels = 2;
    const std::uint16_t bits = 16;
    const std::uint32_t data_bytes = frames * channels * (bits / 8);

    std::string id3;
    if (!tags.empty()) {
        auto syncsafe = [](std::uint32_t n) {
            return std::string{static_cast<char>((n >> 21) & 0x7f), static_cast<char>((n >> 14) & 0x7f),
                               static_cast<char>((n >> 7) & 0x7f), static_cast<char>(n & 0x7f)};
        };
        std::string body;
        for (const auto& [key, value] : tags) {
            const std::string data = std::string("\x03") + key + std::string(1, '\0') + value;
            body += "TXXX" + syncsafe(static_cast<std::uint32_t>(data.size())) + std::string(2, '\0') + data;
        }
        id3 = std::string("ID3\x04\x00\x00", 6) + syncsafe(static_cast<std::uint32_t>(body.size())) + body;
    }
    const std::uint32_t id3_chunk = id3.empty() ? 0 : 8 + static_cast<std::uint32_t>(id3.size() + id3.size() % 2);

    std::ofstream f(path, std::ios::binary);
    auto u32 = [&f](std::uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&f](std::uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    f.write("RIFF", 4);
    u32(36 + data_bytes + id3_chunk);
    f.write("WAVEfmt ", 8);
    u32(16);
    u16(1);  // PCM
    u16(channels);
    u32(static_cast<std::uint32_t>(rate));
    u32(static_cast<std::uint32_t>(rate) * channels * (bits / 8));
    u16(static_cast<std::uint16_t>(channels * (bits / 8)));
    u16(bits);
    f.write("data", 4);
    u32(data_bytes);
    const double scale = std::clamp(amplitude, 0.0, 1.0) * 32767.0;
    for (std::uint32_t i = 0; i < frames; ++i) {
        const auto s = static_cast<std::int16_t>(std::sin(2.0 * M_PI * freq * i / rate) * scale);
        u16(static_cast<std::uint16_t>(s));
        u16(static_cast<std::uint16_t>(right_sign < 0 ? static_cast<std::int16_t>(-s) : s));
    }
    if (!id3.empty()) {
        f.write("id3 ", 4);
        u32(static_cast<std::uint32_t>(id3.size()));
        f.write(id3.data(), static_cast<std::streamsize>(id3.size()));
        if (id3.size() % 2) f.put('\0');
    }
    return path.string();
}

}  // namespace aw::test
