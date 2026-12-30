#include "graphics/common/LoRaPresets.h"
#include "lv_i18n.h"
#include "util/ILog.h"
#include <iterator>

/**
 * LoRa Presets
 * Note: keep order the same as in meshtastic_Config_LoRaConfig_RegionCode and as in settings_region_dropdown
 */
LoRaPresets::RegionInfo LoRaPresets::regionInfo[] = {
    {"UNSET", 902.0f, 928.0f},
    {"US", 902.0f, 928.0f, meshtastic_Config_LoRaConfig_ModemPreset_LONG_TURBO},
    {"EU_433", 433.0f, 434.0f},
    {"EU_868", 869.4f, 869.65f},
    {"CN", 470.0f, 510.0f},
    {"JP", 920.5f, 923.5f},
    {"ANZ", 915.0f, 928.0f},
    {"KR", 920.0f, 923.0f},
    {"TW", 920.0f, 925.0f},
    {"RU", 868.7f, 869.2f},
    {"IN", 865.0f, 867.0f},
    {"NZ_865", 864.0f, 868.0f},
    {"TH", 920.0f, 925.0f},
    {"LORA_24", 2400.0f, 2483.5f},
    {"UA_433", 433.0f, 434.7f},
    {"UA_868", 868.0f, 868.6f}, // deprecated
    {"MY_433", 433.0f, 435.0f},
    {"MY_919", 919.0f, 924.0f},
    {"SG_923", 917.0f, 925.0f},
    {"PH_433", 433.0f, 434.7f},
    {"PH_868", 868.0f, 869.4f},
    {"PH_915", 915.0f, 918.0f},
    {"ANZ_433", 433.05f, 434.79f},
    {"KZ_433", 433.075f, 434.775f},
    {"KZ_863", 863.0f, 868.0f},
    {"NP_865", 865.0f, 868.0f},
    {"BR_902", 902.0f, 907.5f},
    {"ITU1_2M", 144.0f, 146.0f, meshtastic_Config_LoRaConfig_ModemPreset_TINY_FAST},
    {"ITU2_2M", 144.0f, 148.0f, meshtastic_Config_LoRaConfig_ModemPreset_TINY_FAST},
    {"EU_866", 865.6f, 867.6f, meshtastic_Config_LoRaConfig_ModemPreset_LITE_FAST},
    {"EU_874", 874.0f, 874.4f, meshtastic_Config_LoRaConfig_ModemPreset_LITE_FAST},
    {"EU_917", 917.3f, 919.4f, meshtastic_Config_LoRaConfig_ModemPreset_LITE_FAST},
    {"EU_868_NARROW", 869.4f, 869.65f, meshtastic_Config_LoRaConfig_ModemPreset_NARROW_FAST},
    {"ITU3_2M", 144.0f, 148.0f, meshtastic_Config_LoRaConfig_ModemPreset_TINY_FAST},
    {"ITU1_70CM", 430.0f, 440.0f, meshtastic_Config_LoRaConfig_ModemPreset_NARROW_SLOW},
    {"ITU2_70CM", 420.0f, 450.0f, meshtastic_Config_LoRaConfig_ModemPreset_NARROW_SLOW},
    {"ITU3_70CM", 430.0f, 450.0f, meshtastic_Config_LoRaConfig_ModemPreset_NARROW_SLOW},
    {"ITU2_125CM", 220.0f, 225.0f, meshtastic_Config_LoRaConfig_ModemPreset_NARROW_SLOW}};

LoRaPresets::ModemPreset LoRaPresets::modemPreset[] = {
    {"LongFast", "250", .250f, 11, 5},    {"LongSlow", "125", .125f, 12, 8},    {"VLongSlow", "62.5", .0625f, 12, 8},
    {"MediumSlow", "250", .250f, 10, 5},  {"MediumFast", "250", .250f, 9, 5},   {"ShortSlow", "250", .250f, 8, 5},
    {"ShortFast", "250", .250f, 7, 5},    {"LongMod", "125", .125f, 11, 8},     {"ShortTurbo", "500", .500f, 7, 5},
    {"LongTurbo", "500", .500f, 11, 8},   {"LiteFast", "125", .125f, 9, 5},     {"LiteSlow", "125", .125f, 10, 5},
    {"NarrowFast", "62.5", .0625f, 7, 6}, {"NarrowSlow", "62.5", .0625f, 8, 6}, {"TinyFast", "20", .20f, 7, 5},
    {"TinySlow", "20", .20f, 8, 6},       {"MediumTurbo", "500", .500f, 9, 5}};

uint8_t LoRaPresets::getSpreadFactor(meshtastic_Config_LoRaConfig_ModemPreset preset)
{
    auto index = static_cast<std::size_t>(preset);
    return index < std::size(modemPreset) ? modemPreset[index].sf : modemPreset[0].sf;
}

uint8_t LoRaPresets::getCodingRate(meshtastic_Config_LoRaConfig_ModemPreset preset)
{
    auto index = static_cast<std::size_t>(preset);
    return index < std::size(modemPreset) ? modemPreset[index].cr : modemPreset[0].cr;
}

float LoRaPresets::bandwidthCodeToKHz(uint16_t code)
{
    switch (code) {
    case 8:
        return 7.8f;
    case 10:
        return 10.4f;
    case 16:
        return 15.6f;
    case 21:
        return 20.8f;
    case 31:
        return 31.25f;
    case 42:
        return 41.7f;
    case 62:
        return 62.5f;
    case 200:
        return 203.125f;
    case 400:
        return 406.25f;
    case 800:
        return 812.5f;
    case 1600:
        return 1625.0f;
    default:
        return (float)code;
    }
}

const char *LoRaPresets::loRaRegionToString(meshtastic_Config_LoRaConfig_RegionCode region)
{
    auto index = static_cast<std::size_t>(region);
    if (region >= 0 && index < std::size(regionInfo)) {
        return regionInfo[index].region;
    }
    return _("<unsupported>");
}

float LoRaPresets::getFrequencyStart(meshtastic_Config_LoRaConfig_RegionCode region)
{
    auto index = static_cast<std::size_t>(region);
    if (region >= 0 && index < std::size(regionInfo)) {
        return regionInfo[region].freqStart;
    }
    return 0.0;
}

float LoRaPresets::getFrequencyEnd(meshtastic_Config_LoRaConfig_RegionCode region)
{
    auto index = static_cast<std::size_t>(region);
    if (region >= 0 && index < std::size(regionInfo)) {
        return regionInfo[region].freqEnd;
    }
    return 0.0;
}

meshtastic_Config_LoRaConfig_ModemPreset LoRaPresets::getDefaultPreset(meshtastic_Config_LoRaConfig_RegionCode region)
{
    auto index = static_cast<std::size_t>(region);
    if (region >= 0 && index < std::size(regionInfo)) {
        return regionInfo[region].preset;
    }
    return meshtastic_Config_LoRaConfig_ModemPreset_LONG_FAST;
}

/**
 * Default slot number is generated using the same firmware hash algorithm
 */
uint16_t LoRaPresets::getDefaultSlot(meshtastic_Config_LoRaConfig_RegionCode region,
                                     meshtastic_Config_LoRaConfig_ModemPreset preset, const char *channelName)
{
    auto hash = [](const char *str) -> uint32_t {
        uint32_t hash = 5381;
        unsigned char c;
        while ((c = *str++) != '\0')
            hash += (hash << 5) + c;
        return hash;
    };

    uint32_t numChannels = getNumChannels(region, preset);
    return numChannels == 0
               ? (region == meshtastic_Config_LoRaConfig_RegionCode_UNSET ? 0 : 1)
               : hash(channelName && channelName[0] != '\0' ? channelName : modemPreset[preset].preset) % numChannels + 1;
}

float LoRaPresets::getBandwidth(meshtastic_Config_LoRaConfig_ModemPreset preset)
{
    // TODO: LORA_24 wide mode (3.25 vs. 31/.03125f, 62/.0625f, 200/.203125f, 400/.40625f, 800/.8125f, 1600/1.6250f
    return modemPreset[preset].bandwidth_MHz;
}

const char *LoRaPresets::getBandwidthString(meshtastic_Config_LoRaConfig_ModemPreset preset)
{
    return modemPreset[preset].bandwidth_kHz;
}

const char *LoRaPresets::modemPresetToString(meshtastic_Config_LoRaConfig_ModemPreset preset)
{
    return modemPreset[preset].preset;
}

uint32_t LoRaPresets::getNumChannels(meshtastic_Config_LoRaConfig_RegionCode region,
                                     meshtastic_Config_LoRaConfig_ModemPreset preset)
{
    return (region == meshtastic_Config_LoRaConfig_RegionCode_UNSET
                ? 0
                : uint32_t((regionInfo[region].freqEnd - regionInfo[region].freqStart) / modemPreset[preset].bandwidth_MHz));
}

float LoRaPresets::getRadioFreq(meshtastic_Config_LoRaConfig_RegionCode region, meshtastic_Config_LoRaConfig_ModemPreset preset,
                                uint32_t channel)
{
    return (regionInfo[region].freqStart + modemPreset[preset].bandwidth_MHz / 2) +
           (channel - 1) * modemPreset[preset].bandwidth_MHz;
}
