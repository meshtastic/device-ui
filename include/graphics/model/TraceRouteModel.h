#pragma once

#include "graphics/model/Subjects.h"
#include <stdint.h>
#include <utility>
#include <vector>

struct TraceHop {
    uint32_t num = 0; // UINT32_MAX for a hop that did not identify itself
    bool hasSnr = false;
    float snr = 0.0f; // measured by this hop when it received the packet
};

/**
 * The trace route last requested; changes are published with key = target node.
 */
class TraceRouteModel
{
  public:
    enum class State : uint8_t { Idle, Pending, Done, Failed };

    void init(void) { publisher.init(); }

    void start(uint32_t node, uint32_t request)
    {
        target = node;
        requestId = request;
        change(State::Pending, 0);
    }
    // towards: own node to target, back: target to own node (empty if the reply had none)
    void finish(std::vector<TraceHop> to, std::vector<TraceHop> back)
    {
        towardsHops = std::move(to);
        backHops = std::move(back);
        change(State::Done, 0);
    }
    // error: meshtastic_Routing_Error, 0 for no answer
    void fail(uint32_t node, uint8_t error)
    {
        target = node;
        change(State::Failed, error);
    }

    State state(void) const { return current; }
    uint32_t node(void) const { return target; }
    uint32_t request(void) const { return requestId; }
    uint8_t error(void) const { return errorCode; }
    const std::vector<TraceHop> &towards(void) const { return towardsHops; }
    const std::vector<TraceHop> &back(void) const { return backHops; }
    ChangePublisher &changes(void) { return publisher; }

  private:
    void change(State s, uint8_t error)
    {
        current = s;
        errorCode = error;
        if (s != State::Done) {
            towardsHops.clear();
            backHops.clear();
        }
        publisher.publish(ModelChange::Kind::Updated, target);
    }

    State current = State::Idle;
    uint32_t target = 0;
    uint32_t requestId = 0;
    uint8_t errorCode = 0;
    std::vector<TraceHop> towardsHops, backHops;
    ChangePublisher publisher;
};
