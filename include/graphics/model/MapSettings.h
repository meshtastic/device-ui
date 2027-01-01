#pragma once

#include <stdint.h>
#include <string>

// persisted map choices of the UI config, written by the view; the map changes them with Intents
struct MapSettings {
    bool hasHome = false;
    int32_t homeLatitude = 0; // 1e-7 degrees
    int32_t homeLongitude = 0;
    uint8_t homeZoom = 13;
    std::string style; // tile style directory, empty = first one found
    bool followGps = false;
    bool hasGps = true;
};
