#pragma once

#include "comms/IClientBase.h"
#include <string>
#include <vector>

/**
 * @brief The single place where connector kinds are mapped to client types.
 *
 * Availability is decided here without instantiating a client, so the picker can
 * grey out a kind whose class body does not even exist on this platform
 * (BluetoothClient is only defined under ARCH_ESP32, LinuxSerialClient only under
 * ARCH_PORTDUINO). The matrix matches docs/connect-screen-design.md.
 */
namespace ConnectorFactory
{
struct Info
{
    const char *kind;
    const char *label;
    IClientBase *(*create)(void);
    bool (*available)(const char **reason);
};

// fixed order, matching the generated 5-button grid
const std::vector<Info> &connectors(void);

const Info *find(const std::string &kind);

bool isAvailable(const std::string &kind, const char **reason);

// nullptr if the kind is unknown or not compiled in for this platform
IClientBase *create(const std::string &kind);
} // namespace ConnectorFactory
