#include "PortduinoFS.h"
#include "util/ConnParamsStore.h"
#include <doctest/doctest.h>
#include <filesystem>
#include <unistd.h>

namespace
{
struct TempMount {
    TempMount()
    {
        char tmpl[] = "/tmp/conn-params-XXXXXX";
        dir = mkdtemp(tmpl);
        saved = portduinoVFS->mountpoint();
        portduinoVFS->mountpoint(dir.c_str());
    }
    ~TempMount()
    {
        portduinoVFS->mountpoint(saved);
        std::filesystem::remove_all(dir);
    }
    std::string dir;
    const char *saved = nullptr;
};

const std::vector<ParamSpec> wifiSpecs = {
    {"wifi.ssid", "SSID", ParamType::text, true, ""},
    {"wifi.psk", "Password", ParamType::secret, false, ""},
};

const std::vector<ParamSpec> netSpecs = {
    {"net.host", "Host", ParamType::text, true, ""},
    {"net.port", "Port", ParamType::integer, false, "4403"},
};

const std::string *value(const NVL &params, const char *key)
{
    for (const auto &entry : params) {
        if (entry.first == key)
            return &entry.second;
    }
    return nullptr;
}
} // namespace

TEST_CASE("ConnParamsStore round-trips a section")
{
    TempMount mount;

    NVL values = {{"wifi.ssid", "CabinNet"}, {"wifi.host", "10.0.0.7"}};
    REQUIRE(ConnParamsStore::save("wifi", values, wifiSpecs, false));

    NVL loaded = ConnParamsStore::load("wifi");
    REQUIRE(loaded.size() == 2);
    CHECK(*value(loaded, "wifi.ssid") == "CabinNet");
    CHECK(*value(loaded, "wifi.host") == "10.0.0.7");
}

TEST_CASE("ConnParamsStore keeps secrets only when remembered")
{
    TempMount mount;

    NVL values = {{"wifi.ssid", "CabinNet"}, {"wifi.psk", "s3cr3t=1"}};

    REQUIRE(ConnParamsStore::save("wifi", values, wifiSpecs, false));
    CHECK(value(ConnParamsStore::load("wifi"), "wifi.psk") == nullptr);

    REQUIRE(ConnParamsStore::save("wifi", values, wifiSpecs, true));
    const std::string *psk = value(ConnParamsStore::load("wifi"), "wifi.psk");
    REQUIRE(psk != nullptr);
    CHECK(*psk == "s3cr3t=1"); // values may contain '=' themselves

    // turning Remember off again drops the stored secret
    REQUIRE(ConnParamsStore::save("wifi", values, wifiSpecs, false));
    CHECK(value(ConnParamsStore::load("wifi"), "wifi.psk") == nullptr);
}

TEST_CASE("ConnParamsStore keeps other connectors intact")
{
    TempMount mount;

    REQUIRE(ConnParamsStore::save("net", {{"net.host", "10.0.0.9"}, {"net.port", "4403"}}, netSpecs, false));
    REQUIRE(ConnParamsStore::save("wifi", {{"wifi.ssid", "CabinNet"}}, wifiSpecs, false));

    CHECK(*value(ConnParamsStore::load("net"), "net.host") == "10.0.0.9");
    CHECK(*value(ConnParamsStore::load("wifi"), "wifi.ssid") == "CabinNet");

    // a second save replaces only its own section
    REQUIRE(ConnParamsStore::save("wifi", {{"wifi.ssid", "GarageNet"}}, wifiSpecs, false));
    CHECK(*value(ConnParamsStore::load("wifi"), "wifi.ssid") == "GarageNet");
    CHECK(*value(ConnParamsStore::load("net"), "net.host") == "10.0.0.9");
    CHECK(ConnParamsStore::load("wifi").size() == 1);
}

TEST_CASE("ConnParamsStore skips empty values")
{
    TempMount mount;

    REQUIRE(ConnParamsStore::save("wifi", {{"wifi.ssid", "CabinNet"}, {"wifi.psk", ""}}, wifiSpecs, true));
    NVL loaded = ConnParamsStore::load("wifi");
    REQUIRE(loaded.size() == 1);
    CHECK(loaded[0].first == "wifi.ssid");
}

TEST_CASE("ConnParamsStore erase returns a connector to defaults")
{
    TempMount mount;

    REQUIRE(ConnParamsStore::save("net", {{"net.host", "10.0.0.9"}}, netSpecs, false));
    REQUIRE(ConnParamsStore::save("wifi", {{"wifi.ssid", "CabinNet"}}, wifiSpecs, false));

    ConnParamsStore::erase("wifi");
    CHECK(ConnParamsStore::load("wifi").empty());
    CHECK(*value(ConnParamsStore::load("net"), "net.host") == "10.0.0.9");

    // erasing twice and erasing an unknown connector are both harmless
    ConnParamsStore::erase("wifi");
    ConnParamsStore::erase("bt");
    CHECK(ConnParamsStore::load("bt").empty());
    CHECK(*value(ConnParamsStore::load("net"), "net.host") == "10.0.0.9");
}

TEST_CASE("ConnParamsStore reports unknown connectors as empty")
{
    TempMount mount;
    CHECK(ConnParamsStore::load("nothing").empty());
}

TEST_CASE("ConnParamsStore isSecretKey covers the pairing material")
{
    CHECK(ConnParamsStore::isSecretKey("wifi.psk"));
    CHECK(ConnParamsStore::isSecretKey("bt.passkey"));
    CHECK_FALSE(ConnParamsStore::isSecretKey("wifi.ssid"));
    CHECK_FALSE(ConnParamsStore::isSecretKey("net.host"));
    CHECK_FALSE(ConnParamsStore::isSecretKey(nullptr));
}
