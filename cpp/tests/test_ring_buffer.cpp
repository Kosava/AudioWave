// cpp/tests/test_ring_buffer.cpp
#include <catch2/catch_test_macros.hpp>

#include <vector>

#include "ring_buffer.h"

using aw::FrameRing;

TEST_CASE("ring starts empty and respects capacity", "[ring]") {
    FrameRing ring(8, 2);
    REQUIRE(ring.available() == 0);
    REQUIRE(ring.free_frames() == 8);

    std::vector<float> in(2 * 10);
    for (std::size_t i = 0; i < in.size(); ++i) in[i] = static_cast<float>(i);
    REQUIRE(ring.write(in.data(), 10) == 8);
    REQUIRE(ring.free_frames() == 0);
    REQUIRE(ring.available() == 8);
}

TEST_CASE("ring preserves order across wrap-around", "[ring]") {
    FrameRing ring(5, 2);
    std::vector<float> out(2 * 5);
    float next_in = 0.0f;
    float next_out = 0.0f;
    for (int round = 0; round < 20; ++round) {
        std::vector<float> in(2 * 3);
        for (auto& v : in) v = next_in++;
        REQUIRE(ring.write(in.data(), 3) == 3);
        REQUIRE(ring.read(out.data(), 3) == 3);
        for (int i = 0; i < 6; ++i) REQUIRE(out[i] == next_out++);
    }
}

TEST_CASE("consumer discard empties the ring", "[ring]") {
    FrameRing ring(16, 2);
    std::vector<float> in(2 * 10, 1.0f);
    ring.write(in.data(), 10);
    ring.consumer_discard_all();
    REQUIRE(ring.available() == 0);
    REQUIRE(ring.free_frames() == 16);
}
