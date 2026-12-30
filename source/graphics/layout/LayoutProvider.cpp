#include "graphics/layout/LayoutProvider.h"
#include "graphics/plugin/Intent.h"
#include "lv_i18n.h"

const lv_font_t *LayoutProvider::font(FontRole role) const
{
    (void)role;
    return LV_FONT_DEFAULT;
}

const char *routeId(Route r)
{
    switch (r) {
    case Route::Menu:
        return "menu";
    case Route::Dashboard:
        return "dashboard";
    case Route::Nodes:
        return "nodes";
    case Route::Groups:
        return "groups";
    case Route::Chats:
        return "chats";
    case Route::Map:
        return "map";
    case Route::Clock:
        return "clock";
    case Route::Music:
        return "music";
    case Route::Statistics:
        return "statistics";
    case Route::Tools:
        return "tools";
    case Route::Apps:
        return "apps";
    case Route::Settings:
        return "settings";
    case Route::Power:
        return "power";
    default:
        return "none";
    }
}

const char *routeTitle(Route r)
{
    switch (r) {
    case Route::Menu:
        return _("Menu");
    case Route::Dashboard:
        return _("Dashboard");
    case Route::Nodes:
        return _("Nodes");
    case Route::Groups:
        return _("Groups");
    case Route::Chats:
        return _("Messages");
    case Route::Map:
        return _("Map");
    case Route::Clock:
        return _("Clock");
    case Route::Music:
        return _("Music");
    case Route::Statistics:
        return _("Statistics");
    case Route::Tools:
        return _("Tools");
    case Route::Apps:
        return _("Apps");
    case Route::Settings:
        return _("Settings");
    case Route::Power:
        return _("Power");
    default:
        return "";
    }
}
