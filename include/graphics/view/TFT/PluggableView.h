#pragma once

#include "graphics/common/MeshtasticView.h"
#include "graphics/layout/LayoutConfig.h"
#include "graphics/model/ChatStore.h"
#include "graphics/model/MapSettings.h"
#include "graphics/model/NodeDirectory.h"
#include "graphics/model/SignalHistory.h"
#include "graphics/model/TraceRouteModel.h"
#include "graphics/model/UIModel.h"
#include "graphics/model/WaypointDirectory.h"
#include "graphics/plugin/Navigator.h"
#include "meshtastic/clientonly.pb.h"
#include <memory>
#include <string>
#include <vector>

class LayoutProvider;
class AssetSource;
class IStorage;
class MapPlugin;
struct StorageInfo;

/**
 * PluggableView - one view for every display size that is built from plugins.
 *
 * The view is the presenter: it receives the node's data through the
 * MeshtasticView interface, writes it into the models (UIModel subjects,
 * NodeDirectory, ChatStore) and executes the Intents emitted by plugins. It
 * never touches widgets; the LayoutProvider chosen for the display's size class
 * builds them and the Navigator creates and destroys screens on demand.
 */
class PluggableView : public MeshtasticView, public IIntentSink
{
  public:
    static PluggableView *instance(void);
    static PluggableView *instance(const DisplayDriverConfig &cfg);

    void init(IClientBase *client) override;
    bool setupUIConfig(const meshtastic_DeviceUIConfig &uiconfig) override;
    void task_handler(void) override;

    void setMyInfo(uint32_t nodeNum, meshtastic_MyNodeInfo_device_id_t device_id) override;
    void setDeviceMetaData(int hw_model, const char *version, bool has_bluetooth, bool has_wifi, bool has_eth,
                           bool can_shutdown) override;
    void addOrUpdateNode(uint32_t nodeNum, uint8_t channel, const meshtastic_NodeInfo &node) override;
    void addOrUpdateNode(uint32_t nodeNum, uint8_t channel, uint32_t lastHeard, eRole role, bool hasKey, bool viaMqtt) override;
    void addOrUpdateNode(uint32_t nodeNum, uint8_t channel, const meshtastic_NodeInfo &node, const meshtastic_User &cfg) override;
    void addNode(uint32_t nodeNum, uint8_t channel, const char *userShort, const char *userLong, uint32_t lastHeard, eRole role,
                 bool hasKey, bool isFav, bool isIgnored, bool unmessagable) override;
    void updateNode(uint32_t nodeNum, uint8_t channel, const meshtastic_User &cfg) override;
    void removeNode(uint32_t nodeNum) override;
    void updatePosition(uint32_t nodeNum, int32_t lat, int32_t lon, int32_t alt, uint32_t sats, uint32_t precision) override;
    void updateMetrics(uint32_t nodeNum, const meshtastic_DeviceMetrics &metrics) override;
    void updateSignalStrength(uint32_t nodeNum, int32_t rssi, float snr) override;
    void updateHopsAway(uint32_t nodeNum, uint8_t hopsAway) override;
    void updateLastHeard(uint32_t nodeNum) override;
    void handleResponse(uint32_t from, uint32_t id, const meshtastic_Routing &routing, const meshtastic_MeshPacket &p) override;
    void handleResponse(uint32_t from, uint32_t id, const meshtastic_RouteDiscovery &route) override;
    void updateConnectionStatus(const meshtastic_DeviceConnectionStatus &status) override;
    void updateWaypoint(uint32_t from, const meshtastic_Waypoint &waypoint) override;

    void updateChannelConfig(const meshtastic_Channel &ch) override;
    void updateDeviceConfig(const meshtastic_Config_DeviceConfig &cfg) override;
    void updatePositionConfig(const meshtastic_Config_PositionConfig &cfg) override;
    void updateDisplayConfig(const meshtastic_Config_DisplayConfig &cfg) override;
    void updateLoRaConfig(const meshtastic_Config_LoRaConfig &cfg) override;
    void updateNetworkConfig(const meshtastic_Config_NetworkConfig &cfg) override;
    void updateMQTTModule(const meshtastic_ModuleConfig_MQTTConfig &cfg) override;

    void newMessage(uint32_t from, uint32_t to, uint8_t ch, const char *msg, uint32_t &msgtime, bool restore = false) override;
    void receiveMessage(const meshtastic_MeshPacket &p, uint32_t &msgtime) override;
    void restoreMessage(const LogMessage &msg) override;
    void updateTime(uint32_t time) override;
    void packetReceived(const meshtastic_MeshPacket &p) override;
    void notifyConnected(const char *info) override;
    void notifyDisconnected(const char *info) override;
    void textMessageStatus(uint32_t requestId, LogMessage::MsgStatus status) override;
    void textMessageDelivery(uint32_t requestId, LogMessage::MsgStatus status, meshtastic_Routing_Error error,
                             int32_t rssi) override;

    void onIntent(const Intent &intent) override;

  protected:
    PluggableView(const DisplayDriverConfig *cfg, DisplayDriver *driver);

    // layout for the display's size class; override to provide a custom one
    virtual LayoutProvider *createLayout(int32_t width, int32_t height);
    virtual void createPlugins(void);

    void initScreens(void);
    // replyId: the message answered; reaction: text is a tapback to it
    void sendText(uint32_t to, uint8_t channel, const char *text, uint32_t replyId = 0, bool reaction = false);
    // add a message or tapback to the store
    void storeMessage(const ChatMessage &msg, bool reaction, bool restore);
    // select a colors::Scheme and re-colour every live screen
    void applyColorScheme(uint8_t scheme);
    void updateClock(void);
    void updateNodesStatus(void);
    void updateOwnSignal(int32_t rssi, float snr);
    void updateFreeMem(void);
    bool updateSDCard(void);
    void armSDCardStatsPoll(void);
    void refreshSDCardStats(void);
    void formatSDCardLabel(const StorageInfo &info, char *buf, size_t len);
    void updateStorageDirs(bool mounted);
    void onTextMessageCallback(const ResponseHandler::Request &req, ResponseHandler::EventType evt, int32_t result);
    static int32_t signalStrength2Percent(int32_t rx_rssi, float rx_snr);

    void onDashboardToggle(uint32_t id);
    void setOwnUser(const meshtastic_User &user);
    void updateShareUrl(void);
    // "https://meshtastic.org/v/#..." of a SharedContact, empty on failure
    std::string contactUrl(uint32_t nodeNum, const meshtastic_User &user);
    static void applyUser(NodeSummary &node, const meshtastic_User &user);
    static void applyNodeInfo(NodeSummary &node, const meshtastic_NodeInfo &info);
    void onNodeAction(uint32_t nodeNum, NodeAction action);
    void startTraceRoute(uint32_t nodeNum);
    void updateRadio(void);
    void updateGpsStatus(void);
    void updateNetworkStatus(void);
    void updateMqttStatus(void);
    void updateAlertState(void);
    void storeAlertSettings(void);
    void updateMessageStats(void);
    void updateUptime(void);
    // persist the map home; a fixed position moves with it
    void setMapHome(int32_t lat, int32_t lon, uint8_t zoom);
    // fill every dashboard subject from what is known so far
    void refreshDashboard(void);

    static PluggableView *gui;

    UIModel model;
    NodeDirectory nodeStore;
    ChatStore chatStore;
    TraceRouteModel traceRouteModel;
    WaypointDirectory waypointDirectory;
    MapSettings mapSettings;
    Navigator navigator;
    std::unique_ptr<AssetSource> assets;
    std::unique_ptr<LayoutProvider> layout;
    std::vector<std::unique_ptr<GfxPlugin>> plugins;
    MapPlugin *mapPlugin = nullptr;

    time_t lastrun60 = 0, lastrun10 = 0, lastrun1 = 0;
    time_t actTime = 0, lastHeard = 0;
    bool screensInitialised = false;

    struct meshtastic_DeviceProfile_ext : meshtastic_DeviceProfile {
        meshtastic_User user;
        meshtastic_Channel channel[c_max_channels];
        meshtastic_DeviceUIConfig uiConfig;
    };
    meshtastic_DeviceProfile_ext db{};

    bool cardDetected = false;
    IStorage *storage = nullptr;
    uint16_t sdStatsPolls = 0;

    SignalHistory signalHistory;
    uint32_t traceTick = 0; // when the last trace route was sent
    bool traceSent = false;
    meshtastic_DeviceConnectionStatus connectionStatus{};
    bool hasConnectionStatus = false;
    uint32_t reportedUptime = 0, reportedUptimeTick = 0; // from our own device metrics, 0 = none yet
    uint32_t lastPacketTick = 0;
    uint32_t packetTime = 0; // rx_time of the packet being handled
    bool packetSeen = false;
    bool hasMetadata = false;
    bool hasOwnFix = false;
    uint32_t ownSats = 0;
};
