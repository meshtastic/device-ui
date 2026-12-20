#include "PortduinoFS.h"
#include "comms/NetScan.h"
#include "graphics/view/TFT/ConnectScreen.h"
#include "ui.h"
#include "util/ConnParamsStore.h"
#include <chrono>
#include <cstdlib>
#include <doctest/doctest.h>
#include <filesystem>
#include <fstream>
#include <optional>
#include <thread>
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

lv_obj_t *findLabel(lv_obj_t *root, const std::string &text)
{
    if (lv_obj_check_type(root, &lv_label_class) && lv_label_get_text(root) == text)
        return root;
    for (uint32_t i = 0; i < lv_obj_get_child_count(root); ++i) {
        if (lv_obj_t *label = findLabel(lv_obj_get_child(root, i), text))
            return label;
    }
    return nullptr;
}

struct TestPicker : ConnectSink {
    lv_obj_t *previous = objects.connect_screen;
    ConnectScreen picker{*this};
    TestPicker()
    {
        if (!lv_is_initialized())
            lv_init();
        if (!lv_display_get_default())
            lv_display_create(320, 240);
        objects.connect_screen = lv_obj_create(nullptr);
    }
    ~TestPicker() override
    {
        picker.close();
        lv_obj_delete(objects.connect_screen);
        objects.connect_screen = previous;
    }
    void onClientReady(IClientBase *) override { FAIL("Scan must not connect"); }
    void requestConnectingScreen(const char *) override { FAIL("Scan must not connect"); }
    void wait()
    {
        for (int i = 0; i < 200 && findLabel(objects.connect_screen, "Scanning ..."); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            picker.tick();
        }
        REQUIRE_FALSE(findLabel(objects.connect_screen, "Scanning ..."));
    }
};
} // namespace

TEST_CASE("Network picker scans the displayed subnet and clearing it restores automatic discovery")
{
    TempMount mount;
    const std::filesystem::path nmap = std::filesystem::path(mount.dir) / "nmap";
    std::ofstream(nmap)
        << "#!/bin/sh\nprintf '%s\\n' \"$@\" > \"$0.args\"\n"
           "if [ -f \"$0.answer\" ]; then printf 'Nmap scan report for 192.0.2.9\\n4403/tcp open unknown\\n'; fi\n";
    std::filesystem::permissions(nmap, std::filesystem::perms::owner_all);
    struct RestorePath {
        std::optional<std::string> original;
        ~RestorePath() { original ? setenv("PATH", original->c_str(), 1) : unsetenv("PATH"); }
    } restore;
    if (const char *path = getenv("PATH"))
        restore.original = path;
    REQUIRE(setenv("PATH", mount.dir.c_str(), 1) == 0); // never invoke the system nmap

    TestPicker ui;
    auto checkInvocation = [&](const std::string &cidr, const char *port, const char *status = "0 found") {
        ui.wait();
        REQUIRE(findLabel(objects.connect_screen, status));
        std::ifstream args(nmap.string() + ".args");
        std::string arg, last, actualPort;
        while (std::getline(args, arg)) {
            if (last == "-p")
                actualPort = arg;
            last = arg;
        }
        CHECK(actualPort == port);
        CHECK(last == cidr);
        REQUIRE(std::filesystem::remove(nmap.string() + ".args"));
    };
    std::string local;
    bool haveLocal = NetScan::localSubnet(local);
    auto checkAuto = [&](const char *status) {
        if (haveLocal) {
            checkInvocation(local, "4403", status);
        } else {
            ui.wait();
            CHECK(findLabel(objects.connect_screen, "No local IPv4 subnet; enter a subnet"));
            CHECK_FALSE(std::filesystem::exists(nmap.string() + ".args"));
        }
    };
    ui.picker.open("net");
    checkAuto("0 found");
    ui.picker.close();

    REQUIRE(ConnParamsStore::save("net", {{"net.subnet", "192.0.2.7/255.255.255.252"}, {"net.port", "5000"}}, netSpecs, false));
    ui.picker.open("net");
    checkInvocation("192.0.2.4/30", "5000");

    auto field = [](const char *label) {
        lv_obj_t *name = findLabel(objects.connect_screen, label);
        REQUIRE(name);
        lv_obj_t *area = lv_obj_get_child_by_type(lv_obj_get_parent(name), 0, &lv_textarea_class);
        REQUIRE(area);
        return area;
    };
    lv_obj_t *subnet = field("Scan subnet");
    lv_obj_t *port = field("Port");
    lv_obj_t *scan = findLabel(objects.connect_screen, "Scan");
    REQUIRE(scan);
    auto rescan = [&] { lv_obj_send_event(lv_obj_get_parent(scan), LV_EVENT_CLICKED, nullptr); };

    for (const auto &[input, expected] :
         NVL{{"192.0.2.7/30", "192.0.2.4/30"}, {"192.0.2.7", "192.0.2.0/24"}, {"192.0.2.7/32", "192.0.2.7/32"}}) {
        lv_textarea_set_text(subnet, input.c_str());
        rescan();
        checkInvocation(expected, "5000");
    }
    lv_textarea_set_text(subnet, "192.0.2.7/24junk");
    rescan();
    ui.wait();
    CHECK(findLabel(objects.connect_screen, "Invalid scan subnet"));
    CHECK_FALSE(std::filesystem::exists(nmap.string() + ".args"));

    lv_textarea_set_text(subnet, "");
    lv_textarea_set_text(port, "65536");
    rescan();
    CHECK(findLabel(objects.connect_screen, "Invalid port (1-65535)"));
    CHECK_FALSE(std::filesystem::exists(nmap.string() + ".args"));

    lv_textarea_set_text(port, "");
    std::ofstream(nmap.string() + ".answer").put('\n');
    rescan();
    checkAuto("1 found");
}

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
    NVL loaded = ConnParamsStore::load("wifi");
    const std::string *psk = value(loaded, "wifi.psk");
    REQUIRE(psk != nullptr);
    CHECK(*psk == "s3cr3t=1"); // values may contain '=' themselves

    // turning Remember off again drops the stored secret
    REQUIRE(ConnParamsStore::save("wifi", values, wifiSpecs, false));
    CHECK(value(ConnParamsStore::load("wifi"), "wifi.psk") == nullptr);
}

TEST_CASE("ConnParamsStore preserves spaces in values")
{
    TempMount mount;

    NVL values = {{"wifi.ssid", "  Cabin Net  "}};
    REQUIRE(ConnParamsStore::save("wifi", values, wifiSpecs, true));

    NVL loaded = ConnParamsStore::load("wifi");
    const std::string *ssid = value(loaded, "wifi.ssid");
    REQUIRE(ssid != nullptr);
    CHECK(*ssid == "  Cabin Net  ");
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
