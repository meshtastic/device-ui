#include "graphics/model/ChatStore.h"
#include <algorithm>

void ChatStore::init(lv_subject_t *unreadCounter)
{
    publisher.init();
    unreadSubject = unreadCounter;
}

uint32_t ChatStore::keyFor(uint32_t from, uint32_t to, uint8_t channel, uint32_t ownNode)
{
    if (to == UINT32_MAX)
        return channel;
    return from == ownNode ? to : from;
}

Chat &ChatStore::ensureChat(uint32_t key, uint32_t node, uint8_t channel)
{
    auto it = chats.find(key);
    if (it != chats.end())
        return it->second;
    Chat &chat = chats[key];
    chat.key = key;
    chat.node = node;
    chat.channel = channel;
    publisher.publish(ModelChange::Kind::Added, key);
    return chat;
}

uint32_t ChatStore::addMessage(const ChatMessage &msg, uint32_t ownNode, bool countUnread)
{
    uint32_t key = keyFor(msg.from, msg.to, msg.channel, ownNode);
    Chat &chat = ensureChat(key, isGroupKey(key) ? 0 : key, msg.channel);
    if (chat.messages.size() >= maxMessagesPerChat) {
        chat.messages.pop_front();
        publisher.publish(ModelChange::Kind::Removed, key, 0);
    }
    chat.messages.push_back(msg);
    if (countUnread && msg.from != ownNode) {
        chat.unread++;
        updateUnread();
    }
    publisher.publish(ModelChange::Kind::Updated, key, chat.messages.size() - 1);
    return key;
}

bool ChatStore::findMessage(uint32_t id, Chat *&chat, size_t &index)
{
    if (!id)
        return false;
    for (auto &it : chats) {
        auto &msgs = it.second.messages;
        for (size_t i = msgs.size(); i-- > 0;) {
            if (msgs[i].id == id) {
                chat = &it.second;
                index = i;
                return true;
            }
        }
    }
    return false;
}

bool ChatStore::addReaction(uint32_t replyId, const Reaction &reaction)
{
    Chat *chat = nullptr;
    size_t index = 0;
    if (reaction.emoji.empty() || !findMessage(replyId, chat, index))
        return false;
    auto &reactions = chat->messages[index].reactions;
    auto it = std::find_if(reactions.begin(), reactions.end(), [&](const Reaction &r) { return r.from == reaction.from; });
    if (it != reactions.end())
        *it = reaction;
    else
        reactions.push_back(reaction);
    publisher.publish(ModelChange::Kind::Status, chat->key, index);
    return true;
}

bool ChatStore::setDelivery(uint32_t id, ChatMessage::Status status, uint8_t error, int16_t rssi)
{
    Chat *chat = nullptr;
    size_t index = 0;
    if (findMessage(id, chat, index)) {
        ChatMessage &msg = chat->messages[index];
        // a confirmation is final; a late implicit ack must not take it back
        if (msg.status == ChatMessage::Status::Received || msg.status == ChatMessage::Status::Acked)
            return true;
        msg.status = status;
        msg.error = status == ChatMessage::Status::Failed ? error : 0;
        if (rssi)
            msg.ackRssi = rssi;
        publisher.publish(ModelChange::Kind::Status, chat->key, index);
        return true;
    }
    for (auto &it : chats) {
        auto &msgs = it.second.messages;
        for (size_t i = msgs.size(); id && i-- > 0;) {
            for (Reaction &r : msgs[i].reactions) {
                if (r.id == id) {
                    r.failed = status == ChatMessage::Status::Failed;
                    publisher.publish(ModelChange::Kind::Status, it.first, i);
                    return true;
                }
            }
        }
    }
    return false;
}

void ChatStore::expire(uint32_t id, uint8_t error)
{
    Chat *chat = nullptr;
    size_t index = 0;
    if (findMessage(id, chat, index) && chat->messages[index].status == ChatMessage::Status::Pending)
        setDelivery(id, ChatMessage::Status::Failed, error);
}

void ChatStore::markRead(uint32_t key)
{
    auto it = chats.find(key);
    if (it == chats.end() || it->second.unread == 0)
        return;
    it->second.unread = 0;
    updateUnread();
}

void ChatStore::remove(uint32_t key)
{
    if (!chats.erase(key))
        return;
    updateUnread();
    publisher.publish(ModelChange::Kind::Removed, key, wholeChat);
}

void ChatStore::clear(void)
{
    chats.clear();
    updateUnread();
    publisher.publish(ModelChange::Kind::Cleared, 0);
}

const Chat *ChatStore::get(uint32_t key) const
{
    auto it = chats.find(key);
    return it == chats.end() ? nullptr : &it->second;
}

void ChatStore::forEach(const std::function<void(const Chat &)> &fn) const
{
    for (const auto &it : chats)
        fn(it.second);
}

void ChatStore::updateUnread(void)
{
    int32_t total = 0;
    for (const auto &it : chats)
        total += it.second.unread;
    if (unreadSubject)
        lv_subject_set_int(unreadSubject, total);
}
