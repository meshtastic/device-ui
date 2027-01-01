#pragma once

#include "graphics/model/NodeDirectory.h"
#include <stdint.h>
#include <string>
#include <vector>

// the sort orders of the Meshtastic apps
enum class NodeSort : uint8_t { LastHeard, Name, Distance, Hops, Channel, ViaMqtt, Favorite, Count };

/**
 * What the node list shows: sort order and filters of the Meshtastic apps plus a search text.
 * The own node comes first and is only hidden by the search, "only ignored" and the role filter.
 */
struct NodeListQuery {
    NodeSort sort = NodeSort::LastHeard;
    bool excludeInfrastructure = false;
    bool includeUnknown = true;
    bool hideOffline = false;
    bool onlyDirect = false;
    bool onlyIgnored = false; // ignored nodes are only listed with this filter
    bool onlySigned = false;
    bool onlyEncrypted = false;
    bool excludeMqtt = false;
    bool hideUnheard = false; // not heard with the current LoRa settings
    std::string text;         // matched against names and node id
    uint32_t onlineWindow = 60 * 60 + 60;

    bool isOnline(const NodeSummary &node, uint32_t now, uint32_t ownNode) const;
    bool matches(const NodeSummary &node, uint32_t now, uint32_t ownNode) const;
    // node numbers of all matching nodes in display order
    std::vector<uint32_t> select(const NodeDirectory &nodes, uint32_t now) const;
};

// distance in metres between two positions given in 1e-7 degrees (flat earth)
float nodeDistance(int32_t latitude1, int32_t longitude1, int32_t latitude2, int32_t longitude2);
