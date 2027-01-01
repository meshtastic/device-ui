#pragma once

#include "graphics/model/NodeDirectory.h"
#include "graphics/model/NodeListQuery.h"
#include "graphics/model/TraceRouteModel.h"
#include "graphics/plugin/GfxPlugin.h"
#include "graphics/plugin/VirtualList.h"
#include <functional>
#include <time.h>

/**
 * Nodes - the NodeDirectory as a virtualized list of "node_entry" cards, sorted and filtered by a NodeListQuery.
 *
 * Layouts with "node_details" show the selected node beside the list, others open its direct chat. The optional
 * components "node_menu" (long press), "node_filter", "node_rename", "node_confirm", "node_trace" with
 * "trace_hop", "node_qr" and "virtual_keyboard" add the respective functions.
 */
class NodesPlugin : public GfxPlugin
{
  public:
    NodesPlugin(NodeDirectory &store, TraceRouteModel &trace) : GfxPlugin(Route::Nodes, "Nodes"), store(store), trace(trace) {}

    // whether text can be typed without the on-screen keyboard
    void setPhysicalKeyboard(std::function<bool()> fn) { physicalKeyboard = std::move(fn); }

    // navigation argument: node to select, 0 keeps the selection
    void setArgs(uint32_t node, uint32_t) override
    {
        if (node) {
            selected = node;
            scrollToSelected = true;
        }
    }
    void onShow(void) override;
    void task_handler(time_t now) override;

  protected:
    const char *const *slotNames(size_t &count) const override;
    void onAttach(void) override;
    void onDetach(void) override;
    lv_obj_t *defaultFocus(void) override;

  private:
    enum class Overlay : uint8_t { None, Menu, Filter, Rename, Confirm, Trace, Share };
    // order of the context menu entries
    enum class MenuItem : uint8_t { Favorite, Message, Rename, Trace, Ignore, Remove, Count };

    void attachDetails(void);
    lv_obj_t *createRow(lv_obj_t *parent);
    void bindRow(lv_obj_t *row, uint32_t num);
    void activate(uint32_t num);
    void select(uint32_t num);
    void updateDetails(void);

    void rebuild(void);
    void scheduleRebuild(void);
    void applyQuery(void);
    void updateFilterButton(void);
    void onNodeChange(const ModelChange &change);

    lv_obj_t *openOverlay(Overlay kind, const char *component, uint32_t num = 0);
    void focusOverlay(const char *name);
    void closeOverlay(void);
    void openMenu(uint32_t num, lv_obj_t *anchor);
    void onMenu(MenuItem item);
    void openFilter(void);
    void toggleFilter(size_t option);
    void updateFilterMarks(void);
    void openRename(uint32_t num);
    void saveRename(void);
    void openConfirm(uint32_t num);
    void openTrace(uint32_t num);
    void updateTrace(void);
    void openShare(uint32_t num);

    void openKeyboard(lv_obj_t *panel, lv_obj_t *input);
    void closeKeyboard(void);
    void goBack(void);

    static void rowEvent(lv_event_t *e);
    static void searchEvent(lv_event_t *e);
    static void keyEvent(lv_event_t *e);

    NodeDirectory &store;
    TraceRouteModel &trace;
    std::function<bool()> physicalKeyboard;

    // kept while the screen is deleted
    NodeListQuery query;
    uint32_t selected = 0;
    bool scrollToSelected = false;

    VirtualList list;
    lv_timer_t *rebuildTimer = nullptr;
    lv_obj_t *overlay = nullptr;
    Overlay overlayKind = Overlay::None;
    uint32_t overlayNode = 0;
    lv_obj_t *focusBeforeOverlay = nullptr;
    lv_obj_t *keyboard = nullptr;
    bool longPressed = false; // the click that ends a long press is ignored
    time_t lastRefresh = 0;
};
