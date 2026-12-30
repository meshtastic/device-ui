#include "graphics/plugin/MapPlugin.h"
#include "graphics/map/AsyncTileService.h"
#include "graphics/map/MapPanel.h"
#include "graphics/map/MapTileSettings.h"
#include "graphics/map/PMTileService.h"
#include "graphics/map/StorageTileService.h"
#include "storage/IStorage.h"
#include "storage/MapStorage.h"
#if defined(ARCH_PORTDUINO)
#include "graphics/map/CURLService.h"
#elif defined(ARDUINO_ARCH_ESP32) && !defined(CONFIG_IDF_TARGET_ESP32P4)
#include "graphics/map/URLService.h"
#endif
#include <set>
#include <string>

static const char *const mapSlots[] = {"back_button|top_map_back_button", "map_panel", "map_title|top_map_label"};

const char *const *MapPlugin::slotNames(size_t &count) const
{
    count = sizeof(mapSlots) / sizeof(mapSlots[0]);
    return mapSlots;
}

void MapPlugin::onAttach(void)
{
    onActivate(slot(0), Intent::back());
    if (lv_obj_t *title = slot(2))
        lv_label_set_text(title, routeTitle(route));
}

void MapPlugin::onDetach(void)
{
    delete map;
    map = nullptr;
    stylesScanned = false;
}

void MapPlugin::setOwnPosition(int32_t lat, int32_t lon)
{
    ownLat = lat * 1e-7f;
    ownLon = lon * 1e-7f;
    hasOwnPosition = true;
    if (map)
        map->setGpsPosition(ownLat, ownLon);
}

void MapPlugin::onShow(void)
{
    lv_obj_t *panel = slot(1);
    if (!panel)
        return;
    if (!storage)
        storage = createStorage().release();
    if (!map) {
        GroupScope scope(group);
        auto tileService = new StorageTileService(*storage);
        map = new MapPanel(panel, new PMTileService(*storage, tileService));
        auto saveTile = [tileService](const char *name, void *img, size_t len) { return tileService->save(name, img, len); };
#if defined(ARCH_PORTDUINO)
        map->setBackupService(new AsyncTileService(new CURLService(saveTile)));
#elif defined(ARDUINO_ARCH_ESP32) && !defined(CONFIG_IDF_TARGET_ESP32P4)
        map->setBackupService(new AsyncTileService(new URLService(saveTile)));
#endif
        if (hasOwnPosition)
            map->setGpsPosition(ownLat, ownLon);
    }
    if (!stylesScanned) {
        stylesScanned = true;
        if (const void *noTile = layout ? layout->image("no_tile_image") : nullptr)
            map->setNoTileImage(static_cast<const lv_image_dsc_t *>(noTile));
        MapTileSettings::setPrefix("/maps");
        std::set<std::string> styles = MapStorage::loadMapStyles(*storage, MapTileSettings::getPrefix());
        if (styles.find("/map") != styles.end()) {
            MapTileSettings::setPrefix("/map");
            MapTileSettings::setTileStyle("");
        } else if (!styles.empty()) {
            MapTileSettings::setTileStyle(styles.begin()->c_str());
        }
        map->forceRedraw();
    }
    lv_obj_set_hidden(panel, false);
}
