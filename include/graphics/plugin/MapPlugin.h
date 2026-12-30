#pragma once

#include "graphics/plugin/GfxPlugin.h"

class IStorage;
class MapPanel;

/**
 * Map - tile map in the layout's "map_panel". Kept alive across navigation
 * because tile loading is expensive; the storage is owned by the view.
 */
class MapPlugin : public GfxPlugin
{
  public:
    explicit MapPlugin(IStorage *&storage) : GfxPlugin(Route::Map, "Map"), storage(storage) {}
    bool keepAlive(void) const override { return true; }
    void onShow(void) override;
    void setOwnPosition(int32_t lat, int32_t lon);
    void rescan(void) { stylesScanned = false; }

  protected:
    const char *const *slotNames(size_t &count) const override;
    void onAttach(void) override;
    void onDetach(void) override;

  private:
    IStorage *&storage;
    MapPanel *map = nullptr;
    bool stylesScanned = false;
    bool hasOwnPosition = false;
    float ownLat = 0, ownLon = 0;
};
