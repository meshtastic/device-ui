#pragma once

#include "Client.h"
#include "comms/ScanWorker.h"
#include "comms/SerialClient.h"
#include "util/SharedQueue.h"
#include <stdint.h>
#include <string>

#ifndef SERVER_PORT
#define SERVER_PORT 4403
#endif

class EthClient : public SerialClient
{
  public:
    EthClient(const char *serverName = "localhost", uint16_t port = SERVER_PORT);
    void init(void) override;
    bool connect(void) override;
    bool disconnect(void) override;
    bool isConnected(void) override;
    //    bool send(meshtastic_ToRadio &&to) override;
    meshtastic_FromRadio receive(void) override;
    virtual ~EthClient();

    // --- IConfigurableParams ---
    const std::vector<ParamSpec> &paramSpec(void) const override;
    bool setParams(const NVL &params) override;
    NVL getParams(void) const override;
    bool isAvailable(const char **reason) override;
    bool scanSupported(void) override;
    const char *scanReason(void) override;
    bool startScan(void) override;
    bool startScanWithParams(const NVL &params) override;
    const char *scanError(void) const override { return scanFailure.load(); }
    bool scanRunning(void) override;
    std::vector<ScanResult> scanResults(void) override;
    void cancelScan(void) override;

    static std::string defaultHost(void);

  protected:
    // low-level send method to write the encoded buffer to ethernet
    bool send(const uint8_t *buf, size_t len) override;

    // low-level receive method, periodically being called via thread
    size_t receive(uint8_t *buf, size_t space_left) override;

    const char *scanJob(std::string target, uint16_t port, std::vector<ScanResult> &results, const std::atomic<bool> &cancel);

    Client *client;
    uint8_t mac[6];
    IPAddress localIP;
    IPAddress serverIP;
    std::string server;
    std::string subnet;
    uint16_t serverPort;
    std::atomic<const char *> scanFailure{nullptr};
    ScanWorker scan;
};
