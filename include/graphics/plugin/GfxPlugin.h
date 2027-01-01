#pragma once

#include "graphics/layout/LayoutProvider.h"
#include "graphics/model/Subjects.h"
#include "graphics/plugin/Intent.h"
#include "lvgl.h"
#include <functional>
#include <stddef.h>
#include <time.h>
#include <vector>

class UIModel;

/**
 * GfxPlugin - business logic of one screen (route), independent of how the screen is drawn.
 *
 * - Widgets are found by name inside the plugin's own screen (slotNames();
 * "a|b" lists alternatives), so a plugin works with EEZ generated C as well as with XML layouts. Missing slots are nullptr.
 * - State comes in through model subjects (bind/observe), requests go out as Intents (emit()).
 * - Lifecycle is driven by the Navigator: attach() after the layout built the
 * screen, detach() when the screen is deleted. A plugin must keep nothing in widgets that it cannot rebuild from the model.
 */
class GfxPlugin
{
  public:
    // the one event that means "activate" for touch, mouse, encoder and keypad alike
    static constexpr lv_event_code_t ActivateEvent = LV_EVENT_CLICKED;

    GfxPlugin(Route route, const char *name);
    virtual ~GfxPlugin();
    GfxPlugin(const GfxPlugin &) = delete;
    GfxPlugin &operator=(const GfxPlugin &) = delete;

    Route getRoute(void) const { return route; }
    const char *getName(void) const { return name; }
    void setContext(IIntentSink *sink, LayoutProvider *layout, UIModel *model);

    // lifecycle (Navigator)
    void attach(lv_obj_t *screen, lv_group_t *group);
    void detach(void);
    bool isAttached(void) const { return screen != nullptr; }
    lv_obj_t *getScreen(void) const { return screen; }
    lv_group_t *getGroup(void) const { return group; }

    // navigation arguments, set before onShow()
    virtual void setArgs(uint32_t arg0, uint32_t arg1)
    {
        (void)arg0;
        (void)arg1;
    }
    virtual void onShow(void) {}
    virtual void onHide(void) {}
    // widget to focus when the screen is shown (encoder/keypad)
    virtual lv_obj_t *defaultFocus(void);
    // keep the screen when navigating away (e.g. expensive map)
    virtual bool keepAlive(void) const { return false; }
    virtual void task_handler(time_t now) { (void)now; }

  protected:
    virtual const char *const *slotNames(size_t &count) const = 0;
    virtual void onAttach(void) {}
    virtual void onDetach(void) {}

    lv_obj_t *slot(size_t idx) const { return idx < slots.size() ? slots[idx] : nullptr; }
    template <typename E> lv_obj_t *slot(E idx) const { return slot(static_cast<size_t>(idx)); }
    static lv_obj_t *findByName(lv_obj_t *root, const char *names);

    void emit(const Intent &intent);
    // emit `intent` when obj is activated; the binding is released with the object
    void onActivate(lv_obj_t *obj, const Intent &intent);
    // call fn(event) for every change published after now; released on detach
    void observe(ChangePublisher &publisher, std::function<void(const ModelChange &)> fn);
    // bind a label to a model subject (no-op if either is missing)
    static void bindText(lv_obj_t *label, lv_subject_t *subject, const char *fmt = nullptr);
    // cut a label of one line with dots instead of wrapping it
    static void setOneLine(lv_obj_t *label);

    // routes widgets created inside the scope into this plugin's input group
    class GroupScope
    {
      public:
        explicit GroupScope(lv_group_t *g) : prev(lv_group_get_default()) { lv_group_set_default(g); }
        ~GroupScope() { lv_group_set_default(prev); }

      private:
        lv_group_t *prev;
    };

    Route route;
    const char *name;
    IIntentSink *sink = nullptr;
    LayoutProvider *layout = nullptr;
    UIModel *model = nullptr;
    lv_obj_t *screen = nullptr;
    lv_group_t *group = nullptr;
    std::vector<lv_obj_t *> slots;

  private:
    struct Observer {
        GfxPlugin *plugin;
        uint32_t seenSeq;
        std::function<void(const ModelChange &)> fn;
        lv_observer_t *handle;
    };
    std::vector<Observer *> observers;
};
