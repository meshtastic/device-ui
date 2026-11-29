#pragma once

// TEMP DIAGNOSTIC: heap telemetry for the FatFsStorage ioLock corruption hunt.
// Remove once the storage crash is resolved.

#include "util/ILog.h"

#if defined(ARDUINO_ARCH_ESP32)
#include "esp_heap_caps.h"
#endif

namespace HeapProbe
{
    inline void probe(const char *where)
    {
#if defined(ARDUINO_ARCH_ESP32)
        unsigned iFree = (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
        unsigned iLargest = (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
        unsigned dmaFree = (unsigned)heap_caps_get_free_size(MALLOC_CAP_DMA);
        unsigned dmaLargest = (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA);
        ILOG_INFO("heap[%s] internal free=%u largest=%u dma free=%u largest=%u psram free=%u", where,
                  iFree, iLargest, dmaFree, dmaLargest,
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
        // aborts with the offending block if a canary is broken: the last probe that
        // passed bounds the corruption window
        heap_caps_check_integrity_all(true);
        ILOG_INFO("heap[%s] integrity ok", where);
        // when internal gets tight, show the region layout once per probe so we can see
        // whether plain internal or the DMA-capable subset is what runs out
        if (iLargest < 16384) {
            ILOG_WARN("heap[%s] dumping internal heap layout (largest=%u < 16384)", where, iLargest);
            heap_caps_print_heap_info(MALLOC_CAP_INTERNAL);
        }
#else
        (void)where;
#endif
    }
} // namespace HeapProbe
