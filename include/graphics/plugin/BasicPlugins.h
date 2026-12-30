#pragma once

#include "graphics/plugin/GfxPlugin.h"
#include <functional>

/**
 * Menu - one activatable widget per route. Widgets of routes the device cannot
 * show are disabled; focusing a widget writes the route title into the optional menu label (scroll menus).
 */
class MenuPlugin : public GfxPlugin
{
  public:
    MenuPlugin() : GfxPlugin(Route::Menu, "Menu") {}
    void setAvailability(std::function<bool(Route)> fn) { available = std::move(fn); }

  protected:
    const char *const *slotNames(size_t &count) const override;
    void onAttach(void) override;
    lv_obj_t *defaultFocus(void) override;

  private:
    std::function<bool(Route)> available;
};

/**
 * Dashboard - status tiles bound to the UI model; tiles navigate or emit toggle intents.
 */
class DashboardPlugin : public GfxPlugin
{
  public:
    enum class Toggle : uint32_t { Time = 0, LoRa, Bell, Location, Wlan, Mqtt, SdCard, Memory, Qr };
    DashboardPlugin() : GfxPlugin(Route::Dashboard, "Dashboard") {}

  protected:
    const char *const *slotNames(size_t &count) const override;
    void onAttach(void) override;
};

/**
 * Clock - big time display bound to the UI model.
 */
class ClockPlugin : public GfxPlugin
{
  public:
    ClockPlugin() : GfxPlugin(Route::Clock, "Clock") {}

  protected:
    const char *const *slotNames(size_t &count) const override;
    void onAttach(void) override;
};

/**
 * Groups - the eight channel slots, names bound to the model; activating one opens its chat.
 */
class GroupsPlugin : public GfxPlugin
{
  public:
    GroupsPlugin() : GfxPlugin(Route::Groups, "Groups") {}

  protected:
    const char *const *slotNames(size_t &count) const override;
    void onAttach(void) override;
};

/**
 * Settings - colour scheme selection (dark, light, red); the active scheme is highlighted from the model.
 */
class SettingsPlugin : public GfxPlugin
{
  public:
    SettingsPlugin() : GfxPlugin(Route::Settings, "Settings") {}

  protected:
    const char *const *slotNames(size_t &count) const override;
    void onAttach(void) override;
};

/**
 * Screen - a route without own logic yet (settings, tools, ...): title and back navigation only.
 */
class ScreenPlugin : public GfxPlugin
{
  public:
    explicit ScreenPlugin(Route route) : GfxPlugin(route, routeId(route)) {}

  protected:
    const char *const *slotNames(size_t &count) const override;
    void onAttach(void) override;
};
