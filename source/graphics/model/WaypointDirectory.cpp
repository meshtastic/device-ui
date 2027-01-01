#include "graphics/model/WaypointDirectory.h"
#include <vector>

// senders delete a waypoint with an expiry in the past, often 1
bool WaypointDirectory::isExpired(uint32_t expire, uint32_t now)
{
    return expire && (expire < 1000000 || (now && expire <= now));
}

bool WaypointDirectory::apply(const WaypointInfo &waypoint, uint32_t now)
{
    if (!waypoint.id)
        return false;
    auto it = waypoints.find(waypoint.id);
    if (it != waypoints.end() && it->second.lockedTo && it->second.lockedTo != waypoint.from)
        return false;
    if (isExpired(waypoint.expire, now))
        return remove(waypoint.id);
    bool added = it == waypoints.end();
    waypoints[waypoint.id] = waypoint;
    publisher.publish(added ? ModelChange::Kind::Added : ModelChange::Kind::Updated, waypoint.id);
    return true;
}

bool WaypointDirectory::remove(uint32_t id)
{
    if (!waypoints.erase(id))
        return false;
    publisher.publish(ModelChange::Kind::Removed, id);
    return true;
}

void WaypointDirectory::expire(uint32_t now)
{
    std::vector<uint32_t> expired;
    for (const auto &it : waypoints) {
        if (isExpired(it.second.expire, now))
            expired.push_back(it.first);
    }
    for (uint32_t id : expired)
        remove(id);
}

const WaypointInfo *WaypointDirectory::get(uint32_t id) const
{
    auto it = waypoints.find(id);
    return it == waypoints.end() ? nullptr : &it->second;
}

void WaypointDirectory::forEach(const std::function<void(const WaypointInfo &)> &fn) const
{
    for (const auto &it : waypoints)
        fn(it.second);
}
