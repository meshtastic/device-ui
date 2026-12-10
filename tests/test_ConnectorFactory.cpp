#if defined(ARCH_PORTDUINO) || defined(STANDALONE_UI)

#include "comms/ConnectorFactory.h"
#include "comms/EthClient.h"
#include "comms/IClientBase.h"
#include "comms/LinuxSerialClient.h"
#include <doctest/doctest.h>

#if defined(ARCH_PORTDUINO)
#include <atomic>
#include <chrono>
#include <thread>
#endif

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
} // namespace

TEST_CASE("ConnectorFactory exposes the five connectors in picker order")
{
    const auto &table = ConnectorFactory::connectors();
    REQUIRE(table.size() == 5);
    CHECK(table[0].kind == std::string("wifi"));
    CHECK(table[1].kind == std::string("bt"));
    CHECK(table[2].kind == std::string("uart"));
    CHECK(table[3].kind == std::string("usb"));
    CHECK(table[4].kind == std::string("net"));
    for (const auto &info : table) {
        CHECK(info.label != nullptr);
        CHECK(info.create != nullptr);
        CHECK(info.available != nullptr);
    }
}

TEST_CASE("ConnectorFactory::find")
{
    CHECK(ConnectorFactory::find("net") != nullptr);
    CHECK(ConnectorFactory::find("wifi") != nullptr);
    CHECK(ConnectorFactory::find("") == nullptr);
    CHECK(ConnectorFactory::find("serial") == nullptr);
}

TEST_CASE("ConnectorFactory::isAvailable matches the platform matrix")
{
    const char *reason = nullptr;

    CHECK(ConnectorFactory::isAvailable("net", &reason));

#if defined(ARCH_PORTDUINO)
    CHECK(ConnectorFactory::isAvailable("usb", &reason));
    CHECK_FALSE(ConnectorFactory::isAvailable("wifi", &reason));
    CHECK(reason != nullptr);
    CHECK_FALSE(ConnectorFactory::isAvailable("bt", &reason));
    CHECK_FALSE(ConnectorFactory::isAvailable("uart", &reason));
#elif defined(ARCH_ESP32)
    CHECK(ConnectorFactory::isAvailable("wifi", &reason));
    CHECK(ConnectorFactory::isAvailable("bt", &reason));
    CHECK(ConnectorFactory::isAvailable("uart", &reason));
    CHECK_FALSE(ConnectorFactory::isAvailable("usb", &reason));
#endif

    CHECK_FALSE(ConnectorFactory::isAvailable("modem", &reason));
    CHECK(reason != nullptr);
}

TEST_CASE("ConnectorFactory::create follows availability")
{
    // a connector that is not available must never hand out a client
    for (const auto &info : ConnectorFactory::connectors()) {
        const char *reason = nullptr;
        if (!ConnectorFactory::isAvailable(info.kind, &reason)) {
            CAPTURE(info.kind);
            CHECK(ConnectorFactory::create(info.kind) == nullptr);
        }
    }
    CHECK(ConnectorFactory::create("modem") == nullptr);

#if defined(ARCH_PORTDUINO)
    std::unique_ptr<IClientBase> net(ConnectorFactory::create("net"));
    REQUIRE(net != nullptr);
    CHECK_FALSE(net->isConnected());

    std::unique_ptr<IClientBase> usb(ConnectorFactory::create("usb"));
    REQUIRE(usb != nullptr);
    CHECK(usb->isAvailable(nullptr));
#endif
}

TEST_CASE("EthClient parameter round-trip")
{
    EthClient client("localhost");

    const auto &specs = client.paramSpec();
    REQUIRE(specs.size() == 3);
    CHECK(std::string(specs[0].key) == "net.host");
    CHECK(specs[0].required);
    CHECK(std::string(specs[1].key) == "net.port");
    CHECK(specs[1].defaultValue == std::string("4403"));

    NVL values = {{"net.host", "10.0.0.9"}, {"net.port", "5000"}, {"net.subnet", "10.0.0.0/24"}};
    REQUIRE(client.setParams(values));

    NVL read = client.getParams();
    CHECK(*value(read, "net.host") == "10.0.0.9");
    CHECK(*value(read, "net.port") == "5000");
    CHECK(*value(read, "net.subnet") == "10.0.0.0/24");

    // an out of range port keeps the previous value instead of wrapping
    REQUIRE(client.setParams({{"net.host", "10.0.0.9"}, {"net.port", "70000"}}));
    CHECK(*value(client.getParams(), "net.port") == "5000");

    // without a host the connector is not usable
    EthClient empty("");
    CHECK_FALSE(empty.setParams({{"net.port", "4403"}}));
}

#if defined(ARCH_PORTDUINO)
TEST_CASE("LinuxSerialClient parameter round-trip")
{
    LinuxSerialClient client;
    const auto &specs = client.paramSpec();
    REQUIRE(specs.size() == 1);
    CHECK(std::string(specs[0].key) == "usb.tty");
    CHECK(specs[0].type == ParamType::list);
    CHECK(specs[0].required);

    CHECK_FALSE(client.setParams({{"usb.tty", ""}}));
    REQUIRE(client.setParams({{"usb.tty", "/dev/ttyTEST0"}, {"uart.baud", "115200"}}));
    NVL read = client.getParams();
    CHECK(*value(read, "usb.tty") == "/dev/ttyTEST0");
    CHECK(*value(read, "uart.baud") == "115200");
}

TEST_CASE("LinuxSerialClient scan finishes without devices")
{
    LinuxSerialClient client("/dev/ttyTEST0");
    REQUIRE(client.scanSupported());
    REQUIRE(client.startScan());

    for (int i = 0; i < 200 && client.scanRunning(); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));

    CHECK_FALSE(client.scanRunning());
    // the result depends on the host, but the worker must always leave
    std::vector<ScanResult> results = client.scanResults();
    for (const ScanResult &result : results) {
        CHECK_FALSE(result.label.empty());
        CHECK(value(result.params, "usb.tty") != nullptr);
    }
    // results are moved out, a second take is empty
    CHECK(client.scanResults().empty());
}
#endif

#endif