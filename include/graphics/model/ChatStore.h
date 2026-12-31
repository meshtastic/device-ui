#pragma once

#include "graphics/model/Subjects.h"
#include <deque>
#include <functional>
#include <map>
#include <stdint.h>
#include <string>
#include <vector>

// tapback: one per sender and message, a newer one replaces it
struct Reaction {
    uint32_t from = 0;
    uint32_t id = 0; // packet id, to match the delivery report of our own tapbacks
    bool failed = false;
    std::string emoji;
};

struct ChatMessage {
    // Sent: our message without delivery information (restored from the log)
    enum class Status : uint8_t { Received = 0, Sent, Pending, Heard, Acked, Failed };
    uint32_t from = 0;
    uint32_t to = 0;
    uint8_t channel = 0;
    uint32_t time = 0;
    uint32_t id = 0;      // packet id, 0 if unknown
    uint32_t replyId = 0; // packet id of the message answered
    Status status = Status::Received;
    uint8_t error = 0;   // meshtastic_Routing_Error when Failed
    int16_t ackRssi = 0; // of the delivery report, 0 if unknown
    std::string text;
    std::vector<Reaction> reactions;
};

struct Chat {
    uint32_t key = 0;  // channel index (< 8) for group chats, node number for direct messages
    uint32_t node = 0; // 0 for group chats
    uint8_t channel = 0;
    uint16_t unread = 0;
    std::deque<ChatMessage> messages;

    uint32_t lastTime(void) const { return messages.empty() ? 0 : messages.back().time; }
};

/**
 * All conversations, independent of any widget. Changes are published through
 * `changes()`: Added (key = chat), Updated (key = chat, index = new message index),
 * Status (key, index: delivery or tapbacks changed), Removed (key, index = message index or
 * wholeChat) and Cleared. The total number of unread messages is written to the INT subject passed to init().
 */
class ChatStore
{
  public:
    static constexpr size_t maxMessagesPerChat = 100;
    static constexpr uint32_t wholeChat = UINT32_MAX;

    void init(lv_subject_t *unreadCounter);

    static uint32_t keyFor(uint32_t from, uint32_t to, uint8_t channel, uint32_t ownNode);
    static bool isGroupKey(uint32_t key) { return key < 8; }

    Chat &ensureChat(uint32_t key, uint32_t node, uint8_t channel);
    // appends a message to the chat it belongs to; returns the chat key
    uint32_t addMessage(const ChatMessage &msg, uint32_t ownNode, bool countUnread);
    // attach a tapback to the message with packet id replyId; false if that message is unknown
    bool addReaction(uint32_t replyId, const Reaction &reaction);
    // delivery report for our message or tapback with packet id `id`
    bool setDelivery(uint32_t id, ChatMessage::Status status, uint8_t error = 0, int16_t rssi = 0);
    // no report arrived in time: fail what is still pending
    void expire(uint32_t id, uint8_t error);
    void markRead(uint32_t key);
    void remove(uint32_t key);
    void clear(void);

    const Chat *get(uint32_t key) const;
    void forEach(const std::function<void(const Chat &)> &fn) const;
    size_t size(void) const { return chats.size(); }

    ChangePublisher &changes(void) { return publisher; }

  private:
    bool findMessage(uint32_t id, Chat *&chat, size_t &index);
    void updateUnread(void);

    std::map<uint32_t, Chat> chats;
    ChangePublisher publisher;
    lv_subject_t *unreadSubject = nullptr;
};
