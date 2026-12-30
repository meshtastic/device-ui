#include "graphics/model/NodeDirectory.h"

void NodeDirectory::init(void)
{
    publisher.init();
}

bool NodeDirectory::upsert(const NodeSummary &entry)
{
    auto it = nodes.find(entry.num);
    bool added = it == nodes.end();
    nodes[entry.num] = entry;
    publisher.publish(added ? ModelChange::Kind::Added : ModelChange::Kind::Updated, entry.num);
    return added;
}

bool NodeDirectory::update(uint32_t num, const std::function<void(NodeSummary &)> &fn)
{
    auto it = nodes.find(num);
    if (it == nodes.end())
        return false;
    fn(it->second);
    publisher.publish(ModelChange::Kind::Updated, num);
    return true;
}

bool NodeDirectory::remove(uint32_t num)
{
    if (nodes.erase(num) == 0)
        return false;
    publisher.publish(ModelChange::Kind::Removed, num);
    return true;
}

const NodeSummary *NodeDirectory::get(uint32_t num) const
{
    auto it = nodes.find(num);
    return it == nodes.end() ? nullptr : &it->second;
}

void NodeDirectory::forEach(const std::function<void(const NodeSummary &)> &fn) const
{
    auto own = nodes.find(ownNode);
    if (own != nodes.end())
        fn(own->second);
    for (const auto &it : nodes) {
        if (it.first != ownNode)
            fn(it.second);
    }
}
