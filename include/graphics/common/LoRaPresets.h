#pragma once

#include "mesh-pb-constants.h"
#include <stdint.h>

class LoRaPresets
{
  public:
    using DefaultPreset = meshtastic_Config_LoRaConfig_ModemPreset;

    struct RegionInfo {
        const char *region;
        float freqStart;
        float freqEnd;
        DefaultPreset preset;
    };

    static const char *loRaRegionToString(meshtastic_Config_LoRaConfig_RegionCode region);
    static float getFrequencyStart(meshtastic_Config_LoRaConfig_RegionCode region);
    static float getFrequencyEnd(meshtastic_Config_LoRaConfig_RegionCode region);
    static meshtastic_Config_LoRaConfig_ModemPreset getDefaultPreset(meshtastic_Config_LoRaConfig_RegionCode region);
    static uint16_t getDefaultSlot(meshtastic_Config_LoRaConfig_RegionCode region,
                                   meshtastic_Config_LoRaConfig_ModemPreset preset, const char *channelName = nullptr);

    struct ModemPreset {
        const char *preset;
        const char *bandwidth_kHz;
        float bandwidth_MHz;
        uint8_t sf;
        uint8_t cr; // denominator of 4/x
    };

    static uint8_t getSpreadFactor(meshtastic_Config_LoRaConfig_ModemPreset preset);
    static uint8_t getCodingRate(meshtastic_Config_LoRaConfig_ModemPreset preset);
    // bandwidth of a custom (use_preset = false) config, where some codes stand for fractional kHz
    static float bandwidthCodeToKHz(uint16_t code);
    static float getBandwidth(meshtastic_Config_LoRaConfig_ModemPreset preset);
    static const char *getBandwidthString(meshtastic_Config_LoRaConfig_ModemPreset preset);
    static const char *modemPresetToString(meshtastic_Config_LoRaConfig_ModemPreset preset);

    static uint32_t getNumChannels(meshtastic_Config_LoRaConfig_RegionCode region,
                                   meshtastic_Config_LoRaConfig_ModemPreset preset);
    static float getRadioFreq(meshtastic_Config_LoRaConfig_RegionCode region, meshtastic_Config_LoRaConfig_ModemPreset preset,
                              uint32_t channel);

  private:
    static struct RegionInfo regionInfo[];
    static struct ModemPreset modemPreset[];
};
