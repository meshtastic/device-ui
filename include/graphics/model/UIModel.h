#pragma once

#include "graphics/model/Subjects.h"
#include "lvgl.h"
#include <functional>
#include <stdint.h>

/**
 * Scalar UI state. The view (presenter) writes it, plugins and XML layouts bind
 * to it. Every subject has a stable name so declarative layouts can reference it (bind_text="time_text").
 */
class UIModel
{
  public:
    static constexpr uint8_t maxChannels = 8;

    // integers
    lv_subject_t *nodesOnline = nullptr;
    lv_subject_t *nodesTotal = nullptr;
    lv_subject_t *unreadMessages = nullptr;
    lv_subject_t *signalPct = nullptr;
    lv_subject_t *connected = nullptr;
    lv_subject_t *hasSdCard = nullptr;
    lv_subject_t *colorScheme = nullptr; // colors::Scheme

    // formatted strings
    StringSubject timeText{16};      // "14:05"
    StringSubject dateText{32};      // "Mon 29-Dec-26"
    StringSubject dateTimeText{64};  // two-line dashboard time
    StringSubject clockTime{16};     // "14:05"
    StringSubject clockSeconds{8};   // "07"
    StringSubject timezoneText{40};  // "Timezone: CET+0100"
    StringSubject nodesText{48};     // "3 of 12 nodes online"
    StringSubject mailText{32};      // "2 new messages"
    StringSubject loraText{64};      // "LoRa 869.525 MHz\n[250 kHz]"
    StringSubject signalText{48};    // "SNR: 6.5\nRSSI: -88"
    StringSubject signalPctText{16}; // "(78%)"
    StringSubject locationText{64};
    StringSubject wlanText{48};
    StringSubject mqttText{32};
    StringSubject sdText{96};
    StringSubject memText{64};
    StringSubject bellText{32};
    StringSubject ownShortName{8};
    StringSubject ownLongName{48};
    StringSubject channelName[maxChannels] = {StringSubject(16), StringSubject(16), StringSubject(16), StringSubject(16),
                                              StringSubject(16), StringSubject(16), StringSubject(16), StringSubject(16)};

    void init(void);
    bool isInitialised(void) const { return nodesOnline != nullptr; }

    // name/subject pairs for registration with a declarative layout engine
    void forEachSubject(const std::function<void(const char *name, lv_subject_t *subject)> &fn);
};
