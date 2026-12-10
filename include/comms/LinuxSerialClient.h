#pragma once

#include "comms/UARTClient.h"
#include <string>

class LinuxSerialClient : public UARTClient
{
  public:
    LinuxSerialClient(const char *tty = "");
    void init(void) override;

    // --- IConfigurableParams ---
    const std::vector<ParamSpec> &paramSpec(void) const override;
    bool setParams(const NVL &params) override;
    NVL getParams(void) const override;
    bool isAvailable(const char **reason) override;
    bool scanSupported(void) override;
    bool startScan(void) override;

    virtual ~LinuxSerialClient() {}

  protected:
    static void ttyScanJob(std::vector<ScanResult> &results, const std::atomic<bool> &cancel);

    std::string tty;
};
