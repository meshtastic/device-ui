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

    // dashboard: clock, messages
    StringSubject uptimeText{32};     // "3d 04:12:05"
    StringSubject msgReadText{16};    // "15"
    lv_subject_t *bannerOn = nullptr; // 0/1
    lv_subject_t *soundOn = nullptr;  // 0/1
    StringSubject bannerStateText{32};
    StringSubject soundStateText{32};

    // dashboard: own node
    StringSubject ownIdText{16};   // "!a1b2c3d4"
    StringSubject ownRoleText{32}; // "Client"
    StringSubject ownHwText{32};   // "THINKNODE_M5"
    StringSubject ownFwText{32};
    StringSubject shareUrl{384};   // contact URL for the QR code, empty while unknown
    StringSubject contactUrl{384}; // contact URL of the node shared from the node list

    // dashboard: radio
    StringSubject radioFreqText{16};
    StringSubject radioRegionText{24};
    StringSubject radioPresetText{24};
    StringSubject radioSfText{16};
    StringSubject radioBwText{24};
    StringSubject radioCrText{16};
    StringSubject radioPowerText{24};
    lv_subject_t *radioPower = nullptr; // dBm
    StringSubject radioRssiText{16};
    StringSubject radioSnrText{16};
    lv_subject_t *radioRssi = nullptr; // dBm, -130 while nothing was received
    lv_subject_t *radioSnr = nullptr;  // dB, -20 while nothing was received
    StringSubject radioAgeText{32};    // "12 s ago"
    StringSubject radioUtilText{48};   // "ChUtil 4.2%  Air TX 0.8%"

    // dashboard: position; state 0 = off, 1 = searching, 2 = position known
    lv_subject_t *gpsState = nullptr;
    StringSubject gpsStatusText{40};
    StringSubject gpsLatText{32};
    StringSubject gpsLonText{32};
    StringSubject gpsAltText{32};

    // dashboard: network; state 0 = off, 1 = not connected, 2 = connected
    lv_subject_t *wifiState = nullptr;
    StringSubject wifiStatusText{40};
    StringSubject wifiIpText{24};
    StringSubject wifiRssiText{56};
    lv_subject_t *mqttState = nullptr;
    StringSubject mqttStatusText{32};
    StringSubject mqttRootText{48};
    StringSubject mqttServerText{72};

    // dashboard: storage and memory
    StringSubject storageText{96};
    StringSubject storageDirsText{128};
    lv_subject_t *heapPct = nullptr; // used, 0..100
    lv_subject_t *lvglPct = nullptr; // used, 0..100
    StringSubject heapText{48};
    StringSubject lvglText{48};

    // bound where a component has no subject of its own
    StringSubject blankText{4};

    bool use12hClock = false; // set before the screens are built from the display config
    bool metricUnits = true;

    void init(void);
    bool isInitialised(void) const { return nodesOnline != nullptr; }

    // name/subject pairs for registration with a declarative layout engine
    void forEachSubject(const std::function<void(const char *name, lv_subject_t *subject)> &fn);
};
