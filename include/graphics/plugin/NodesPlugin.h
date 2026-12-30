#pragma once

#include "graphics/model/NodeDirectory.h"
#include "graphics/plugin/GfxPlugin.h"
#include <unordered_map>

/**
 * Nodes - one "node_entry" row per NodeDirectory entry, kept in sync through
 * the store's change events. Activating a row opens the direct chat with that node.
 */
class NodesPlugin : public GfxPlugin
{
  public:
    explicit NodesPlugin(NodeDirectory &store) : GfxPlugin(Route::Nodes, "Nodes"), store(store) {}

  protected:
    const char *const *slotNames(size_t &count) const override;
    void onAttach(void) override;
    void onDetach(void) override;

  private:
    void addOrUpdateRow(const NodeSummary &entry);
    void removeRow(uint32_t num);

    NodeDirectory &store;
    std::unordered_map<uint32_t, lv_obj_t *> rows;
};
