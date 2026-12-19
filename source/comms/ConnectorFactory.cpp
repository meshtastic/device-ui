#if defined(ARCH_PORTDUINO) || defined(STANDALONE_UI)

#include "comms/ConnectorFactory.h"
#include "comms/BluetoothClient.h"
#include "comms/EthClient.h"
#include "comms/LinuxSerialClient.h"
#include "comms/UARTClient.h"
#include "comms/WLANClient.h"

namespace
{
#if defined(ARCH_ESP32)
IClientBase *createBt(void)
{
    return new BluetoothClient();
}
#else
IClientBase *createBt(void)
{
    return nullptr; // BluetoothClient is only implemented under ARCH_ESP32
}
#endif

#if defined(ARCH_PORTDUINO)
IClientBase *createUsb(void)
{
    return new LinuxSerialClient();
}
#else
IClientBase *createUsb(void)
{
    return nullptr; // LinuxSerialClient is only implemented under ARCH_PORTDUINO
}
#endif

// WiFi and UART only reach a radio/UART peripheral on the ESP32 targets: the
// classes do compile everywhere, but a client that can never connect is worse
// than none, so the create functions follow the availability matrix.
#if defined(ARCH_ESP32)
IClientBase *createWifi(void)
{
    return new WLANClient();
}

IClientBase *createUart(void)
{
    return new UARTClient();
}
#else
IClientBase *createWifi(void)
{
    return nullptr;
}

IClientBase *createUart(void)
{
    return nullptr;
}
#endif

IClientBase *createNet(void)
{
    std::string host = EthClient::defaultHost();
    return new EthClient(host.c_str());
}

bool wifiAvailable(const char **reason)
{
#if defined(ARCH_ESP32)
    (void)reason;
    return true;
#else
    if (reason)
        *reason = "no WiFi radio on this platform";
    return false;
#endif
}

bool btAvailable(const char **reason)
{
#if defined(ARCH_ESP32)
    (void)reason;
    return true;
#else
    if (reason)
        *reason = "no BLE stack on this platform";
    return false;
#endif
}

bool uartAvailable(const char **reason)
{
#if defined(ARCH_ESP32)
    (void)reason;
    return true;
#else
    if (reason)
        *reason = "no UART transport on this platform";
    return false;
#endif
}

bool usbAvailable(const char **reason)
{
#if defined(ARCH_PORTDUINO)
    (void)reason;
    return true;
#else
    if (reason)
        *reason = "no /dev serial devices";
    return false;
#endif
}

bool netAvailable(const char **reason)
{
    (void)reason;
    return true;
}
} // namespace

namespace ConnectorFactory
{
const std::vector<Info> &connectors(void)
{
    // order mirrors connect_{wifi,bluetooth,serial,usb,network}_button
    static const std::vector<Info> table = {
        {"wifi", "WiFi", createWifi, wifiAvailable}, {"bt", "Bluetooth", createBt, btAvailable},
        {"uart", "UART", createUart, uartAvailable}, {"usb", "USB", createUsb, usbAvailable},
        {"net", "Network", createNet, netAvailable},
    };
    return table;
}

const Info *find(const std::string &kind)
{
    for (const auto &info : connectors()) {
        if (kind == info.kind) {
            return &info;
        }
    }
    return nullptr;
}

bool isAvailable(const std::string &kind, const char **reason)
{
    const Info *info = find(kind);
    if (!info) {
        if (reason)
            *reason = "unknown connector";
        return false;
    }
    return info->available(reason);
}

IClientBase *create(const std::string &kind)
{
    const Info *info = find(kind);
    if (!info) {
        return nullptr;
    }
    return info->create();
}
} // namespace ConnectorFactory

#endif