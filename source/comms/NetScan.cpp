#if defined(ARCH_PORTDUINO) || defined(STANDALONE_UI)

#include "comms/NetScan.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifndef ARCH_RP2040
#include <unistd.h>
#endif

#ifdef ARCH_PORTDUINO
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#elif defined(ARCH_ESP32)
#include <WiFi.h>
#endif

namespace
{
std::string trim(const std::string &s)
{
    size_t begin = s.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos)
        return "";
    size_t end = s.find_last_not_of(" \t\r\n");
    return s.substr(begin, end - begin + 1);
}

// netmask -> prefix length, rejects non contiguous masks
bool prefixFromMask(uint32_t mask, uint8_t &prefix)
{
    uint32_t inverted = ~mask & 0xffffffffu;
    if (inverted && ((inverted + 1) & inverted) != 0)
        return false;
    uint8_t bits = 0;
    for (uint32_t m = mask; m & 0x80000000u; m <<= 1)
        bits++;
    prefix = bits;
    return true;
}

// "router (192.168.1.1)" -> "192.168.1.1", "192.168.1.10" -> "192.168.1.10"
std::string hostFromReport(const std::string &rest)
{
    size_t open = rest.find('(');
    if (open != std::string::npos) {
        size_t close = rest.find(')', open);
        if (close != std::string::npos)
            return trim(rest.substr(open + 1, close - open - 1));
    }
    return trim(rest);
}
} // namespace

namespace NetScan
{
bool parseIPv4(const std::string &text, uint32_t &address)
{
    // typed in by hand in the connect panel, so surrounding blanks are tolerated
    const std::string trimmed = trim(text);
    if (trimmed.find_first_not_of("0123456789.") != std::string::npos)
        return false;
    unsigned int a, b, c, d;
    char extra;
    if (sscanf(trimmed.c_str(), "%3u.%3u.%3u.%3u%c", &a, &b, &c, &d, &extra) != 4)
        return false;
    if (a > 255 || b > 255 || c > 255 || d > 255)
        return false;
    address = ((uint32_t)a << 24) | ((uint32_t)b << 16) | ((uint32_t)c << 8) | (uint32_t)d;
    return true;
}

bool deriveSubnet(const std::string &ip, const std::string &netmask, std::string &subnet)
{
    uint32_t address, mask;
    if (!parseIPv4(ip, address) || !parseIPv4(netmask, mask) || address == 0 || mask == 0)
        return false;
    uint8_t prefix = 0;
    if (!prefixFromMask(mask, prefix))
        return false;

    subnet = formatSubnet(address & mask, prefix);
    return true;
}

std::string formatSubnet(uint32_t network, uint8_t prefix)
{
    char buf[32];
    snprintf(buf, sizeof(buf), "%u.%u.%u.%u/%u", (network >> 24) & 0xff, (network >> 16) & 0xff, (network >> 8) & 0xff,
             network & 0xff, prefix);
    return buf;
}

bool parseSubnet(const std::string &text, uint32_t &network, uint8_t &prefix)
{
    const std::string trimmed = trim(text);
    size_t slash = trimmed.find('/');
    std::string hostPart = slash == std::string::npos ? trimmed : trimmed.substr(0, slash);
    if (!parseIPv4(hostPart, network))
        return false;

    uint8_t bits = 24; // a bare address is the network of a class C sized sweep
    if (slash != std::string::npos) {
        const std::string spec = trim(trimmed.substr(slash + 1));
        if (spec.find('.') != std::string::npos) {
            uint32_t mask = 0;
            if (!parseIPv4(spec, mask) || !prefixFromMask(mask, bits))
                return false;
        } else {
            if (spec.empty() || spec.find_first_not_of("0123456789") != std::string::npos)
                return false;
            long value = strtol(spec.c_str(), nullptr, 10);
            if (value > 32)
                return false;
            bits = (uint8_t)value;
        }
    }
    prefix = bits;
    network &= prefix == 0 ? 0u : (uint32_t)(0xffffffffu << (32 - prefix));
    return true;
}

bool hostRange(uint32_t address, uint32_t netmask, uint32_t &firstHost, uint32_t &lastHost)
{
    uint8_t prefix = 0;
    if (!prefixFromMask(netmask, prefix))
        return false;
    // /31 and /32 carry no usable host range for a sweep
    if (prefix > 30)
        return false;

    uint32_t network = address & netmask;
    uint32_t broadcast = network | ~netmask;
    uint32_t first = network + 1;
    uint32_t last = broadcast - 1;
    if (last < first)
        return false;
    if (last - first + 1 > 1024)
        last = first + 1023;
    firstHost = first;
    lastHost = last;
    return true;
}

std::vector<ScanResult> parseNmapOutput(const std::string &output, uint16_t port)
{
    std::vector<ScanResult> results;
    std::string host;
    char portPrefix[16];
    snprintf(portPrefix, sizeof(portPrefix), "%u/tcp", (unsigned)port);

    size_t lineStart = 0;
    while (lineStart <= output.size()) {
        size_t lineEnd = output.find('\n', lineStart);
        if (lineEnd == std::string::npos)
            lineEnd = output.size();
        std::string line = trim(output.substr(lineStart, lineEnd - lineStart));
        lineStart = lineEnd + 1;

        const std::string marker = "Nmap scan report for ";
        if (line.compare(0, marker.size(), marker) == 0) {
            host = hostFromReport(line.substr(marker.size()));
            continue;
        }
        if (host.empty() || line.compare(0, strlen(portPrefix), portPrefix) != 0)
            continue;
        // "<port>/tcp open  unknown"
        std::string state = trim(line.substr(strlen(portPrefix)));
        if (state.compare(0, 4, "open") != 0)
            continue;

        ScanResult result;
        char label[64];
        snprintf(label, sizeof(label), "%s:%u", host.c_str(), (unsigned)port);
        result.label = label;
        result.params.push_back({"net.host", host});
        result.params.push_back({"net.port", std::to_string(port)});
        results.push_back(std::move(result));
    }
    return results;
}

bool nmapAvailable(void)
{
#ifdef ARCH_PORTDUINO
    static const char *candidates[] = {"/usr/bin/nmap", "/usr/local/bin/nmap", "/bin/nmap", "/opt/homebrew/bin/nmap"};
    for (const char *path : candidates) {
        if (access(path, X_OK) == 0)
            return true;
    }
    const char *env = getenv("PATH");
    if (env) {
        std::string path(env);
        size_t start = 0;
        while (start <= path.size()) {
            size_t sep = path.find(':', start);
            if (sep == std::string::npos)
                sep = path.size();
            std::string dir = path.substr(start, sep - start);
            if (!dir.empty()) {
                std::string candidate = dir + "/nmap";
                if (access(candidate.c_str(), X_OK) == 0)
                    return true;
            }
            start = sep + 1;
        }
    }
#endif
    return false;
}

bool localSubnet(std::string &subnet)
{
#ifdef ARCH_PORTDUINO
    struct ifaddrs *ifaddr = nullptr;
    if (getifaddrs(&ifaddr) == -1)
        return false;

    bool found = false;
    for (struct ifaddrs *ifa = ifaddr; ifa != nullptr && !found; ifa = ifa->ifa_next) {
        if (ifa->ifa_addr == nullptr || ifa->ifa_addr->sa_family != AF_INET || ifa->ifa_netmask == nullptr)
            continue;
        if (!(ifa->ifa_flags & IFF_UP) || (ifa->ifa_flags & IFF_LOOPBACK))
            continue;

        char ip[INET_ADDRSTRLEN] = {0};
        char mask[INET_ADDRSTRLEN] = {0};
        const auto *addr = reinterpret_cast<struct sockaddr_in *>(ifa->ifa_addr);
        const auto *netmask = reinterpret_cast<struct sockaddr_in *>(ifa->ifa_netmask);
        if (inet_ntop(AF_INET, &addr->sin_addr, ip, sizeof(ip)) == nullptr)
            continue;
        if (inet_ntop(AF_INET, &netmask->sin_addr, mask, sizeof(mask)) == nullptr)
            continue;
        found = deriveSubnet(ip, mask, subnet);
    }
    freeifaddrs(ifaddr);
    return found;
#elif defined(ARCH_ESP32)
    return WiFi.status() == WL_CONNECTED &&
           deriveSubnet(WiFi.localIP().toString().c_str(), WiFi.subnetMask().toString().c_str(), subnet);
#else
    (void)subnet;
    return false;
#endif
}

} // namespace NetScan

#endif