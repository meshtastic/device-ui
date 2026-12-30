#include "graphics/model/ChatStore.h"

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
    if (chat.messages.size() >= maxMessagesPerChat)
        chat.messages.pop_front();
    chat.messages.push_back(msg);
    if (countUnread && msg.from != ownNode) {
        chat.unread++;
        updateUnread();
    }
    publisher.publish(ModelChange::Kind::Updated, key, chat.messages.size() - 1);
    return key;
}

bool ChatStore::setStatus(uint32_t requestId, ChatMessage::Status status)
{
    for (auto &it : chats) {
        auto &msgs = it.second.messages;
        for (size_t i = msgs.size(); i-- > 0;) {
            if (msgs[i].requestId == requestId) {
                msgs[i].status = status;
                publisher.publish(ModelChange::Kind::Status, it.first, i);
                return true;
            }
        }
    }
    return false;
}

void ChatStore::markRead(uint32_t key)
{
    auto it = chats.find(key);
    if (it == chats.end() || it->second.unread == 0)
        return;
    it->second.unread = 0;
    updateUnread();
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
