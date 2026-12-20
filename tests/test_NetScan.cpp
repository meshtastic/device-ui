#include "comms/NetScan.h"
#include <doctest/doctest.h>

namespace
{
// nmap -sT -p 4403 --open -T4 192.168.1.0/24 (trimmed to the parts that matter)
const char *nmapFixture = "Starting Nmap 7.93 ( https://nmap.org ) at 2026-11-26 19:04 CET\n"
                          "Nmap scan report for 192.168.1.1\n"
                          "Host is up (0.0021s latency).\n"
                          "\n"
                          "PORT     STATE SERVICE\n"
                          "4403/tcp open  unknown\n"
                          "\n"
                          "Nmap scan report for repeater (192.168.1.10)\n"
                          "Host is up (0.0130s latency).\n"
                          "4403/tcp closed unknown\n"
                          "\n"
                          "Nmap scan report for 192.168.1.22\n"
                          "Host is up (0.0044s latency).\n"
                          "4403/tcp open  telnet\n"
                          "\n"
                          "Nmap done: 254 IP addresses (3 hosts up) scanned in 12.31 seconds\n";
} // namespace

TEST_CASE("NetScan::parseIPv4")
{
    uint32_t address = 0;
    CHECK(NetScan::parseIPv4("10.0.0.1", address));
    CHECK(address == 0x0A000001u);
    CHECK(NetScan::parseIPv4("  192.168.1.255 ", address));
    CHECK_FALSE(NetScan::parseIPv4("256.1.1.1", address));
    CHECK_FALSE(NetScan::parseIPv4("1.2.3", address));
    CHECK_FALSE(NetScan::parseIPv4("1.2.3.4.5", address));
    CHECK_FALSE(NetScan::parseIPv4("host.local", address));
    CHECK_FALSE(NetScan::parseIPv4("", address));
}

TEST_CASE("NetScan::deriveSubnet")
{
    std::string subnet;
    REQUIRE(NetScan::deriveSubnet("192.168.1.42", "255.255.255.0", subnet));
    CHECK(subnet == "192.168.1.0/24");

    REQUIRE(NetScan::deriveSubnet("10.20.30.40", "255.255.0.0", subnet));
    CHECK(subnet == "10.20.0.0/16");

    CHECK_FALSE(NetScan::deriveSubnet("10.20.30.40", "255.0.255.0", subnet));
    CHECK_FALSE(NetScan::deriveSubnet("10.20.30.40", "bogus", subnet));
    CHECK_FALSE(NetScan::deriveSubnet("nope", "255.255.255.0", subnet));
    CHECK_FALSE(NetScan::deriveSubnet("0.0.0.0", "255.255.255.0", subnet));
    CHECK_FALSE(NetScan::deriveSubnet("10.20.30.40", "0.0.0.0", subnet));
}

TEST_CASE("NetScan::parseNmapOutput keeps only hosts with the port open")
{
    auto results = NetScan::parseNmapOutput(nmapFixture, 4403);
    REQUIRE(results.size() == 2);

    CHECK(results[0].label == "192.168.1.1:4403");
    CHECK(results[1].label == "192.168.1.22:4403");

    const NVL &first = results[0].params;
    REQUIRE(first.size() == 2);
    CHECK(first[0].first == "net.host");
    CHECK(first[0].second == "192.168.1.1");
    CHECK(first[1].first == "net.port");
    CHECK(first[1].second == "4403");
}

TEST_CASE("NetScan::parseNmapOutput is port specific")
{
    CHECK(NetScan::parseNmapOutput(nmapFixture, 4404).empty());
    CHECK(NetScan::parseNmapOutput("", 4403).empty());
    CHECK(NetScan::parseNmapOutput("Nmap scan report for 10.0.0.5\n", 4403).empty());
}

TEST_CASE("NetScan::localSubnet reports only what it found")
{
    std::string subnet;
    bool found = NetScan::localSubnet(subnet);
    // either a usable CIDR or nothing at all - never a half filled result
    CHECK(found == !subnet.empty());
    if (found) {
        uint32_t address = 0;
        std::string bare = subnet.substr(0, subnet.find('/'));
        CHECK(NetScan::parseIPv4(bare, address));
        CHECK(subnet.find('/') != std::string::npos);
    }
}

TEST_CASE("NetScan::parseSubnet accepts what is typed and what is auto derived")
{
    uint32_t network = 0;
    uint8_t prefix = 0;

    CHECK(NetScan::parseSubnet("192.168.178.0/24", network, prefix));
    CHECK(network == 0xC0A8B200u);
    CHECK(prefix == 24);

    // a host address inside the network is masked down
    CHECK(NetScan::parseSubnet("192.168.178.47/24", network, prefix));
    CHECK(network == 0xC0A8B200u);

    // netmask notation, with the blanks a user leaves around
    CHECK(NetScan::parseSubnet(" 192.168.178.47 / 255.255.255.0 ", network, prefix));
    CHECK(network == 0xC0A8B200u);
    CHECK(prefix == 24);

    // a bare address means the /24 it lives in
    CHECK(NetScan::parseSubnet("10.0.5.7", network, prefix));
    CHECK(network == 0x0A000500u);
    CHECK(prefix == 24);

    // whatever localSubnet() produces must feed back into the sweep
    std::string detected;
    if (NetScan::localSubnet(detected)) {
        CHECK(NetScan::parseSubnet(detected, network, prefix));
        const size_t slash = detected.find('/');
        REQUIRE(slash != std::string::npos);
        CHECK(detected.substr(slash + 1) == std::to_string(prefix));
    }

    CHECK_FALSE(NetScan::parseSubnet("192.168.178.0/255.0.255.0", network, prefix));
    CHECK_FALSE(NetScan::parseSubnet("192.168.178.0/33", network, prefix));
    CHECK_FALSE(NetScan::parseSubnet("192.168.178.0/24junk", network, prefix));
    CHECK_FALSE(NetScan::parseSubnet("192.168.178", network, prefix));
    CHECK_FALSE(NetScan::parseSubnet("", network, prefix));
}

TEST_CASE("NetScan::hostRange bounds a sweep to the usable hosts")
{
    uint32_t first = 0;
    uint32_t last = 0;

    // 192.168.178.0/24 -> .1 .. .254
    CHECK(NetScan::hostRange(0xC0A8B200u, 0xFFFFFF00u, first, last));
    CHECK(first == 0xC0A8B201u);
    CHECK(last == 0xC0A8B2FEu);

    // a host address still yields its network range
    CHECK(NetScan::hostRange(0xC0A8B22Fu, 0xFFFFFF00u, first, last));
    CHECK(first == 0xC0A8B201u);
    CHECK(last == 0xC0A8B2FEu);

    // /30 leaves exactly two hosts
    CHECK(NetScan::hostRange(0x0A000004u, 0xFFFFFFFCu, first, last));
    CHECK(first == 0x0A000005u);
    CHECK(last == 0x0A000006u);

    CHECK_FALSE(NetScan::hostRange(0x0A000001u, 0xFFFFFFFFu, first, last));
    CHECK_FALSE(NetScan::hostRange(0x0A000001u, 0xFFFF0100u, first, last));

    // a /8 must not turn into a 16 million address sweep
    CHECK(NetScan::hostRange(0x0A000001u, 0xFF000000u, first, last));
    CHECK(first == 0x0A000001u);
    CHECK(last - first + 1 == 1024u);
}
