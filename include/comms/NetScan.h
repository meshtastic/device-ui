#pragma once

#include "comms/IConfigurableParams.h"
#include <cstdint>
#include <string>

/**
 * @brief Helpers for network endpoint discovery, kept free of sockets so they
 * can be unit tested with fixture strings.
 */
namespace NetScan
{
std::vector<ScanResult> parseNmapOutput(const std::string &output, uint16_t port);
bool deriveSubnet(const std::string &ip, const std::string &netmask, std::string &subnet);
bool parseIPv4(const std::string &text, uint32_t &address);
// "192.168.178.0/24", "192.168.178.47/255.255.255.0" or a plain address (assumed /24)
bool parseSubnet(const std::string &text, uint32_t &network, uint8_t &prefix);
std::string formatSubnet(uint32_t network, uint8_t prefix);
// usable host addresses of an address/mask pair in host byte order: network+1 .. broadcast-1,
// capped to 1024 addresses so a mistaken /8 cannot run for hours
bool hostRange(uint32_t address, uint32_t netmask, uint32_t &firstHost, uint32_t &lastHost);
bool nmapAvailable(void);
// Native: first up non-loopback IPv4 interface. ESP32: connected WiFi station.
bool localSubnet(std::string &subnet);
} // namespace NetScan
