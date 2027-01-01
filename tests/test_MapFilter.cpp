/*
 * MapFilter (source/graphics/model/MapFilter.cpp) decides which nodes the mesh map draws.
 *
 * The own node is always drawn, ignored nodes never, and each switch of the map's filter panel must hide
 * exactly what it names: a filter that hides the own position or leaks ignored nodes is a regression.
 */
#include "graphics/common/NodeRoles.h"
#include "graphics/model/MapFilter.h"

#include <doctest/doctest.h>

namespace
{
constexpr uint32_t own = 0x100, now = 1000000000;

NodeSummary node(uint32_t num, uint32_t age, uint8_t role = noderole::Client)
{
    NodeSummary n;
    n.num = num;
    n.lastHeard = now - age;
    n.role = role;
    return n;
}
} // namespace

TEST_CASE("MapFilter shows every node that is not ignored by default")
{
    MapFilter filter;
    CHECK(filter.isDefault());
    CHECK(filter.matches(node(1, 100000), now, own));
    NodeSummary ignored = node(2, 10);
    ignored.ignored = true;
    CHECK_FALSE(filter.matches(ignored, now, own));
}

TEST_CASE("MapFilter switches hide what they name, never the own node")
{
    MapFilter filter;
    filter.onlyFavorites = true;
    filter.roles = 1u << noderole::Router;
    filter.heardStep = 1; // 1 hour
    CHECK_FALSE(filter.isDefault());

    NodeSummary router = node(1, 60, noderole::Router);
    CHECK_FALSE(filter.matches(router, now, own)); // not a favorite
    router.favorite = true;
    CHECK(filter.matches(router, now, own));

    router.lastHeard = now - 3601;
    CHECK_FALSE(filter.matches(router, now, own));
    router.lastHeard = 0; // never heard
    CHECK_FALSE(filter.matches(router, now, own));

    NodeSummary client = node(2, 60);
    client.favorite = true;
    CHECK_FALSE(filter.matches(client, now, own));

    CHECK(filter.matches(node(own, 100000), now, own));
}
