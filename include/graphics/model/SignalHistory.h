#pragma once

#include "graphics/model/Subjects.h"
#include <stdint.h>

/**
 * RSSI of received packets over the last ten minutes, in fixed time buckets.
 * A bucket keeps the strongest packet of its interval; empty buckets read `none`.
 * Time is the caller's millisecond tick, so clock adjustments don't move the window.
 */
class SignalHistory
{
  public:
    static constexpr uint32_t bucketCount = 60;
    static constexpr uint32_t bucketMs = 10 * 1000;
    static constexpr int16_t none = INT16_MIN;

    SignalHistory();
    void init(void);

    void add(int32_t rssi, uint32_t nowMs);
    // slides the window; publishes only if the visible content changed
    void advance(uint32_t nowMs);

    // oldest first, at(bucketCount - 1) is the current interval
    int16_t at(uint32_t idx) const;
    ChangePublisher &changes(void) { return publisher; }

  private:
    bool shift(uint32_t nowMs);

    int16_t buckets[bucketCount];
    uint32_t head = 0; // index of the current interval
    uint32_t headStartMs = 0;
    bool started = false;
    ChangePublisher publisher;
};
