#include "graphics/plugin/MessagesPlugin.h"
#include "graphics/layout/ColorPalette.h"
#include "graphics/model/UIModel.h"
#include "input/InputDriver.h"
#include "lv_i18n.h"
#include <ctime>
#include <string.h>
#include <string>

static void setChildText(lv_obj_t *root, const char *name, const char *text)
{
    if (lv_obj_t *lbl = root ? lv_obj_find_by_name(root, name) : nullptr)
        lv_label_set_text(lbl, text);
}

enum class MsgSlot : size_t { Back = 0, Title, ChatsPanel, ChatPanel, Input, KeyboardPanel, Count };
static const char *const msgSlots[] = {"back_button|top_chat_back_button",
                                       "chat_title|top_chat_label",
                                       "chats_panel",
                                       "chat_panel",
                                       "message_input_area",
                                       "keyboard_panel"};
static_assert(sizeof(msgSlots) / sizeof(msgSlots[0]) == static_cast<size_t>(MsgSlot::Count), "slot table");

const char *const *MessagesPlugin::slotNames(size_t &count) const
{
    count = static_cast<size_t>(MsgSlot::Count);
    return msgSlots;
}

void MessagesPlugin::setArgs(uint32_t node, uint32_t channel)
{
    if (node == 0 && channel == 0 && activeKey == noChat)
        return; // plain navigation: keep showing the chat list
    activeKey = node ? node : channel;
    chats.ensureChat(activeKey, node, (uint8_t)channel);
}

void MessagesPlugin::onAttach(void)
{
    // back leaves an open chat first, then the screen
    if (lv_obj_t *back = slot(MsgSlot::Back)) {
        lv_obj_add_event_cb(
            back,
            [](lv_event_t *e) {
                auto *self = static_cast<MessagesPlugin *>(lv_event_get_user_data(e));
                if (self->activeKey != noChat && self->slot(MsgSlot::ChatsPanel)) {
                    self->activeKey = noChat;
                    self->showChatList();
                } else {
                    self->emit(Intent::back());
                }
            },
            ActivateEvent, this);
    }
    if (lv_obj_t *input = slot(MsgSlot::Input))
        lv_obj_add_event_cb(input, inputEvent, LV_EVENT_ALL, this);
    if (lv_obj_t *kbPanel = slot(MsgSlot::KeyboardPanel))
        lv_obj_set_hidden(kbPanel, true);

    chats.forEach([this](const Chat &c) { addChatEntry(c); });
    observe(chats.changes(), [this](const ModelChange &c) {
        if (c.kind == ModelChange::Kind::Cleared) {
            activeKey = noChat;
            for (auto &it : chatEntries)
                lv_obj_delete(it.second);
            chatEntries.clear();
            showChatList();
            return;
        }
        const Chat *chat = chats.get(c.key);
        if (!chat)
            return;
        switch (c.kind) {
        case ModelChange::Kind::Added:
            addChatEntry(*chat);
            break;
        case ModelChange::Kind::Updated:
            updateChatEntry(*chat);
            if (c.key == activeKey && container) {
                appendMessage(*chat, c.index);
                chats.markRead(c.key);
            }
            break;
        case ModelChange::Kind::Status:
            if (c.key == activeKey && c.index < messageEntries.size() && c.index < chat->messages.size())
                applyStatus(messageEntries[c.index], chat->messages[c.index]);
            break;
        default:
            break;
        }
    });
}

void MessagesPlugin::onDetach(void)
{
    if (kb) {
        t9_kb_del(kb);
        kb = nullptr;
    }
    container = nullptr;
    chatEntries.clear();
    messageEntries.clear();
}

void MessagesPlugin::onShow(void)
{
    if (activeKey != noChat)
        showChat(activeKey);
    else
        showChatList();
}

lv_obj_t *MessagesPlugin::defaultFocus(void)
{
    if (activeKey != noChat && slot(MsgSlot::Input))
        return slot(MsgSlot::Input);
    return slot(MsgSlot::Back);
}

void MessagesPlugin::chatTitle(const Chat &chat, char *buf, size_t len) const
{
    if (ChatStore::isGroupKey(chat.key)) {
        const char *name = model ? model->channelName[chat.channel].get() : "";
        snprintf(buf, len, "%s", *name ? name : _("Channel"));
    } else if (const NodeSummary *n = nodes.get(chat.node)) {
        snprintf(buf, len, "%s", n->longName[0] ? n->longName : n->shortName);
    } else {
        snprintf(buf, len, "!%08x", (unsigned)chat.node);
    }
}

void MessagesPlugin::addChatEntry(const Chat &chat)
{
    lv_obj_t *panel = slot(MsgSlot::ChatsPanel);
    if (!panel || chatEntries.count(chat.key))
        return;
    GroupScope scope(group);
    lv_obj_t *entry = layout->createWidget("chat_entry", panel);
    if (!entry)
        return;
    chatEntries[chat.key] = entry;
    onActivate(entry, Intent::openChat(chat.node, chat.channel));
    updateChatEntry(chat);
}

void MessagesPlugin::updateChatEntry(const Chat &chat)
{
    auto it = chatEntries.find(chat.key);
    if (it == chatEntries.end())
        return;
    char id[16], title[48];
    if (ChatStore::isGroupKey(chat.key))
        snprintf(id, sizeof(id), "%u", (unsigned)chat.channel);
    else if (const NodeSummary *n = nodes.get(chat.node))
        snprintf(id, sizeof(id), "%s", n->shortName);
    else
        snprintf(id, sizeof(id), "%04x", (unsigned)(chat.node & 0xffff));
    chatTitle(chat, title, sizeof(title));
    if (chat.unread) {
        char withCount[64];
        snprintf(withCount, sizeof(withCount), "%s (%u)", title, (unsigned)chat.unread);
        setChildText(it->second, "chat_name", withCount);
    } else {
        setChildText(it->second, "chat_name", title);
    }
    setChildText(it->second, "chat_id", id);
}

void MessagesPlugin::showChatList(void)
{
    lv_obj_t *list = slot(MsgSlot::ChatsPanel);
    lv_obj_t *chat = slot(MsgSlot::ChatPanel);
    if (chat)
        lv_obj_set_hidden(chat, true);
    if (list)
        lv_obj_set_hidden(list, false);
    if (lv_obj_t *title = slot(MsgSlot::Title))
        lv_label_set_text_fmt(title, _("%d active chat(s)"), (int)chats.size());
    if (container) {
        lv_obj_delete(container);
        container = nullptr;
    }
    messageEntries.clear();
}

void MessagesPlugin::showChat(uint32_t key)
{
    const Chat *chat = chats.get(key);
    lv_obj_t *chatPanel = slot(MsgSlot::ChatPanel);
    if (!chat || !chatPanel) {
        showChatList();
        return;
    }
    if (lv_obj_t *list = slot(MsgSlot::ChatsPanel))
        lv_obj_set_hidden(list, true);
    lv_obj_set_hidden(chatPanel, false);
    if (lv_obj_t *title = slot(MsgSlot::Title)) {
        char buf[48];
        chatTitle(*chat, buf, sizeof(buf));
        lv_label_set_text(title, buf);
    }
    if (container)
        lv_obj_delete(container);
    messageEntries.clear();
    {
        GroupScope scope(group);
        container = layout->createWidget("message_container", chatPanel);
    }
    if (container) {
        // keep the input area below the message list
        if (lv_obj_t *input = slot(MsgSlot::Input))
            lv_obj_move_to_index(container, lv_obj_get_index(input));
        for (size_t i = 0; i < chat->messages.size(); i++)
            appendMessage(*chat, i);
    }
    chats.markRead(key);
    updateChatEntry(*chat);
    if (lv_obj_t *input = slot(MsgSlot::Input)) {
        lv_obj_remove_state(input, lv_state_t(LV_STATE_CHECKED | LV_STATE_PRESSED));
        if (group)
            lv_group_focus_obj(input);
    }
}

void MessagesPlugin::appendMessage(const Chat &chat, size_t index)
{
    if (!container || index >= chat.messages.size())
        return;
    const ChatMessage &msg = chat.messages[index];
    bool sent = msg.from == nodes.ownNode;
    lv_obj_t *entry;
    {
        GroupScope scope(group);
        entry = layout->createWidget(sent ? "sent_message" : "received_message", container);
    }
    if (!entry)
        return;
    char ts[48] = "";
    time_t t = msg.time;
    if (t > 1000000) {
        std::tm tm{};
        localtime_r(&t, &tm);
        strftime(ts, sizeof(ts), "%H:%M", &tm);
    }
    if (!sent && ChatStore::isGroupKey(chat.key)) {
        const NodeSummary *n = nodes.get(msg.from);
        size_t len = strlen(ts);
        if (n && n->shortName[0])
            snprintf(ts + len, sizeof(ts) - len, " %s", n->shortName);
        else
            snprintf(ts + len, sizeof(ts) - len, " %04x", (unsigned)(msg.from & 0xffff));
    }
    setChildText(entry, "time_label", ts);
    setChildText(entry, "text_label", msg.text.c_str());
    if (sent)
        applyStatus(entry, msg);
    if (messageEntries.size() <= index)
        messageEntries.resize(index + 1, nullptr);
    messageEntries[index] = entry;
    lv_obj_scroll_to_view(entry, LV_ANIM_OFF);
}

void MessagesPlugin::applyStatus(lv_obj_t *entry, const ChatMessage &msg)
{
    if (!entry || msg.status == ChatMessage::Status::Received)
        return;
    lv_color_t color = msg.status == ChatMessage::Status::Failed  ? colors::danger()
                       : msg.status == ChatMessage::Status::Acked ? colors::signal_good()
                                                                  : colors::signal_fair();
    lv_obj_set_style_border_color(entry, color, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(entry, 1, LV_PART_MAIN | LV_STATE_DEFAULT);
}

void MessagesPlugin::submit(const char *text)
{
    if (!text || !*text || activeKey == noChat)
        return;
    const Chat *chat = chats.get(activeKey);
    if (!chat)
        return;
    if (ChatStore::isGroupKey(activeKey))
        emit(Intent::sendText(UINT32_MAX, chat->channel, text));
    else
        emit(Intent::sendText(chat->node, chat->channel, text));
}

void MessagesPlugin::inputEvent(lv_event_t *e)
{
    auto *self = static_cast<MessagesPlugin *>(lv_event_get_user_data(e));
    lv_obj_t *input = lv_event_get_target_obj(e);
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_KEY) {
        uint32_t key = *(uint32_t *)lv_event_get_param(e);
        if (key == LV_KEY_ESC) {
            lv_textarea_set_text(input, "");
            self->emit(Intent::back());
        } else if (key == 0x0D) {
            // the textarea has already inserted the return char; strip it from a copy
            std::string txt(lv_textarea_get_text(input));
            if (!txt.empty())
                txt.pop_back();
            self->submit(txt.c_str());
            lv_textarea_set_text(input, "");
        }
    } else if (code == LV_EVENT_READY) {
        std::string txt(lv_textarea_get_text(input));
        self->submit(txt.c_str());
        lv_textarea_set_text(input, "");
        if (self->kb) {
            lv_obj_set_hidden(self->kb->container, true);
            t9_kb_del(self->kb);
            self->kb = nullptr;
        }
    } else if (code == LV_EVENT_FOCUSED) {
        lv_obj_t *kbPanel = self->slot(MsgSlot::KeyboardPanel);
        if (kbPanel && !InputDriver::instance()->hasKeyboardDevice() && !self->kb) {
            lv_obj_set_hidden(kbPanel, false);
            GroupScope scope(self->group);
            self->kb = t9_kb_create(kbPanel, input);
            lv_obj_remove_state(input, LV_STATE_FOCUSED);
        }
    }
}
