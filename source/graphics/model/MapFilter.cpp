#include "graphics/model/MapFilter.h"
#include "graphics/model/NodeListQuery.h"

bool MapFilter::matches(const NodeSummary &node, uint32_t now, uint32_t ownNode) const
{
    if (node.num == ownNode)
        return true;

    NodeListQuery query;
    query.hideOffline = hideOffline;
    query.onlyDirect = onlyDirect;
    query.onlySigned = onlySigned;
    query.onlyEncrypted = onlyEncrypted;
    query.excludeMqtt = excludeMqtt;
    if (!query.matches(node, now, ownNode))
        return false;

    if (onlyFavorites && !node.favorite)
        return false;
    if (roles && (node.role >= 16 || !(roles & (1u << node.role))))
        return false;
    uint32_t window = heardStep < heardSteps ? heardWindows[heardStep] : 0;
    if (window && (!node.lastHeard || (node.lastHeard < now && now - node.lastHeard > window)))
        return false;
    return true;
}

bool MapFilter::isDefault(void) const
{
    const MapFilter d;
    return onlyFavorites == d.onlyFavorites && showWaypoints == d.showWaypoints && showPrecision == d.showPrecision &&
           showGeofences == d.showGeofences && hideOffline == d.hideOffline && onlyDirect == d.onlyDirect &&
           onlySigned == d.onlySigned && onlyEncrypted == d.onlyEncrypted && excludeMqtt == d.excludeMqtt &&
           heardStep == d.heardStep && roles == d.roles;
}
