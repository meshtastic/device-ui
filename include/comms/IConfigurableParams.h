#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

/**
 * @brief Connector parameter description, used to build the connect screen panel
 * without the view knowing anything about concrete client types.
 */
using NVL = std::vector<std::pair<std::string, std::string>>;

enum class ParamType { text, secret, list, integer, boolean };

struct ParamSpec {
    const char *key;
    const char *label;
    ParamType type;
    bool required;
    const char *defaultValue;
    // which connect stage asks for this value (see stageCount())
    uint8_t stage = 0;
    // fixed newline separated options of a `list` parameter, e.g. "15\n16\n43". A list without
    // them is filled by scanResults() instead, so it must not offer options of its own.
    const char *options = nullptr;
};

struct ScanResult {
    std::string label;
    NVL params;
};

/**
 * @brief Parameters a transport client needs before connect(), plus optional
 * background discovery of candidate endpoints.
 *
 * All methods have non-pure defaults so that existing IClientBase implementers
 * keep compiling. Scanning runs on a worker thread owned by the client; results
 * are only ever moved out from the UI thread.
 */
class IConfigurableParams
{
  public:
    virtual ~IConfigurableParams() = default;

    virtual const std::vector<ParamSpec> &paramSpec(void) const
    {
        static const std::vector<ParamSpec> none;
        return none;
    }
    virtual bool setParams(const NVL &params)
    {
        (void)params;
        return false;
    }
    virtual NVL getParams(void) const { return {}; }
    virtual bool isAvailable(const char **reason)
    {
        (void)reason;
        return true;
    }
    // --- optional multi-stage connect ---
    // A transport can need more than one step: WLAN first joins an access point, and only
    // then can the endpoint on that network be discovered and reached. The connect screen
    // shows the parameters of the current stage, runs connect() per stage and scans in
    // between, and hands the client over after the last stage only.
    virtual uint8_t stageCount(void) { return 1; }
    virtual uint8_t stage(void) const { return 0; }
    // move to the next stage after the current one succeeded
    virtual void advanceStage(void) {}
    // label for the connect action of the current stage (nullptr = "Connect")
    virtual const char *stageActionLabel(void) { return nullptr; }

    virtual bool scanSupported(void) { return false; }
    // why scanning is not possible here, shown next to the scan button (nullptr = no reason given)
    virtual const char *scanReason(void) { return nullptr; }
    virtual bool startScan(void) { return false; }
    // The visible fields are a fresh snapshot; discovery must not require a connection host.
    virtual bool startScanWithParams(const NVL &) { return startScan(); }
    virtual const char *scanError(void) const { return nullptr; }
    virtual bool scanRunning(void) { return false; }
    virtual std::vector<ScanResult> scanResults(void) { return {}; }
    virtual void cancelScan(void) {}

  protected:
    IConfigurableParams() = default;
};
