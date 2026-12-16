#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

/**
 * Bounded per-sender packet counters for the statistics view.
 *
 * Capacity is reserved once so steady-state updates, pruning on node
 * eviction, and capacity-bounded replacements reuse existing storage
 * instead of accumulating small per-node heap allocations.
 */
class PacketStatistics
{
  public:
    enum class Category : uint8_t {
        Telemetry,
        Position,
        NodeInfo,
        TraceRoute,
        Text,
        NeighborInfo,
        AdminOnly,
    };

    struct Entry {
        uint32_t id = 0;
        uint16_t row = 0; // 1-based visible table row, or 0 when not mapped to a row
        uint16_t tel = 0;
        uint16_t pos = 0;
        uint16_t inf = 0;
        uint16_t trc = 0;
        uint16_t txt = 0;
        uint16_t nbr = 0;
        uint32_t sum = 0;
    };

    explicit PacketStatistics(size_t maxEntries = 250) : maxEntries_(maxEntries) {}

    bool record(uint32_t nodeId, Category category)
    {
        if (nodeId == 0 || maxEntries_ == 0) {
            return false;
        }

        ensureReserved();

        auto it = findEntry(nodeId);
        if (it == entries_.end()) {
            if (entries_.size() >= maxEntries_) {
                // Keep capacity fixed at maxEntries_ by dropping the lowest-ranked sender.
                entries_.pop_back();
            }
            Entry created;
            created.id = nodeId;
            created.sum = 1;
            incrementCategory(created, category);
            // Existing entries all have sum >= 1, so sum == 1 is already in stable descending order.
            entries_.push_back(created);
        } else {
            incrementCategory(*it, category);
            it->sum += 1;
            // Reposition only the incremented entry without temporary sort buffer allocations.
            auto target =
                std::upper_bound(entries_.begin(), it, it->sum, [](uint32_t sum, const Entry &entry) { return sum > entry.sum; });
            if (target != it) {
                std::rotate(target, it, it + 1);
            }
        }
        return true;
    }

    bool prune(uint32_t nodeId)
    {
        auto it = findEntry(nodeId);
        if (it == entries_.end()) {
            return false;
        }
        entries_.erase(it);
        return true;
    }

    void clear()
    {
        // Retain allocated storage across clears so later traffic avoids reallocations.
        entries_.clear();
    }

    const Entry *find(uint32_t nodeId) const
    {
        auto it = std::find_if(entries_.begin(), entries_.end(), [nodeId](const Entry &entry) { return entry.id == nodeId; });
        return it == entries_.end() ? nullptr : &(*it);
    }

    std::vector<Entry> &entries() { return entries_; }
    const std::vector<Entry> &entries() const { return entries_; }
    size_t size() const { return entries_.size(); }
    size_t capacity() const { return entries_.capacity(); }
    size_t maxEntries() const { return maxEntries_; }

  private:
    void ensureReserved()
    {
        if (entries_.capacity() < maxEntries_) {
            entries_.reserve(maxEntries_);
        }
    }

    std::vector<Entry>::iterator findEntry(uint32_t nodeId)
    {
        return std::find_if(entries_.begin(), entries_.end(), [nodeId](const Entry &entry) { return entry.id == nodeId; });
    }

    static void incrementCategory(Entry &entry, Category category)
    {
        switch (category) {
        case Category::Telemetry:
            entry.tel++;
            break;
        case Category::Position:
            entry.pos++;
            break;
        case Category::NodeInfo:
            entry.inf++;
            break;
        case Category::TraceRoute:
            entry.trc++;
            break;
        case Category::Text:
            entry.txt++;
            break;
        case Category::NeighborInfo:
            entry.nbr++;
            break;
        case Category::AdminOnly:
            break;
        }
    }

    size_t maxEntries_;
    std::vector<Entry> entries_;
};
