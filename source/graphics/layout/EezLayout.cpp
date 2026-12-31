#include "graphics/layout/EezLayout.h"

#if defined(MUI_EEZ_LAYOUT)

#include "eez_names.h"
#include "images.h"
#include "screens.h"
#include "util/ILog.h"
#include <string.h>

namespace
{
struct ScreenEntry {
    Route route;
    void (*create)(void);
    int id;
    lv_obj_t **obj;
};

const ScreenEntry screens[] = {
    {Route::Menu, create_screen_menu, SCREEN_ID_MENU, &objects.menu},
    {Route::Dashboard, create_screen_home, SCREEN_ID_HOME, &objects.home},
    {Route::Nodes, create_screen_nodes, SCREEN_ID_NODES, &objects.nodes},
    {Route::Groups, create_screen_groups, SCREEN_ID_GROUPS, &objects.groups},
    {Route::Chats, create_screen_chats, SCREEN_ID_CHATS, &objects.chats},
    {Route::Map, create_screen_map, SCREEN_ID_MAP, &objects.map},
    {Route::Clock, create_screen_clock, SCREEN_ID_CLOCK, &objects.clock},
    {Route::Settings, create_screen_settings, SCREEN_ID_SETTINGS, &objects.settings},
};

// standard component -> EEZ user widget, and EEZ child name -> standard child name
struct WidgetEntry {
    const char *component;
    const char *userWidget;
    void (*create)(lv_obj_t *, int);
    const char *renames[3][2];
};

const WidgetEntry widgets[] = {
    {"node_entry",
     "node_entry",
     create_user_widget_node_entry,
     {{"node_short_name", "short_name"}, {"node_long_name", "long_name"}}},
    {"chat_entry",
     "add_chat_entry",
     create_user_widget_add_chat_entry,
     {{"chat_id", "chat_id"}, {"chat_group_name", "chat_name"}}},
    {"message_container", "message_container", create_user_widget_message_container, {}},
    {"sent_message",
     "add_message_entry",
     create_user_widget_add_message_entry,
     {{"add_message_entry_time_label", "time_label"}, {"add_message_entry_text_label", "text_label"}}},
    {"received_message",
     "new_message_entry",
     create_user_widget_new_message_entry,
     {{"new_message_time_label", "time_label"}, {"new_message_text_label", "text_label"}}},
};
} // namespace

lv_obj_t *EezLayout::createBootScreen(void)
{
    create_screen_boot();
    eez_name_screen(SCREEN_ID_BOOT);
    return objects.boot;
}

bool EezLayout::supports(Route route) const
{
    for (const ScreenEntry &s : screens) {
        if (s.route == route)
            return true;
    }
    return false;
}

lv_obj_t *EezLayout::createScreen(Route route)
{
    for (const ScreenEntry &s : screens) {
        if (s.route == route) {
            s.create();
            eez_name_screen(s.id);
            return *s.obj;
        }
    }
    return nullptr;
}

lv_obj_t *EezLayout::createWidget(const char *component, lv_obj_t *parent)
{
    for (const WidgetEntry &w : widgets) {
        if (strcmp(w.component, component) != 0)
            continue;
        int start = eez_user_widget_start(w.userWidget);
        if (start < 0)
            return nullptr;
        w.create(parent, start);
        lv_obj_t *root = eez_name_user_widget(w.userWidget, start);
        for (const auto &r : w.renames) {
            if (!r[0])
                break;
            if (lv_obj_t *child = lv_obj_find_by_name(root, r[0]))
                lv_obj_set_name_static(child, r[1]);
        }
        return root;
    }
    ILOG_WARN("EezLayout: no user widget for %s", component);
    return nullptr;
}

bool EezLayout::hasWidget(const char *component) const
{
    for (const WidgetEntry &w : widgets) {
        if (strcmp(w.component, component) == 0)
            return true;
    }
    return false;
}

const void *EezLayout::image(const char *name) const
{
    if (strcmp(name, "no_tile_image") == 0)
        return &img_no_tile_image;
    return nullptr;
}

#else

lv_obj_t *EezLayout::createBootScreen(void)
{
    return nullptr;
}
bool EezLayout::supports(Route) const
{
    return false;
}
lv_obj_t *EezLayout::createScreen(Route)
{
    return nullptr;
}
lv_obj_t *EezLayout::createWidget(const char *, lv_obj_t *)
{
    return nullptr;
}
bool EezLayout::hasWidget(const char *) const
{
    return false;
}
const void *EezLayout::image(const char *) const
{
    return nullptr;
}

#endif
