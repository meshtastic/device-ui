#pragma once

#include "graphics/model/MapFilter.h"
#include "graphics/plugin/GfxPlugin.h"
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

class IStorage;
class MapPanel;
class NodeDirectory;
class WaypointDirectory;
struct MapSettings;
struct NodeSummary;
struct WaypointInfo;

/**
 * Map - the mesh map: tiles drawn by a MapPanel in "map_panel", nodes, waypoints, precision circles
 * and geofences in "map_overlay". The map is dragged with the finger (with inertia), zoomed with the
 * buttons or a pinch; devices without pointer get the direction pad "map_dpad".
 *
 * Kept alive across navigation because tile loading is expensive; the storage is owned by the view.
 */
class MapPlugin : public GfxPlugin
{
  public:
    MapPlugin(IStorage *&storage, NodeDirectory &nodes, WaypointDirectory &waypoints, const MapSettings &settings);
    ~MapPlugin() override;
    bool keepAlive(void) const override { return true; }
    void onShow(void) override;
    void onHide(void) override;
    void task_handler(time_t now) override;
    void setOwnPosition(int32_t lat, int32_t lon);
    void rescan(void) { stylesScanned = false; }

  protected:
    const char *const *slotNames(size_t &count) const override;
    void onAttach(void) override;
    void onDetach(void) override;

  private:
    enum class Popup : uint8_t { None, Filter, Styles, Info };

    void createMap(void);
    void showInitialPosition(void);
    bool fitNodes(void);
    void scanStyles(void);
    void applyStyle(const std::string &style);
    void updateAttribution(void);
    void updateFollowButton(void);
    void updateZoomButtons(void);
    void updateFilterButton(void);

    // user interaction
    void pan(int32_t dx, int32_t dy);
    void zoomBy(int levels);
    void goHome(void);
    void setHomeHere(void);
    void setFollow(bool on);
    bool ownPosition(float &lat, float &lon) const;
    void tick(void);
    static void pointerEvent(lv_event_t *e);
    static void keyEvent(lv_event_t *e);
    static void markerEvent(lv_event_t *e);

    // graphical objects
    lv_obj_t *layer(void) const;
    void updateOverlay(void);
    void updateNodes(uint32_t now);
    void updateWaypoints(void);
    void updateShapes(uint32_t now);
    void updatePositionMarkers(void);
    lv_obj_t *createMarker(const char *component, uint32_t id);
    void bindNodeMarker(lv_obj_t *marker, const NodeSummary &node);
    void bindWaypointMarker(lv_obj_t *marker, const WaypointInfo &waypoint);
    void showCircle(uint64_t key, float lat, float lon, float radiusMeters, bool geofence);
    void showShape(uint64_t key, int32_t x, int32_t y, int32_t width, int32_t height, bool circle, bool geofence);
    void restyle(void);
    void removeNodeMarker(uint32_t num);
    void removeWaypoint(uint32_t id);

    // popups
    lv_obj_t *openPopup(Popup kind, const char *component);
    void focusPopup(lv_obj_t *target);
    void closePopup(void);
    static void closeEvent(lv_event_t *e);
    void openFilter(void);
    void updateFilterMarks(void);
    void openStyles(void);
    void openNodeInfo(uint32_t num);
    void openWaypointInfo(uint32_t id);
    void updateInfo(void);

    IStorage *&storage;
    NodeDirectory &nodes;
    WaypointDirectory &waypoints;
    const MapSettings &settings;

    MapPanel *map = nullptr;
    lv_timer_t *timer = nullptr;

    // kept while the screen is deleted
    MapFilter filter;
    bool hasOwnFix = false;
    int32_t ownLat = 0, ownLon = 0;

    bool stylesScanned = false;
    std::vector<std::string> styles;
    std::string style;
    bool following = false;
    bool autoCenter = false; // center on the first position, unless the user moved the map
    bool dirty = false;      // overlay objects need an update
    bool visible = false;

    // drag and inertia
    bool pressed = false;
    bool dragged = false;
    bool longPressed = false;
    lv_point_t dragSum{};
    lv_point_t velocity{};
    lv_point_t fling{};
    uint32_t moveTick = 0;
    int pinchLevels = 0; // zoom levels applied by the ongoing pinch

    std::unordered_map<uint32_t, lv_obj_t *> nodeMarkers;
    std::unordered_map<uint32_t, lv_obj_t *> waypointMarkers;
    std::map<uint64_t, lv_obj_t *> shapes; // kind and node number or waypoint id
    lv_obj_t *homeMarker = nullptr;
    lv_obj_t *gpsMarker = nullptr;
    bool dots = false; // zoomed out: nodes as dots

    lv_obj_t *popup = nullptr;
    Popup popupKind = Popup::None;
    uint32_t infoId = 0;
    bool infoIsNode = true;
    lv_obj_t *focusBeforePopup = nullptr;
    time_t lastRefresh = 0;
};
