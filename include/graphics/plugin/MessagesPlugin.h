#pragma once

#include "graphics/model/ChatStore.h"
#include "graphics/model/NodeDirectory.h"
#include "graphics/plugin/GfxPlugin.h"
#include "input/lv_t9_keyboard.h"
#include <unordered_map>
#include <vector>

/**
 * Messages - list of chats and the messages of the active chat, both rebuilt
 * from the ChatStore. Navigation args (Intent::openChat): arg0 = node (0 for a channel), arg1 = channel.
 */
class MessagesPlugin : public GfxPlugin
{
  public:
    static constexpr uint32_t noChat = UINT32_MAX;

    MessagesPlugin(ChatStore &chats, NodeDirectory &nodes) : GfxPlugin(Route::Chats, "Messages"), chats(chats), nodes(nodes) {}

    void setArgs(uint32_t arg0, uint32_t arg1) override;
    void onShow(void) override;

  protected:
    const char *const *slotNames(size_t &count) const override;
    void onAttach(void) override;
    void onDetach(void) override;
    lv_obj_t *defaultFocus(void) override;

  private:
    void showChatList(void);
    void showChat(uint32_t key);
    void addChatEntry(const Chat &chat);
    void updateChatEntry(const Chat &chat);
    void appendMessage(const Chat &chat, size_t index);
    void applyStatus(lv_obj_t *entry, const ChatMessage &msg);
    void submit(const char *text);
    void chatTitle(const Chat &chat, char *buf, size_t len) const;
    static void inputEvent(lv_event_t *e);

    ChatStore &chats;
    NodeDirectory &nodes;
    uint32_t activeKey = noChat;
    lv_obj_t *container = nullptr;
    std::unordered_map<uint32_t, lv_obj_t *> chatEntries;
    std::vector<lv_obj_t *> messageEntries;
    t9_kb_t *kb = nullptr;
};
