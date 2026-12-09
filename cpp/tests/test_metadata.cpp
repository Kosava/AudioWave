// cpp/tests/test_metadata.cpp
#include <catch2/catch_test_macros.hpp>

#include <fstream>

#include "metadata.h"
#include "test_support.h"

TEST_CASE("tag reader gets duration and audio properties from WAV", "[metadata]") {
    const auto path = aw::test::write_wav("meta.wav", 2.0, 44100);
    const aw::TagInfo info = aw::read_tags(path);
    REQUIRE(info.ok);
    CHECK(info.duration_ms >= 1990);
    CHECK(info.duration_ms <= 2010);
    CHECK(info.sample_rate == 44100);
    CHECK(info.channels == 2);
    CHECK(info.title.empty());
}

TEST_CASE("tag reader reports missing and non-audio files", "[metadata]") {
    CHECK_FALSE(aw::read_tags((aw::test::temp_dir() / "missing.flac").string()).ok);
    const auto text = aw::test::temp_dir() / "fake.mp3";
    std::ofstream(text) << "not really audio";
    const aw::TagInfo info = aw::read_tags(text.string());
    CHECK((info.ok == false || info.duration_ms <= 0));
}

TEST_CASE("batch preserves order", "[metadata]") {
    const auto a = aw::test::write_wav("batch_a.wav", 0.5);
    const auto b = aw::test::write_wav("batch_b.wav", 1.0);
    const auto infos = aw::read_tags_batch({a, (aw::test::temp_dir() / "nope.ogg").string(), b});
    REQUIRE(infos.size() == 3);
    CHECK(infos[0].path == a);
    CHECK_FALSE(infos[1].ok);
    CHECK(infos[2].duration_ms > infos[0].duration_ms);
}

TEST_CASE("cover reader returns nothing for files without pictures", "[metadata]") {
    const auto path = aw::test::write_wav("nocover.wav", 0.2);
    CHECK_FALSE(aw::read_cover(path).has_value());
    CHECK_FALSE(aw::read_cover((aw::test::temp_dir() / "missing.mp3").string()).has_value());
}
