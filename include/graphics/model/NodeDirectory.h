#pragma once

#include "graphics/model/Subjects.h"
#include <functional>
#include <map>
#include <stdint.h>

struct NodeSummary {
    uint32_t num = 0;
    uint8_t channel = 0;
    char shortName[5] = {};
    char longName[40] = {};
    uint32_t lastHeard = 0;
    uint8_t role = 0;
    bool hasKey = false;
    bool favorite = false;
    bool ignored = false;
    bool unmessagable = false;
    int32_t rssi = 0;
    float snr = 0.0f;
    int32_t latitude = 0;
    int32_t longitude = 0;
};

/**
 * Known nodes, independent of any widget. Changes are published through
 * `changes()` (Added/Updated/Removed with key = node number); counters are INT subjects.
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

    uint32_t ownNode = 0;
    ChangePublisher &changes(void) { return publisher; }

  private:
    std::map<uint32_t, NodeSummary> nodes;
    ChangePublisher publisher;
};
