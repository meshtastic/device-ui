#include "graphics/model/NodeDirectory.h"
#include <stdio.h>
#include <stdlib.h>

void NodeDirectory::init(void)
{
    publisher.init();
}

bool NodeDirectory::upsert(const NodeSummary &entry)
{
    auto it = nodes.find(entry.num);
    bool added = it == nodes.end();
    NodeSummary &stored = nodes[entry.num];
    stored = entry;
    applyAlias(stored);
    publisher.publish(added ? ModelChange::Kind::Added : ModelChange::Kind::Updated, entry.num);
    return added;
}

void NodeDirectory::applyAlias(NodeSummary &entry) const
{
    auto it = names.find(entry.num);
    snprintf(entry.alias, sizeof(entry.alias), "%s", it == names.end() ? "" : it->second.c_str());
}

void NodeDirectory::setAlias(uint32_t num, const char *name)
{
    std::string text = name ? name : "";
    for (char &c : text) {
        if (c == '\n' || c == '\r')
            c = ' ';
    }
    text.erase(text.find_last_not_of(' ') + 1);
    text.erase(0, text.find_first_not_of(' '));
    // cut at a UTF-8 character boundary
    constexpr size_t maxLen = sizeof(NodeSummary::alias) - 1;
    if (text.size() > maxLen) {
        size_t len = maxLen;
        while (len && (text[len] & 0xC0) == 0x80)
            len--;
        text.resize(len);
    }
    if (text.empty())
        names.erase(num);
    else
        names[num] = text;
    auto it = nodes.find(num);
    if (it == nodes.end())
        return;
    applyAlias(it->second);
    publisher.publish(ModelChange::Kind::Updated, num);
}

std::string NodeDirectory::serializeAliases(void) const
{
    std::string text;
    char num[12];
    for (const auto &it : names) {
        snprintf(num, sizeof(num), "%08x ", (unsigned)it.first);
        text += num + it.second + '\n';
    }
    return text;
}

void NodeDirectory::loadAliases(const std::string &text)
{
    for (size_t start = 0; start < text.size();) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos)
            end = text.size();
        std::string line = text.substr(start, end - start);
        start = end + 1;
        char *rest = nullptr;
        uint32_t num = (uint32_t)strtoul(line.c_str(), &rest, 16);
        if (num && rest && *rest == ' ')
            setAlias(num, rest + 1);
    }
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
