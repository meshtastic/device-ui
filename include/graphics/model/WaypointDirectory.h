#pragma once

#include "graphics/model/Subjects.h"
#include <functional>
#include <map>
#include <stdint.h>

// a waypoint as received from the mesh, coordinates in 1e-7 degrees
struct WaypointInfo {
    uint32_t id = 0;
    uint32_t from = 0;
    uint32_t expire = 0;   // epoch, 0 = never
    uint32_t lockedTo = 0; // only this node may change it, 0 = anyone
    uint32_t icon = 0;     // emoji code point, 0 = none
    int32_t latitude = 0;
    int32_t longitude = 0;
    char name[31] = {};
    char description[101] = {};
    uint32_t geofenceRadius = 0; // meters, 0 = no circle
    bool hasBox = false;
    int32_t west = 0, south = 0, east = 0, north = 0;
};

/**
 * Waypoints and their geofences. Changes are published through `changes()` with key = waypoint id.
 */
class WaypointDirectory
{
  public:
    void init(void) { publisher.init(); }

    // add, replace or (expired) remove a waypoint; now = 0 while the time is unknown.
    // false if nothing changed, e.g. a locked waypoint changed by another node
    bool apply(const WaypointInfo &waypoint, uint32_t now);
    bool remove(uint32_t id);
    // remove all waypoints expired at `now`
    void expire(uint32_t now);

    const WaypointInfo *get(uint32_t id) const;
    size_t size(void) const { return waypoints.size(); }
    void forEach(const std::function<void(const WaypointInfo &)> &fn) const;
    ChangePublisher &changes(void) { return publisher; }

  private:
    static bool isExpired(uint32_t expire, uint32_t now);

    std::map<uint32_t, WaypointInfo> waypoints;
    ChangePublisher publisher;
};
