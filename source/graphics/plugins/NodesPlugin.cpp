#include "graphics/plugin/NodesPlugin.h"
#include "graphics/model/UIModel.h"
#include <stdio.h>

static void setChildText(lv_obj_t *root, const char *name, const char *text)
{
    if (lv_obj_t *lbl = root ? lv_obj_find_by_name(root, name) : nullptr)
        lv_label_set_text(lbl, text);
}

enum class NodesSlot : size_t { Back = 0, Online, Panel, OwnRow, Count };
static const char *const nodesSlots[] = {"back_button|top_nodes_back_button", "nodes_online_label|top_nodes_online_label",
                                         "nodes_panel", "node_button"};
static_assert(sizeof(nodesSlots) / sizeof(nodesSlots[0]) == static_cast<size_t>(NodesSlot::Count), "slot table");

const char *const *NodesPlugin::slotNames(size_t &count) const
{
    count = static_cast<size_t>(NodesSlot::Count);
    return nodesSlots;
}

void NodesPlugin::onAttach(void)
{
    onActivate(slot(NodesSlot::Back), Intent::back());
    if (model)
        bindText(slot(NodesSlot::Online), model->nodesText.subject());
    // EEZ layouts carry a static template row; all rows are generated from the store instead
    if (lv_obj_t *tmpl = slot(NodesSlot::OwnRow))
        lv_obj_set_hidden(tmpl, true);
    if (!slot(NodesSlot::Panel))
        return;
    store.forEach([this](const NodeSummary &e) { addOrUpdateRow(e); });
    observe(store.changes(), [this](const ModelChange &c) {
        if (c.kind == ModelChange::Kind::Removed) {
            removeRow(c.key);
        } else if (const NodeSummary *e = store.get(c.key)) {
            addOrUpdateRow(*e);
        }
    });
}

void NodesPlugin::onDetach(void)
{
    rows.clear();
}

void NodesPlugin::addOrUpdateRow(const NodeSummary &e)
{
    lv_obj_t *row;
    auto it = rows.find(e.num);
    if (it == rows.end()) {
        GroupScope scope(group);
        row = layout->createWidget("node_entry", slot(NodesSlot::Panel));
        if (!row)
            return;
        rows[e.num] = row;
        onActivate(row, Intent::openChat(e.num, e.channel));
    } else {
        row = it->second;
    }
    char shortName[16];
    snprintf(shortName, sizeof(shortName), "%d %s", (int)e.channel, e.shortName);
    setChildText(row, "short_name", shortName);
    setChildText(row, "long_name", e.longName);
}

void NodesPlugin::removeRow(uint32_t num)
{
    auto it = rows.find(num);
    if (it == rows.end())
        return;
    lv_obj_delete(it->second);
    rows.erase(it);
}
