#include "graphics/model/SignalHistory.h"
#include <algorithm>

SignalHistory::SignalHistory()
{
    std::fill_n(buckets, bucketCount, none);
}

void SignalHistory::init(void)
{
    publisher.init();
}

bool SignalHistory::shift(uint32_t nowMs)
{
    if (!started) {
        started = true;
        headStartMs = nowMs;
        return false;
    }
    // unsigned difference stays correct across the tick wrap
    uint32_t steps = (nowMs - headStartMs) / bucketMs;
    if (!steps)
        return false;
    headStartMs += steps * bucketMs;

    bool hadData = std::any_of(buckets, buckets + bucketCount, [](int16_t v) { return v != none; });
    for (uint32_t i = 0; i < std::min(steps, bucketCount); i++) {
        head = (head + 1) % bucketCount;
        buckets[head] = none;
    }
    return hadData;
}

void SignalHistory::add(int32_t rssi, uint32_t nowMs)
{
    shift(nowMs);
    int16_t value = static_cast<int16_t>(std::max<int32_t>(std::min<int32_t>(rssi, INT16_MAX), INT16_MIN + 1));
    buckets[head] = buckets[head] == none ? value : std::max(buckets[head], value);
    publisher.publish(ModelChange::Kind::Updated, 0, head);
}

void SignalHistory::advance(uint32_t nowMs)
{
    if (shift(nowMs))
        publisher.publish(ModelChange::Kind::Status, 0, head);
}

int16_t SignalHistory::at(uint32_t idx) const
{
    return idx < bucketCount ? buckets[(head + 1 + idx) % bucketCount] : none;
}
