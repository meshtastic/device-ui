#include "comms/EthClient.h"
#include "Arduino.h"
#include "comms/MeshEnvelope.h"
#include "comms/NetScan.h"
#include "util/ILog.h"
#include <cstdlib>

#if defined(ARCH_PORTDUINO)
#include "WiFi.h"
#include "WiFiClient.h"
// as of now Portduino implements the ethernet functionality via WiFiClient
class EthernetClient : public WiFiClient
{
  public:
    EthernetClient() : WiFiClient(0) {}
    virtual ~EthernetClient() {}
};
#elif HAS_ETHERNET
#include "Ethernet.h"
#include "EthernetClient.h"
#endif

#ifdef ARCH_PORTDUINO
#include <unistd.h>
#endif

#if defined(ARCH_ESP32)
#include <WiFi.h>
#include <WiFiClient.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <lwip/sockets.h>
#include <sys/select.h>
#include <unistd.h>
#endif

#define MAX_PACKET_SIZE 284

extern const uint8_t MT_MAGIC_0;

EthClient::EthClient(const char *serverName, uint16_t port)
    : SerialClient("eth"), client(nullptr), server(serverName ? serverName : ""), serverPort(port)
{
}

std::string EthClient::defaultHost(void)
{
#if defined(ARCH_ESP32)
    return "";
#else
    return "localhost";
#endif
}

void EthClient::init(void)
{
    ILOG_DEBUG("EthClient::init()");
#if HAS_ETHERNET
    client = new EthernetClient();

    // Ethernet.init(SS_PIN); // TODO for ESP32
    Ethernet.begin(mac, localIP);

    // Check for Ethernet hardware present
    if (Ethernet.hardwareStatus() == EthernetNoHardware) {
        ILOG_ERROR("Ethernet device not found!");
    } else if (Ethernet.linkStatus() == LinkOFF) {
        ILOG_WARN("Ethernet cable not connected!");
    }
#elif defined(ARCH_PORTDUINO)
    client = new EthernetClient();
#elif defined(ARCH_ESP32)
    // no wired ethernet: the TCP API is reached over the WiFi station link
    client = new WiFiClient();
#elif HAS_WIFI
    // client = new WiFiClient();
    // WiFi.begin(ssid);
    // if (WiFi.status() != WL_CONNECTED) {
    //     ILOG_ERROR("WiFi/Eth device not found!");
    // }
#endif
    SerialClient::init();
}

/**
 * @brief Connect to the server via ethernet socket communication links
 *
 * @return true - connected
 * @return false - not connected
 */
bool EthClient::connect(void)
{
    if (clientStatus != eConnected) {
        setConnectionStatus(eConnecting, "Connecting...");
        if (client && !server.empty() && client->connect(server.c_str(), serverPort)) {
            ILOG_INFO("EthClient connected!");
            setConnectionStatus(eConnected, "Connected!");
        } else {
            ILOG_WARN("EthClient connection failed!");
            setConnectionStatus(eError, "Connection failed!");
        }
    }
    return clientStatus == eConnected;
}

bool EthClient::disconnect(void)
{
    ILOG_DEBUG("EthClient disconnecting...");
    if (client) {
        client->stop();
    }
    setConnectionStatus(eDisconnected, "Disconnected!");
    return SerialClient::disconnect();
}

bool EthClient::isConnected(void)
{
    bool result = clientStatus == eConnected && client && client->connected();
    return result;
}

meshtastic_FromRadio EthClient::receive(void)
{
    return SerialClient::receive();
}

EthClient::~EthClient()
{
    disconnect();
    delete client;
};

// --- protected part ---

/**
 * @brief Send a packet to the server
 *
 * @param buf - pointer to the buffer
 * @param len - length of the buffer
 * @return true - send ok
 * @return false - send failed
 */
bool EthClient::send(const uint8_t *buf, size_t len)
{
    ILOG_TRACE("sending %d bytes to radio", len);
    int32_t wrote = 0;
#ifdef ARCH_PORTDUINO
    try {
        wrote = client->write(buf, len);
    } catch (const std::exception &e) {
        ILOG_ERROR("caught exception: %s", e.what());
    }
#else
    wrote = client->write(buf, len);
#endif

    if (wrote != (int32_t)len) {
        if (wrote < 0) {
            ILOG_ERROR("send failed, disconnecting!");
            setConnectionStatus(eDisconnected);
            return false;
        }
        ILOG_ERROR("only %d bytes were sent this time", wrote);
        return false;
    }
    return wrote == (int32_t)len;
}

/**
 * @brief Receive a packet from the server if available
 *
 * @param buf - pointer to the buffer
 * @param space_left - space left in the buffer
 * @return size_t - number of bytes read
 */
size_t EthClient::receive(uint8_t *buf, size_t space_left)
{
    size_t bytes_read = 0;
    // bound by space_left *before* writing: writing first puts a byte past the caller's
    // space when the assembly buffer is already full
    while (bytes_read < space_left && bytes_read < (size_t)MAX_PACKET_SIZE) {
        if (!client->available()) {
            break;
        }
        int read = client->read();
        if (read < 0) {
            break; // error reading
        }
        buf[bytes_read++] = read & 0xff;
    }
    if (bytes_read > 0) {
        ILOG_TRACE("received %d bytes via tcp", bytes_read);
    }
    return bytes_read;
}

// --- IConfigurableParams ---

const std::vector<ParamSpec> &EthClient::paramSpec(void) const
{
    static const std::vector<ParamSpec> specs = {
        {"net.host", "Host", ParamType::text, true, ""},
        {"net.port", "Port", ParamType::integer, false, "4403"},
        {"net.subnet", "Scan subnet", ParamType::text, false, ""},
    };
    return specs;
}

bool EthClient::setParams(const NVL &params)
{
    for (const auto &p : params) {
        if (p.first == "net.host") {
            server = p.second;
        } else if (p.first == "net.port") {
            long port = strtol(p.second.c_str(), nullptr, 10);
            if (port > 0 && port <= 65535)
                serverPort = (uint16_t)port;
        } else if (p.first == "net.subnet") {
            subnet = p.second;
        }
    }
    return !server.empty();
}

NVL EthClient::getParams(void) const
{
    return {{"net.host", server}, {"net.port", std::to_string(serverPort)}, {"net.subnet", subnet}};
}

bool EthClient::isAvailable(const char **reason)
{
#if defined(ARCH_PORTDUINO) || defined(ARCH_ESP32) || HAS_ETHERNET
    return true;
#else
    if (reason)
        *reason = "no network stack on this platform";
    return false;
#endif
}

bool EthClient::scanSupported(void)
{
#if defined(ARCH_PORTDUINO)
    return NetScan::nmapAvailable();
#elif defined(ARCH_ESP32)
    return WiFi.status() == WL_CONNECTED;
#else
    return false;
#endif
}

const char *EthClient::scanReason(void)
{
    if (scanSupported())
        return nullptr;
#if defined(ARCH_PORTDUINO)
    return "nmap not found";
#elif defined(ARCH_ESP32)
    return "no wifi connection";
#else
    return "no network stack";
#endif
}

bool EthClient::startScan(void)
{
    return scan.start([this](std::vector<ScanResult> &results, const std::atomic<bool> &cancel) { scanJob(results, cancel); });
}

bool EthClient::scanRunning(void)
{
    return scan.running();
}

std::vector<ScanResult> EthClient::scanResults(void)
{
    return scan.takeResults();
}

void EthClient::cancelScan(void)
{
    scan.cancel();
}

#if defined(ARCH_ESP32)
namespace
{
// connect with a timeout without blocking longer than timeoutMs
bool probeTcp(uint32_t address, uint16_t port, uint32_t timeoutMs)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
        return false;

    int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(address);

    bool open = false;
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0) {
        open = true;
    } else if (errno == EINPROGRESS) {
        fd_set writers;
        FD_ZERO(&writers);
        FD_SET(fd, &writers);
        struct timeval tv;
        tv.tv_sec = timeoutMs / 1000;
        tv.tv_usec = (timeoutMs % 1000) * 1000;
        if (select(fd + 1, nullptr, &writers, nullptr, &tv) > 0 && FD_ISSET(fd, &writers)) {
            int error = 0;
            socklen_t len = sizeof(error);
            open = (getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &len) == 0 && error == 0);
        }
    }
    close(fd);
    return open;
}
} // namespace
#endif

void EthClient::scanJob(std::vector<ScanResult> &results, const std::atomic<bool> &cancel)
{
#if defined(ARCH_PORTDUINO)
    std::string target = subnet;
    if (target.empty() && !NetScan::localSubnet(target)) {
        ILOG_WARN("EthClient::scan: no subnet found, run 'nmap <subnet>' manually");
        return;
    }
    std::string command =
        "nmap -sT -p " + std::to_string(serverPort) + " --open -T4 --host-timeout 3s " + target + " 2>/dev/null";
    ILOG_INFO("EthClient::scan: %s", command.c_str());
    FILE *pipe = popen(command.c_str(), "r");
    if (!pipe) {
        ILOG_ERROR("EthClient::scan: popen failed");
        return;
    }
    std::string output;
    char line[256];
    while (fgets(line, sizeof(line), pipe)) {
        output += line;
        if (cancel)
            break;
    }
    pclose(pipe);
    if (cancel)
        return;
    results = NetScan::parseNmapOutput(output, serverPort);
    ILOG_INFO("EthClient::scan: %d endpoints found", (int)results.size());
#elif defined(ARCH_ESP32)
    std::string own = WiFi.localIP().toString().c_str();
    std::string mask = WiFi.subnetMask().toString().c_str();
    std::string network;
    if (!subnet.empty()) {
        network = subnet;
    } else if (!NetScan::deriveSubnet(own, mask, network)) {
        ILOG_WARN("EthClient::scan: no local subnet (%s/%s)", own.c_str(), mask.c_str());
        return;
    }
    uint32_t base = 0;
    uint8_t prefix = 24;
    if (!NetScan::parseSubnet(network, base, prefix)) {
        ILOG_WARN("EthClient::scan: invalid subnet '%s'", network.c_str());
        return;
    }

    // the sweep is bounded to the first 253 addresses of the network
    ILOG_INFO("EthClient::scan: sweeping %s (/%u) for port %d", network.c_str(), (unsigned)prefix, serverPort);
    for (uint32_t host = 1; host < 254; host++) {
        if (cancel)
            return;
        uint32_t address = base + host;
        if (address == base) // skip network address
            continue;
        if (!probeTcp(address, serverPort, 200))
            continue;

        char ip[16];
        snprintf(ip, sizeof(ip), "%u.%u.%u.%u", (address >> 24) & 0xff, (address >> 16) & 0xff, (address >> 8) & 0xff,
                 address & 0xff);
        ScanResult result;
        char label[64];
        snprintf(label, sizeof(label), "%s:%u", ip, serverPort);
        result.label = label;
        result.params.push_back({"net.host", ip});
        result.params.push_back({"net.port", std::to_string(serverPort)});
        results.push_back(std::move(result));
    }
#endif
}
