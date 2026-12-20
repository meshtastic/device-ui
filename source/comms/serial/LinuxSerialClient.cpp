#ifdef ARCH_PORTDUINO

#include "comms/LinuxSerialClient.h"
#include "linux/LinuxSerial.h"
#include "util/ILog.h"
#include <glob.h>
#include <limits.h>
#include <stdlib.h>
#include <unistd.h>

#ifndef SERIAL_BAUD
#define SERIAL_BAUD 115200
#endif

namespace
{
std::vector<std::string> globVector(const std::string &pattern)
{
    std::vector<std::string> files;
    glob_t glob_result;
    if (glob(pattern.c_str(), GLOB_TILDE, nullptr, &glob_result) == 0) {
        for (size_t i = 0; i < glob_result.gl_pathc; i++) {
            files.push_back(std::string(glob_result.gl_pathv[i]));
        }
    }
    globfree(&glob_result);
    return files;
}
} // namespace

LinuxSerialClient::LinuxSerialClient(const char *tty) : UARTClient("lnxser"), tty(tty ? tty : "") {}

void LinuxSerialClient::init(void)
{
    uint32_t baud = uartBaud ? uartBaud : SERIAL_BAUD;
    ILOG_INFO("LinuxSerialClient::setPath %s with %d baud", tty.c_str(), baud);
    LinuxSerial *serial = new LinuxSerial;
    serial->setPath(tty);
    serial->begin(baud);
    _serial = serial;

    time(&lastReceived);
    SerialClient::init();
}

// --- IConfigurableParams ---

const std::vector<ParamSpec> &LinuxSerialClient::paramSpec(void) const
{
    static const std::vector<ParamSpec> specs = {
        {"usb.tty", "Serial device", ParamType::list, true, ""},
    };
    return specs;
}

bool LinuxSerialClient::setParams(const NVL &params)
{
    for (const auto &p : params) {
        if (p.first == "usb.tty") {
            tty = p.second;
        } else if (p.first == "uart.baud") {
            uartBaud = (uint32_t)strtoul(p.second.c_str(), nullptr, 10);
        }
    }
    return !tty.empty();
}

NVL LinuxSerialClient::getParams(void) const
{
    return {{"usb.tty", tty}, {"uart.baud", std::to_string(uartBaud ? uartBaud : SERIAL_BAUD)}};
}

bool LinuxSerialClient::isAvailable(const char **reason)
{
    (void)reason;
    return true;
}

bool LinuxSerialClient::scanSupported(void)
{
    return true;
}

bool LinuxSerialClient::startScan(void)
{
    return scan.start(ttyScanJob);
}

void LinuxSerialClient::ttyScanJob(std::vector<ScanResult> &results, const std::atomic<bool> &cancel)
{
    // stable names first: udev symlinks survive replugging
    std::vector<std::string> byId = globVector("/dev/serial/by-id/*");
    if (!byId.empty()) {
        for (const auto &link : byId) {
            if (cancel)
                return;
            char resolved[PATH_MAX];
            const char *target = realpath(link.c_str(), resolved);

            ScanResult result;
            result.label = link.substr(link.rfind('/') + 1);
            result.params.push_back({"usb.tty", target ? std::string(target) : link});
            results.push_back(std::move(result));
        }
        return;
    }

    for (const char *pattern : {"/dev/ttyACM*", "/dev/ttyUSB*"}) {
        for (const auto &dev : globVector(pattern)) {
            if (cancel)
                return;
            ScanResult result;
            result.label = dev;
            result.params.push_back({"usb.tty", dev});
            results.push_back(std::move(result));
        }
    }
}

#endif
