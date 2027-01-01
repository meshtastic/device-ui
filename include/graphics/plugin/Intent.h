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

// what the node list can ask for, applied to the node given with the intent
enum class NodeAction : uint8_t { ToggleFavorite, ToggleIgnore, Remove, TraceRoute, ShareContact };

/**
 * Something a plugin asks the outside world to do. Plugins never navigate or
 * talk to the mesh themselves; they emit an Intent and the view decides.
 */
struct Intent {
    // set in arg1 of OpenChat, so that channel 0 differs from a plain navigation to the chats
    static constexpr uint32_t chatFlag = 0x100;

    enum class Kind : uint8_t {
        Navigate, // route = target, arg0/arg1 = route specific argument
        Back,
        Home,
        OpenChat,     // arg0 = node number (0 for channel), arg1 = chatFlag | channel index
        SendText,     // arg0 = node number (UINT32_MAX for channel), arg1 = channel index, text = message
        SendReaction, // like SendText with text = emoji, replyId = the message's packet id
        Toggle,       // arg0 = plugin specific toggle id
        Shutdown,
        SetColorScheme, // arg0 = colors::Scheme
        NodeAction,     // arg0 = node number, arg1 = NodeAction
        SetNodeAlias,   // arg0 = node number, text = local display name, empty restores the node's own
        SetMapHome,     // arg0/arg1 = latitude/longitude in 1e-7 degrees, replyId = zoom
        SetMapStyle,    // text = tile style directory
        SetMapFollow    // arg0 = follow the GPS position
    };

    Kind kind = Kind::Navigate;
    Route route = Route::None;
    uint32_t arg0 = 0;
    uint32_t arg1 = 0;
    const char *text = nullptr;
    uint32_t replyId = 0;

    static Intent navigate(Route r, uint32_t a0 = 0, uint32_t a1 = 0) { return {Kind::Navigate, r, a0, a1, nullptr}; }
    static Intent back(void) { return {Kind::Back, Route::None, 0, 0, nullptr}; }
    static Intent openChat(uint32_t node, uint8_t channel)
    {
        return {Kind::OpenChat, Route::Chats, node, chatFlag | channel, nullptr};
    }
    static Intent sendText(uint32_t to, uint8_t channel, const char *msg)
    {
        return {Kind::SendText, Route::Chats, to, channel, msg};
    }
    static Intent sendReaction(uint32_t to, uint8_t channel, uint32_t replyId, const char *emoji)
    {
        return {Kind::SendReaction, Route::Chats, to, channel, emoji, replyId};
    }
    static Intent toggle(Route r, uint32_t id) { return {Kind::Toggle, r, id, 0, nullptr}; }
    static Intent shutdown(void) { return {Kind::Shutdown, Route::Power, 0, 0, nullptr}; }
    static Intent colorScheme(uint8_t scheme) { return {Kind::SetColorScheme, Route::Settings, scheme, 0, nullptr}; }
    static Intent nodeAction(NodeAction action, uint32_t node)
    {
        return {Kind::NodeAction, Route::Nodes, node, static_cast<uint32_t>(action), nullptr};
    }
    static Intent setNodeAlias(uint32_t node, const char *name) { return {Kind::SetNodeAlias, Route::Nodes, node, 0, name}; }
    static Intent setMapHome(int32_t lat, int32_t lon, uint8_t zoom)
    {
        return {Kind::SetMapHome, Route::Map, static_cast<uint32_t>(lat), static_cast<uint32_t>(lon), nullptr, zoom};
    }
    static Intent setMapStyle(const char *style) { return {Kind::SetMapStyle, Route::Map, 0, 0, style}; }
    static Intent setMapFollow(bool follow) { return {Kind::SetMapFollow, Route::Map, follow, 0, nullptr}; }
};

class IIntentSink
{
  public:
    virtual void onIntent(const Intent &intent) = 0;
    virtual ~IIntentSink() = default;
};
