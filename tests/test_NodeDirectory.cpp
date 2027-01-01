/*
 * NodeListQuery (source/graphics/model/NodeListQuery.cpp) decides what the node list shows, NodeDirectory
 * (source/graphics/model/NodeDirectory.cpp) keeps the local display names.
 *
 * The list follows the Meshtastic apps: the own node comes first, ignored nodes are only listed by their own
 * filter, and "infrastructure" means router roles and unmessagable nodes. A display name is local: it has to
 * survive node updates, removal and a reload, and must never replace the node's own name.
 */
#include "graphics/common/NodeRoles.h"
#include "graphics/model/NodeListQuery.h"

#include <doctest/doctest.h>

#include <cstdio>
#include <string>
#include <vector>

namespace
{
constexpr uint32_t own = 0x100, now = 1000000000;
using List = std::vector<uint32_t>;

void ensureLvgl()
{
    if (!lv_is_initialized())
        lv_init();
}

NodeSummary node(uint32_t num, const char *name, uint32_t age)
{
    NodeSummary n;
    n.num = num;
    std::snprintf(n.longName, sizeof(n.longName), "%s", name);
    n.lastHeard = now - age;
    return n;
}

void fill(NodeDirectory &nodes)
{
    ensureLvgl();
    nodes.init();
    nodes.ownNode = own;
    NodeSummary self = node(own, "Self", 5000);
    self.latitude = 480000000;
    self.longitude = 110000000;
    nodes.upsert(self);

    NodeSummary a = node(1, "charlie", 10); // newest, MQTT, channel 2
    a.viaMqtt = true;
    a.channel = 2;
    a.hopsAway = 3;
    nodes.upsert(a);
    NodeSummary b = node(2, "Alpha", 100); // direct, key, signed, near
    b.hopsAway = 0;
    b.hasKey = true;
    b.signsPackets = true;
    b.latitude = 480001000;
    b.longitude = 110000000;
    nodes.upsert(b);
    NodeSummary c = node(3, "bravo", 7200); // offline router, favorite, far
    c.role = noderole::Router;
    c.favorite = true;
    c.channel = 1;
    c.latitude = 481000000;
    c.longitude = 110000000;
    nodes.upsert(c);
    NodeSummary d = node(4, "delta", 200); // ignored
    d.ignored = true;
    nodes.upsert(d);
    NodeSummary e = node(5, "Meshtastic 0005", 300); // no user info, not heard on the current settings
    e.hasUser = false;
    e.heardOnCurrentLora = false;
    nodes.upsert(e);
}
} // namespace

TEST_CASE("node list sorts like the Meshtastic apps with the own node first")
{
    NodeDirectory nodes;
    fill(nodes);
    NodeListQuery query;
    CHECK(query.select(nodes, now) == List{own, 1, 2, 5, 3});
    query.sort = NodeSort::Name;
    CHECK(query.select(nodes, now) == List{own, 2, 3, 1, 5});
    query.sort = NodeSort::Distance; // unknown positions go last
    CHECK(query.select(nodes, now) == List{own, 2, 3, 1, 5});
    query.sort = NodeSort::Hops; // unknown hops go last
    CHECK(query.select(nodes, now) == List{own, 2, 1, 5, 3});
    query.sort = NodeSort::Channel;
    CHECK(query.select(nodes, now) == List{own, 2, 5, 3, 1});
    query.sort = NodeSort::ViaMqtt;
    CHECK(query.select(nodes, now) == List{own, 2, 5, 3, 1});
    query.sort = NodeSort::Favorite;
    CHECK(query.select(nodes, now) == List{own, 3, 1, 2, 5});
}

TEST_CASE("node list filters")
{
    NodeDirectory nodes;
    fill(nodes);
    auto with = [&nodes](bool NodeListQuery::*flag, bool value = true) {
        NodeListQuery query;
        query.*flag = value;
        return query.select(nodes, now);
    };
    CHECK(with(&NodeListQuery::onlyIgnored) == List{4});
    CHECK(with(&NodeListQuery::excludeInfrastructure) == List{own, 1, 2, 5});
    CHECK(with(&NodeListQuery::includeUnknown, false) == List{own, 1, 2, 3});
    CHECK(with(&NodeListQuery::hideOffline) == List{own, 1, 2, 5});
    CHECK(with(&NodeListQuery::onlyDirect) == List{own, 2});
    CHECK(with(&NodeListQuery::onlySigned) == List{own, 2});
    CHECK(with(&NodeListQuery::onlyEncrypted) == List{own, 2});
    CHECK(with(&NodeListQuery::excludeMqtt) == List{own, 2, 5, 3});
    CHECK(with(&NodeListQuery::hideUnheard) == List{own, 1, 2, 3});
}

TEST_CASE("node search matches names, display names and node ids")
{
    NodeDirectory nodes;
    fill(nodes);
    nodes.setAlias(3, "Roof antenna");
    NodeListQuery query;
    query.text = "ALPH";
    CHECK(query.select(nodes, now) == List{2});
    query.text = "roof";
    CHECK(query.select(nodes, now) == List{3});
    query.text = "bravo"; // the node's own name still finds it
    CHECK(query.select(nodes, now) == List{3});
    query.text = "!00000005";
    CHECK(query.select(nodes, now) == List{5});
}

TEST_CASE("display names are local and survive updates, removal and a reload")
{
    NodeDirectory nodes;
    fill(nodes);
    nodes.setAlias(2, "  My friend \n");
    CHECK(std::string(nodes.get(2)->displayName()) == "My friend");
    CHECK(std::string(nodes.get(2)->longName) == "Alpha");

    nodes.upsert(node(2, "Alpha renamed", 1));
    CHECK(std::string(nodes.get(2)->displayName()) == "My friend");
    nodes.remove(2);
    nodes.upsert(node(2, "Alpha", 1));
    CHECK(std::string(nodes.get(2)->displayName()) == "My friend");

    NodeDirectory reloaded;
    reloaded.init();
    reloaded.loadAliases(nodes.serializeAliases() + "garbage\n");
    reloaded.upsert(node(2, "Alpha", 1));
    CHECK(std::string(reloaded.get(2)->displayName()) == "My friend");
    CHECK(reloaded.aliases().size() == 1);

    reloaded.setAlias(2, "");
    CHECK(std::string(reloaded.get(2)->displayName()) == "Alpha");
    CHECK(reloaded.serializeAliases().empty());
}

TEST_CASE("a long display name is cut between UTF-8 characters")
{
    NodeDirectory nodes;
    fill(nodes);
    std::string name;
    for (int i = 0; i < 30; i++)
        name += "\xC3\xA4"; // 'ä'
    nodes.setAlias(2, name.c_str());
    std::string stored = nodes.get(2)->alias;
    CHECK(stored.size() == 38);
    CHECK(name.compare(0, stored.size(), stored) == 0);
}
