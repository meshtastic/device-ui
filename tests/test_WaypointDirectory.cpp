/*
 * WaypointDirectory (source/graphics/model/WaypointDirectory.cpp) holds the waypoints and geofences the map draws.
 *
 * Senders delete a waypoint with an expiry in the past (often 1), also before the device knows the time;
 * a locked waypoint may only be changed by its owner. Losing either rule keeps deleted waypoints on the
 * map or lets any node move another's.
 */
#include "graphics/model/WaypointDirectory.h"

#include <doctest/doctest.h>

namespace
{
constexpr uint32_t now = 1800000000;

WaypointInfo waypoint(uint32_t id, uint32_t from, uint32_t expire = 0)
{
    WaypointInfo w;
    w.id = id;
    w.from = from;
    w.expire = expire;
    return w;
}

WaypointDirectory makeStore()
{
    if (!lv_is_initialized())
        lv_init();
    WaypointDirectory store;
    store.init();
    return store;
}
} // namespace

TEST_CASE("WaypointDirectory removes deleted and expired waypoints")
{
    WaypointDirectory store = makeStore();
    CHECK(store.apply(waypoint(1, 10), 0));
    CHECK(store.apply(waypoint(2, 10, now + 60), now));
    CHECK_FALSE(store.apply(waypoint(3, 10, now - 1), now));
    CHECK(store.size() == 2);

    CHECK(store.apply(waypoint(1, 10, 1), 0)); // deletion without a known time
    CHECK(store.get(1) == nullptr);

    store.expire(now + 61);
    CHECK(store.size() == 0);
}

TEST_CASE("WaypointDirectory lets only the owner change a locked waypoint")
{
    WaypointDirectory store = makeStore();
    WaypointInfo locked = waypoint(1, 10);
    locked.lockedTo = 10;
    CHECK(store.apply(locked, now));

    CHECK_FALSE(store.apply(waypoint(1, 11, 1), now));
    CHECK(store.get(1) != nullptr);

    CHECK(store.apply(waypoint(1, 10, 1), now));
    CHECK(store.get(1) == nullptr);
}
