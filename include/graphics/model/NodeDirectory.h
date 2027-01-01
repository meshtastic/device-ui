#pragma once

#include "graphics/model/Subjects.h"
#include <functional>
#include <map>
#include <stdint.h>
#include <string>

struct NodeSummary {
    uint32_t num = 0;
    uint8_t channel = 0;
    char shortName[5] = {};
    char longName[40] = {};
    char alias[40] = {}; // local display name, never sent
    char userId[16] = {};
    uint32_t lastHeard = 0;
    uint8_t role = 0;
    uint16_t hwModel = 0;
    bool hasUser = true; // false while only packets of the node were seen
    bool hasKey = false;
    uint8_t publicKey[32] = {};
    bool favorite = false;
    bool ignored = false;
    bool unmessagable = false;
    bool viaMqtt = false;
    bool keyVerified = false;
    bool signsPackets = false;
    bool licensed = false;
    bool heardOnCurrentLora = true;
    int8_t hopsAway = -1; // -1 unknown
    int32_t rssi = 0;
    float snr = 0.0f;
    int32_t latitude = 0;
    int32_t longitude = 0;
    int32_t altitude = 0;
    uint8_t precisionBits = 0; // valid bits of latitude/longitude, 0 or 32 = exact
    uint32_t batteryLevel = 0; // percent, above 100 = externally powered
    float voltage = 0.0f;      // 0 unknown

    const char *displayName(void) const { return alias[0] ? alias : longName; }
    bool hasPosition(void) const { return latitude || longitude; }
};

/**
 * Known nodes, independent of any widget. Changes are published through
 * `changes()` (Added/Updated/Removed with key = node number); counters are INT subjects.
 * Local display names (aliases) are kept apart, so they survive a node being removed and heard again.
 */
class NodeDirectory
{
  public:
    void init(void);

    // returns true if the node was newly added
    bool upsert(const NodeSummary &entry);
    // mutate an existing entry in place; returns false if unknown
    bool update(uint32_t num, const std::function<void(NodeSummary &)> &fn);
    bool remove(uint32_t num);

    const NodeSummary *get(uint32_t num) const;
    bool contains(uint32_t num) const { return nodes.find(num) != nodes.end(); }
    size_t size(void) const { return nodes.size(); }
    // ordered by node number for stable iteration; own node first
    void forEach(const std::function<void(const NodeSummary &)> &fn) const;

    // local display name of a node; an empty name restores the node's own
    void setAlias(uint32_t num, const char *name);
    const std::map<uint32_t, std::string> &aliases(void) const { return names; }
    // "<hex node number> <name>" per line, as persisted by the view
    std::string serializeAliases(void) const;
    void loadAliases(const std::string &text);

    uint32_t ownNode = 0;
    ChangePublisher &changes(void) { return publisher; }

  private:
    void applyAlias(NodeSummary &entry) const;

    std::map<uint32_t, NodeSummary> nodes;
    std::map<uint32_t, std::string> names;
    ChangePublisher publisher;
};
