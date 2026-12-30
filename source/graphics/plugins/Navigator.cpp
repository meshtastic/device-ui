#include "graphics/plugin/Navigator.h"
#include "util/ILog.h"

void Navigator::add(GfxPlugin *plugin)
{
    if (plugin)
        plugins[static_cast<size_t>(plugin->getRoute())] = plugin;
}

GfxPlugin *Navigator::get(Route route) const
{
    size_t idx = static_cast<size_t>(route);
    return idx < plugins.size() ? plugins[idx] : nullptr;
}

bool Navigator::canShow(Route route) const
{
    return get(route) && layout && layout->supports(route);
}

void Navigator::screenDeleted(lv_event_t *e)
{
    auto *plugin = static_cast<GfxPlugin *>(lv_event_get_user_data(e));
    lv_group_t *group = plugin->getGroup();
    plugin->detach();
    if (group)
        lv_group_delete(group);
}

bool Navigator::ensureCreated(GfxPlugin *plugin)
{
    if (plugin->isAttached())
        return true;
    lv_group_t *group = lv_group_create();
    lv_obj_t *screen = nullptr;
    {
        lv_group_t *prev = lv_group_get_default();
        lv_group_set_default(group);
        screen = layout->createScreen(plugin->getRoute());
        lv_group_set_default(prev);
    }
    if (!screen) {
        ILOG_ERROR("Navigator: layout %s cannot create route %s", layout->name(), routeId(plugin->getRoute()));
        lv_group_delete(group);
        return false;
    }
    lv_obj_add_event_cb(screen, screenDeleted, LV_EVENT_DELETE, plugin);
    plugin->attach(screen, group);
    ILOG_DEBUG("Navigator: created %s (%u focusable)", routeId(plugin->getRoute()), (unsigned)lv_group_get_obj_count(group));
    return true;
}

void Navigator::focusGroup(lv_group_t *group)
{
    for (lv_indev_t *indev = lv_indev_get_next(nullptr); indev; indev = lv_indev_get_next(indev)) {
        lv_indev_type_t type = lv_indev_get_type(indev);
        if (type == LV_INDEV_TYPE_KEYPAD || type == LV_INDEV_TYPE_ENCODER)
            lv_indev_set_group(indev, group);
    }
}

void Navigator::show(GfxPlugin *plugin, lv_screen_load_anim_t anim, bool deleteOld)
{
    focusGroup(plugin->getGroup());
    lv_obj_t *focus = plugin->defaultFocus();
    if (focus && plugin->getGroup())
        lv_group_focus_obj(focus);
    plugin->onShow();
    lv_screen_load_anim(plugin->getScreen(), anim, animTime, 0, deleteOld);
}

bool Navigator::push(Route route, uint32_t arg0, uint32_t arg1)
{
    GfxPlugin *plugin = get(route);
    if (!plugin || !layout || !layout->supports(route)) {
        ILOG_WARN("Navigator: no screen for route %s", routeId(route));
        return false;
    }
    if (current() == route) {
        plugin->setArgs(arg0, arg1);
        plugin->onShow();
        return true;
    }
    if (depth >= maxDepth) {
        ILOG_WARN("Navigator: stack full, resetting to %s", routeId(route));
        return reset(route);
    }
    if (!ensureCreated(plugin))
        return false;
    if (GfxPlugin *prev = get(current()))
        prev->onHide();
    plugin->setArgs(arg0, arg1);
    stack[depth++] = route;
    show(plugin, LV_SCREEN_LOAD_ANIM_MOVE_LEFT, false);
    return true;
}

bool Navigator::reset(Route route)
{
    GfxPlugin *plugin = get(route);
    if (!plugin || !layout || !layout->supports(route) || !ensureCreated(plugin))
        return false;
    lv_obj_t *old = lv_screen_active();
    for (uint8_t i = 0; i < depth; i++) {
        GfxPlugin *p = get(stack[i]);
        if (p && p != plugin && p->isAttached()) {
            p->onHide();
            if (p->getScreen() != old && !p->keepAlive())
                lv_obj_delete(p->getScreen());
        }
    }
    depth = 0;
    stack[depth++] = route;
    bool deleteOld = old && old != plugin->getScreen();
    if (deleteOld) {
        GfxPlugin *owner = nullptr;
        for (GfxPlugin *p : plugins) {
            if (p && p->getScreen() == old)
                owner = p;
        }
        deleteOld = !owner || !owner->keepAlive();
    }
    show(plugin, LV_SCREEN_LOAD_ANIM_FADE_IN, deleteOld);
    return true;
}

void Navigator::back(void)
{
    if (depth <= 1)
        return;
    GfxPlugin *leaving = get(stack[--depth]);
    GfxPlugin *target = get(stack[depth - 1]);
    if (!target || !ensureCreated(target))
        return;
    if (leaving)
        leaving->onHide();
    show(target, LV_SCREEN_LOAD_ANIM_MOVE_RIGHT, leaving && !leaving->keepAlive());
}

void Navigator::home(void)
{
    if (depth <= 1)
        return;
    // screens between root and the active one are not visible and can go immediately
    for (uint8_t i = 1; i + 1 < depth; i++) {
        GfxPlugin *p = get(stack[i]);
        if (p && p->isAttached() && !p->keepAlive()) {
            p->onHide();
            lv_obj_delete(p->getScreen());
        }
    }
    stack[1] = stack[depth - 1];
    depth = 2;
    back();
}

size_t Navigator::liveScreens(lv_obj_t **out, size_t max) const
{
    size_t n = 0;
    lv_obj_t *active = lv_screen_active();
    bool activeListed = false;
    for (GfxPlugin *p : plugins) {
        if (p && p->isAttached() && n < max) {
            out[n++] = p->getScreen();
            activeListed |= p->getScreen() == active;
        }
    }
    if (active && !activeListed && n < max)
        out[n++] = active;
    return n;
}

void Navigator::task_handler(time_t now)
{
    for (GfxPlugin *p : plugins) {
        if (p && p->isAttached())
            p->task_handler(now);
    }
}

void Navigator::forEach(void (*fn)(GfxPlugin *, void *), void *user)
{
    for (GfxPlugin *p : plugins) {
        if (p)
            fn(p, user);
    }
}
