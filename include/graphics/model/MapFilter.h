#pragma once

#include "graphics/model/NodeDirectory.h"
#include <stdint.h>

/**
 * What the mesh map shows. The own node is always shown, ignored nodes never.
 */
struct MapFilter {
    // "last heard within" choices in seconds, 0 = any
    static constexpr uint32_t heardWindows[] = {0, 3600, 8 * 3600, 24 * 3600, 48 * 3600};
    static constexpr uint8_t heardSteps = sizeof(heardWindows) / sizeof(heardWindows[0]);

    bool onlyFavorites = false;
    bool showWaypoints = true;
    bool showPrecision = true;
    bool showGeofences = true;
    bool hideOffline = false;
    bool onlyDirect = false;
    bool onlySigned = false;
    bool onlyEncrypted = false;
    bool excludeMqtt = false;
    uint8_t heardStep = 0; // index into heardWindows
    uint16_t roles = 0;    // bit per role to show, 0 = all

    bool matches(const NodeSummary &node, uint32_t now, uint32_t ownNode) const;
    bool isDefault(void) const;
};
