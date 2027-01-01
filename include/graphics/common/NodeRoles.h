#pragma once

#include <stdint.h>

// values of meshtastic_Config_DeviceConfig_Role, for code that does not include the protobufs
namespace noderole
{
enum : uint8_t {
    Client = 0,
    ClientMute = 1,
    Router = 2,
    RouterClient = 3,
    Repeater = 4,
    Tracker = 5,
    Sensor = 6,
    Tak = 7,
    ClientHidden = 8,
    LostAndFound = 9,
    TakTracker = 10,
    RouterLate = 11,
    ClientBase = 12,
};

inline const char *name(uint8_t role)
{
    static const char *const names[] = {"Client",      "Client Mute", "Router",     "Router Client", "Repeater",
                                        "Tracker",     "Sensor",      "TAK",        "Client Hidden", "Lost & Found",
                                        "TAK Tracker", "Router Late", "Client Base"};
    return role < sizeof(names) / sizeof(names[0]) ? names[role] : "?";
}

// roles that do not accept direct messages unless the node says otherwise (as in the Meshtastic apps)
inline bool isUnmessagable(uint8_t role)
{
    return role == Router || role == Repeater || role == RouterLate || role == Sensor || role == Tracker || role == TakTracker;
}

inline bool isInfrastructure(uint8_t role)
{
    return role == Router || role == Repeater || role == RouterLate || role == ClientBase;
}
} // namespace noderole
