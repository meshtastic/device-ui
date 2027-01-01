#include "graphics/model/NodeListQuery.h"
#include "graphics/common/NodeRoles.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <stdio.h>

namespace
{
std::string lower(const char *s)
{
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return out;
}
} // namespace

float nodeDistance(int32_t latitude1, int32_t longitude1, int32_t latitude2, int32_t longitude2)
{
    constexpr float metresPerUnit = 111319.5f * 1e-7f;
    float lat = (latitude1 / 2 + latitude2 / 2) * 1e-7f * 3.14159265f / 180.0f;
    float dy = ((float)latitude2 - (float)latitude1) * metresPerUnit;
    float dx = ((float)longitude2 - (float)longitude1) * metresPerUnit * std::cos(lat);
    return std::sqrt(dx * dx + dy * dy);
}

bool NodeListQuery::isOnline(const NodeSummary &node, uint32_t now, uint32_t ownNode) const
{
    return node.num == ownNode || (node.lastHeard && (node.lastHeard >= now || now - node.lastHeard < onlineWindow));
}

bool NodeListQuery::matches(const NodeSummary &node, uint32_t now, uint32_t ownNode) const
{
    bool own = node.num == ownNode;
    if (node.ignored != onlyIgnored)
        return false;
    if (excludeInfrastructure && (noderole::isInfrastructure(node.role) || node.unmessagable))
        return false;
    if (!own) {
        if (!includeUnknown && !node.hasUser)
            return false;
        if (hideOffline && !isOnline(node, now, ownNode))
            return false;
        if (onlyDirect && (node.hopsAway != 0 || node.viaMqtt))
            return false;
        if (onlySigned && !node.signsPackets)
            return false;
        if (onlyEncrypted && !node.hasKey)
            return false;
        if (excludeMqtt && node.viaMqtt)
            return false;
        if (hideUnheard && !node.heardOnCurrentLora && !node.viaMqtt)
            return false;
    }
    if (text.empty())
        return true;
    std::string needle = lower(text.c_str());
    char id[12];
    snprintf(id, sizeof(id), "!%08x", (unsigned)node.num);
    for (const char *field : {node.longName, node.alias, node.shortName, (const char *)id}) {
        if (lower(field).find(needle) != std::string::npos)
            return true;
    }
    return false;
}

std::vector<uint32_t> NodeListQuery::select(const NodeDirectory &nodes, uint32_t now) const
{
    struct Item {
        uint32_t num;
        uint32_t lastHeard;
        bool own;
        float key;
        std::string name;
    };
    const NodeSummary *self = nodes.get(nodes.ownNode);
    constexpr float last = 1e12f;
    std::vector<Item> items;
    items.reserve(nodes.size());
    nodes.forEach([&](const NodeSummary &n) {
        if (!matches(n, now, nodes.ownNode))
            return;
        Item item{n.num, n.lastHeard, n.num == nodes.ownNode, 0, {}};
        switch (sort) {
        case NodeSort::Name:
            item.name = lower(n.displayName());
            break;
        case NodeSort::Distance:
            item.key = self && self->hasPosition() && n.hasPosition()
                           ? nodeDistance(self->latitude, self->longitude, n.latitude, n.longitude)
                           : last;
            break;
        case NodeSort::Hops:
            item.key = n.hopsAway < 0 ? last : n.hopsAway;
            break;
        case NodeSort::Channel:
            item.key = n.channel;
            break;
        case NodeSort::ViaMqtt:
            item.key = n.viaMqtt;
            break;
        case NodeSort::Favorite:
            item.key = !n.favorite;
            break;
        default:
            break;
        }
        items.push_back(std::move(item));
    });
    std::sort(items.begin(), items.end(), [](const Item &a, const Item &b) {
        if (a.own != b.own)
            return a.own;
        if (a.key != b.key)
            return a.key < b.key;
        if (a.name != b.name)
            return a.name < b.name;
        if (a.lastHeard != b.lastHeard)
            return a.lastHeard > b.lastHeard;
        return a.num < b.num;
    });
    std::vector<uint32_t> result;
    result.reserve(items.size());
    for (const Item &item : items)
        result.push_back(item.num);
    return result;
}
