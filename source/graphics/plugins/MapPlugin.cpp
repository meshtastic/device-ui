#include "graphics/plugin/MapPlugin.h"
#include "graphics/common/NodeRoles.h"
#include "graphics/driver/DisplayDriver.h" // PINCH_ZOOM_STEP
#include "graphics/map/AsyncTileService.h"
#include "graphics/map/MapPanel.h"
#include "graphics/map/MapTileSettings.h"
#include "graphics/map/PMTileService.h"
#include "graphics/map/StorageTileService.h"
#include "graphics/map/TileProvider.h"
#include "graphics/model/MapSettings.h"
#include "graphics/model/NodeDirectory.h"
#include "graphics/model/UIModel.h"
#include "graphics/model/WaypointDirectory.h"
#include "graphics/plugin/NodeText.h"
#include "storage/IStorage.h"
#include "storage/MapStorage.h"
#include "util/ILog.h"
#if defined(ARCH_PORTDUINO)
#include "graphics/map/CURLService.h"
#elif defined(ARDUINO_ARCH_ESP32) && !defined(CONFIG_IDF_TARGET_ESP32P4)
#include "graphics/map/URLService.h"
#endif
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <ctype.h>
#include <set>
#include <string.h>

using namespace nodetext;

namespace
{
constexpr uint32_t framePeriodMs = 30;
constexpr int32_t dragThreshold = 8;    // pixels before a press pans instead of clicking
constexpr uint32_t flingWindowMs = 100; // a finger that rested longer releases without inertia
constexpr int32_t viewMargin = 60;      // markers this far outside are still drawn
constexpr uint8_t minZoom = 3;          // below, the world is narrower than a large panel
constexpr uint8_t maxZoom = 19;
constexpr uint8_t dotZoom = 9;        // below, nodes are dots without name
constexpr time_t refreshSeconds = 10; // "last heard" filter and online state

enum ShapeKind : uint8_t { PrecisionCircle = 1, GeofenceCircle, GeofenceBox };

uint64_t shapeKey(ShapeKind kind, uint32_t id)
{
    return (static_cast<uint64_t>(kind) << 32) | id;
}

const char *const heardNames[] = {"Any", "1 hour", "8 hours", "1 day", "2 days"};
static_assert(sizeof(heardNames) / sizeof(heardNames[0]) == MapFilter::heardSteps, "heard windows");

struct FilterFlag {
    const char *name;
    bool MapFilter::*flag;
};
const FilterFlag filterFlags[] = {
    {"filter_favorites", &MapFilter::onlyFavorites}, {"filter_waypoints", &MapFilter::showWaypoints},
    {"filter_precision", &MapFilter::showPrecision}, {"filter_geofences", &MapFilter::showGeofences},
    {"filter_offline", &MapFilter::hideOffline},     {"filter_direct", &MapFilter::onlyDirect},
    {"filter_signed", &MapFilter::onlySigned},       {"filter_encrypted", &MapFilter::onlyEncrypted},
    {"filter_mqtt", &MapFilter::excludeMqtt},
};

constexpr uint8_t roleCount = noderole::ClientBase + 1;

lv_obj_t *child(lv_obj_t *root, const char *name)
{
    return root ? lv_obj_find_by_name(root, name) : nullptr;
}

void setHidden(lv_obj_t *obj, bool hidden)
{
    if (obj)
        lv_obj_set_hidden(obj, hidden);
}

void setText(lv_obj_t *label, const std::string &text)
{
    if (label)
        lv_label_set_text(label, text.c_str());
}

std::string utf8(uint32_t cp)
{
    char buf[5] = {};
    if (cp < 0x80) {
        buf[0] = (char)cp;
    } else if (cp < 0x800) {
        buf[0] = (char)(0xC0 | (cp >> 6));
        buf[1] = (char)(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        buf[0] = (char)(0xE0 | (cp >> 12));
        buf[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        buf[2] = (char)(0x80 | (cp & 0x3F));
    } else if (cp <= 0x10FFFF) {
        buf[0] = (char)(0xF0 | (cp >> 18));
        buf[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        buf[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        buf[3] = (char)(0x80 | (cp & 0x3F));
    }
    return buf;
}

// radius of the area a position with reduced precision lies in
float precisionRadius(uint8_t bits)
{
    return 23905787.925f * std::pow(0.5f, (float)bits);
}

float mercatorY(float lat)
{
    const float rad = lat * (float)PI / 180.0f;
    return (1.0f - std::log(std::tan(rad) + 1.0f / std::cos(rad)) / (float)PI) / 2.0f;
}

bool hasPointer(void)
{
    for (lv_indev_t *indev = lv_indev_get_next(nullptr); indev; indev = lv_indev_get_next(indev)) {
        if (lv_indev_get_type(indev) == LV_INDEV_TYPE_POINTER)
            return true;
    }
    return false;
}

// a shape is worth drawing if its edge can be seen
bool edgeVisible(int32_t x1, int32_t y1, int32_t x2, int32_t y2, int32_t width, int32_t height, bool circle)
{
    if (x2 < 0 || y2 < 0 || x1 >= width || y1 >= height)
        return false;
    if (!circle)
        return !(x1 < 0 && y1 < 0 && x2 > width && y2 > height);
    const int64_t r = (x2 - x1) / 2, cx = x1 + r, cy = y1 + r;
    const int64_t dx = std::max<int64_t>(std::abs(cx), std::abs(cx - width));
    const int64_t dy = std::max<int64_t>(std::abs(cy), std::abs(cy - height));
    return dx * dx + dy * dy > r * r;
}
} // namespace

enum class MapSlot : size_t {
    Back = 0,
    Title,
    Area,
    Panel,
    Overlay,
    Location,
    Attribution,
    Home,
    Filter,
    Style,
    Follow,
    ZoomIn,
    ZoomOut,
    Dpad,
    Up,
    Down,
    Left,
    Right,
    Count
};

static const char *const mapSlots[] = {"back_button|top_map_back_button",
                                       "title_label|top_map_label",
                                       "map_area",
                                       "map_panel",
                                       "map_overlay",
                                       "map_location|map_location_label",
                                       "map_attribution",
                                       "map_home",
                                       "map_filter_button",
                                       "map_style_button",
                                       "map_follow",
                                       "map_zoom_in",
                                       "map_zoom_out",
                                       "map_dpad",
                                       "map_up",
                                       "map_down",
                                       "map_left",
                                       "map_right"};
static_assert(sizeof(mapSlots) / sizeof(mapSlots[0]) == static_cast<size_t>(MapSlot::Count), "slot table");

MapPlugin::MapPlugin(IStorage *&storage, NodeDirectory &nodes, WaypointDirectory &waypoints, const MapSettings &settings)
    : GfxPlugin(Route::Map, "Map"), storage(storage), nodes(nodes), waypoints(waypoints), settings(settings)
{
}

MapPlugin::~MapPlugin()
{
    detach();
}

const char *const *MapPlugin::slotNames(size_t &count) const
{
    count = static_cast<size_t>(MapSlot::Count);
    return mapSlots;
}

// ---------------------------------------------------------------- lifecycle

void MapPlugin::onAttach(void)
{
    if (lv_obj_t *back = slot(MapSlot::Back)) {
        lv_obj_add_event_cb(
            back,
            [](lv_event_t *e) {
                auto *self = static_cast<MapPlugin *>(lv_event_get_user_data(e));
                if (self->popup)
                    self->closePopup();
                else
                    self->emit(Intent::back());
            },
            ActivateEvent, this);
    }

    // drag, click and pinch bubble up from the panel and the markers
    lv_obj_t *surface = slot(MapSlot::Area) ? slot(MapSlot::Area) : slot(MapSlot::Panel);
    if (surface) {
        lv_obj_set_scrollable(surface, false);
        for (lv_event_code_t code :
             {LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST, LV_EVENT_CLICKED, LV_EVENT_GESTURE})
            lv_obj_add_event_cb(surface, pointerEvent, code, this);
    }
    if (lv_obj_t *panel = slot(MapSlot::Panel))
        lv_obj_set_scrollable(panel, false);

    auto button = [this](MapSlot id, lv_event_cb_t cb) {
        if (lv_obj_t *obj = slot(id)) {
            lv_obj_add_event_cb(obj, cb, ActivateEvent, this);
            lv_obj_add_event_cb(obj, keyEvent, LV_EVENT_KEY, this);
        }
    };
    button(MapSlot::Home, [](lv_event_t *e) {
        auto *p = static_cast<MapPlugin *>(lv_event_get_user_data(e));
        if (!p->longPressed)
            p->goHome();
    });
    if (lv_obj_t *home = slot(MapSlot::Home)) {
        lv_obj_add_event_cb(
            home, [](lv_event_t *e) { static_cast<MapPlugin *>(lv_event_get_user_data(e))->longPressed = false; },
            LV_EVENT_PRESSED, this);
        lv_obj_add_event_cb(
            home,
            [](lv_event_t *e) {
                auto *p = static_cast<MapPlugin *>(lv_event_get_user_data(e));
                p->longPressed = true;
                p->setHomeHere();
            },
            LV_EVENT_LONG_PRESSED, this);
    }
    button(MapSlot::Filter, [](lv_event_t *e) { static_cast<MapPlugin *>(lv_event_get_user_data(e))->openFilter(); });
    button(MapSlot::Style, [](lv_event_t *e) { static_cast<MapPlugin *>(lv_event_get_user_data(e))->openStyles(); });
    button(MapSlot::Follow, [](lv_event_t *e) {
        auto *p = static_cast<MapPlugin *>(lv_event_get_user_data(e));
        p->setFollow(!p->following);
    });
    button(MapSlot::ZoomIn, [](lv_event_t *e) { static_cast<MapPlugin *>(lv_event_get_user_data(e))->zoomBy(1); });
    button(MapSlot::ZoomOut, [](lv_event_t *e) { static_cast<MapPlugin *>(lv_event_get_user_data(e))->zoomBy(-1); });

    // a quarter of the panel per step, the content moves against the direction of the arrow
    button(MapSlot::Up, [](lv_event_t *e) {
        auto *p = static_cast<MapPlugin *>(lv_event_get_user_data(e));
        if (p->map)
            p->pan(0, p->map->getHeight() / 4);
    });
    button(MapSlot::Down, [](lv_event_t *e) {
        auto *p = static_cast<MapPlugin *>(lv_event_get_user_data(e));
        if (p->map)
            p->pan(0, -p->map->getHeight() / 4);
    });
    button(MapSlot::Left, [](lv_event_t *e) {
        auto *p = static_cast<MapPlugin *>(lv_event_get_user_data(e));
        if (p->map)
            p->pan(p->map->getWidth() / 4, 0);
    });
    button(MapSlot::Right, [](lv_event_t *e) {
        auto *p = static_cast<MapPlugin *>(lv_event_get_user_data(e));
        if (p->map)
            p->pan(-p->map->getWidth() / 4, 0);
    });
    setHidden(slot(MapSlot::Dpad), hasPointer());
    setHidden(slot(MapSlot::Attribution), true);

    observe(nodes.changes(), [this](const ModelChange &c) {
        if (c.kind == ModelChange::Kind::Removed) {
            removeNodeMarker(c.key);
        } else {
            auto it = nodeMarkers.find(c.key);
            const NodeSummary *n = nodes.get(c.key);
            if (it != nodeMarkers.end() && n)
                bindNodeMarker(it->second, *n);
        }
        dirty = true;
        if (popupKind == Popup::Info && infoIsNode && infoId == c.key)
            updateInfo();
    });
    observe(waypoints.changes(), [this](const ModelChange &c) {
        removeWaypoint(c.key); // rebuilt by the next update
        dirty = true;
        if (popupKind == Popup::Info && !infoIsNode && infoId == c.key)
            updateInfo();
    });
    if (model) {
        lv_subject_add_observer_obj(
            model->colorScheme,
            [](lv_observer_t *observer, lv_subject_t *) {
                static_cast<MapPlugin *>(lv_observer_get_user_data(observer))->restyle();
            },
            screen, this);
    }

    timer =
        lv_timer_create([](lv_timer_t *t) { static_cast<MapPlugin *>(lv_timer_get_user_data(t))->tick(); }, framePeriodMs, this);
    lv_timer_pause(timer);
}

void MapPlugin::onDetach(void)
{
    if (timer) {
        lv_timer_delete(timer);
        timer = nullptr;
    }
    delete map;
    map = nullptr;
    stylesScanned = false;
    visible = false;
    nodeMarkers.clear();
    waypointMarkers.clear();
    shapes.clear();
    homeMarker = gpsMarker = nullptr;
    popup = focusBeforePopup = nullptr;
    popupKind = Popup::None;
}

void MapPlugin::onShow(void)
{
    if (!slot(MapSlot::Panel))
        return;
    if (!storage)
        storage = createStorage().release();
    if (!map)
        createMap();
    if (!stylesScanned)
        scanStyles();
    setHidden(slot(MapSlot::Panel), false);
    following = settings.followGps && settings.hasGps;
    float lat, lon;
    if (following && ownPosition(lat, lon))
        map->panTo(lat, lon);
    updateFollowButton();
    updateZoomButtons();
    updateFilterButton();
    updateOverlay();
    visible = true;
    lv_timer_resume(timer);
}

void MapPlugin::onHide(void)
{
    closePopup();
    visible = false;
    pressed = false;
    fling = {};
    if (timer)
        lv_timer_pause(timer);
}

void MapPlugin::task_handler(time_t now)
{
    if (now - lastRefresh < refreshSeconds)
        return;
    lastRefresh = now;
    dirty = true;
}

void MapPlugin::createMap(void)
{
    GroupScope scope(group);
    auto tileService = new StorageTileService(*storage);
    map = new MapPanel(slot(MapSlot::Panel), new PMTileService(*storage, tileService));
    auto saveTile = [tileService](const char *name, void *img, size_t len) { return tileService->save(name, img, len); };
#if defined(ARCH_PORTDUINO)
    map->setBackupService(new AsyncTileService(new CURLService(saveTile)));
#elif defined(ARDUINO_ARCH_ESP32) && !defined(CONFIG_IDF_TARGET_ESP32P4)
    map->setBackupService(new AsyncTileService(new URLService(saveTile)));
#else
    (void)saveTile;
#endif
    map->setLocationLabel(slot(MapSlot::Location));
    map->setViewChangedCallback([this]() { dirty = true; });
    MapTileSettings::setUniqueId(nodes.ownNode);
    showInitialPosition();
}

void MapPlugin::showInitialPosition(void)
{
    float lat, lon;
    bool own = ownPosition(lat, lon);
    autoCenter = false;
    const bool validZoom = settings.homeZoom >= minZoom && settings.homeZoom <= maxZoom;
    MapTileSettings::setDefaultZoom(settings.hasHome && validZoom ? settings.homeZoom : 13);
    if (settings.hasHome) {
        map->setHomeLocation(settings.homeLatitude * 1e-7f, settings.homeLongitude * 1e-7f);
        map->setZoom(MapTileSettings::getDefaultZoom());
    } else if (own) {
        map->setHomeLocation(lat, lon);
        map->setZoom(13);
    } else {
        autoCenter = true;
        if (!fitNodes())
            map->setZoom(3);
    }
    if (own)
        map->setGpsPosition(lat, lon);
    if (settings.followGps && settings.hasGps && own)
        map->setScrolledPosition(lat, lon);
}

// center on the located nodes and zoom so that their central 60% fit
bool MapPlugin::fitNodes(void)
{
    std::vector<int32_t> lats, lons;
    nodes.forEach([&](const NodeSummary &n) {
        if (n.hasPosition()) {
            lats.push_back(n.latitude);
            lons.push_back(n.longitude);
        }
    });
    if (lats.empty())
        return false;
    std::sort(lats.begin(), lats.end());
    std::sort(lons.begin(), lons.end());
    const size_t lo = lats.size() / 5, hi = lats.size() - 1 - lo;
    const float south = lats[lo] * 1e-7f, north = lats[hi] * 1e-7f;
    const float west = lons[lo] * 1e-7f, east = lons[hi] * 1e-7f;
    map->updateDimensions();
    const float spanX = (east - west) / 360.0f;
    const float spanY = std::fabs(mercatorY(south) - mercatorY(north));
    uint8_t zoom = 13;
    for (; zoom > 3; zoom--) {
        const float world = (float)MapTileSettings::getTileSize() * (float)(1 << zoom);
        if (spanX * world <= 0.8f * map->getWidth() && spanY * world <= 0.8f * map->getHeight())
            break;
    }
    map->setHomeLocation((south + north) / 2, (west + east) / 2);
    map->setZoom(zoom);
    return true;
}

bool MapPlugin::ownPosition(float &lat, float &lon) const
{
    const NodeSummary *self = nodes.get(nodes.ownNode);
    if (self && self->hasPosition()) {
        lat = self->latitude * 1e-7f;
        lon = self->longitude * 1e-7f;
        return true;
    }
    lat = ownLat * 1e-7f;
    lon = ownLon * 1e-7f;
    return hasOwnFix;
}

void MapPlugin::setOwnPosition(int32_t lat, int32_t lon)
{
    ownLat = lat;
    ownLon = lon;
    hasOwnFix = true;
    if (!map)
        return;
    map->setGpsPosition(lat * 1e-7f, lon * 1e-7f);
    if (following && visible) // a hidden map catches up when shown
        map->panTo(lat * 1e-7f, lon * 1e-7f);
    else if (autoCenter)
        map->setScrolledPosition(lat * 1e-7f, lon * 1e-7f);
    autoCenter = false;
    dirty = true;
}

void MapPlugin::tick(void)
{
    if (!map)
        return;
    const bool complete = map->redrawComplete();
    map->task_handler();
    if ((fling.x || fling.y) && !pressed) {
        int32_t dx = fling.x, dy = fling.y;
        fling.x = fling.x * 9 / 10;
        fling.y = fling.y * 9 / 10;
        if (!map->panBy(dx, dy))
            fling = {};
        dirty = true;
    }
    // layouts without overlay need the markers on top of the reloaded tiles
    if (dirty || (!complete && map->redrawComplete()))
        updateOverlay();
}

// ---------------------------------------------------------------- interaction

void MapPlugin::pointerEvent(lv_event_t *e)
{
    auto *self = static_cast<MapPlugin *>(lv_event_get_user_data(e));
    lv_indev_t *indev = lv_indev_active();
    switch (lv_event_get_code(e)) {
    case LV_EVENT_PRESSED:
        self->pressed = true;
        self->dragged = false;
        self->dragSum = {};
        self->velocity = {};
        self->fling = {};
        self->pinchLevels = 0;
        break;
    case LV_EVENT_PRESSING: {
        if (!self->pressed || !indev || lv_indev_get_type(indev) != LV_INDEV_TYPE_POINTER)
            break;
        lv_point_t vect;
        lv_indev_get_vect(indev, &vect);
        if (!self->dragged) {
            self->dragSum.x += vect.x;
            self->dragSum.y += vect.y;
            if (LV_ABS(self->dragSum.x) + LV_ABS(self->dragSum.y) < dragThreshold)
                break;
            self->dragged = true;
            vect = self->dragSum;
        }
        if (!vect.x && !vect.y)
            break;
        self->velocity.x = (self->velocity.x + vect.x) / 2;
        self->velocity.y = (self->velocity.y + vect.y) / 2;
        self->moveTick = lv_tick_get();
        self->pan(vect.x, vect.y);
        break;
    }
    case LV_EVENT_RELEASED:
        self->pressed = false;
        if (self->dragged && lv_tick_elaps(self->moveTick) < flingWindowMs &&
            LV_ABS(self->velocity.x) + LV_ABS(self->velocity.y) > 6)
            self->fling = self->velocity;
        break;
    case LV_EVENT_PRESS_LOST:
        self->pressed = false;
        break;
    case LV_EVENT_CLICKED: {
        // a click on the map itself, not on a marker
        lv_obj_t *target = lv_event_get_target_obj(e);
        if (!self->dragged && self->popupKind == Popup::Info &&
            (target == self->slot(MapSlot::Panel) || target == self->slot(MapSlot::Overlay) ||
             target == self->slot(MapSlot::Area)))
            self->closePopup();
        break;
    }
#if LV_USE_GESTURE_RECOGNITION
    case LV_EVENT_GESTURE: {
        // one zoom level per PINCH_ZOOM_STEP change of the finger distance
        lv_indev_gesture_state_t state = lv_event_get_gesture_state(e, LV_INDEV_GESTURE_PINCH);
        float scale = lv_event_get_pinch_scale(e);
        if (state == LV_INDEV_GESTURE_STATE_NONE || scale <= 0.0f || !self->map)
            break;
        int levels = (int)std::floor(std::fabs(std::log(scale)) / std::log(PINCH_ZOOM_STEP));
        if (scale < 1.0f)
            levels = -levels;
        const bool ended = state == LV_INDEV_GESTURE_STATE_ENDED;
        if (levels != self->pinchLevels && (ended || self->map->redrawComplete())) {
            self->zoomBy(levels - self->pinchLevels);
            self->pinchLevels = levels;
        }
        if (ended) {
            self->pinchLevels = 0;
            self->dragged = true; // the release must not click the first finger's marker
            lv_indev_reset(static_cast<lv_indev_t *>(lv_event_get_param(e)), nullptr);
        }
        break;
    }
#endif
    default:
        break;
    }
}

void MapPlugin::keyEvent(lv_event_t *e)
{
    auto *self = static_cast<MapPlugin *>(lv_event_get_user_data(e));
    const uint32_t key = lv_event_get_key(e);
    if (!self->map)
        return;
    const int32_t stepX = self->map->getWidth() / 4;
    const int32_t stepY = self->map->getHeight() / 4;
    switch (key) {
    case LV_KEY_UP:
        self->pan(0, stepY);
        break;
    case LV_KEY_DOWN:
        self->pan(0, -stepY);
        break;
    case LV_KEY_LEFT:
        self->pan(stepX, 0);
        break;
    case LV_KEY_RIGHT:
        self->pan(-stepX, 0);
        break;
    case '+':
    case '=':
        self->zoomBy(1);
        break;
    case '-':
        self->zoomBy(-1);
        break;
    case LV_KEY_ESC:
        if (self->popup)
            self->closePopup();
        else
            self->emit(Intent::back());
        break;
    default:
        break;
    }
}

void MapPlugin::pan(int32_t dx, int32_t dy)
{
    if (!map || !map->panBy(dx, dy))
        return;
    autoCenter = false;
    if (following)
        setFollow(false);
    updateOverlay();
}

void MapPlugin::zoomBy(int levels)
{
    if (!map)
        return;
    int zoom = std::clamp((int)MapTileSettings::getZoomLevel() + levels, (int)minZoom, (int)maxZoom);
    if (zoom == MapTileSettings::getZoomLevel())
        return;
    autoCenter = false;
    fling = {};
    map->setZoom((uint8_t)zoom);
    updateZoomButtons();
}

void MapPlugin::goHome(void)
{
    if (!map)
        return;
    autoCenter = false;
    fling = {};
    if (following)
        setFollow(false);
    float lat, lon;
    if (settings.hasHome)
        map->moveHome();
    else if (ownPosition(lat, lon))
        map->setScrolledPosition(lat, lon);
    else
        fitNodes();
    updateZoomButtons();
    dirty = true;
}

// long press on home: the map center and zoom become home
void MapPlugin::setHomeHere(void)
{
    if (!map)
        return;
    float lat, lon;
    map->setHomePosition();
    map->getHomeLocation(lat, lon);
    emit(Intent::setMapHome((int32_t)(lat * 1e7f), (int32_t)(lon * 1e7f), MapTileSettings::getZoomLevel()));
    dirty = true;
}

void MapPlugin::setFollow(bool on)
{
    if (following == on)
        return;
    following = on;
    emit(Intent::setMapFollow(on));
    float lat, lon;
    if (on && map && ownPosition(lat, lon)) {
        fling = {};
        map->panTo(lat, lon);
        dirty = true;
    }
    updateFollowButton();
}

void MapPlugin::updateFollowButton(void)
{
    lv_obj_t *button = slot(MapSlot::Follow);
    if (!button)
        return;
    setHidden(button, !settings.hasGps);
    lv_obj_set_state(button, LV_STATE_CHECKED, following);
    setHidden(child(button, "follow_on"), !following);
    setHidden(child(button, "follow_off"), following);
}

void MapPlugin::updateZoomButtons(void)
{
    if (lv_obj_t *in = slot(MapSlot::ZoomIn))
        lv_obj_set_state(in, LV_STATE_DISABLED, MapTileSettings::getZoomLevel() >= maxZoom);
    if (lv_obj_t *out = slot(MapSlot::ZoomOut))
        lv_obj_set_state(out, LV_STATE_DISABLED, MapTileSettings::getZoomLevel() <= minZoom);
}

void MapPlugin::updateFilterButton(void)
{
    if (lv_obj_t *button = slot(MapSlot::Filter))
        lv_obj_set_state(button, LV_STATE_CHECKED, !filter.isDefault());
}

// ---------------------------------------------------------------- tile styles

void MapPlugin::scanStyles(void)
{
    stylesScanned = true;
    if (const void *noTile = layout ? layout->image("no_tile_image") : nullptr)
        map->setNoTileImage(static_cast<const lv_image_dsc_t *>(noTile));
    styles.clear();
    style.clear();
    MapTileSettings::setPrefix("/maps");
    std::set<std::string> found = MapStorage::loadMapStyles(*storage, MapTileSettings::getPrefix());
    if (found.find("/map") != found.end()) {
        MapTileSettings::setPrefix("/map");
        MapTileSettings::setTileStyle("");
        MapTileSettings::setPMTiles(false);
        updateAttribution();
    } else if (!found.empty()) {
        styles.assign(found.begin(), found.end());
        char saved[MapTileSettings::TILE_STYLE_SIZE];
        MapTileSettings::styleToDir(settings.style.c_str(), saved, sizeof(saved));
        std::string pick = styles.front();
        for (const std::string &s : styles) {
            char dir[MapTileSettings::TILE_STYLE_SIZE];
            MapTileSettings::styleToDir(s.c_str(), dir, sizeof(dir));
            if (strcmp(dir, saved) == 0)
                pick = s;
        }
        applyStyle(pick);
    } else {
        MapTileSettings::setPMTiles(false);
        updateAttribution();
    }
    map->forceRedraw();
}

// tiles of the style come from the SD card; a ".url" file in its folder downloads the missing ones
void MapPlugin::applyStyle(const std::string &name)
{
    style = name;
    MapTileSettings::setTileStyle(name.c_str());
    char dir[MapTileSettings::TILE_STYLE_SIZE];
    MapTileSettings::styleToDir(name.c_str(), dir, sizeof(dir));
    MapTileSettings::setPMTiles(MapStorage::hasMapArchive(*storage, MapTileSettings::getPrefix(), dir));
    std::string url = MapStorage::getUrlProvider(*storage, MapTileSettings::getPrefix(), dir);
    if (url.empty()) {
        MapTileSettings::setTileProvider(-1); // never mix another provider's tiles into this style
    } else {
        TileProvider::selectTemplate(TileProvider::addTemplate("URL: " + name, url));
    }
    MapTileSettings::setSaveOK(!url.empty());
    updateAttribution();
}

void MapPlugin::updateAttribution(void)
{
    lv_obj_t *label = slot(MapSlot::Attribution);
    if (!label)
        return;
    std::string source = style + " " + (MapTileSettings::getTileProvider() >= 0 ? TileProvider::url() : std::string());
    std::transform(source.begin(), source.end(), source.begin(), [](unsigned char c) { return (char)tolower(c); });
    const char *text = source.find("opentopomap") != std::string::npos     ? "\xC2\xA9 OpenTopoMap, OpenStreetMap"
                       : source.find("openstreetmap") != std::string::npos ? "\xC2\xA9 OpenStreetMap"
                       : source.find("google") != std::string::npos        ? "\xC2\xA9 Google"
                                                                           : nullptr;
    if (text)
        lv_label_set_text(label, text);
    setHidden(label, !text);
}

// ---------------------------------------------------------------- graphical objects

lv_obj_t *MapPlugin::layer(void) const
{
    return slot(MapSlot::Overlay) ? slot(MapSlot::Overlay) : slot(MapSlot::Panel);
}

void MapPlugin::updateOverlay(void)
{
    if (!map || !layer())
        return;
    dirty = false;
    const uint32_t now = (uint32_t)time(nullptr);
    bool nowDots = MapTileSettings::getZoomLevel() < dotZoom;
    if (nowDots != dots) {
        dots = nowDots;
        for (auto &it : nodeMarkers) {
            if (const NodeSummary *n = nodes.get(it.first))
                bindNodeMarker(it.second, *n);
        }
    }
    updateShapes(now);
    updateNodes(now);
    updateWaypoints();
    updatePositionMarkers();
}

lv_obj_t *MapPlugin::createMarker(const char *component, uint32_t id)
{
    if (!layout->hasWidget(component))
        return nullptr;
    GroupScope scope(nullptr); // markers are not focusable
    lv_obj_t *marker = layout->createWidget(component, layer());
    if (!marker)
        return nullptr;
    lv_obj_set_user_data(marker, (void *)(uintptr_t)id);
    lv_obj_add_event_cb(marker, markerEvent, ActivateEvent, this);
    return marker;
}

void MapPlugin::markerEvent(lv_event_t *e)
{
    auto *self = static_cast<MapPlugin *>(lv_event_get_user_data(e));
    if (self->dragged)
        return;
    lv_obj_t *marker = lv_event_get_current_target_obj(e);
    const uint32_t id = (uint32_t)(uintptr_t)lv_obj_get_user_data(marker);
    if (self->waypointMarkers.count(id) && self->waypointMarkers[id] == marker)
        self->openWaypointInfo(id);
    else
        self->openNodeInfo(id);
}

void MapPlugin::bindNodeMarker(lv_obj_t *marker, const NodeSummary &n)
{
    const bool own = n.num == nodes.ownNode;
    lv_obj_t *label = child(marker, "marker_label");
    const bool dot = dots && !own;
    setHidden(label, dot);
    if (dot)
        lv_obj_set_size(marker, 16, 16);
    else
        lv_obj_set_size(marker, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    setText(label, shortNameOf(n));
    tintChip(marker, n.num);
    if (own) {
        lv_obj_set_style_border_color(marker, colors::accent(), 0);
        lv_obj_set_style_border_width(marker, 3, 0);
    }
}

void MapPlugin::updateNodes(uint32_t now)
{
    if (!layout->hasWidget("map_marker"))
        return;
    const int32_t width = map->getWidth(), height = map->getHeight();
    uint32_t shown = 0;
    float ownLatitude, ownLongitude;
    const bool hasGpsMarker = settings.hasGps && ownPosition(ownLatitude, ownLongitude);
    int32_t homeX = 0, homeY = 0;
    if (settings.hasHome)
        map->project(settings.homeLatitude * 1e-7f, settings.homeLongitude * 1e-7f, homeX, homeY);
    nodes.forEach([&](const NodeSummary &n) {
        int32_t x = 0, y = 0;
        bool visible = n.hasPosition() && filter.matches(n, now, nodes.ownNode);
        if (visible) {
            map->project(n.latitude * 1e-7f, n.longitude * 1e-7f, x, y);
            visible = x > -viewMargin && y > -viewMargin && x < width + viewMargin && y < height + viewMargin;
        }
        auto it = nodeMarkers.find(n.num);
        if (!visible) {
            if (it != nodeMarkers.end())
                setHidden(it->second, true);
            return;
        }
        lv_obj_t *marker = it != nodeMarkers.end() ? it->second : nullptr;
        if (!marker) {
            marker = createMarker("map_marker", n.num);
            if (!marker)
                return;
            nodeMarkers[n.num] = marker;
            bindNodeMarker(marker, n);
        }
        // centered on the position; the own name sits above the GPS dot or home marker
        const bool overHome = settings.hasHome && std::abs(x - homeX) < 24 && std::abs(y - homeY) < 24;
        const bool above = n.num == nodes.ownNode && (hasGpsMarker || overHome);
        lv_obj_set_style_translate_x(marker, LV_PCT(-50), 0);
        lv_obj_set_style_translate_y(marker, above ? LV_PCT(-100) : LV_PCT(-50), 0);
        lv_obj_set_pos(marker, x, above ? y - 14 : y);
        setHidden(marker, false);
        if (slot(MapSlot::Overlay) == nullptr)
            lv_obj_move_foreground(marker);
        shown++;
    });
    if (lv_obj_t *title = slot(MapSlot::Title))
        lv_label_set_text_fmt(title, _("Mesh Map (%u/%u)"), (unsigned)shown, (unsigned)nodes.size());
}

void MapPlugin::bindWaypointMarker(lv_obj_t *marker, const WaypointInfo &w)
{
    setText(child(marker, "waypoint_icon"), w.icon ? utf8(w.icon) : std::string());
    setHidden(child(marker, "waypoint_default"), w.icon != 0);
    lv_obj_t *name = child(marker, "waypoint_name");
    setText(name, w.name);
    setHidden(name, !w.name[0]);
}

void MapPlugin::updateWaypoints(void)
{
    const int32_t width = map->getWidth(), height = map->getHeight();
    waypoints.forEach([&](const WaypointInfo &w) {
        int32_t x = 0, y = 0;
        bool visible = filter.showWaypoints && (w.latitude || w.longitude);
        if (visible) {
            map->project(w.latitude * 1e-7f, w.longitude * 1e-7f, x, y);
            visible = x > -viewMargin && y > -viewMargin && x < width + viewMargin && y < height + viewMargin;
        }
        auto it = waypointMarkers.find(w.id);
        if (!visible) {
            if (it != waypointMarkers.end())
                setHidden(it->second, true);
            return;
        }
        lv_obj_t *marker = it != waypointMarkers.end() ? it->second : nullptr;
        if (!marker) {
            marker = createMarker("map_waypoint", w.id);
            if (!marker)
                return;
            waypointMarkers[w.id] = marker;
            bindWaypointMarker(marker, w);
        }
        // the pin, not the name below it, marks the spot
        lv_obj_set_style_translate_x(marker, LV_PCT(-50), 0);
        lv_obj_set_style_translate_y(marker, -20, 0);
        lv_obj_set_pos(marker, x, y);
        setHidden(marker, false);
        if (slot(MapSlot::Overlay) == nullptr)
            lv_obj_move_foreground(marker);
    });
}

void MapPlugin::showShape(uint64_t key, int32_t x, int32_t y, int32_t width, int32_t height, bool circle, bool geofence)
{
    auto it = shapes.find(key);
    lv_obj_t *shape = it != shapes.end() ? it->second : nullptr;
    if (!shape) {
        GroupScope scope(nullptr);
        shape = lv_obj_create(layer());
        lv_obj_remove_style_all(shape);
        lv_obj_set_clickable(shape, false);
        lv_obj_set_scrollable(shape, false);
        lv_obj_move_to_index(shape, 0); // below the markers
        lv_color_t color = geofence ? colors::warning() : colors::accent();
        lv_obj_set_style_bg_color(shape, color, 0);
        lv_obj_set_style_bg_opa(shape, LV_OPA_20, 0);
        lv_obj_set_style_border_color(shape, color, 0);
        lv_obj_set_style_border_opa(shape, geofence ? LV_OPA_COVER : LV_OPA_70, 0);
        lv_obj_set_style_border_width(shape, geofence ? 3 : 2, 0);
        lv_obj_set_style_radius(shape, circle ? LV_RADIUS_CIRCLE : 4, 0);
        shapes[key] = shape;
    }
    lv_obj_set_pos(shape, x, y);
    lv_obj_set_size(shape, width, height);
    setHidden(shape, false);
}

void MapPlugin::showCircle(uint64_t key, float lat, float lon, float radiusMeters, bool geofence)
{
    const int32_t radius = (int32_t)(radiusMeters / map->metersPerPixel(lat));
    if (radius < 4 || radius > 8000) // too small to see, or larger than any view
        return;
    int32_t x, y;
    map->project(lat, lon, x, y);
    if (edgeVisible(x - radius, y - radius, x + radius, y + radius, map->getWidth(), map->getHeight(), true))
        showShape(key, x - radius, y - radius, 2 * radius, 2 * radius, true, geofence);
}

void MapPlugin::updateShapes(uint32_t now)
{
    for (auto &it : shapes)
        setHidden(it.second, true);
    if (filter.showPrecision) {
        nodes.forEach([&](const NodeSummary &n) {
            if (n.num != nodes.ownNode && n.hasPosition() && n.precisionBits > 0 && n.precisionBits < 32 &&
                filter.matches(n, now, nodes.ownNode))
                showCircle(shapeKey(PrecisionCircle, n.num), n.latitude * 1e-7f, n.longitude * 1e-7f,
                           precisionRadius(n.precisionBits), false);
        });
    }
    if (!filter.showGeofences)
        return;
    waypoints.forEach([&](const WaypointInfo &w) {
        if (w.geofenceRadius && (w.latitude || w.longitude))
            showCircle(shapeKey(GeofenceCircle, w.id), w.latitude * 1e-7f, w.longitude * 1e-7f, (float)w.geofenceRadius, true);
        if (w.hasBox) {
            int32_t x1, y1, x2, y2;
            map->project(w.north * 1e-7f, w.west * 1e-7f, x1, y1);
            map->project(w.south * 1e-7f, w.east * 1e-7f, x2, y2);
            if (x2 > x1 && y2 > y1 && edgeVisible(x1, y1, x2, y2, map->getWidth(), map->getHeight(), false))
                showShape(shapeKey(GeofenceBox, w.id), x1, y1, x2 - x1, y2 - y1, false, true);
        }
    });
}

void MapPlugin::updatePositionMarkers(void)
{
    auto dot = [this](int32_t size, lv_color_t fill, lv_color_t border) {
        GroupScope scope(nullptr);
        lv_obj_t *obj = lv_obj_create(layer());
        lv_obj_remove_style_all(obj);
        lv_obj_set_size(obj, size, size);
        lv_obj_set_clickable(obj, false);
        lv_obj_set_scrollable(obj, false);
        lv_obj_set_style_radius(obj, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(obj, fill, 0);
        lv_obj_set_style_border_color(obj, border, 0);
        lv_obj_set_style_translate_x(obj, -size / 2, 0);
        lv_obj_set_style_translate_y(obj, -size / 2, 0);
        return obj;
    };
    int32_t x, y;
    if (settings.hasHome) {
        if (!homeMarker) {
            homeMarker = dot(32, colors::surface(), colors::accent());
            lv_obj_set_style_border_width(homeMarker, 2, 0);
            if (const void *icon = layout->image("svg:home@24")) {
                lv_obj_t *image = lv_image_create(homeMarker);
                lv_image_set_src(image, icon);
                lv_image_set_scale(image, 192); // 18 px
                lv_obj_set_style_image_recolor(image, colors::accent(), 0);
                lv_obj_set_style_image_recolor_opa(image, LV_OPA_COVER, 0);
                lv_obj_center(image);
            }
            lv_obj_move_to_index(homeMarker, (int32_t)shapes.size()); // below the markers
        }
        map->project(settings.homeLatitude * 1e-7f, settings.homeLongitude * 1e-7f, x, y);
        lv_obj_set_pos(homeMarker, x, y);
        if (slot(MapSlot::Overlay) == nullptr)
            lv_obj_move_foreground(homeMarker);
    }
    setHidden(homeMarker, !settings.hasHome);

    float lat, lon;
    const bool gps = settings.hasGps && ownPosition(lat, lon);
    if (gps) {
        if (!gpsMarker) {
            gpsMarker = dot(18, colors::accent(), colors::text());
            lv_obj_set_style_border_width(gpsMarker, 3, 0);
            lv_obj_set_style_shadow_width(gpsMarker, 16, 0);
            lv_obj_set_style_shadow_color(gpsMarker, colors::accent(), 0);
        }
        map->project(lat, lon, x, y);
        lv_obj_set_pos(gpsMarker, x, y);
        lv_obj_move_foreground(gpsMarker);
    }
    setHidden(gpsMarker, !gps);
}

// new colour scheme: nodes are re-coloured, code-drawn shapes are recreated
void MapPlugin::restyle(void)
{
    for (auto &it : nodeMarkers) {
        if (const NodeSummary *n = nodes.get(it.first))
            bindNodeMarker(it.second, *n);
    }
    for (auto &it : shapes)
        lv_obj_delete(it.second);
    shapes.clear();
    for (lv_obj_t **marker : {&homeMarker, &gpsMarker}) {
        if (*marker)
            lv_obj_delete(*marker);
        *marker = nullptr;
    }
    dirty = true;
}

void MapPlugin::removeNodeMarker(uint32_t num)
{
    auto it = nodeMarkers.find(num);
    if (it != nodeMarkers.end()) {
        lv_obj_delete(it->second);
        nodeMarkers.erase(it);
    }
    auto shape = shapes.find(shapeKey(PrecisionCircle, num));
    if (shape != shapes.end()) {
        lv_obj_delete(shape->second);
        shapes.erase(shape);
    }
}

void MapPlugin::removeWaypoint(uint32_t id)
{
    auto it = waypointMarkers.find(id);
    if (it != waypointMarkers.end()) {
        // may be called while one of its events runs
        lv_obj_set_hidden(it->second, true);
        lv_obj_delete_async(it->second);
        waypointMarkers.erase(it);
    }
    for (ShapeKind kind : {GeofenceCircle, GeofenceBox}) {
        auto shape = shapes.find(shapeKey(kind, id));
        if (shape != shapes.end()) {
            lv_obj_delete(shape->second);
            shapes.erase(shape);
        }
    }
}

// ---------------------------------------------------------------- popups

lv_obj_t *MapPlugin::openPopup(Popup kind, const char *component)
{
    closePopup();
    if (!layout->hasWidget(component))
        return nullptr;
    focusBeforePopup = group ? lv_group_get_focused(group) : nullptr;
    {
        GroupScope scope(group);
        popup = layout->createWidget(component, screen);
    }
    if (!popup)
        return nullptr;
    popupKind = kind;
    if (kind == Popup::Info) {
        setOneLine(child(popup, "info_title"));
        setOneLine(child(popup, "info_subtitle"));
    } else {
        // a click on the backdrop closes it
        lv_obj_add_event_cb(
            popup,
            [](lv_event_t *e) {
                if (lv_event_get_target_obj(e) == lv_event_get_current_target_obj(e))
                    static_cast<MapPlugin *>(lv_event_get_user_data(e))->closePopup();
            },
            ActivateEvent, this);
    }
    return popup;
}

// Escape closes the popup from any of its widgets; `target` gets the focus
void MapPlugin::focusPopup(lv_obj_t *target)
{
    if (!popup || !group)
        return;
    for (uint32_t i = 0; i < lv_group_get_obj_count(group); i++) {
        lv_obj_t *obj = lv_group_get_obj_by_index(group, i);
        lv_obj_t *parent = obj;
        while (parent && parent != popup)
            parent = lv_obj_get_parent(parent);
        if (!parent)
            continue;
        lv_obj_add_event_cb(
            obj,
            [](lv_event_t *e) {
                if (lv_event_get_key(e) == LV_KEY_ESC)
                    static_cast<MapPlugin *>(lv_event_get_user_data(e))->closePopup();
            },
            LV_EVENT_KEY, this);
    }
    if (target)
        lv_group_focus_obj(target);
}

void MapPlugin::closeEvent(lv_event_t *e)
{
    static_cast<MapPlugin *>(lv_event_get_user_data(e))->closePopup();
}

void MapPlugin::closePopup(void)
{
    if (!popup)
        return;
    if (focusBeforePopup && lv_obj_is_valid(focusBeforePopup))
        lv_group_focus_obj(focusBeforePopup);
    lv_obj_set_hidden(popup, true);
    lv_obj_delete_async(popup); // may be called from one of its own events
    popup = focusBeforePopup = nullptr;
    popupKind = Popup::None;
}

void MapPlugin::openFilter(void)
{
    if (!openPopup(Popup::Filter, "map_filter"))
        return;
    if (lv_obj_t *close = child(popup, "filter_close"))
        lv_obj_add_event_cb(close, closeEvent, ActivateEvent, this);
    for (size_t i = 0; i < sizeof(filterFlags) / sizeof(filterFlags[0]); i++) {
        lv_obj_t *item = child(popup, filterFlags[i].name);
        if (!item)
            continue;
        lv_obj_set_user_data(item, (void *)(uintptr_t)i);
        lv_obj_add_event_cb(
            item,
            [](lv_event_t *e) {
                auto *p = static_cast<MapPlugin *>(lv_event_get_user_data(e));
                auto i = (uintptr_t)lv_obj_get_user_data(lv_event_get_current_target_obj(e));
                p->filter.*filterFlags[i].flag ^= true;
                p->updateFilterMarks();
            },
            ActivateEvent, this);
    }
    for (uint8_t role = 0; role <= roleCount; role++) {
        lv_obj_t *chip = child(popup, role < roleCount ? format("role_%u", role).c_str() : "role_all");
        if (!chip)
            continue;
        lv_obj_set_user_data(chip, (void *)(uintptr_t)role);
        lv_obj_add_event_cb(
            chip,
            [](lv_event_t *e) {
                auto *p = static_cast<MapPlugin *>(lv_event_get_user_data(e));
                auto role = (uintptr_t)lv_obj_get_user_data(lv_event_get_current_target_obj(e));
                p->filter.roles = role < roleCount ? p->filter.roles ^ (1u << role) : 0;
                p->updateFilterMarks();
            },
            ActivateEvent, this);
    }
    if (lv_obj_t *slider = child(popup, "filter_heard")) {
        lv_slider_set_value(slider, filter.heardStep, LV_ANIM_OFF);
        lv_obj_add_event_cb(
            slider,
            [](lv_event_t *e) {
                auto *p = static_cast<MapPlugin *>(lv_event_get_user_data(e));
                p->filter.heardStep = (uint8_t)lv_slider_get_value(lv_event_get_current_target_obj(e));
                p->updateFilterMarks();
            },
            LV_EVENT_VALUE_CHANGED, this);
    }
    updateFilterMarks();
    focusPopup(child(popup, "filter_favorites"));
}

void MapPlugin::updateFilterMarks(void)
{
    if (popupKind == Popup::Filter) {
        for (const FilterFlag &f : filterFlags) {
            lv_obj_t *item = child(popup, f.name);
            setHidden(child(item, "mark_on"), !(filter.*f.flag));
            setHidden(child(item, "mark_off"), filter.*f.flag);
        }
        for (uint8_t role = 0; role < roleCount; role++) {
            if (lv_obj_t *chip = child(popup, format("role_%u", role).c_str()))
                lv_obj_set_state(chip, LV_STATE_CHECKED, filter.roles & (1u << role));
        }
        if (lv_obj_t *all = child(popup, "role_all"))
            lv_obj_set_state(all, LV_STATE_CHECKED, !filter.roles);
        setText(child(popup, "filter_heard_label"),
                format(_("Filter by Last Heard time: %s"), _(heardNames[filter.heardStep % MapFilter::heardSteps])));
    }
    updateFilterButton();
    updateOverlay();
}

void MapPlugin::openStyles(void)
{
    lv_obj_t *card = child(openPopup(Popup::Styles, "map_style_menu"), "style_card");
    if (!card)
        return;
    setHidden(child(card, "style_empty"), !styles.empty());
    char current[MapTileSettings::TILE_STYLE_SIZE];
    MapTileSettings::styleToDir(style.c_str(), current, sizeof(current));
    lv_obj_t *focus = nullptr;
    for (size_t i = 0; i < styles.size(); i++) {
        lv_obj_t *item;
        {
            GroupScope scope(group);
            item = layout->createWidget("map_style_item", card);
        }
        if (!item)
            continue;
        char dir[MapTileSettings::TILE_STYLE_SIZE];
        MapTileSettings::styleToDir(styles[i].c_str(), dir, sizeof(dir));
        setText(child(item, "title"), styles[i]);
        bool checked = strcmp(dir, current) == 0;
        setHidden(child(item, "check"), !checked);
        if (checked || !focus)
            focus = item;
        lv_obj_set_user_data(item, (void *)(uintptr_t)i);
        lv_obj_add_event_cb(
            item,
            [](lv_event_t *e) {
                auto *p = static_cast<MapPlugin *>(lv_event_get_user_data(e));
                auto i = (uintptr_t)lv_obj_get_user_data(lv_event_get_current_target_obj(e));
                if (i < p->styles.size() && p->styles[i] != p->style && p->map) {
                    p->applyStyle(p->styles[i]);
                    p->emit(Intent::setMapStyle(p->style.c_str()));
                    p->map->forceRedraw();
                }
                p->closePopup();
            },
            ActivateEvent, this);
    }
    // below the style button
    if (lv_obj_t *button = slot(MapSlot::Style)) {
        lv_obj_update_layout(screen);
        lv_area_t area;
        lv_obj_get_coords(button, &area);
        int32_t x = std::min<int32_t>(area.x1, lv_obj_get_width(screen) - lv_obj_get_width(card) - 8);
        lv_obj_set_pos(card, std::max<int32_t>(8, x), area.y2 + 14);
    }
    focusPopup(focus);
}

void MapPlugin::openNodeInfo(uint32_t num)
{
    if (!nodes.get(num) || !openPopup(Popup::Info, "map_info"))
        return;
    infoIsNode = true;
    infoId = num;
    if (lv_obj_t *close = child(popup, "info_close"))
        lv_obj_add_event_cb(close, closeEvent, ActivateEvent, this);
    if (lv_obj_t *message = child(popup, "info_message"))
        lv_obj_add_event_cb(
            message,
            [](lv_event_t *e) {
                auto *p = static_cast<MapPlugin *>(lv_event_get_user_data(e));
                if (const NodeSummary *n = p->nodes.get(p->infoId)) {
                    Intent chat = Intent::openChat(n->num, n->channel);
                    p->closePopup();
                    p->emit(chat);
                }
            },
            ActivateEvent, this);
    if (lv_obj_t *details = child(popup, "info_node"))
        lv_obj_add_event_cb(
            details,
            [](lv_event_t *e) {
                auto *p = static_cast<MapPlugin *>(lv_event_get_user_data(e));
                uint32_t num = p->infoId;
                p->closePopup();
                p->emit(Intent::navigate(Route::Nodes, num));
            },
            ActivateEvent, this);
    updateInfo();
    focusPopup(child(popup, "info_close"));
}

void MapPlugin::openWaypointInfo(uint32_t id)
{
    if (!waypoints.get(id) || !openPopup(Popup::Info, "map_info"))
        return;
    infoIsNode = false;
    infoId = id;
    if (lv_obj_t *close = child(popup, "info_close"))
        lv_obj_add_event_cb(close, closeEvent, ActivateEvent, this);
    updateInfo();
    focusPopup(child(popup, "info_close"));
}

void MapPlugin::updateInfo(void)
{
    if (popupKind != Popup::Info || !popup)
        return;
    const uint32_t now = (uint32_t)time(nullptr);
    const bool metric = !model || model->metricUnits;
    lv_obj_t *chip = child(popup, "info_chip");

    if (!infoIsNode) {
        const WaypointInfo *w = waypoints.get(infoId);
        if (!w) {
            closePopup();
            return;
        }
        setText(child(popup, "info_short"), w->icon ? utf8(w->icon) : std::string("\xF0\x9F\x93\x8D"));
        setText(child(popup, "info_title"), w->name[0] ? std::string(w->name) : std::string(_("Waypoint")));
        const NodeSummary *from = nodes.get(w->from);
        setText(child(popup, "info_subtitle"),
                format(_("Waypoint from %s%s"), from ? nameOf(*from).c_str() : nodeIdText(w->from).c_str(),
                       w->lockedTo ? _(", locked") : ""));
        std::string details = w->description;
        auto line = [&details](const std::string &text) {
            if (!text.empty())
                details += (details.empty() ? "" : "\n") + text;
        };
        line(format("%.5f, %.5f", w->latitude * 1e-7, w->longitude * 1e-7));
        if (w->geofenceRadius)
            line(format(_("Geofence radius %s"), lengthText((float)w->geofenceRadius, metric).c_str()));
        if (w->expire && w->expire > now && w->expire - now < 365u * 86400)
            line(format(_("Expires in %u h %u min"), (unsigned)((w->expire - now) / 3600),
                        (unsigned)((w->expire - now) / 60 % 60)));
        setText(child(popup, "info_details"), details);
        setHidden(child(popup, "info_actions"), true);
        return;
    }

    const NodeSummary *n = nodes.get(infoId);
    if (!n) {
        closePopup();
        return;
    }
    const bool own = n->num == nodes.ownNode;
    setText(child(popup, "info_short"), shortNameOf(*n));
    tintChip(chip, n->num);
    setText(child(popup, "info_title"), nameOf(*n));
    setText(child(popup, "info_subtitle"), format("%s \xE2\x80\xA2 %s", nodeIdText(n->num).c_str(), noderole::name(n->role)));

    std::string details;
    auto line = [&details](const std::string &text) {
        if (!text.empty())
            details += (details.empty() ? "" : "\n") + text;
    };
    if (!own) {
        std::string heard = format(_("Heard %s"), ageText(n->lastHeard, now).c_str());
        if (n->viaMqtt)
            heard += " via MQTT";
        else if (n->hopsAway == 0)
            heard += n->rssi ? format(_(", direct (SNR %.1f dB)"), n->snr) : std::string(_(", direct"));
        else if (n->hopsAway == 1)
            heard += _(", 1 hop away");
        else if (n->hopsAway > 1)
            heard += format(_(", %d hops away"), n->hopsAway);
        line(heard);
        std::string distance = distanceText(nodes.get(nodes.ownNode), *n, metric);
        if (!distance.empty())
            line(format(_("Distance %s"), distance.c_str()));
    }
    if (n->hasPosition()) {
        std::string position = format("%.5f, %.5f", n->latitude * 1e-7, n->longitude * 1e-7);
        if (n->precisionBits > 0 && n->precisionBits < 32)
            position += format(" (\xC2\xB1%s)", lengthText(precisionRadius(n->precisionBits), metric).c_str());
        line(position);
    }
    setText(child(popup, "info_details"), details);
    setHidden(child(popup, "info_message"), own);
    if (lv_obj_t *message = child(popup, "info_message"))
        lv_obj_set_state(message, LV_STATE_DISABLED, n->unmessagable);
}
