#pragma once

#include <stdint.h>

/**
 * Screens a plugin can own. The order is the default menu order.
 */
enum class Route : uint8_t {
    None = 0,
    Menu,
    Dashboard,
    Nodes,
    Groups,
    Chats,
    Map,
    Clock,
    Music,
    Statistics,
    Tools,
    Apps,
    Settings,
    Power,
    Count
};

// lower-case identifier, used for XML component names ("screen_nodes") and slot names ("menu_nodes")
const char *routeId(Route r);
// translatable display title
const char *routeTitle(Route r);

/**
 * Something a plugin asks the outside world to do. Plugins never navigate or
 * talk to the mesh themselves; they emit an Intent and the view decides.
 */
struct Intent {
    enum class Kind : uint8_t {
        Navigate, // route = target, arg0/arg1 = route specific argument
        Back,
        Home,
        OpenChat, // arg0 = node number (0 for channel), arg1 = channel index
        SendText, // arg0 = node number (UINT32_MAX for channel), arg1 = channel index, text = message
        Toggle,   // arg0 = plugin specific toggle id
        Shutdown,
        SetColorScheme // arg0 = colors::Scheme
    };

    Kind kind = Kind::Navigate;
    Route route = Route::None;
    uint32_t arg0 = 0;
    uint32_t arg1 = 0;
    const char *text = nullptr;

    static Intent navigate(Route r, uint32_t a0 = 0, uint32_t a1 = 0) { return {Kind::Navigate, r, a0, a1, nullptr}; }
    static Intent back(void) { return {Kind::Back, Route::None, 0, 0, nullptr}; }
    static Intent openChat(uint32_t node, uint8_t channel) { return {Kind::OpenChat, Route::Chats, node, channel, nullptr}; }
    static Intent sendText(uint32_t to, uint8_t channel, const char *msg)
    {
        return {Kind::SendText, Route::Chats, to, channel, msg};
    }
    static Intent toggle(Route r, uint32_t id) { return {Kind::Toggle, r, id, 0, nullptr}; }
    static Intent shutdown(void) { return {Kind::Shutdown, Route::Power, 0, 0, nullptr}; }
    static Intent colorScheme(uint8_t scheme) { return {Kind::SetColorScheme, Route::Settings, scheme, 0, nullptr}; }
};

class IIntentSink
{
  public:
    virtual void onIntent(const Intent &intent) = 0;
    virtual ~IIntentSink() = default;
};
