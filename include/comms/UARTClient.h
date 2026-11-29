#pragma once

#include "HardwareSerial.h"
#include "comms/ScanWorker.h"
#include "comms/SerialClient.h"
#include <time.h>

class UARTClient : public SerialClient
{
  public:
    UARTClient(const char *name = "uart");
    void init(void) override;
    bool connect(void) override;
    bool disconnect(void) override;
    bool isConnected(void) override;
    meshtastic_FromRadio receive(void) override;
    virtual ~UARTClient();

    // --- IConfigurableParams ---
    const std::vector<ParamSpec> &paramSpec(void) const override;
    bool setParams(const NVL &params) override;
    NVL getParams(void) const override;
    bool isAvailable(const char **reason) override;
    bool scanSupported(void) override;
    bool startScan(void) override;
    bool scanRunning(void) override;
    std::vector<ScanResult> scanResults(void) override;
    void cancelScan(void) override;

  protected:
    // built-in endpoint list of this platform (UART ports on ESP32)
    static void scanJob(std::vector<ScanResult> &results, const std::atomic<bool> &cancel);

    int uartPort = -1;     // UART index, -1 keeps the compile-time selection
    uint32_t uartBaud = 0; // 0 keeps the SERIAL_BAUD default
    // GPIOs of the connector, -1 keeps SERIAL_RX/SERIAL_TX (or the board's default RX/TX)
    int uartRx = -1;
    int uartTx = -1;
    ScanWorker scan;

    // low-level send method to write the buffer to serial
    bool send(const uint8_t *buf, size_t len) override;

    // low-level receive method, periodically being called via thread
    size_t receive(uint8_t *buf, size_t space_left) override;

    bool isActive;
    HardwareSerial *_serial;
    time_t lastReceived;
};