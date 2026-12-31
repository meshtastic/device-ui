#pragma once

#include "graphics/model/ChatStore.h"
#include "graphics/model/NodeDirectory.h"
#include "graphics/plugin/GfxPlugin.h"
#include "input/lv_t9_keyboard.h"
#include <functional>
#include <unordered_map>
#include <vector>

/**
 * Messages - conversations of the ChatStore.
 *
 * Plain navigation shows the entry window (group channels or direct messages); Intent::openChat() goes
 * straight to a conversation. Layouts with a "split_view" keep the conversation list beside the open
 * conversation, others show one of both. Widgets and components a layout lacks are left out.
 */
class MessagesPlugin : public GfxPlugin
{
  public:
    static constexpr uint32_t noChat = UINT32_MAX;

    MessagesPlugin(ChatStore &chats, NodeDirectory &nodes) : GfxPlugin(Route::Chats, "Messages"), chats(chats), nodes(nodes) {}

    // whether text can be typed without the on-screen keyboard
    void setPhysicalKeyboard(std::function<bool()> fn) { physicalKeyboard = std::move(fn); }

    void setArgs(uint32_t node, uint32_t channel) override;
    void onShow(void) override;
    void task_handler(time_t now) override;

  protected:
    const char *const *slotNames(size_t &count) const override;
    void onAttach(void) override;
    void onDetach(void) override;
    lv_obj_t *defaultFocus(void) override;

  private:
    enum class Mode : uint8_t { Channels, Direct };
    struct Entry {
        lv_obj_t *separator = nullptr; // date line above the message, if it starts a day
        lv_obj_t *widget = nullptr;
    };

    void render(void);
    void goBack(void);
    void showList(Mode m);
    void openChat(uint32_t key);
    bool listed(const Chat &chat) const;

    void updateHome(void);
    void rebuildList(void);
    void addChatEntry(uint32_t key);
    void updateChatEntry(uint32_t key);

    void showConversation(void);
    void closeConversation(void);
    void updateHeader(void);
    void appendMessage(const Chat &chat, size_t index);
    void updateMessage(const Chat &chat, size_t index);
    void removeFirstMessage(void);
    void applyStatus(lv_obj_t *widget, const Chat &chat, const ChatMessage &msg);
    void applyReactions(lv_obj_t *widget, const ChatMessage &msg);
    void fitFooters(size_t first);
    void scrollToBottom(void);
    void onChatChange(const ModelChange &change);

    void submit(void);
    bool keyboardNeeded(void) const { return !physicalKeyboard || !physicalKeyboard(); }
    void openKeyboard(void);
    void closeKeyboard(bool animate);
    void slideKeyboard(int32_t height);
    void setKeyboardHeight(int32_t height);
    void openTapbacks(lv_obj_t *bubble);
    void closeTapbacks(void);
    void sendTapback(size_t which);
    static void inputEvent(lv_event_t *e);

    ChatStore &chats;
    NodeDirectory &nodes;
    std::function<bool()> physicalKeyboard;

    // kept while the screen is deleted
    Mode mode = Mode::Channels;
    uint32_t activeKey = noChat;
    bool home = true;      // the entry window is shown
    bool fromHome = false; // back returns to the entry window

    bool shown = false;
    lv_obj_t *container = nullptr; // messages of the active chat
    std::unordered_map<uint32_t, lv_obj_t *> chatEntries;
    std::vector<Entry> messages;
    uint32_t lastDay = 0;
    lv_obj_t *keyboard = nullptr;
    bool keyboardOpen = false;
    t9_kb_t *t9 = nullptr;
    lv_obj_t *tapbackMenu = nullptr;
    lv_obj_t *focusBeforeTapback = nullptr;
    uint32_t tapbackMessage = 0; // packet id
    time_t lastHeader = 0;
};
