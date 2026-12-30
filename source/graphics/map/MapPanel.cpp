#include "graphics/map/MapPanel.h"
#include "graphics/map/MapTileSettings.h"
#include "graphics/map/TileService.h"
#if __has_include("screens.h") // EEZ export of the selected view, absent for declarative layouts
#include "screens.h"
#define HAS_EEZ_OBJECTS 1
#endif
#include "util/ILog.h"
#include <assert.h>

#define HASH(X, Y) (((X) << 16) | ((Y) & 0xFFFF))

extern OSMTiles<lv_obj_t> *osm;

namespace
{
void reassignCoordinates(GeoPoint &point, float lat, float lon, uint8_t zoom)
{
    const bool filtered = point.isFiltered;
    const bool visible = point.isVisible;
    point = GeoPoint(lat, lon, zoom);
    point.isFiltered = filtered;
    point.isVisible = visible;
}
} // namespace

MapPanel::MapPanel(lv_obj_t *p, ITileService *s)
    : widthPixel(320), heightPixel(240),
      home(GeoPoint(MapTileSettings::getDefaultLat(), MapTileSettings::getDefaultLon(), MapTileSettings::getZoomLevel())),
      current(home), scrolled(home), panel(p), homeLocationImage(nullptr), gpsPositionImage(nullptr), noTileImage(nullptr),
      service(new TileService(s)), objectsOnMap(0)
{
    // loadcb only uses non-async (fast) services; async tiles go through AsyncTileService
    osm = OSMTiles<lv_obj_t>::create([this](const char *name, void *img) -> bool { return service->loadSyncOnly(name, img); });
    if (panel) {
        lv_obj_add_event_cb(panel, lv_event_PanelResize, LV_EVENT_SIZE_CHANGED, this);
    }
    center();
}

/**
 * Re-center the map when the panel got a new size, e.g. the SDL window was resized.
 * The tile grid (offset, number of tiles and first tile) is derived from the panel
 * size, so it has to be recalculated. center() also requests the redraw.
 */
void MapPanel::lv_event_PanelResize(lv_event_t *e)
{
    MapPanel *mapPanel = static_cast<MapPanel *>(lv_event_get_user_data(e));
    if (!mapPanel || !mapPanel->panel)
        return;

    // the panel has LV_OBJ_FLAG_EVENT_BUBBLE, ignore the size changes of its tiles
    if (static_cast<lv_obj_t *>(lv_event_get_target(e)) != mapPanel->panel)
        return;

    mapPanel->center();
}

/**
 * incremental redraw function; draw one row of tiles per invocation
 */
void MapPanel::redraw(void)
{
    static int16_t x = INT16_MAX;
    static int16_t y = INT16_MAX;

    constexpr uint32_t RETRY_MS = 10000;

    auto tickDue = [](uint32_t now, uint32_t due) -> bool {
        return (int32_t)(now - due) >= 0; // wrap-safe
    };

    // retry one failed tile per redraw() call
    auto retryFailedTile = [&]() {
        if (failedTilesRetryAt_.empty())
            return;

        const uint32_t now = lv_tick_get();

        for (auto it = failedTilesRetryAt_.begin(); it != failedTilesRetryAt_.end(); ++it) {
            if (!tickDue(now, it->second))
                continue;

            auto tileIt = tiles.find(it->first);
            if (tileIt == tiles.end()) {
                failedTilesRetryAt_.erase(it);
                return;
            }

            MapTile &tile = *tileIt->second;
            if (tile.isPending) {
                it->second = now + RETRY_MS; // still waiting; push back retry window
                return;
            }

            loadTile(it->first, tile.getX(), tile.getY());
            return;
        }
    };

    if (needsRedraw) {
        needsRedraw = false;
        redrawCompleted = false;
        x = 0;
        y = 0;
        generation_++;
        service->resetAsync();
        tiles.clear();
        failedTilesRetryAt_.clear();
    }

    if (redrawCompleted) {
        retryFailedTile();
        return;
    }

    int16_t size = MapTileSettings::getTileSize();
#if defined(MAP_FULL_REDRAW)
    for (int x = 0; x < tilesX; x++) {
        for (int y = 0; y < tilesY; y++) {
            uint32_t hash = HASH(xStart + x, yStart + y);
            if (tiles.find(hash) != tiles.end()) {
                ILOG_ERROR("internal error: tile %d/%d (hash:%u) already exists", xStart + x, yStart + y, hash);
                needsRedraw = true;
                return;
            }
            tiles[hash] = std::move(std::unique_ptr<MapTile>(new MapTile(xStart + x, yStart + y)));
            loadTile(hash, x * size + xOffset, y * size + yOffset);
        }
    }
    redrawCompleted = true;
    drawLocation();
    drawObjects();
#else // incremental redraw
    for (int i = 0; i < tilesY; i++) {
        if (x < tilesX && y < tilesY) {
            uint32_t hash = HASH(xStart + x, yStart + y);
            tiles[hash] = std::move(std::unique_ptr<MapTile>(new MapTile(xStart + x, yStart + y)));
            loadTile(hash, x * size + xOffset, y * size + yOffset);
            x++;
        } else {
            if (y < tilesY) {
                x = 0;
                y++;
                if (y >= tilesY) {
                    redrawCompleted = true;
                    drawLocation();
                    drawObjects();
                }
            }
        }
    }
#endif
}

/**
 * draw a pin/pos at home location and current GPS location
 */
void MapPanel::drawLocation(void)
{
    if (gpsPositionImage) {
        auto it = tiles.find(HASH(current.xTile, current.yTile));
        if (it != tiles.end()) {
            MapTile &tile = *it->second;
            lv_obj_set_pos(gpsPositionImage, current.xPos + tile.getX() - 4, current.yPos + tile.getY() - 10);
            lv_obj_set_hidden(gpsPositionImage, false);
            lv_obj_move_foreground(gpsPositionImage);
        } else {
            lv_obj_set_hidden(gpsPositionImage, true);
        }
    }
    if (homeLocationImage) {
        auto it = tiles.find(HASH(home.xTile, home.yTile));
        if (it != tiles.end()) {
            MapTile &tile = *it->second;
            lv_obj_set_pos(homeLocationImage, home.xPos + tile.getX() - 4, home.yPos + tile.getY() - 10);
            lv_obj_set_hidden(homeLocationImage, false);
            lv_obj_move_foreground(homeLocationImage);
        } else {
            lv_obj_set_hidden(homeLocationImage, true);
        }
    }
#if HAS_EEZ_OBJECTS
    if (objects.map_location_label) {
        char buf[40];
        sprintf(buf, "%0.4f %0.4f", scrolled.latitude, scrolled.longitude);
        lv_label_set_text(objects.map_location_label, buf);
        lv_obj_move_foreground(objects.map_location_label);
    }
#endif
}

/**
 * draw all added objects onto map
 * TODO: allow incremental drawing via task_handler
 */
void MapPanel::drawObjects(void)
{
    objectsOnMap = 0;
    for (auto &it : mapObjects) {
        drawObject(*it.second, true);
    }
}

/**
 * draw a single object
 * @param obj object to draw
 * @param count if true, count the number of objects drawn
 */
void MapPanel::drawObject(MapObject &obj, bool count)
{
    const bool wasVisible = obj.point.isVisible;
    bool nowVisible = false;
    if (obj.draw) {
        if (!obj.point.isFiltered) {
            if (obj.point.zoomLevel != MapTileSettings::getZoomLevel()) {
                obj.point.setZoom(MapTileSettings::getZoomLevel());
            }
            // check if object is in the visible tile area
            auto tileIt = tiles.find(HASH(obj.point.xTile, obj.point.yTile));
            if (tileIt != tiles.end()) {
                MapTile &tile = *tileIt->second;
                if (tile.getX() + obj.point.xPos >= 0 && tile.getX() + obj.point.xPos < widthPixel &&
                    tile.getY() + obj.point.yPos >= 0 && tile.getY() + obj.point.yPos < heightPixel) {
                    obj.draw(obj.id, tile.getX() + obj.point.xPos, tile.getY() + obj.point.yPos, MapTileSettings::getZoomLevel());
                    nowVisible = true;
                }
            }
        }
        if (!nowVisible) {
            obj.draw(obj.id, 0, 0, 0); // hide object
        }
    }
    obj.point.isVisible = nowVisible;
    if (count) {
        if (nowVisible) {
            objectsOnMap++;
        }
    } else if (wasVisible != nowVisible) {
        if (nowVisible) {
            objectsOnMap++;
        } else if (objectsOnMap > 0) {
            objectsOnMap--;
        }
    }
}

/**
 * center map at current (scrolled) location
 */
void MapPanel::center(void)
{
    updateDimensions();
    int16_t size = MapTileSettings::getTileSize();
    int16_t xpos = widthPixel / 2 - scrolled.xPos;
    int16_t ypos = heightPixel / 2 - scrolled.yPos;
    xOffset = xpos % size - size;
    yOffset = ypos % size - size;
    tilesX = (widthPixel - xOffset + size - 2) / size;
    tilesY = (heightPixel - yOffset + size - 2) / size;
    xStart = scrolled.xTile - (xpos / size + 1);
    yStart = scrolled.yTile - (ypos / size + 1);
    needsRedraw = true;
}

void MapPanel::loadTile(uint32_t hash, int tx, int ty)
{
    constexpr uint32_t RETRY_MS = 10000;
    bool ok = tiles[hash]->load(panel, tx, ty, noTileImage);
    if (ok) {
        failedTilesRetryAt_.erase(hash);
    } else if (service->hasAsync()) {
        osm->resolveFilename(*tiles[hash]);
        tiles[hash]->isPending = true;
        service->loadAsync(hash, generation_, tiles[hash]->filename);
        failedTilesRetryAt_.erase(hash); // in-flight; task_handler re-schedules on failure
    } else {
        failedTilesRetryAt_[hash] = lv_tick_get() + RETRY_MS; // upsert: add or push deadline
    }
}

void MapPanel::setTileService(ITileService *s)
{
    service->setService(s);
}

void MapPanel::setBackupService(ITileService *s)
{
    service->setBackupService(s);
}

void MapPanel::setHomePosition(void)
{
    home = scrolled;
    MapTileSettings::setDefaultZoom(MapTileSettings::getZoomLevel());
    drawLocation();
}

void MapPanel::getHomeLocation(float &lat, float &lon) const
{
    lat = home.latitude;
    lon = home.longitude;
}

void MapPanel::setHomeLocation(float lat, float lon)
{
    home = GeoPoint(lat, lon, MapTileSettings::getZoomLevel());
    current = home;
    scrolled = home;
    center();
}

void MapPanel::setScrolledPosition(float lat, float lon)
{
    scrolled = GeoPoint(lat, lon, MapTileSettings::getZoomLevel());
    center();
}

void MapPanel::setGpsPosition(float lat, float lon)
{
    current = GeoPoint(lat, lon, MapTileSettings::getZoomLevel());
    if (locked) {
        moveCurrent();
    } else {
        drawLocation();
    }
}

void MapPanel::moveHome(bool zoomDefault)
{
    setZoom(MapTileSettings::getDefaultZoom());
    scrolled = home;
    center();
}

void MapPanel::moveCurrent(void)
{
    ILOG_DEBUG("moveCurrent: pos=%0.4f, %0.4f (%d/%d/%d)", current.latitude, current.longitude, current.zoomLevel, current.xTile,
               current.yTile);
    scrolled = current;
    center();
}

void MapPanel::setZoom(uint8_t zoom)
{
    if (zoom > 1 && zoom <= 20) {
        ILOG_DEBUG("setZoom: %d", zoom);
        MapTileSettings::setZoomLevel(zoom);
        home.setZoom(zoom);
        current.setZoom(zoom);
        scrolled.setZoom(zoom);
        center();
    }
}

void MapPanel::updateDimensions(void)
{
    if (panel) {
        lv_obj_update_layout(panel);
        widthPixel = lv_obj_get_width(panel);
        heightPixel = lv_obj_get_height(panel);
        ILOG_DEBUG("panel size: %dx%d", widthPixel, heightPixel);
    }
}

void MapPanel::setLocked(bool lock)
{
    locked = lock;
    if (lock)
        moveCurrent();
}

/**
 * move map in direction x/y -1, 0, 1 by fraction of panel width but not more than tile size
 */
bool MapPanel::scroll(int16_t deltaX, int16_t deltaY, uint16_t fraction)
{
    int16_t size = MapTileSettings::getTileSize();
    int16_t scrollX, scrollY;

    // scroll by fraction but not more(!) than a tile size
    if (widthPixel / fraction > size)
        scrollX = deltaX * size;
    else
        scrollX = deltaX * widthPixel / fraction;

    if (heightPixel / fraction > size)
        scrollY = deltaY * size;
    else
        scrollY = deltaY * heightPixel / fraction;

    // first check if we are already at the edge of the world tile map
    // TODO: allow sub-tile movement to the exact border (adapt scrollX/scrollY)
    if ((xStart == 0 && scrollX > 0) || (yStart == 0 && scrollY > 0) ||
        (xStart + tilesX > (uint32_t)pow(2, MapTileSettings::getZoomLevel()) && scrollX < 0) ||
        (yStart + tilesY > (uint32_t)pow(2, MapTileSettings::getZoomLevel()) && scrollY < 0)) {
        return false;
    }

    // check if the scrolling requires new tiles at the beginning row or column
    auto sit = tiles.find(HASH(xStart, yStart));
    if (sit != tiles.end()) {
        MapTile &tile00 = *sit->second;
        if (tile00.getX() + scrollX > 0) {
            if (xStart == 0)
                return false;
            xStart--;
            tilesX++;
        }
        if (tile00.getY() + scrollY > 0) {
            if (yStart == 0)
                return false;
            yStart--;
            tilesY++;
        }
    } else {
        ILOG_ERROR("scroll: start tile %d/%d missing", xStart, yStart);
        return false;
    }
    // check if scrolling requires new tiles at the ending row or column
    auto eit = tiles.find(HASH(xStart + tilesX - 1, yStart + tilesY - 1));
    if (eit != tiles.end()) {
        MapTile &tileNN = *eit->second;
        if (tileNN.getX() + scrollX < widthPixel - size) {
            tilesX++;
        }
        if (tileNN.getY() + scrollY < heightPixel - size) {
            tilesY++;
        }
    } else {
        ILOG_ERROR("scroll: end tile %d/%d missing", xStart + tilesX - 1, yStart + tilesY - 1);
        return false;
    }

    // calculate new x/y offset of the first entirely visible tile
    xOffset += scrollX;
    yOffset += scrollY;

    if (xOffset <= -size)
        xOffset += size;
    if (yOffset <= -size)
        yOffset += size;
    if (xOffset >= size)
        xOffset -= size;
    if (yOffset >= size)
        yOffset -= size;

    // remember if scroll changes start or number of tiles
    bool changeXstart = false;
    bool changeYstart = false;
    bool changeXtiles = false;
    bool changeYtiles = false;

    ILOG_DEBUG("load tiles (%d*%d), from %d/%d/%d to %d/%d/%d", tilesX, tilesY, MapTileSettings::getZoomLevel(), xStart, yStart,
               MapTileSettings::getZoomLevel(), xStart + tilesX - 1, yStart + tilesY - 1);

    // now loop over the extended square of tiles, create, move and delete as required
    for (int x = 0; x < tilesX; x++) {
        for (int y = 0; y < tilesY; y++) {
            uint32_t hash = HASH(xStart + x, yStart + y);
            if (tiles.find(hash) == tiles.end()) {
                // create new tiles at panel pos x/y
                int16_t xpos = x * size + xOffset;
                int16_t ypos = y * size + yOffset;
                if ((x == 0 && xpos > 0) || (x == tilesX - 1 && xpos >= widthPixel)) {
                    xpos -= size;
                    xOffset -= size;
                }
                if ((y == 0 && ypos > 0) || (y == tilesY - 1 && ypos >= heightPixel)) {
                    ypos -= size;
                    yOffset -= size;
                }
                tiles[hash] = std::move(std::unique_ptr<MapTile>(new MapTile(xStart + x, yStart + y)));
                loadTile(hash, xpos, ypos);
            } else {
                // check if tile is still visible after scrolling
                MapTile &tile = *tiles[hash];
                int16_t newX = tile.getX() + scrollX;
                int16_t newY = tile.getY() + scrollY;
                if (newX >= -size && newX < widthPixel) {
                    if (newY >= -size && newY < heightPixel) {
                        tile.move(scrollX, scrollY);
                    } else {
                        tiles.erase(hash);
                        changeYtiles = true;
                        if (newY < -size)
                            changeYstart = true;
                    }
                } else {
                    tiles.erase(hash);
                    changeXtiles = true;
                    if (newX < -size)
                        changeXstart = true;
                }
            }
        }
    }

    // correct x/y offset of the first entirely visible tile
    if (xOffset <= -size)
        xOffset += size;
    if (yOffset <= -size)
        yOffset += size;
    if (xOffset >= size)
        xOffset -= size;
    if (yOffset >= size)
        yOffset -= size;

    // correct tile square size after scroll
    // note: works only if scroll step < tile size
    if (changeXstart)
        xStart++;
    if (changeYstart)
        yStart++;
    if (changeXtiles)
        tilesX--;
    if (changeYtiles)
        tilesY--;

    scrolled.move(scrollX, scrollY);
    drawLocation();
    drawObjects();

    if (tilesX * tilesY != tiles.size()) {
        ILOG_ERROR("tile size mismatch: %d*%d != %d", tilesX, tilesY, tiles.size());
        return false;
    }
    return true;
}

void MapPanel::add(uint32_t id, float lat, float lon, DrawCallback drawCB)
{
    auto it = mapObjects.find(id);
    if (it != mapObjects.end()) {
        reassignCoordinates(it->second->point, lat, lon, MapTileSettings::getZoomLevel());
        drawObject(*it->second);
    } else {
        auto object = std::unique_ptr<MapObject>(
            new MapObject({.id = id, .point = GeoPoint(lat, lon, MapTileSettings::getZoomLevel()), .draw = drawCB}));
        drawObject(*object, true);
        mapObjects.emplace(id, std::move(object));
    }
}

void MapPanel::update(uint32_t id, float lat, float lon)
{
    auto it = mapObjects.find(id);
    if (it != mapObjects.end()) {
        reassignCoordinates(it->second->point, lat, lon, MapTileSettings::getZoomLevel());
        drawObject(*it->second);
    }
}

void MapPanel::update(uint32_t id, bool filtered)
{
    auto it = mapObjects.find(id);
    if (it != mapObjects.end() && it->second->point.isFiltered != filtered) {
        // only update if filter state changed
        it->second->point.isFiltered = filtered;
        drawObject(*it->second);
    }
}

void MapPanel::remove(uint32_t id)
{
    auto it = mapObjects.find(id);
    if (it != mapObjects.end()) {
        if (it->second->point.isVisible && objectsOnMap > 0) {
            objectsOnMap--;
        }
        mapObjects.erase(it);
    }
}

void MapPanel::setHomeLocationImage(lv_obj_t *img)
{
    homeLocationImage = img;
}

void MapPanel::setGpsPositionImage(lv_obj_t *img)
{
    gpsPositionImage = img;
}

void MapPanel::setNoTileImage(const lv_image_dsc_t *img_src)
{
    noTileImage = img_src;
}

void MapPanel::forceRedraw(bool onlyObjects)
{
    if (onlyObjects) {
        drawObjects();
        drawLocation();
    } else {
        needsRedraw = true;
    }
}

void MapPanel::task_handler(void)
{
    constexpr uint32_t RETRY_MS = 10000;

    // drain async results before redraw so applyImage() runs on the UI task
    service->tick([this](uint32_t hash, uint32_t generation, lv_image_dsc_t *img_dsc) {
        if (generation != generation_) {
            if (img_dsc) {
                if (img_dsc->data)
                    lv_free((void *)img_dsc->data);
                lv_free(img_dsc);
            }
            return;
        }
        auto it = tiles.find(hash);
        if (it == tiles.end()) {
            if (img_dsc) {
                if (img_dsc->data)
                    lv_free((void *)img_dsc->data);
                lv_free(img_dsc);
            }
            return;
        }
        MapTile &tile = *it->second;
        if (img_dsc) {
            tile.applyImage(img_dsc);
            failedTilesRetryAt_.erase(hash);
            drawLocation();
            drawObjects();
        } else {
            tile.isPending = false;
            if (failedTilesRetryAt_.find(hash) == failedTilesRetryAt_.end())
                failedTilesRetryAt_[hash] = lv_tick_get() + RETRY_MS;
        }
    });

    redraw();
}

MapPanel::~MapPanel(void)
{
    if (panel) {
        lv_obj_remove_event_cb(panel, lv_event_PanelResize);
    }
    delete service;
}

#ifdef UNIT_TEST
#include "sstream"
void MapPanel::printTiles(void)
{
    std::stringstream ss;
    for (int x = 0; x < tilesX; x++) {
        for (int y = 0; y < tilesY; y++) {
            uint32_t hash = HASH(xStart + x, yStart + y);
            if (tiles.find(hash) != tiles.end()) {
                ss << x << "/" << y << ": "
                   << "(" << (uint32_t)MapTileSettings::getZoomLevel() << "/" << tiles[hash].get()->xTile << "/"
                   << tiles[hash].get()->yTile << ") " << hash << " - " << tiles[hash].get()->xPos << "/"
                   << tiles[hash].get()->yPos << " ==> " << tiles[hash].get()->getX() << "/" << tiles[hash].get()->getY()
                   << std::endl;
            }
        }
    }
    ILOG_DEBUG("tiles: %d\n%s", tiles.size(), ss.str().c_str());
}
#endif
