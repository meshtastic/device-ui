/*
 * ChatStore (source/graphics/model/ChatStore.cpp): the conversations the messages screen draws.
 * Delivery reports arrive in any order (a relay's implicit ack, the recipient's ack, a timeout) and
 * tapbacks refer to a packet id. Guards against a late report undoing a confirmation, a timeout
 * failing a delivered message, and tapbacks piling up per sender or showing as separate messages.
 */
#include "graphics/model/ChatStore.h"

#include <doctest/doctest.h>

namespace
{
constexpr uint32_t own = 0x100, peer = 0x200;

ChatMessage sentTo(uint32_t to, uint32_t id)
{
    ChatMessage m;
    m.from = own;
    m.to = to;
    m.id = id;
    m.status = ChatMessage::Status::Pending;
    m.text = "hi";
    return m;
}

const ChatMessage &first(const ChatStore &store, uint32_t key)
{
    return store.get(key)->messages.front();
}
} // namespace

TEST_CASE("ChatStore keeps a confirmation against later reports")
{
    ChatStore store;
    store.addMessage(sentTo(peer, 1), own, false);
    CHECK(store.setDelivery(1, ChatMessage::Status::Heard, 0, -90));
    store.expire(1, 3); // no longer pending
    CHECK(first(store, peer).status == ChatMessage::Status::Heard);
    store.setDelivery(1, ChatMessage::Status::Acked, 0, -100);
    store.setDelivery(1, ChatMessage::Status::Heard, 0, -80);
    store.setDelivery(1, ChatMessage::Status::Failed, 5);
    CHECK(first(store, peer).status == ChatMessage::Status::Acked);
    CHECK(first(store, peer).ackRssi == -100);
    CHECK(first(store, peer).error == 0);
}

TEST_CASE("ChatStore fails a pending message with its routing error")
{
    ChatStore store;
    store.addMessage(sentTo(peer, 1), own, false);
    store.expire(1, 3);
    CHECK(first(store, peer).status == ChatMessage::Status::Failed);
    CHECK(first(store, peer).error == 3);
}

TEST_CASE("ChatStore attaches one tapback per sender to the message it answers")
{
    ChatStore store;
    store.addMessage(sentTo(UINT32_MAX, 7), own, false);
    CHECK(store.addReaction(7, {peer, 0, false, "a"}));
    CHECK(store.addReaction(7, {peer, 0, false, "b"}));
    CHECK(store.addReaction(7, {0x300, 0, false, "a"}));
    CHECK_FALSE(store.addReaction(8, {peer, 0, false, "a"}));
    CHECK_FALSE(store.addReaction(0, {peer, 0, false, "a"}));
    const ChatMessage &msg = first(store, 0);
    REQUIRE(msg.reactions.size() == 2);
    CHECK(msg.reactions[0].emoji == "b");
    CHECK(store.get(0)->messages.size() == 1);
}

TEST_CASE("ChatStore marks only the failed tapback of its own")
{
    ChatStore store;
    store.addMessage(sentTo(peer, 1), own, false);
    store.addReaction(1, {own, 9, false, "a"});
    CHECK(store.setDelivery(9, ChatMessage::Status::Failed, 5));
    CHECK(first(store, peer).reactions[0].failed);
    CHECK(first(store, peer).status == ChatMessage::Status::Pending);
}

TEST_CASE("ChatStore drops the oldest message beyond its limit")
{
    ChatStore store;
    for (uint32_t i = 1; i <= ChatStore::maxMessagesPerChat + 1; i++)
        store.addMessage(sentTo(peer, i), own, false);
    CHECK(store.get(peer)->messages.size() == ChatStore::maxMessagesPerChat);
    CHECK(first(store, peer).id == 2);
    store.remove(peer);
    CHECK(store.get(peer) == nullptr);
}
