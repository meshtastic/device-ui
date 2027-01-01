#include "graphics/plugin/MessagesPlugin.h"
#include "graphics/common/NodeColors.h"
#include "graphics/layout/ColorPalette.h"
#include "graphics/model/UIModel.h"
#include "lv_i18n.h"
#include <algorithm>
#include <ctime>
#include <string.h>
#include <string>

namespace
{
constexpr size_t maxTextBytes = 200; // the limit of the Meshtastic apps
constexpr uint32_t keyboardSlideMs = 220;

// the iOS tapbacks; "name" selects the layout's colour image tapback_<name>[_small]
struct Tapback {
    const char *emoji;
    const char *name;
};
const Tapback tapbacks[] = {{"\xE2\x9D\xA4\xEF\xB8\x8F", "love"},      {"\xF0\x9F\x91\x8D", "like"},
                            {"\xF0\x9F\x91\x8E", "dislike"},           {"\xF0\x9F\x98\x82", "laugh"},
                            {"\xE2\x80\xBC\xEF\xB8\x8F", "emphasize"}, {"\xE2\x9D\x93", "question"}};
constexpr size_t tapbackCount = sizeof(tapbacks) / sizeof(tapbacks[0]);

lv_obj_t *child(lv_obj_t *root, const char *name)
{
    return root ? lv_obj_find_by_name(root, name) : nullptr;
}

// the object passed as user data of an event callback
template <typename T> T *owner(lv_event_t *e)
{
    return static_cast<T *>(lv_event_get_user_data(e));
}

void setText(lv_obj_t *label, const char *text)
{
    if (label)
        lv_label_set_text(label, text);
}

void setChildText(lv_obj_t *root, const char *name, const char *text)
{
    setText(child(root, name), text);
}

void setHidden(lv_obj_t *obj, bool hidden)
{
    if (obj)
        lv_obj_set_hidden(obj, hidden);
}

// cut a one-line label with dots instead of wrapping it
void setOneLine(lv_obj_t *label)
{
    if (label)
        lv_obj_set_height(label, lv_font_get_line_height(lv_obj_get_style_text_font(label, LV_PART_MAIN)));
}

// the fonts have no glyphs for emoji modifiers: drop variation selectors, joiners and skin tones
std::string displayText(const std::string &in)
{
    std::string out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size();) {
        uint8_t lead = (uint8_t)in[i];
        size_t len = lead < 0x80 ? 1 : (lead >> 5) == 0x6 ? 2 : (lead >> 4) == 0xE ? 3 : (lead >> 3) == 0x1E ? 4 : 1;
        len = std::min(len, in.size() - i);
        uint32_t cp = len == 1 ? lead : lead & (0xFF >> (len + 1));
        for (size_t k = 1; k < len; k++)
            cp = (cp << 6) | ((uint8_t)in[i + k] & 0x3F);
        if (!(cp == 0xFE0E || cp == 0xFE0F || cp == 0x200D || (cp >= 0x1F3FB && cp <= 0x1F3FF)))
            out.append(in, i, len);
        i += len;
    }
    return out;
}

// the layout's colour image of a tapback (given as displayText), nullptr for other emojis
const void *tapbackImage(const LayoutProvider &layout, const std::string &emoji, bool small)
{
    for (const Tapback &t : tapbacks) {
        if (displayText(t.emoji) == emoji)
            return layout.image((std::string("tapback_") + t.name + (small ? "_small" : "")).c_str());
    }
    return nullptr;
}

bool validTime(uint32_t t)
{
    return t > 1000000;
}

std::tm localTime(uint32_t t)
{
    time_t tt = t;
    std::tm tm{};
    localtime_r(&tt, &tm);
    return tm;
}

// identifies a calendar day, 0 if the time is unknown
uint32_t dayOf(uint32_t t)
{
    if (!validTime(t))
        return 0;
    std::tm tm = localTime(t);
    return (tm.tm_year + 1900) * 1000 + tm.tm_yday;
}

std::string formatTime(uint32_t t, const char *fmt)
{
    char buf[32] = "";
    std::tm tm = localTime(t);
    strftime(buf, sizeof(buf), fmt, &tm);
    return buf;
}

std::string clockText(uint32_t t, bool h12)
{
    return validTime(t) ? formatTime(t, h12 ? "%I:%M %p" : "%H:%M") : std::string();
}

std::string dayText(uint32_t t)
{
    time_t now = time(nullptr);
    if (dayOf(t) == dayOf((uint32_t)now))
        return _("Today");
    if (dayOf(t) == dayOf((uint32_t)now - 86400))
        return _("Yesterday");
    bool thisYear = localTime(t).tm_year == localTime((uint32_t)now).tm_year;
    return formatTime(t, thisYear ? "%a, %d %b" : "%a, %d %b %Y");
}

// compact time of the conversation list
std::string listTime(uint32_t t, bool h12)
{
    if (!validTime(t))
        return "";
    uint32_t now = (uint32_t)time(nullptr);
    if (dayOf(t) == dayOf(now))
        return clockText(t, h12);
    if (dayOf(t) == dayOf(now - 86400))
        return _("Yesterday");
    return formatTime(t, now - t < 6 * 86400 ? "%a" : "%d %b");
}

// meshtastic_Routing_Error
const char *errorText(uint8_t error)
{
    switch (error) {
    case 1:
        return _("no route");
    case 2:
        return _("rejected");
    case 3:
        return _("timeout");
    case 4:
        return _("no interface");
    case 5:
        return _("max retries");
    case 6:
        return _("no channel");
    case 7:
        return _("too large");
    case 8:
        return _("no response");
    case 9:
        return _("duty cycle limit");
    case 32:
        return _("bad request");
    case 33:
        return _("not authorized");
    case 34:
        return _("encryption failed");
    case 35:
    case 39:
        return _("no public key");
    case 38:
        return _("rate limited");
    default:
        return _("failed");
    }
}

// avatar colours as in the node list; the night vision scheme keeps the palette's colours
void applyNodeColor(lv_obj_t *obj, uint32_t node)
{
    if (!obj)
        return;
    if (!node || colors::scheme() == colors::Scheme::Red) {
        lv_obj_remove_local_style_prop(obj, LV_STYLE_BG_COLOR, 0);
        lv_obj_remove_local_style_prop(obj, LV_STYLE_BG_OPA, 0);
        lv_obj_remove_local_style_prop(obj, LV_STYLE_TEXT_COLOR, 0);
        return;
    }
    uint32_t bg, fg;
    std::tie(bg, fg) = NodeListRowPresentation::nodeColors(node);
    lv_obj_set_style_bg_color(obj, lv_color_hex(bg), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(obj, lv_color_hex(fg), 0);
}

std::string shortName(const NodeDirectory &nodes, uint32_t num)
{
    const NodeSummary *n = nodes.get(num);
    if (n && n->shortName[0])
        return n->shortName;
    char id[8];
    snprintf(id, sizeof(id), "%04x", (unsigned)(num & 0xffff));
    return id;
}

std::string chatTitle(const NodeDirectory &nodes, const UIModel *model, uint32_t key)
{
    char buf[48];
    if (ChatStore::isGroupKey(key)) {
        const char *name = model ? model->channelName[key].get() : "";
        if (*name)
            return name;
        snprintf(buf, sizeof(buf), "%s %u", _("Channel"), (unsigned)key);
        return buf;
    }
    const NodeSummary *n = nodes.get(key);
    if (n && n->longName[0])
        return n->longName;
    if (n && n->shortName[0])
        return n->shortName;
    snprintf(buf, sizeof(buf), "!%08x", (unsigned)key);
    return buf;
}

void fitFooter(lv_obj_t *widget)
{
    lv_obj_t *bubble = child(widget, "bubble");
    lv_obj_t *footer = child(widget, "footer");
    if (bubble && footer)
        lv_obj_set_width(footer, lv_obj_get_content_width(bubble));
}
} // namespace

enum class MsgSlot : size_t {
    Back = 0,
    Title,
    ChatsPanel,
    ChatPanel,
    Input,
    KeyboardPanel,
    Home,
    Split,
    HomeChannels,
    HomeDirect,
    HomeChannelsInfo,
    HomeDirectInfo,
    TabChannels,
    TabDirect,
    ListEmpty,
    Placeholder,
    Avatar,
    Subtitle,
    Lock,
    MessageList,
    Send,
    Count
};
static const char *const msgSlots[] = {"back_button|top_chat_back_button",
                                       "chat_title|top_chat_label",
                                       "chats_panel",
                                       "chat_panel",
                                       "message_input_area",
                                       "keyboard_panel",
                                       "home_view",
                                       "split_view",
                                       "home_channels",
                                       "home_direct",
                                       "home_channels_info",
                                       "home_direct_info",
                                       "tab_channels",
                                       "tab_direct",
                                       "list_empty",
                                       "chat_placeholder",
                                       "chat_avatar",
                                       "chat_subtitle",
                                       "chat_lock",
                                       "message_list",
                                       "send_button"};
static_assert(sizeof(msgSlots) / sizeof(msgSlots[0]) == static_cast<size_t>(MsgSlot::Count), "slot table");

const char *const *MessagesPlugin::slotNames(size_t &count) const
{
    count = static_cast<size_t>(MsgSlot::Count);
    return msgSlots;
}

void MessagesPlugin::setArgs(uint32_t node, uint32_t channelArg)
{
    fromHome = false;
    if (!(channelArg & Intent::chatFlag)) {
        activeKey = noChat;
        home = true;
        return;
    }
    uint8_t channel = channelArg & 0xff;
    activeKey = node ? node : channel;
    mode = node ? Mode::Direct : Mode::Channels;
    home = false;
    chats.ensureChat(activeKey, node, channel);
}

void MessagesPlugin::onAttach(void)
{
    auto bind = [this](MsgSlot s, lv_event_cb_t cb) {
        if (lv_obj_t *obj = slot(s))
            lv_obj_add_event_cb(obj, cb, ActivateEvent, this);
    };
    bind(MsgSlot::Back, [](lv_event_t *e) { owner<MessagesPlugin>(e)->goBack(); });
    bind(MsgSlot::HomeChannels, [](lv_event_t *e) { owner<MessagesPlugin>(e)->showList(Mode::Channels); });
    bind(MsgSlot::HomeDirect, [](lv_event_t *e) { owner<MessagesPlugin>(e)->showList(Mode::Direct); });
    bind(MsgSlot::TabChannels, [](lv_event_t *e) {
        auto *self = owner<MessagesPlugin>(e);
        self->mode = Mode::Channels;
        self->rebuildList();
    });
    bind(MsgSlot::TabDirect, [](lv_event_t *e) {
        auto *self = owner<MessagesPlugin>(e);
        self->mode = Mode::Direct;
        self->rebuildList();
    });
    bind(MsgSlot::Send, [](lv_event_t *e) { owner<MessagesPlugin>(e)->submit(); });
    if (lv_obj_t *input = slot(MsgSlot::Input))
        lv_obj_add_event_cb(input, inputEvent, LV_EVENT_ALL, this);
    setHidden(slot(MsgSlot::KeyboardPanel), true);
    setOneLine(slot(MsgSlot::Subtitle));
    if (slot(MsgSlot::Split))
        setOneLine(slot(MsgSlot::Title));

    observe(chats.changes(), [this](const ModelChange &c) { onChatChange(c); });
    observe(nodes.changes(), [this](const ModelChange &c) {
        if (!shown)
            return;
        updateChatEntry(c.key);
        if (c.key == activeKey)
            updateHeader();
    });
    if (!model)
        return;
    for (uint8_t ch = 0; ch < UIModel::maxChannels; ch++) {
        lv_subject_add_observer_obj(
            model->channelName[ch].subject(),
            [](lv_observer_t *observer, lv_subject_t *) {
                auto *p = static_cast<MessagesPlugin *>(lv_observer_get_user_data(observer));
                if (!p->shown)
                    return;
                if (p->home)
                    p->updateHome();
                else if (p->mode == Mode::Channels)
                    p->rebuildList();
                p->updateHeader();
            },
            screen, this);
    }
    lv_subject_add_observer_obj(
        model->colorScheme,
        [](lv_observer_t *observer, lv_subject_t *) {
            auto *p = static_cast<MessagesPlugin *>(lv_observer_get_user_data(observer));
            if (p->shown)
                p->render();
        },
        screen, this);
}

void MessagesPlugin::onDetach(void)
{
    shown = false;
    lv_anim_delete(this, nullptr);
    if (t9) {
        t9_kb_del(t9);
        t9 = nullptr;
    }
    keyboard = nullptr;
    keyboardOpen = false;
    tapbackMenu = nullptr;
    container = nullptr;
    chatEntries.clear();
    messages.clear();
}

void MessagesPlugin::onShow(void)
{
    closeTapbacks();
    closeKeyboard(false);
    shown = true;
    render();
}

void MessagesPlugin::task_handler(time_t now)
{
    // keeps "heard ... ago" of the header current
    if (shown && !home && activeKey != noChat && now - lastHeader >= 30)
        updateHeader();
}

lv_obj_t *MessagesPlugin::defaultFocus(void)
{
    // the input is focused by showConversation(), after the screen content is in place
    if (home && slot(MsgSlot::HomeChannels))
        return slot(MsgSlot::HomeChannels);
    return slot(MsgSlot::Back);
}

void MessagesPlugin::render(void)
{
    if (!slot(MsgSlot::Home))
        home = false;
    setHidden(slot(MsgSlot::Home), !home);
    setHidden(slot(MsgSlot::Split), home);
    // XML selectors cannot reach the placeholder part
    if (lv_obj_t *input = slot(MsgSlot::Input))
        lv_obj_set_style_text_color(input, colors::text_muted(), LV_PART_TEXTAREA_PLACEHOLDER);
    if (home) {
        closeConversation();
        updateHome();
        return;
    }
    rebuildList();
    if (activeKey != noChat && chats.get(activeKey))
        showConversation();
    else
        closeConversation();
}

void MessagesPlugin::goBack(void)
{
    if (tapbackMenu) {
        closeTapbacks();
    } else if (keyboardOpen) {
        closeKeyboard(true);
    } else if (!home && fromHome && slot(MsgSlot::Home)) {
        home = true;
        activeKey = noChat;
        render();
    } else if (!home && !slot(MsgSlot::Split) && activeKey != noChat) {
        activeKey = noChat;
        render();
    } else {
        emit(Intent::back());
    }
}

void MessagesPlugin::showList(Mode m)
{
    mode = m;
    home = false;
    fromHome = true;
    activeKey = noChat;
    render();
    if (group && !chatEntries.empty()) {
        lv_obj_t *panel = slot(MsgSlot::ChatsPanel);
        lv_group_focus_obj(lv_obj_get_child(panel, 0));
    }
}

void MessagesPlugin::openChat(uint32_t key)
{
    if (key == activeKey && container)
        return;
    closeTapbacks();
    closeKeyboard(false);
    uint32_t previous = activeKey;
    activeKey = key;
    bool groupChat = ChatStore::isGroupKey(key);
    chats.ensureChat(key, groupChat ? 0 : key, groupChat ? (uint8_t)key : 0);
    updateChatEntry(previous);
    showConversation();
}

bool MessagesPlugin::listed(const Chat &chat) const
{
    if (!slot(MsgSlot::TabChannels))
        return true;
    if (ChatStore::isGroupKey(chat.key))
        return mode == Mode::Channels && (chat.key == activeKey || (model && *model->channelName[chat.key].get()));
    return mode == Mode::Direct && (chat.key == activeKey || !chat.messages.empty());
}

void MessagesPlugin::updateHome(void)
{
    unsigned channels = 0, channelUnread = 0, peers = 0, peerUnread = 0;
    for (uint8_t ch = 0; model && ch < UIModel::maxChannels; ch++)
        channels += *model->channelName[ch].get() ? 1 : 0;
    chats.forEach([&](const Chat &c) {
        if (ChatStore::isGroupKey(c.key)) {
            channelUnread += c.unread;
        } else if (!c.messages.empty()) {
            peers++;
            peerUnread += c.unread;
        }
    });
    auto info = [](lv_obj_t *label, const char *what, unsigned count, unsigned unread) {
        if (!label)
            return;
        if (unread)
            lv_label_set_text_fmt(label, "%u %s, %u %s", count, what, unread, _("unread"));
        else
            lv_label_set_text_fmt(label, "%u %s", count, what);
    };
    info(slot(MsgSlot::HomeChannelsInfo), channels == 1 ? _("active channel") : _("active channels"), channels, channelUnread);
    info(slot(MsgSlot::HomeDirectInfo), peers == 1 ? _("conversation") : _("conversations"), peers, peerUnread);
}

void MessagesPlugin::rebuildList(void)
{
    if (!slot(MsgSlot::ChatsPanel))
        return;
    for (auto &it : chatEntries)
        lv_obj_delete(it.second);
    chatEntries.clear();

    std::vector<uint32_t> keys;
    bool tabbed = slot(MsgSlot::TabChannels);
    if (tabbed) {
        lv_obj_set_state(slot(MsgSlot::TabChannels), LV_STATE_CHECKED, mode == Mode::Channels);
        lv_obj_set_state(slot(MsgSlot::TabDirect), LV_STATE_CHECKED, mode == Mode::Direct);
    }
    if (tabbed && mode == Mode::Channels) {
        for (uint8_t ch = 0; model && ch < UIModel::maxChannels; ch++) {
            if (ch == activeKey || *model->channelName[ch].get())
                keys.push_back(ch);
        }
    } else {
        std::vector<const Chat *> list;
        chats.forEach([&](const Chat &c) {
            if (listed(c))
                list.push_back(&c);
        });
        if (tabbed) {
            std::stable_sort(list.begin(), list.end(),
                             [](const Chat *a, const Chat *b) { return a->lastTime() > b->lastTime(); });
        }
        for (const Chat *c : list)
            keys.push_back(c->key);
    }
    for (uint32_t key : keys)
        addChatEntry(key);

    if (lv_obj_t *empty = slot(MsgSlot::ListEmpty)) {
        lv_label_set_text(empty, mode == Mode::Channels ? _("No active channels")
                                                        : _("No conversations yet. Select a node in Nodes to start one."));
        lv_obj_set_hidden(empty, !chatEntries.empty());
    }
}

void MessagesPlugin::addChatEntry(uint32_t key)
{
    lv_obj_t *panel = slot(MsgSlot::ChatsPanel);
    if (!panel || chatEntries.count(key))
        return;
    lv_obj_t *entry;
    {
        GroupScope scope(group);
        entry = layout->createWidget("chat_entry", panel);
    }
    if (!entry)
        return;
    chatEntries[key] = entry;
    lv_obj_set_user_data(entry, (void *)(uintptr_t)key);
    lv_obj_add_event_cb(
        entry,
        [](lv_event_t *e) {
            owner<MessagesPlugin>(e)->openChat((uint32_t)(uintptr_t)lv_obj_get_user_data(lv_event_get_current_target_obj(e)));
        },
        ActivateEvent, this);
    setOneLine(child(entry, "chat_preview"));
    if (child(entry, "chat_preview"))
        setOneLine(child(entry, "chat_name"));
    updateChatEntry(key);
}

void MessagesPlugin::updateChatEntry(uint32_t key)
{
    auto it = chatEntries.find(key);
    if (it == chatEntries.end())
        return;
    lv_obj_t *entry = it->second;
    const Chat *chat = chats.get(key);
    bool groupChat = ChatStore::isGroupKey(key);
    std::string id = groupChat ? std::to_string(key) : shortName(nodes, key);
    std::string title = chatTitle(nodes, model, key);
    unsigned unread = chat ? chat->unread : 0;

    setChildText(entry, "chat_id", id.c_str());
    lv_obj_t *badge = child(entry, "chat_unread");
    if (badge) {
        lv_label_set_text_fmt(badge, "%u", unread);
        lv_obj_set_hidden(badge, !unread);
    } else if (unread) {
        title += " (" + std::to_string(unread) + ")";
    }
    setChildText(entry, "chat_name", title.c_str());

    std::string preview = _("No messages yet");
    if (chat && !chat->messages.empty()) {
        const ChatMessage &last = chat->messages.back();
        preview = displayText(last.text);
        std::replace(preview.begin(), preview.end(), '\n', ' ');
        if (last.from == nodes.ownNode)
            preview = std::string(_("You")) + ": " + preview;
        else if (groupChat)
            preview = shortName(nodes, last.from) + ": " + preview;
    }
    setChildText(entry, "chat_preview", preview.c_str());
    setChildText(entry, "chat_time", chat ? listTime(chat->lastTime(), model && model->use12hClock).c_str() : "");
    lv_obj_t *avatar = child(entry, "chat_id");
    if (child(entry, "chat_preview") && avatar)
        applyNodeColor(lv_obj_get_parent(avatar), groupChat ? 0 : key);
    lv_obj_set_state(entry, LV_STATE_CHECKED, key == activeKey);
}

void MessagesPlugin::showConversation(void)
{
    const Chat *chat = chats.get(activeKey);
    lv_obj_t *panel = slot(MsgSlot::ChatPanel);
    if (!chat || !panel) {
        closeConversation();
        return;
    }
    closeTapbacks();
    if (!slot(MsgSlot::Split))
        setHidden(slot(MsgSlot::ChatsPanel), true);
    setHidden(slot(MsgSlot::Placeholder), true);
    lv_obj_set_hidden(panel, false);
    updateHeader();

    lv_obj_t *input = slot(MsgSlot::Input);
    if (lv_obj_t *list = slot(MsgSlot::MessageList)) {
        lv_obj_clean(list);
        container = list;
    } else {
        if (container)
            lv_obj_delete(container);
        GroupScope scope(group);
        container = layout->createWidget("message_container", panel);
        // keep the input area below the message list
        if (container && input)
            lv_obj_move_to_index(container, lv_obj_get_index(input));
    }
    messages.clear();
    lastDay = 0;
    for (size_t i = 0; i < chat->messages.size(); i++)
        appendMessage(*chat, i);
    fitFooters(0);
    scrollToBottom();

    chats.markRead(activeKey);
    updateChatEntry(activeKey);
    // a virtual keyboard only slides in when the input is touched
    if (input && group && (!keyboardNeeded() || !layout->hasWidget("virtual_keyboard"))) {
        lv_obj_remove_state(input, lv_state_t(LV_STATE_CHECKED | LV_STATE_PRESSED));
        lv_group_focus_obj(input);
    }
}

void MessagesPlugin::closeConversation(void)
{
    closeTapbacks();
    closeKeyboard(false);
    setHidden(slot(MsgSlot::ChatPanel), true);
    setHidden(slot(MsgSlot::Placeholder), false);
    if (lv_obj_t *list = slot(MsgSlot::MessageList)) {
        lv_obj_clean(list);
    } else if (container) {
        lv_obj_delete(container);
    }
    container = nullptr;
    messages.clear();
    if (!slot(MsgSlot::Split)) {
        setHidden(slot(MsgSlot::ChatsPanel), false);
        if (lv_obj_t *title = slot(MsgSlot::Title))
            lv_label_set_text_fmt(title, _("%d active chat(s)"), (int)chats.size());
    }
}

void MessagesPlugin::updateHeader(void)
{
    const Chat *chat = chats.get(activeKey);
    if (!chat || home)
        return;
    lastHeader = time(nullptr);
    bool groupChat = ChatStore::isGroupKey(activeKey);
    const NodeSummary *node = groupChat ? nullptr : nodes.get(activeKey);
    setText(slot(MsgSlot::Title), chatTitle(nodes, model, activeKey).c_str());

    if (lv_obj_t *avatar = slot(MsgSlot::Avatar)) {
        lv_label_set_text(avatar, groupChat ? std::to_string(activeKey).c_str() : shortName(nodes, activeKey).c_str());
        applyNodeColor(lv_obj_get_parent(avatar), groupChat ? 0 : activeKey);
    }
    if (lv_obj_t *subtitle = slot(MsgSlot::Subtitle)) {
        if (groupChat) {
            lv_label_set_text_fmt(subtitle, "%s %u, %s", _("Channel"), (unsigned)activeKey, _("to everyone on this channel"));
        } else {
            std::string text(16, '\0');
            text.resize(snprintf(&text[0], text.size(), "!%08x", (unsigned)activeKey));
            uint32_t heard = node ? node->lastHeard : 0;
            if (validTime(heard)) {
                uint32_t age = (uint32_t)std::max<time_t>(0, lastHeader - (time_t)heard);
                char buf[32];
                if (age < 60)
                    snprintf(buf, sizeof(buf), "%s", _("heard just now"));
                else if (age < 3600)
                    snprintf(buf, sizeof(buf), _("heard %u min ago"), (unsigned)(age / 60));
                else if (age < 86400)
                    snprintf(buf, sizeof(buf), _("heard %u h ago"), (unsigned)(age / 3600));
                else
                    snprintf(buf, sizeof(buf), _("heard %u d ago"), (unsigned)(age / 86400));
                text += std::string(", ") + buf;
            }
            lv_label_set_text(subtitle, text.c_str());
        }
    }
    setHidden(slot(MsgSlot::Lock), !(node && node->hasKey));
}

void MessagesPlugin::appendMessage(const Chat &chat, size_t index)
{
    if (!container || index >= chat.messages.size())
        return;
    const ChatMessage &msg = chat.messages[index];
    bool sent = msg.from == nodes.ownNode;
    bool groupChat = ChatStore::isGroupKey(chat.key);
    Entry e;
    uint32_t day = dayOf(msg.time);
    if (day && day != lastDay && layout->hasWidget("message_separator")) {
        e.separator = layout->createWidget("message_separator", container);
        setChildText(e.separator, "date_label", dayText(msg.time).c_str());
        lastDay = day;
    }
    {
        GroupScope scope(group);
        e.widget = layout->createWidget(sent ? "sent_message" : "received_message", container);
    }
    messages.push_back(e);
    if (!e.widget)
        return;

    std::string stamp = clockText(msg.time, model && model->use12hClock);
    if (!sent && groupChat) {
        if (lv_obj_t *sender = child(e.widget, "sender_label")) {
            const NodeSummary *n = nodes.get(msg.from);
            std::string name = shortName(nodes, msg.from);
            if (n && n->longName[0])
                name += std::string("  ") + n->longName;
            lv_label_set_text(sender, name.c_str());
            lv_obj_set_hidden(sender, false);
            applyNodeColor(sender, msg.from);
        } else {
            stamp += " " + shortName(nodes, msg.from);
        }
    }
    setChildText(e.widget, "time_label", stamp.c_str());
    setChildText(e.widget, "text_label", displayText(msg.text).c_str());
    if (sent)
        applyStatus(e.widget, chat, msg);
    applyReactions(e.widget, msg);

    lv_obj_t *bubble = child(e.widget, "bubble");
    if (!sent && bubble && msg.id && layout->hasWidget("tapback_menu")) {
        lv_obj_set_user_data(bubble, (void *)(uintptr_t)msg.id);
        lv_obj_add_event_cb(
            bubble, [](lv_event_t *ev) { owner<MessagesPlugin>(ev)->openTapbacks(lv_event_get_current_target_obj(ev)); },
            LV_EVENT_LONG_PRESSED, this);
    }
}

void MessagesPlugin::updateMessage(const Chat &chat, size_t index)
{
    lv_obj_t *widget = messages[index].widget;
    if (!widget)
        return;
    bool atBottom = lv_obj_get_scroll_bottom(container) <= 8;
    const ChatMessage &msg = chat.messages[index];
    if (msg.from == nodes.ownNode)
        applyStatus(widget, chat, msg);
    applyReactions(widget, msg);
    if (lv_obj_t *footer = child(widget, "footer")) {
        lv_obj_set_width(footer, LV_SIZE_CONTENT);
        lv_obj_update_layout(container);
        fitFooter(widget);
    }
    if (atBottom)
        scrollToBottom();
}

void MessagesPlugin::removeFirstMessage(void)
{
    if (messages.empty())
        return;
    Entry first = messages.front();
    messages.erase(messages.begin());
    if (first.widget)
        lv_obj_delete(first.widget);
    if (!first.separator)
        return;
    // the date line stays if the next message is of the same day
    if (!messages.empty() && !messages.front().separator)
        messages.front().separator = first.separator;
    else
        lv_obj_delete(first.separator);
}

void MessagesPlugin::applyStatus(lv_obj_t *widget, const Chat &chat, const ChatMessage &msg)
{
    using Status = ChatMessage::Status;
    Status s = msg.status;
    lv_obj_t *pending = child(widget, "status_pending");
    if (!pending) {
        // layouts without ticks mark the state by the border colour
        if (s == Status::Sent || s == Status::Received)
            return;
        lv_color_t color = s == Status::Failed  ? colors::danger()
                           : s == Status::Acked ? colors::signal_good()
                                                : colors::signal_fair();
        lv_obj_set_style_border_color(widget, color, 0);
        lv_obj_set_style_border_width(widget, 1, 0);
        return;
    }
    // on a channel any rebroadcast counts as heard; only a direct message can be confirmed
    bool groupChat = ChatStore::isGroupKey(chat.key);
    lv_obj_set_hidden(pending, s != Status::Pending);
    setHidden(child(widget, "status_heard"), !(s == Status::Heard || (s == Status::Acked && groupChat)));
    setHidden(child(widget, "status_acked"), !(s == Status::Acked && !groupChat));
    setHidden(child(widget, "status_failed"), s != Status::Failed);
    if (lv_obj_t *rssi = child(widget, "rssi_label")) {
        bool show = msg.ackRssi && (s == Status::Heard || s == Status::Acked);
        if (show)
            lv_label_set_text_fmt(rssi, "%d dBm", (int)msg.ackRssi);
        lv_obj_set_hidden(rssi, !show);
    }
    if (lv_obj_t *error = child(widget, "error_label")) {
        if (s == Status::Failed && msg.error)
            lv_label_set_text_fmt(error, "%s (%u)", errorText(msg.error), (unsigned)msg.error);
        else
            lv_label_set_text(error, errorText(0));
        lv_obj_set_hidden(error, s != Status::Failed);
    }
    if (lv_obj_t *bubble = child(widget, "bubble")) {
        lv_obj_set_state(bubble, LV_STATE_USER_1, s == Status::Pending);
        lv_obj_set_state(bubble, LV_STATE_USER_2, s == Status::Failed);
    }
}

void MessagesPlugin::applyReactions(lv_obj_t *widget, const ChatMessage &msg)
{
    struct Tally {
        std::string emoji;
        unsigned count;
        bool failed;
    };
    std::vector<Tally> tallies;
    for (const Reaction &r : msg.reactions) {
        std::string emoji = displayText(r.emoji);
        auto it = std::find_if(tallies.begin(), tallies.end(), [&](const Tally &t) { return t.emoji == emoji; });
        if (it == tallies.end()) {
            tallies.push_back({emoji, 1, r.failed});
        } else {
            it->count++;
            it->failed |= r.failed;
        }
    }
    auto label = [](const Tally &t) { return t.count > 1 ? t.emoji + " " + std::to_string(t.count) : t.emoji; };

    lv_obj_t *row = child(widget, "reactions");
    if (!row || !layout->hasWidget("reaction_chip")) {
        if (tallies.empty())
            return;
        std::string text = displayText(msg.text) + "\n";
        for (const Tally &t : tallies)
            text += label(t) + " ";
        setChildText(widget, "text_label", text.c_str());
        return;
    }
    lv_obj_clean(row);
    for (const Tally &t : tallies) {
        lv_obj_t *chip = layout->createWidget("reaction_chip", row);
        if (!chip)
            break;
        lv_obj_t *icon = child(chip, "emoji_image");
        const void *image = icon ? tapbackImage(*layout, t.emoji, true) : nullptr;
        if (image) {
            lv_image_set_src(icon, image);
            lv_obj_set_hidden(icon, false);
            // the image says it all, only a count needs text
            setChildText(chip, "emoji_label", t.count > 1 ? std::to_string(t.count).c_str() : "");
            setHidden(child(chip, "emoji_label"), t.count == 1);
        } else {
            setChildText(chip, "emoji_label", label(t).c_str());
        }
        lv_obj_set_state(chip, LV_STATE_USER_2, t.failed);
    }
    lv_obj_set_hidden(row, tallies.empty());
}

void MessagesPlugin::fitFooters(size_t first)
{
    if (!container)
        return;
    lv_obj_update_layout(container);
    for (size_t i = first; i < messages.size(); i++)
        fitFooter(messages[i].widget);
}

void MessagesPlugin::scrollToBottom(void)
{
    if (!container)
        return;
    lv_obj_update_layout(container);
    int32_t below = lv_obj_get_scroll_bottom(container);
    if (below > 0)
        lv_obj_scroll_by(container, 0, -below, LV_ANIM_OFF);
}

void MessagesPlugin::onChatChange(const ModelChange &c)
{
    if (!shown)
        return;
    if (c.kind == ModelChange::Kind::Cleared) {
        activeKey = noChat;
        render();
        return;
    }
    if (home) {
        updateHome();
        return;
    }
    if (c.kind == ModelChange::Kind::Removed && c.index == ChatStore::wholeChat) {
        if (c.key == activeKey) {
            activeKey = noChat;
            closeConversation();
        }
        rebuildList();
        return;
    }
    const Chat *chat = chats.get(c.key);
    if (!chat)
        return;
    bool open = c.key == activeKey && container;
    switch (c.kind) {
    case ModelChange::Kind::Added:
        if (listed(*chat))
            addChatEntry(c.key);
        break;
    case ModelChange::Kind::Removed:
        if (open)
            removeFirstMessage();
        break;
    case ModelChange::Kind::Updated:
        if (open) {
            if (messages.size() == c.index) {
                // don't pull somebody reading older messages down, unless it is their own message
                bool follow = lv_obj_get_scroll_bottom(container) <= 8 || chat->messages[c.index].from == nodes.ownNode;
                appendMessage(*chat, c.index);
                fitFooters(c.index);
                if (follow)
                    scrollToBottom();
            } else {
                showConversation();
            }
            chats.markRead(c.key);
        }
        if (listed(*chat)) {
            addChatEntry(c.key);
            updateChatEntry(c.key);
            // the latest conversation moves to the top
            if (slot(MsgSlot::TabDirect) && mode == Mode::Direct && chatEntries.count(c.key))
                lv_obj_move_to_index(chatEntries[c.key], 0);
            if (!chatEntries.empty())
                setHidden(slot(MsgSlot::ListEmpty), true);
        }
        break;
    case ModelChange::Kind::Status:
        if (open && c.index < messages.size() && c.index < chat->messages.size())
            updateMessage(*chat, c.index);
        break;
    default:
        break;
    }
}

void MessagesPlugin::submit(void)
{
    lv_obj_t *input = slot(MsgSlot::Input);
    const Chat *chat = chats.get(activeKey);
    if (!input || !chat)
        return;
    std::string text(lv_textarea_get_text(input));
    text.erase(text.find_last_not_of(" \t\r\n") + 1);
    text.erase(0, text.find_first_not_of(" \t\r\n"));
    lv_textarea_set_text(input, "");
    if (!text.empty())
        emit(Intent::sendText(ChatStore::isGroupKey(activeKey) ? UINT32_MAX : chat->node, chat->channel, text.c_str()));
}

void MessagesPlugin::openKeyboard(void)
{
    lv_obj_t *panel = slot(MsgSlot::KeyboardPanel);
    lv_obj_t *input = slot(MsgSlot::Input);
    if (!panel || !input || keyboardOpen || !keyboardNeeded())
        return;
    if (!layout->hasWidget("virtual_keyboard")) {
        lv_obj_set_hidden(panel, false);
        GroupScope scope(group);
        t9 = t9_kb_create(panel, input);
        keyboardOpen = t9;
        lv_obj_remove_state(input, LV_STATE_FOCUSED);
        return;
    }
    if (!keyboard) {
        GroupScope scope(group);
        keyboard = layout->createWidget("virtual_keyboard", panel);
        if (!keyboard)
            return;
        lv_keyboard_set_textarea(keyboard, input);
        lv_obj_add_event_cb(
            keyboard, [](lv_event_t *e) { owner<MessagesPlugin>(e)->closeKeyboard(true); }, LV_EVENT_CANCEL, this);
    }
    lv_obj_set_hidden(panel, false);
    lv_obj_update_layout(panel);
    keyboardOpen = true;
    slideKeyboard(lv_obj_get_height(keyboard));
    lv_obj_add_state(input, LV_STATE_FOCUSED);
}

void MessagesPlugin::closeKeyboard(bool animate)
{
    lv_obj_t *panel = slot(MsgSlot::KeyboardPanel);
    keyboardOpen = false;
    if (t9) {
        t9_kb_del(t9);
        t9 = nullptr;
        setHidden(panel, true);
    }
    if (!keyboard || !panel)
        return;
    if (animate) {
        slideKeyboard(0);
        return;
    }
    lv_anim_delete(this, nullptr);
    lv_obj_delete(keyboard);
    keyboard = nullptr;
    setKeyboardHeight(0);
    lv_obj_set_hidden(panel, true);
}

// grows or shrinks the panel, so the keyboard slides in or out below the composer
void MessagesPlugin::slideKeyboard(int32_t height)
{
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, this);
    lv_anim_set_user_data(&anim, this);
    lv_anim_set_values(&anim, lv_obj_get_height(slot(MsgSlot::KeyboardPanel)), height);
    lv_anim_set_duration(&anim, keyboardSlideMs);
    lv_anim_set_path_cb(&anim, lv_anim_path_ease_out);
    lv_anim_set_exec_cb(&anim, [](void *var, int32_t v) { static_cast<MessagesPlugin *>(var)->setKeyboardHeight(v); });
    lv_anim_set_completed_cb(&anim, [](lv_anim_t *a) {
        auto *self = static_cast<MessagesPlugin *>(lv_anim_get_user_data(a));
        if (!self->keyboardOpen && self->keyboard) {
            lv_obj_delete(self->keyboard);
            self->keyboard = nullptr;
            setHidden(self->slot(MsgSlot::KeyboardPanel), true);
        }
    });
    lv_anim_start(&anim);
}

// the newest message stays in view while the list changes its height with the panel
void MessagesPlugin::setKeyboardHeight(int32_t height)
{
    bool atBottom = container && lv_obj_get_scroll_bottom(container) <= 8;
    lv_obj_set_height(slot(MsgSlot::KeyboardPanel), height);
    if (!container)
        return;
    if (atBottom)
        scrollToBottom();
    lv_obj_update_layout(container);
    lv_obj_readjust_scroll(container, LV_ANIM_OFF);
}

void MessagesPlugin::openTapbacks(lv_obj_t *bubble)
{
    closeTapbacks();
    uint32_t id = (uint32_t)(uintptr_t)lv_obj_get_user_data(bubble);
    if (!id)
        return;
    focusBeforeTapback = group ? lv_group_get_focused(group) : nullptr;
    {
        GroupScope scope(group);
        tapbackMenu = layout->createWidget("tapback_menu", screen);
    }
    lv_obj_t *bar = child(tapbackMenu, "tapback_bar");
    if (!bar)
        return;
    tapbackMessage = id;
    lv_obj_add_event_cb(
        tapbackMenu,
        [](lv_event_t *e) {
            if (lv_event_get_target_obj(e) == lv_event_get_current_target_obj(e))
                owner<MessagesPlugin>(e)->closeTapbacks();
        },
        ActivateEvent, this);
    for (size_t i = 0; i < tapbackCount; i++) {
        char name[16];
        snprintf(name, sizeof(name), "tapback_%u", (unsigned)i);
        lv_obj_t *button = child(bar, name);
        if (!button)
            continue;
        lv_obj_t *icon = child(button, "emoji_image");
        const void *image = tapbackImage(*layout, displayText(tapbacks[i].emoji), false);
        if (icon && image)
            lv_image_set_src(icon, image);
        lv_obj_set_user_data(button, (void *)(uintptr_t)i);
        lv_obj_add_event_cb(
            button,
            [](lv_event_t *e) {
                owner<MessagesPlugin>(e)->sendTapback(
                    (size_t)(uintptr_t)lv_obj_get_user_data(lv_event_get_current_target_obj(e)));
            },
            ActivateEvent, this);
    }

    // above the message if there is room, else below it
    lv_obj_update_layout(screen);
    lv_area_t area;
    lv_obj_get_coords(bubble, &area);
    int32_t width = lv_obj_get_width(bar), height = lv_obj_get_height(bar);
    int32_t x = std::max<int32_t>(8, std::min<int32_t>(area.x1, lv_obj_get_width(screen) - width - 8));
    int32_t y = area.y1 - height - 8;
    if (y < 8)
        y = area.y2 + 8;
    lv_obj_set_pos(bar, x, y);
    if (group)
        lv_group_focus_obj(child(bar, "tapback_0"));
}

void MessagesPlugin::closeTapbacks(void)
{
    if (!tapbackMenu)
        return;
    // else the group moves the focus to a message and scrolls there
    if (focusBeforeTapback && lv_obj_is_valid(focusBeforeTapback))
        lv_group_focus_obj(focusBeforeTapback);
    focusBeforeTapback = nullptr;
    lv_obj_set_hidden(tapbackMenu, true);
    // may be called from one of its own events
    lv_obj_delete_async(tapbackMenu);
    tapbackMenu = nullptr;
}

void MessagesPlugin::sendTapback(size_t which)
{
    closeTapbacks();
    const Chat *chat = chats.get(activeKey);
    if (!chat || which >= tapbackCount)
        return;
    emit(Intent::sendReaction(ChatStore::isGroupKey(activeKey) ? UINT32_MAX : chat->node, chat->channel, tapbackMessage,
                              tapbacks[which].emoji));
}

void MessagesPlugin::inputEvent(lv_event_t *e)
{
    auto *self = owner<MessagesPlugin>(e);
    lv_obj_t *input = lv_event_get_current_target_obj(e);
    switch (lv_event_get_code(e)) {
    case LV_EVENT_VALUE_CHANGED:
        if (strlen(lv_textarea_get_text(input)) > maxTextBytes) {
            if (lv_textarea_get_cursor_pos(input) == 0)
                lv_textarea_set_cursor_pos(input, LV_TEXTAREA_CURSOR_LAST);
            lv_textarea_delete_char(input);
        }
        break;
    case LV_EVENT_READY: // Enter, or the keyboard's OK key
        self->submit();
        if (self->t9)
            self->closeKeyboard(false);
        break;
    case LV_EVENT_KEY: {
        uint32_t key = *static_cast<uint32_t *>(lv_event_get_param(e));
        if (key == LV_KEY_ESC) {
            if (!self->keyboardOpen)
                lv_textarea_set_text(input, "");
            self->goBack();
        } else if (key == '\r') {
            self->submit();
        }
        break;
    }
    case LV_EVENT_CLICKED:
        self->openKeyboard();
        break;
    case LV_EVENT_FOCUSED:
        // the small T9 keyboard opens with the focus, as encoder devices expect
        if (!self->layout->hasWidget("virtual_keyboard"))
            self->openKeyboard();
        break;
    default:
        break;
    }
}
