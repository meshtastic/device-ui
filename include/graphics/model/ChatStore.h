#pragma once

#include "graphics/model/Subjects.h"
#include <deque>
#include <functional>
#include <map>
#include <stdint.h>
#include <string>

struct ChatMessage {
    enum class Status : uint8_t { Received = 0, Pending, Acked, Failed };
    uint32_t from = 0;
    uint32_t to = 0;
    uint8_t channel = 0;
    uint32_t time = 0;
    uint32_t requestId = 0;
    Status status = Status::Received;
    std::string text;
};

struct Chat {
    uint32_t key = 0;  // channel index (< 8) for group chats, node number for direct messages
    uint32_t node = 0; // 0 for group chats
    uint8_t channel = 0;
    uint16_t unread = 0;
    std::deque<ChatMessage> messages;
};

/**
 * All conversations, independent of any widget. Changes are published through
 * `changes()`: Added (key = chat), Updated (key = chat, index = message index),
 * Status (key, index), Removed/Cleared. The total number of unread messages is written to the INT subject passed to init().
 */
class ChatStore
{
  public:
    static constexpr size_t maxMessagesPerChat = 100;

    void init(lv_subject_t *unreadCounter);

    static uint32_t keyFor(uint32_t from, uint32_t to, uint8_t channel, uint32_t ownNode);
    static bool isGroupKey(uint32_t key) { return key < 8; }

    Chat &ensureChat(uint32_t key, uint32_t node, uint8_t channel);
    // appends a message to the chat it belongs to; returns the chat key
    uint32_t addMessage(const ChatMessage &msg, uint32_t ownNode, bool countUnread);
    bool setStatus(uint32_t requestId, ChatMessage::Status status);
    void markRead(uint32_t key);
    void clear(void);

    const Chat *get(uint32_t key) const;
    void forEach(const std::function<void(const Chat &)> &fn) const;
    size_t size(void) const { return chats.size(); }

    ChangePublisher &changes(void) { return publisher; }

  private:
    void updateUnread(void);

    std::map<uint32_t, Chat> chats;
    ChangePublisher publisher;
    lv_subject_t *unreadSubject = nullptr;
};
