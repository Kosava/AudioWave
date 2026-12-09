// cpp/tests/test_decoder.cpp
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <fstream>
#include <vector>

#include "decoder.h"
#include "test_support.h"

using aw::Decoder;

namespace {

std::size_t read_all(Decoder& d) {
    std::vector<float> buf(4096 * 2);
    std::size_t total = 0;
    for (;;) {
        const long n = d.read(buf.data(), 4096);
        REQUIRE(n >= 0);
        if (n == 0) break;
        total += static_cast<std::size_t>(n);
    }
    return total;
}

}  // namespace

TEST_CASE("decoder reads a WAV file and resamples to the output rate", "[decoder]") {
    const auto path = aw::test::write_wav("one_second.wav", 1.0, 44100);
    Decoder d(48000, 2);
    REQUIRE(d.open(path, nullptr, 5000, 5000).empty());
    CHECK(d.duration_ms() >= 990);
    CHECK(d.duration_ms() <= 1010);
    CHECK(d.seekable());
    CHECK(d.format().sample_rate == 44100);
    CHECK(d.format().channels == 2);
    CHECK(d.format().bits_per_sample == 16);

    const std::size_t frames = read_all(d);
    CHECK(frames >= 47800);
    CHECK(frames <= 48200);
}

TEST_CASE("decoder seeks sample-accurately", "[decoder]") {
    const auto path = aw::test::write_wav("seek.wav", 2.0, 44100);
    Decoder d(48000, 2);
    REQUIRE(d.open(path, nullptr, 5000, 5000).empty());
    REQUIRE(d.seek(1500));
    const std::size_t frames = read_all(d);  // ~0.5 s remaining
    CHECK(frames >= 23500);
    CHECK(frames <= 24500);
}

TEST_CASE("decoder reports missing files", "[decoder]") {
    Decoder d(48000, 2);
    const std::string err = d.open((aw::test::temp_dir() / "missing.flac").string(), nullptr, 5000, 5000);
    CHECK_FALSE(err.empty());
    CHECK_FALSE(d.is_open());
}

TEST_CASE("decoder rejects non-audio files", "[decoder]") {
    const auto path = aw::test::temp_dir() / "notes.txt";
    std::ofstream(path) << "this is not audio\n";
    Decoder d(48000, 2);
    CHECK_FALSE(d.open(path.string(), nullptr, 5000, 5000).empty());
}

TEST_CASE("decoder open can be interrupted", "[decoder]") {
    const auto path = aw::test::write_wav("interrupt.wav", 0.5);
    Decoder d(48000, 2);
    const std::string err = d.open(path, [] { return true; }, 5000, 5000);
    CHECK_THAT(err, Catch::Matchers::ContainsSubstring("abort"));
}

TEST_CASE("ICY StreamTitle is extracted from a metadata packet", "[decoder][icy]") {
    CHECK(aw::parse_icy_title("StreamTitle='Daft Punk - Around the World';StreamUrl='';") ==
          "Daft Punk - Around the World");
    CHECK(aw::parse_icy_title("StreamTitle='Guns N' Roses - Don't Cry';") == "Guns N' Roses - Don't Cry");
    CHECK(aw::parse_icy_title("StreamTitle='  padded  ';") == "padded");
    CHECK(aw::parse_icy_title("StreamTitle='';") == "");
    CHECK(aw::parse_icy_title("StreamUrl='x';") == "");
    CHECK(aw::parse_icy_title("StreamTitle='no terminator") == "no terminator");
}

TEST_CASE("Non-UTF-8 text is decoded as Windows-1252", "[decoder][icy]") {
    CHECK(aw::to_utf8("plain ascii") == "plain ascii");
    CHECK(aw::to_utf8("\xC4\x8C" "evapi \xC5\xA1" "ta") == "\xC4\x8C" "evapi \xC5\xA1" "ta");  // UTF-8 stays
    CHECK(aw::to_utf8("Caf\xE9") == "Caf\xC3\xA9");                                       // Latin-1 é
    CHECK(aw::to_utf8("\x93quoted\x94 \x80") == "\xE2\x80\x9Cquoted\xE2\x80\x9D \xE2\x82\xAC");  // cp1252 “ ” €
    CHECK(aw::to_utf8("\xED\xA0\x80") == "\xC3\xAD\xC2\xA0\xE2\x82\xAC");  // surrogate → not UTF-8 (í, NBSP, €)
    CHECK(aw::to_utf8("\xC3") == "\xC3\x83");                                             // cut sequence
}
