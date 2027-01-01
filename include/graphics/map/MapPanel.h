#pragma once

#include "graphics/map/GeoPoint.h"
#include "graphics/map/MapTile.h"
#include "graphics/map/TileService.h"
#include "lvgl.h"

#include <deque>
#include <functional>
#include <memory>
#include <unordered_map>

/**
 * Size independent map panel for x/y/z raster tiles
 * Draws the tiles and objects to the provided lvgl panel.
 * Stores three positions:
 *   - home
 *   - GPS (current)
 *   - scrolled (manual)
 */
class MapPanel
{
  public:
    MapPanel(lv_obj_t *panel, ITileService *s = nullptr);

    // draw callback for map objects: img, x, y, zoom
    using DrawCallback = std::function<void(uint32_t, uint16_t, uint16_t, uint8_t)>;
    // called whenever the visible area changes (center, zoom, pan or panel size)
    using ViewCallback = std::function<void(void)>;

    // replace service for loading tiles
    void setTileService(ITileService *s);
    void setBackupService(ITileService *s);
    // zooming
    void setZoom(uint8_t zoom);
    // follow GPS
    void setLocked(bool lock);
    // reset panel size to actual dimensions
    void updateDimensions(void);

    // positioning
    // set new home position according current
    void setHomePosition(void);
    void getHomeLocation(float &lat, float &lon) const;
    // set new home position
    void setHomeLocation(float lat, float lon);
    void setScrolledPosition(float lat, float lon);
    void setGpsPosition(float lat, float lon);
    bool scroll(int16_t deltaX, int16_t deltaY, uint16_t fraction = 3); // -1, 0, +1, 1/3
    // move the map content by pixels; new tiles are loaded one per task_handler(). false if nothing moved
    bool panBy(int32_t deltaX, int32_t deltaY);
    // center at lat/lon, panning if it is less than a panel away
    void panTo(float lat, float lon);
    void moveHome(bool zoomDefault = true);
    void moveCurrent(void);
    // panel pixel of a location at the current zoom, may be outside of the panel
    void project(float lat, float lon, int32_t &x, int32_t &y) const;
    float metersPerPixel(float lat) const;
    void getCenter(float &lat, float &lon) const;
    int32_t getWidth(void) const { return widthPixel; }
    int32_t getHeight(void) const { return heightPixel; }
    bool tilesPending(void) const { return !pendingTiles.empty(); }
    void setViewChangedCallback(ViewCallback cb) { viewChanged = std::move(cb); }
    // placing objects
    void add(uint32_t id, float lat, float lon, DrawCallback drawCB);
    void update(uint32_t id, float lat, float lon);
    void update(uint32_t id, bool filtered);
    void remove(uint32_t id);
    uint32_t getObjectsOnMap(void) { return objectsOnMap; }
    // images
    void setHomeLocationImage(lv_obj_t *img);
    void setGpsPositionImage(lv_obj_t *img);
    // label showing the coordinates of the map center
    void setLocationLabel(lv_obj_t *label) { locationLabel = label; }
    void setNoTileImage(const lv_image_dsc_t *img_src);
    void forceRedraw(bool onlyObjects = false);
    bool redrawComplete(void) { return redrawCompleted; }
    // for debugging
    void printTiles(void);
    // must be called for incremental drawing of all changes
    void task_handler(void);
    ~MapPanel(void);

  protected:
    struct MapObject {
        uint32_t id;
        GeoPoint point;
        DrawCallback draw;
    };

    void center(void);
    void redraw(void);
    // lvgl callback of the panel's LV_EVENT_SIZE_CHANGED (resized window or display)
    static void lv_event_PanelResize(lv_event_t *e);
    // create or reload one tile at (tx,ty); handles async enqueue and retry scheduling
    void loadTile(uint32_t hash, int tx, int ty);
    // load the next tile queued by panBy()
    void loadPendingTile(void);
    void notifyViewChanged(void);
    void drawLocation(void);
    void drawObjects(void);
    void drawObject(MapObject &obj, bool count = false);

    bool needsRedraw = false;
    bool redrawCompleted = true;
    bool locked = false; // map follows GPS location

    uint32_t generation_ = 0;                                   // incremented on full redraw; stale async results are discarded
    std::unordered_map<uint32_t, uint32_t> failedTilesRetryAt_; // hash → next retry time (ms)
    std::deque<uint32_t> pendingTiles;                          // hashes of tiles panBy() has not loaded yet
    ViewCallback viewChanged;

    int16_t widthPixel;  // visible panel width
    int16_t heightPixel; // visible panel height
    int16_t xOffset;     // pixel offset x panel to upper left corner of (fully visible) upper left tile
    int16_t yOffset;     // pixel offset y panel to upper left corner of (fully visible) upper left tile
    uint32_t xStart;     // xTile number of (partly covered) upper left tile
    uint32_t yStart;     // yTile number of (partly covered) upper left tile
    uint8_t tilesX;      // number of (partly) visible tiles horizontal
    uint8_t tilesY;      // number of (partly) visible tiles vertical

    GeoPoint home;     // home location
    GeoPoint current;  // current (GPS) location
    GeoPoint scrolled; // current scrolled location, lat/lon always centered to the panel

    lv_obj_t *panel;                   // lvgl parent panel object
    lv_obj_t *homeLocationImage;       // lvgl image of home position
    lv_obj_t *gpsPositionImage;        // lvgl image of actual position
    lv_obj_t *locationLabel = nullptr; // lvgl label with the center coordinates
    const lv_image_dsc_t *noTileImage; // lvgl image src for displaying "no tile"
    TileService *service;              // tile service provider
    uint32_t objectsOnMap;             // num of visible objcts on map
    std::unordered_map<uint32_t, std::unique_ptr<MapTile>> tiles;
    std::unordered_map<uintptr_t, std::unique_ptr<MapObject>> mapObjects;
};
