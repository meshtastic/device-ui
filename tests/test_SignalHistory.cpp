#include "graphics/model/SignalHistory.h"

#include <doctest/doctest.h>

namespace
{
constexpr uint32_t newest = SignalHistory::bucketCount - 1;
}

TEST_CASE("SignalHistory keeps the strongest packet of an interval")
{
    SignalHistory h;
    h.add(-100, 1000);
    h.add(-80, 5000);
    h.add(-110, 9000);
    CHECK(h.at(newest) == -80);
    CHECK(h.at(newest - 1) == SignalHistory::none);
}

TEST_CASE("SignalHistory slides a ten minute window")
{
    SignalHistory h;
    h.add(-90, 0);
    h.advance(3 * SignalHistory::bucketMs);
    CHECK(h.at(newest) == SignalHistory::none);
    CHECK(h.at(newest - 3) == -90);
    h.advance(newest * SignalHistory::bucketMs);
    CHECK(h.at(0) == -90);
    h.advance(SignalHistory::bucketCount * SignalHistory::bucketMs);
    CHECK(h.at(0) == SignalHistory::none);
}

TEST_CASE("SignalHistory is empty after a gap longer than the window")
{
    SignalHistory h;
    h.add(-90, 0);
    h.advance(100 * SignalHistory::bucketCount * SignalHistory::bucketMs);
    for (uint32_t i = 0; i < SignalHistory::bucketCount; i++)
        CHECK(h.at(i) == SignalHistory::none);
}

TEST_CASE("SignalHistory survives the millisecond tick wrap")
{
    SignalHistory h;
    uint32_t start = UINT32_MAX - 4000;
    h.add(-70, start);
    h.add(-60, start + 2 * SignalHistory::bucketMs);
    CHECK(h.at(newest) == -60);
    CHECK(h.at(newest - 2) == -70);
}

TEST_CASE("SignalHistory only publishes a slide that moves data")
{
    SignalHistory h;
    h.advance(0);
    h.advance(5 * SignalHistory::bucketMs);
    CHECK(h.changes().seq() == 0);
    h.add(-90, 5 * SignalHistory::bucketMs);
    uint32_t seq = h.changes().seq();
    h.advance(5 * SignalHistory::bucketMs + 1);
    CHECK(h.changes().seq() == seq);
    h.advance(6 * SignalHistory::bucketMs);
    CHECK(h.changes().seq() == seq + 1);
}
