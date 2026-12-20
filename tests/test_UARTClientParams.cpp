#include "comms/UARTClient.h"
#include <doctest/doctest.h>

#include <cstring>

namespace
{
const std::string *value(const NVL &params, const char *key)
{
    for (const auto &entry : params) {
        if (entry.first == key)
            return &entry.second;
    }
    return nullptr;
}

const ParamSpec *spec(const char *key)
{
    UARTClient client; // paramSpec() lives in a function local static, so it outlives this
    for (const auto &entry : client.paramSpec()) {
        if (!strcmp(entry.key, key))
            return &entry;
    }
    return nullptr;
}
} // namespace

TEST_CASE("UARTClient keeps the port and baud parameters")
{
    UARTClient client;

    CHECK(client.setParams({{"uart.port", "1"}, {"uart.baud", "115200"}}));
    const NVL values = client.getParams();
    REQUIRE(value(values, "uart.port"));
    REQUIRE(value(values, "uart.baud"));
    CHECK(*value(values, "uart.port") == "1");
    CHECK(*value(values, "uart.baud") == "115200");

    CHECK_FALSE(client.setParams({{"uart.port", "bogus"}}));
}

TEST_CASE("UARTClient pin parameters round-trip and reject junk")
{
    UARTClient client;

    CHECK(client.setParams({{"uart.rx", "16"}, {"uart.tx", "15"}}));
    NVL values = client.getParams();
    REQUIRE(value(values, "uart.rx"));
    REQUIRE(value(values, "uart.tx"));
    CHECK(*value(values, "uart.rx") == "16");
    CHECK(*value(values, "uart.tx") == "15");

    // empty means "keep what the board was built with"
    CHECK(client.setParams({{"uart.rx", ""}, {"uart.tx", ""}}));
    values = client.getParams();
    CHECK(*value(values, "uart.rx") == "");
    CHECK(*value(values, "uart.tx") == "");

    CHECK_FALSE(client.setParams({{"uart.rx", "1b"}}));
    CHECK_FALSE(client.setParams({{"uart.tx", "-2"}}));
}

TEST_CASE("UARTClient offers the connector pins only when the board lists them")
{
#ifdef SERIAL_GPIO_LIST
    const ParamSpec *rx = spec("uart.rx");
    const ParamSpec *tx = spec("uart.tx");
    REQUIRE(rx);
    REQUIRE(tx);
    CHECK(rx->type == ParamType::list);
    REQUIRE(rx->options);
    CHECK(*rx->options != '\0');
    // the fixed option set must not turn the row into a scan target
    CHECK(tx->options);
#else
    CHECK(spec("uart.rx") == nullptr);
    CHECK(spec("uart.tx") == nullptr);
#endif
}
