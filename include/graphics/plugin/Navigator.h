#pragma once

#include "graphics/plugin/GfxPlugin.h"
#include "lvgl.h"
#include <array>
#include <stdint.h>

/**
 * Navigator - owns the screen stack.
 *
 * push() creates a route's screen on first use: it gives the plugin a fresh
 * input group, makes it the default group while the layout assembles the screen
 * (so every focusable widget the layout creates joins it), attaches the plugin
 * and loads the screen. back() returns to the previous screen and lets LVGL
 * delete the one it leaves unless the plugin wants to be kept alive; deleting a screen detaches its plugin and frees its group.
 */
class Navigator
{
  public:
    static constexpr uint8_t maxDepth = 8;

    void setLayout(LayoutProvider *l) { layout = l; }
    void add(GfxPlugin *plugin);
    GfxPlugin *get(Route route) const;
    bool canShow(Route route) const;

    // show `route` on top of the current screen
    bool push(Route route, uint32_t arg0 = 0, uint32_t arg1 = 0);
    // show `route` as the only screen (e.g. the root menu)
    bool reset(Route route);
    void back(void);
    void home(void);
    Route current(void) const { return depth ? stack[depth - 1] : Route::None; }

    // screens that currently exist (active and kept-alive); returns the number written to `out`
    size_t liveScreens(lv_obj_t **out, size_t max) const;

    void task_handler(time_t now);
    void forEach(void (*fn)(GfxPlugin *, void *), void *user);

    uint32_t animTime = 250;

  private:
    bool ensureCreated(GfxPlugin *plugin);
    void show(GfxPlugin *plugin, lv_screen_load_anim_t anim, bool deleteOld);
    static void focusGroup(lv_group_t *group);
    static void screenDeleted(lv_event_t *e);

    LayoutProvider *layout = nullptr;
    std::array<GfxPlugin *, static_cast<size_t>(Route::Count)> plugins{};
    std::array<Route, maxDepth> stack{};
    uint8_t depth = 0;
};
