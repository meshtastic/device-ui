#include "doctest.h"
#include "graphics/common/PacketStatistics.h"

TEST_CASE("packet statistics counts categories and sorts descending by total")
{
    PacketStatistics stats(10);

    CHECK(stats.record(0x1111, PacketStatistics::Category::Telemetry));
    CHECK(stats.record(0x2222, PacketStatistics::Category::Position));
    CHECK(stats.record(0x2222, PacketStatistics::Category::NodeInfo));
    CHECK(stats.record(0x3333, PacketStatistics::Category::TraceRoute));
    CHECK(stats.record(0x3333, PacketStatistics::Category::Text));
    CHECK(stats.record(0x3333, PacketStatistics::Category::NeighborInfo));
    CHECK(stats.record(0x1111, PacketStatistics::Category::AdminOnly));

    REQUIRE(stats.size() == 3);
    // Expected order: 0x3333 (3), then stable ties 0x2222 (2) and 0x1111 (2).
    CHECK(stats.entries()[0].id == 0x3333);
    CHECK(stats.entries()[1].id == 0x2222);
    CHECK(stats.entries()[2].id == 0x1111);
    CHECK(stats.entries()[0].sum == 3);
    CHECK(stats.entries()[0].trc == 1);
    CHECK(stats.entries()[0].txt == 1);
    CHECK(stats.entries()[0].nbr == 1);

    const auto *node1 = stats.find(0x1111);
    REQUIRE(node1 != nullptr);
    CHECK(node1->tel == 1);
    CHECK(node1->sum == 2);

    const auto *node2 = stats.find(0x2222);
    REQUIRE(node2 != nullptr);
    CHECK(node2->pos == 1);
    CHECK(node2->inf == 1);
    CHECK(node2->sum == 2);
}

TEST_CASE("packet statistics bounds storage at max entries and preserves capacity on prune and clear")
{
    constexpr size_t cap = 4;
    PacketStatistics stats(cap);

    for (uint32_t id = 1; id <= cap; ++id) {
        for (uint32_t n = 0; n < id; ++n) {
            CHECK(stats.record(id, PacketStatistics::Category::Position));
        }
    }
    REQUIRE(stats.size() == cap);
    const size_t reservedCapacity = stats.capacity();
    CHECK(reservedCapacity >= cap);

    // Highest count first: 4 (4), 3 (3), 2 (2), 1 (1)
    CHECK(stats.entries().front().id == 4);
    CHECK(stats.entries().back().id == 1);

    // A new unseen sender evicts the lowest-ranked entry (id 1) without growing capacity.
    CHECK(stats.record(99, PacketStatistics::Category::Telemetry));
    CHECK(stats.size() == cap);
    CHECK(stats.capacity() == reservedCapacity);
    CHECK(stats.find(1) == nullptr);
    CHECK(stats.find(99) != nullptr);

    // Pruning an evicted node frees its slot while retaining allocated storage.
    CHECK(stats.prune(3));
    CHECK_FALSE(stats.prune(3));
    CHECK(stats.size() == cap - 1);
    CHECK(stats.capacity() == reservedCapacity);
    CHECK(stats.find(3) == nullptr);

    // Row indices stored on mutable entries remain updated in-place across packets.
    stats.entries()[0].row = 1;
    CHECK(stats.record(stats.entries()[0].id, PacketStatistics::Category::Position));
    CHECK(stats.find(stats.entries()[0].id)->row == 1);

    stats.clear();
    CHECK(stats.size() == 0);
    CHECK(stats.capacity() == reservedCapacity);
}

TEST_CASE("packet statistics ignores invalid node id zero")
{
    PacketStatistics stats(4);
    CHECK_FALSE(stats.record(0, PacketStatistics::Category::Telemetry));
    CHECK(stats.size() == 0);
}

TEST_CASE("packet statistics repositions promoted entries while preserving tie order")
{
    PacketStatistics stats(8);

    // Build initial descending order: A(3), B(2), C(2), D(1)
    CHECK(stats.record(0xA, PacketStatistics::Category::Position));
    CHECK(stats.record(0xA, PacketStatistics::Category::Position));
    CHECK(stats.record(0xA, PacketStatistics::Category::Position));
    CHECK(stats.record(0xB, PacketStatistics::Category::Position));
    CHECK(stats.record(0xB, PacketStatistics::Category::Position));
    CHECK(stats.record(0xC, PacketStatistics::Category::Position));
    CHECK(stats.record(0xC, PacketStatistics::Category::Position));
    CHECK(stats.record(0xD, PacketStatistics::Category::Position));

    REQUIRE(stats.size() == 4);
    CHECK(stats.entries()[0].id == 0xA);
    CHECK(stats.entries()[1].id == 0xB);
    CHECK(stats.entries()[2].id == 0xC);
    CHECK(stats.entries()[3].id == 0xD);

    // Promote C to 3: must move ahead of B(2) but stay after existing A(3).
    CHECK(stats.record(0xC, PacketStatistics::Category::Position));
    CHECK(stats.entries()[0].id == 0xA);
    CHECK(stats.entries()[1].id == 0xC);
    CHECK(stats.entries()[2].id == 0xB);
    CHECK(stats.entries()[3].id == 0xD);

    // Promote D to 2: must stay after existing B(2).
    CHECK(stats.record(0xD, PacketStatistics::Category::Position));
    CHECK(stats.entries()[2].id == 0xB);
    CHECK(stats.entries()[3].id == 0xD);

    // Promote B past 2 -> 3 (stays after C(3)) and then to 4 (moves to index 0).
    CHECK(stats.record(0xB, PacketStatistics::Category::Position));
    CHECK(stats.entries()[0].id == 0xA);
    CHECK(stats.entries()[1].id == 0xC);
    CHECK(stats.entries()[2].id == 0xB);
    CHECK(stats.entries()[3].id == 0xD);

    CHECK(stats.record(0xB, PacketStatistics::Category::Position));
    CHECK(stats.entries()[0].id == 0xB);
    CHECK(stats.entries()[1].id == 0xA);
    CHECK(stats.entries()[2].id == 0xC);
    CHECK(stats.entries()[3].id == 0xD);
}
