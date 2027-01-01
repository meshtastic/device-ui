#include "graphics/map/MapPanel.h"
#include "graphics/map/MapTileSettings.h"
#include <doctest/doctest.h>

class TestMapPanel : public MapPanel
{
  public:
    TestMapPanel(lv_obj_t *p, ITileService *s = nullptr) : MapPanel(p, s) {}
    void setHome(GeoPoint &p) { home = p; }
    void setCurrent(GeoPoint &p) { current = p; }
    void setScrolled(GeoPoint &p) { scrolled = p; }
    void redraw(void) { MapPanel::redraw(); }
    void center(void) { MapPanel::center(); }
    void setWidthPixel(int16_t width) { widthPixel = width; }
    void setHeightPixel(int16_t height) { heightPixel = height; }
    int16_t getWidthPixel(void) const { return widthPixel; }
    int16_t getHeightPixel(void) const { return heightPixel; }
    bool redrawRequested(void) const { return needsRedraw; }
    void setXStart(uint32_t x) { xStart = x; }
    void setYStart(uint32_t y) { yStart = y; }
    void setTilesX(uint32_t x) { tilesX = x; }
    void setTilesY(uint32_t y) { tilesY = y; }
    void setXOffset(int16_t x) { xOffset = x; }
    void setYOffset(int16_t y) { yOffset = y; }
    uint32_t getXStart() const { return xStart; }
    uint32_t getYStart() const { return yStart; }
    uint8_t getTilesX() const { return tilesX; }
    uint8_t getTilesY() const { return tilesY; }
    int16_t getXOffset() const { return xOffset; }
    int16_t getYOffset() const { return yOffset; }

    void redrawAll(void)
    {
        for (int i = 0; i <= tilesX; i++) {
            MapPanel::redraw();
        }
    }
};

TEST_CASE("MapPanel::scroll")
{
    TestMapPanel mapPanel(nullptr, nullptr);

    mapPanel.redrawAll();
    mapPanel.printTiles();

    SUBCASE("Scroll left by one pixel")
    {
        for (int i = 0; i < 256; i++) {
            CHECK(mapPanel.scroll(-1, 0, 256));
            mapPanel.printTiles();
        }
    }

    SUBCASE("Scroll right by one pixel")
    {
        for (int i = 0; i < 256; i++) {
            CHECK(mapPanel.scroll(1, 0, 256));
            mapPanel.printTiles();
        }
    }

    SUBCASE("Scroll up by one pixel")
    {
        for (int i = 0; i < 256; i++) {
            CHECK(mapPanel.scroll(0, -1, 256));
            mapPanel.printTiles();
        }
    }

    SUBCASE("Scroll down by one pixel")
    {
        for (int i = 0; i < 256; i++) {
            CHECK(mapPanel.scroll(0, 1, 256));
            mapPanel.printTiles();
        }
    }
}

TEST_CASE("MapPanel::panBy moves the map by exact pixels and stops at the world edge")
{
    TestMapPanel mapPanel(nullptr, nullptr);
    MapTileSettings::setZoomLevel(13);
    mapPanel.setScrolledPosition(48.1374f, 11.5755f);
    mapPanel.redrawAll();

    int32_t x0, y0;
    mapPanel.project(48.14f, 11.58f, x0, y0);
    // several tiles at once, which scroll() cannot do
    REQUIRE(mapPanel.panBy(700, -300));
    int32_t x1, y1;
    mapPanel.project(48.14f, 11.58f, x1, y1);
    CHECK(x1 == x0 + 700);
    CHECK(y1 == y0 - 300);

    // the grid covers the panel
    CHECK(mapPanel.getXOffset() <= 0);
    CHECK(mapPanel.getYOffset() <= 0);
    CHECK(mapPanel.getXOffset() + mapPanel.getTilesX() * MapTileSettings::getTileSize() >= mapPanel.getWidth());
    CHECK(mapPanel.getYOffset() + mapPanel.getTilesY() * MapTileSettings::getTileSize() >= mapPanel.getHeight());
    mapPanel.task_handler();
    CHECK(mapPanel.scroll(1, 0, 3));

    mapPanel.setZoom(3);
    mapPanel.setScrolledPosition(0.0f, -150.0f);
    mapPanel.redrawAll();
    mapPanel.panBy(10000, 0);
    int32_t edge, y;
    mapPanel.project(0.0f, -180.0f, edge, y);
    CHECK(edge <= 0);
    CHECK_FALSE(mapPanel.panBy(10, 0));
    CHECK(mapPanel.getXStart() == 0);
    MapTileSettings::setZoomLevel(13);
}

TEST_CASE("MapPanel::project puts the center in the middle of the panel")
{
    TestMapPanel mapPanel(nullptr, nullptr);
    MapTileSettings::setZoomLevel(13);
    mapPanel.setScrolledPosition(48.1374f, 11.5755f);
    int32_t x, y;
    mapPanel.project(48.1374f, 11.5755f, x, y);
    CHECK(x == mapPanel.getWidth() / 2);
    CHECK(y == mapPanel.getHeight() / 2);
    // one zoom 13 pixel is about 19 m at the equator, 12.8 m in Munich
    CHECK(mapPanel.metersPerPixel(48.1374f) == doctest::Approx(12.75f).epsilon(0.01));
}

TEST_CASE("MapPanel::resize")
{
    if (!lv_is_initialized())
        lv_init();
    lv_display_t *disp = lv_display_get_default();
    if (!disp)
        disp = lv_display_create(320, 240);

    lv_obj_t *screen = lv_obj_create(NULL);
    lv_obj_t *outerPanel = lv_obj_create(screen);
    lv_obj_set_size(outerPanel, LV_PCT(88), LV_PCT(90));
    lv_obj_t *panel = lv_obj_create(outerPanel);
    lv_obj_set_size(panel, LV_PCT(100), LV_PCT(100));
    lv_obj_update_layout(panel);

    {
        TestMapPanel mapPanel(panel, NULL);
        CHECK(mapPanel.getWidthPixel() == (int16_t)lv_obj_get_width(panel));
        CHECK(mapPanel.getHeightPixel() == (int16_t)lv_obj_get_height(panel));

        // consume the redraw the constructor requested
        mapPanel.redraw();
        CHECK_FALSE(mapPanel.redrawRequested());

        SUBCASE("A larger display requests a redraw with the new panel size")
        {
            lv_display_set_resolution(disp, 640, 480);
            lv_obj_update_layout(panel);

            CHECK(mapPanel.redrawRequested());
            CHECK(mapPanel.getWidthPixel() == (int16_t)lv_obj_get_width(panel));
            CHECK(mapPanel.getHeightPixel() == (int16_t)lv_obj_get_height(panel));
            lv_display_set_resolution(disp, 320, 240);
        }

        SUBCASE("A resized child of the panel does not request a redraw")
        {
            lv_obj_t *child = lv_obj_create(panel);
            lv_obj_set_event_bubble(child, true);
            lv_obj_set_size(child, 10, 10);
            lv_obj_update_layout(child);

            CHECK_FALSE(mapPanel.redrawRequested());
            lv_obj_delete(child);
        }
    }

    lv_obj_delete(screen);
}

TEST_CASE("MapPanel::update guards unknown ids, preserves filter state, and "
          "tracks objectsOnMap")
{
    TestMapPanel mapPanel(nullptr, nullptr);
    mapPanel.redrawAll();

    // Calling update on a missing id must be a safe no-op.
    mapPanel.update(0xdeadbeef, 10.0f, 20.0f);
    mapPanel.update(0xdeadbeef, true);
    mapPanel.update(0xdeadbeef, false);
    mapPanel.remove(0xdeadbeef);
    CHECK(mapPanel.getObjectsOnMap() == 0);

    struct DrawCall {
        uint32_t id = 0;
        uint16_t x = 0;
        uint16_t y = 0;
        uint8_t zoom = 0;
    };
    DrawCall lastCall{};
    uint32_t callbackCalls = 0;
    auto drawCB = [&lastCall, &callbackCalls](uint32_t id, uint16_t x, uint16_t y, uint8_t zoom) {
        callbackCalls++;
        lastCall = {id, x, y, zoom};
    };

    const float visibleLat = MapTileSettings::getDefaultLat();
    const float visibleLon = MapTileSettings::getDefaultLon();
    const float offscreenLat = -visibleLat;
    const float offscreenLon = visibleLon > 0.0f ? visibleLon - 180.0f : visibleLon + 180.0f;

    mapPanel.add(1, visibleLat, visibleLon, drawCB);
    CHECK(lastCall.zoom > 0);
    CHECK(mapPanel.getObjectsOnMap() == 1);

    // Adding an existing object updates coordinates without replacing its filter
    // state.
    mapPanel.update(1, true);
    lastCall = {};
    callbackCalls = 0;
    mapPanel.add(1, visibleLat + 0.001f, visibleLon + 0.001f, drawCB);
    CHECK(callbackCalls == 1);
    CHECK(lastCall.x == 0);
    CHECK(lastCall.y == 0);
    CHECK(lastCall.zoom == 0);
    CHECK(mapPanel.getObjectsOnMap() == 0);

    lastCall = {};
    callbackCalls = 0;
    mapPanel.add(1, visibleLat, visibleLon, drawCB);
    CHECK(callbackCalls == 1);
    CHECK(lastCall.zoom == 0);
    CHECK(mapPanel.getObjectsOnMap() == 0);

    // Filtering hides the object and decrements objectsOnMap.
    lastCall = {};
    callbackCalls = 0;
    mapPanel.update(1, false);
    CHECK(callbackCalls == 1);
    CHECK(lastCall.zoom > 0);
    CHECK(mapPanel.getObjectsOnMap() == 1);

    lastCall = {};
    callbackCalls = 0;
    mapPanel.update(1, true);
    CHECK(callbackCalls == 1);
    CHECK(lastCall.x == 0);
    CHECK(lastCall.y == 0);
    CHECK(lastCall.zoom == 0);
    CHECK(mapPanel.getObjectsOnMap() == 0);

    // Repeating the same filter state must not change the visible-object count.
    lastCall = {};
    callbackCalls = 0;
    mapPanel.update(1, true);
    mapPanel.update(1, true);
    CHECK(callbackCalls == 0);
    CHECK(mapPanel.getObjectsOnMap() == 0);

    // Updating coordinates must preserve the filtered state and keep it hidden.
    lastCall = {};
    callbackCalls = 0;
    mapPanel.update(1, visibleLat + 0.001f, visibleLon + 0.001f);
    CHECK(callbackCalls == 1);
    CHECK(lastCall.x == 0);
    CHECK(lastCall.y == 0);
    CHECK(lastCall.zoom == 0);
    CHECK(mapPanel.getObjectsOnMap() == 0);

    // Unfiltering reveals it again and increments objectsOnMap.
    lastCall = {};
    callbackCalls = 0;
    mapPanel.update(1, false);
    CHECK(callbackCalls == 1);
    CHECK(lastCall.zoom > 0);
    CHECK(mapPanel.getObjectsOnMap() == 1);

    // Moving off-screen hides it and decrements objectsOnMap; moving back
    // increments it.
    lastCall = {};
    callbackCalls = 0;
    mapPanel.update(1, offscreenLat, offscreenLon);
    CHECK(callbackCalls == 1);
    CHECK(lastCall.zoom == 0);
    CHECK(mapPanel.getObjectsOnMap() == 0);

    // Repeated off-screen updates must not decrement the count below zero.
    lastCall = {};
    callbackCalls = 0;
    mapPanel.update(1, offscreenLat + 0.001f, offscreenLon + 0.001f);
    CHECK(callbackCalls == 1);
    mapPanel.update(1, offscreenLat - 0.001f, offscreenLon - 0.001f);
    CHECK(callbackCalls == 2);
    CHECK(mapPanel.getObjectsOnMap() == 0);

    lastCall = {};
    callbackCalls = 0;
    mapPanel.update(1, visibleLat, visibleLon);
    CHECK(callbackCalls == 1);
    CHECK(lastCall.zoom > 0);
    CHECK(mapPanel.getObjectsOnMap() == 1);

    // Removing a visible object decrements once; repeated remove calls are safe.
    callbackCalls = 0;
    mapPanel.remove(1);
    CHECK(mapPanel.getObjectsOnMap() == 0);
    CHECK(callbackCalls == 0);
    mapPanel.remove(1);
    mapPanel.remove(1);
    CHECK(mapPanel.getObjectsOnMap() == 0);
    CHECK(callbackCalls == 0);

    // Removing a hidden object must not underflow or decrement the wrong count.
    lastCall = {};
    callbackCalls = 0;
    mapPanel.add(2, visibleLat, visibleLon, drawCB);
    CHECK(callbackCalls == 1);
    CHECK(mapPanel.getObjectsOnMap() == 1);
    lastCall = {};
    callbackCalls = 0;
    mapPanel.update(2, true);
    CHECK(callbackCalls == 1);
    CHECK(lastCall.x == 0);
    CHECK(lastCall.y == 0);
    CHECK(lastCall.zoom == 0);
    CHECK(mapPanel.getObjectsOnMap() == 0);
    callbackCalls = 0;
    mapPanel.remove(2);
    CHECK(mapPanel.getObjectsOnMap() == 0);
    CHECK(callbackCalls == 0);
    mapPanel.remove(2);
    CHECK(mapPanel.getObjectsOnMap() == 0);
    CHECK(callbackCalls == 0);
}
