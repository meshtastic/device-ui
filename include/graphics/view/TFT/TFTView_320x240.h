#pragma once
#include "graphics/common/ChatHistory.h"

#include "graphics/common/MeshtasticView.h"
#include "graphics/common/NodeStore.h"
#include "graphics/common/PacketStatistics.h"
#include "graphics/common/VisibleNodeIndex.h"
#include "graphics/view/TFT/VirtualNodeList.h"

#if defined(ARCH_PORTDUINO) || defined(STANDALONE_UI)
#include "graphics/view/TFT/ConnectScreen.h"
#endif

#include "input/policy/InputTypes.h"
#include "meshtastic/clientonly.pb.h"
#include <array>
#include <memory>
#include <set>
#include <string>

class MapPanel;
class TFTView_Debug;
class IStorage;
struct StorageInfo;

/**
 * @brief RAII helper to temporarily change the default LVGL input group
 * Saves current group in ctor and restores it in dtor automatically.
 * Ensures correct group assignment for dynamically created widgets.
 */
class GroupGuard
{
  private:
    lv_group_t *saved_group;

  public:
    GroupGuard(lv_group_t *target_group) : saved_group(lv_group_get_default())
    {
        if (target_group) {
            lv_group_set_default(target_group);
        }
    }

    ~GroupGuard() { lv_group_set_default(saved_group); }

    // Prevent copying
    GroupGuard(const GroupGuard &) = delete;
    GroupGuard &operator=(const GroupGuard &) = delete;
};

/**
 * @brief GUI view for e.g. T-Deck
 * Handles creation of display driver and controller.
 * Note: due to static callbacks in lvgl this class is modelled as
 *       a singleton with static callback members
 */
class TFTView_320x240 : public MeshtasticView,
                        private NodeListActionSink
#if defined(ARCH_PORTDUINO) || defined(STANDALONE_UI)
    ,
                        private ConnectSink
#endif
{
  public:
    void init(IClientBase *client) override;
    bool setupUIConfig(const meshtastic_DeviceUIConfig &uiconfig) override;
    void task_handler(void) override;

    // methods to update view
    void setMyInfo(uint32_t nodeNum, meshtastic_MyNodeInfo_device_id_t device_id) override;
    void setDeviceMetaData(int hw_model, const char *version, bool has_bluetooth, bool has_wifi, bool has_eth,
                           bool can_shutdown) override;
    void addOrUpdateNode(uint32_t nodeNum, uint8_t channel, uint32_t lastHeard, eRole role, bool hasKey, bool viaMqtt) override;
    void addOrUpdateNode(uint32_t nodeNum, uint8_t channel, uint32_t lastHeard, const meshtastic_User &cfg) override;
    void addNode(uint32_t nodeNum, uint8_t channel, const char *userShort, const char *userLong, uint32_t lastHeard, eRole role,
                 bool hasKey, bool unmessagable) override;
    void updateNode(uint32_t nodeNum, uint8_t channel, const meshtastic_User &cfg) override;
    void updatePosition(uint32_t nodeNum, int32_t lat, int32_t lon, int32_t alt, uint32_t sats, uint32_t precision) override;
    void updateMetrics(uint32_t nodeNum, const meshtastic_DeviceMetrics &metrics) override;
    void updateEnvironmentMetrics(uint32_t nodeNum, const meshtastic_EnvironmentMetrics &metrics) override;
    void updateAirQualityMetrics(uint32_t nodeNum, const meshtastic_AirQualityMetrics &metrics) override;
    void updatePowerMetrics(uint32_t nodeNum, const meshtastic_PowerMetrics &metrics) override;
    void updateSignalStrength(uint32_t nodeNum, int32_t rssi, float snr) override;
    void updateHopsAway(uint32_t nodeNum, uint8_t hopsAway) override;
    void updateConnectionStatus(const meshtastic_DeviceConnectionStatus &status) override;

    // methods to update device config
    void updateChannelConfig(const meshtastic_Channel &ch) override;
    void updateDeviceConfig(const meshtastic_Config_DeviceConfig &cfg) override;
    void updatePositionConfig(const meshtastic_Config_PositionConfig &cfg) override;
    void updatePowerConfig(const meshtastic_Config_PowerConfig &cfg) override;
    void updateNetworkConfig(const meshtastic_Config_NetworkConfig &cfg) override;
    void updateDisplayConfig(const meshtastic_Config_DisplayConfig &cfg) override;
    void updateLoRaConfig(const meshtastic_Config_LoRaConfig &cfg) override;
    void updateBluetoothConfig(const meshtastic_Config_BluetoothConfig &cfg, uint32_t id = 0) override;
    void updateSecurityConfig(const meshtastic_Config_SecurityConfig &cfg) override;
    void updateSessionKeyConfig(const meshtastic_Config_SessionkeyConfig &cfg) override;

    // methods to update module config
    void updateMQTTModule(const meshtastic_ModuleConfig_MQTTConfig &cfg) override;
    void updateSerialModule(const meshtastic_ModuleConfig_SerialConfig &cfg) override {}
    void updateExtNotificationModule(const meshtastic_ModuleConfig_ExternalNotificationConfig &cfg) override;
    void updateStoreForwardModule(const meshtastic_ModuleConfig_StoreForwardConfig &cfg) override {}
    void updateRangeTestModule(const meshtastic_ModuleConfig_RangeTestConfig &cfg) override {}
    void updateTelemetryModule(const meshtastic_ModuleConfig_TelemetryConfig &cfg) override {}
    void updateCannedMessageModule(const meshtastic_ModuleConfig_CannedMessageConfig &) override {}
    void updateAudioModule(const meshtastic_ModuleConfig_AudioConfig &cfg) override {}
    void updateRemoteHardwareModule(const meshtastic_ModuleConfig_RemoteHardwareConfig &cfg) override {}
    void updateNeighborInfoModule(const meshtastic_ModuleConfig_NeighborInfoConfig &cfg) override {}
    void updateAmbientLightingModule(const meshtastic_ModuleConfig_AmbientLightingConfig &cfg) override {}
    void updateDetectionSensorModule(const meshtastic_ModuleConfig_DetectionSensorConfig &cfg) override {}
    void updatePaxCounterModule(const meshtastic_ModuleConfig_PaxcounterConfig &cfg) override {}
    void updateFileinfo(const meshtastic_FileInfo &fileinfo) override {}
    void updateRingtone(const char rtttl[231]) override;

    // update internal time
    void updateTime(uint32_t time) override;

    void packetReceived(const meshtastic_MeshPacket &p) override;
    void handleResponse(uint32_t from, uint32_t id, const meshtastic_Routing &routing, const meshtastic_MeshPacket &p) override;
    void handleResponse(uint32_t from, uint32_t id, const meshtastic_RouteDiscovery &route) override;
    void handlePositionResponse(uint32_t from, uint32_t request_id, int32_t rx_rssi, float rx_snr, bool isNeighbor) override;
    void notifyRestoreMessages(int32_t percentage) override;
    void notifyMessagesRestored(void) override;
    void notifyConnected(const char *info) override;
    void notifyDisconnected(const char *info) override;
    void notifyResync(bool show) override;
    void notifyReboot(bool show) override;
    void notifyShutdown(void) override;
    void blankScreen(bool enable) override;
    void screenSaving(bool enabled) override;
    bool isScreenLocked(void) override;
    void newMessage(uint32_t from, uint32_t to, uint8_t ch, const char *msg, uint32_t &msgtime, bool restore = true) override;
    void restoreMessage(const LogMessage &msg) override;
    void removeNode(uint32_t nodeNum) override;
    bool hasKnownNodeForPacket(uint32_t nodeNum) const override;

    const NodeRecord *nodeRecord(NodeId id) const { return nodeStore.find(id); }

    enum BasicSettings {
        eNone,
        eSetup,
        eUsername,
        eDeviceRole,
        eRegion,
        eModemPreset,
        eChannel,
        eWifi,
        eLanguage,
        eScreenTimeout,
        eScreenLock,
        eScreenBrightness,
        eTheme,
        eInputControl,
        eAlertBuzzer,
        eBackupRestore,
        eReset,
        eReboot,
        eDisplayMode,
        eModifyChannel,
        eFtpPassword
    };

    enum class Language {
        English,
        Azerbaijani,
        Bulgarian,
        Czech,
        Danish,
        Deutsch,
        Greek,
        Spanish,
        French,
        Italian,
        Hungarian,
        Dutch,
        Norwegian,
        Polish,
        Portuguese,
        Russian,
        Slovenian,
        Serbian,
        Finnish,
        Swedish,
        Turkish,
        Ukrainian,
        SimplyfiedChinese,
        TraditionalChinese
    };

  protected:
    struct NodeFilter {
        bool unknown;  // filter out unknown nodes
        bool mqtt;     // filter out via mqtt nodes
        bool offline;  // filter out offline nodes (>15min lastheard)
        bool position; // filter out nodes without position
        char *name;    // filter by name
        bool active;   // flag for active filter
    };

    struct NodeHighlight {
        bool chat;      // highlight nodes with active chats
        bool position;  // highlight nodes with position
        bool telemetry; // highlight nodes with telemetry
        bool iaq;       // highlight nodes with IAQ
        char *name;     // hightlight by name
        bool active;    // flag for active highlight;
    };

    typedef void (*UserWidgetFunc)(lv_obj_t *, void *, int);

    // initialize all ui screens
    virtual void init_screens(void);
    // update custom display string on boot screen
    virtual void updateBootMessage(const char *);
    // show initial setup panel to configure region and name
    virtual void requestSetup(void);
    // patch widgets on generated screens
    virtual void apply_hotfix(void);
    // update node counter display (online and filtered)
    virtual void updateNodesStatus(void);
    // display message popup
    virtual void showMessagePopup(uint32_t from, uint32_t to, uint8_t ch, const char *name);
    // hide new message popup
    virtual void hideMessagePopup(void);
    // display user widget (dynamically created)
    void showUserWidget(UserWidgetFunc createWidget);
    // display messages of a group channel
    virtual void addChat(uint32_t from, uint32_t to, uint8_t ch);
    // mark chat border to indicate a new message
    virtual void highlightChat(uint32_t from, uint32_t to, uint8_t ch);
    // display number of active chats
    virtual void updateActiveChats(void);
    // display new message popup
    virtual void showMessages(uint8_t channel);
    // display messages of a node
    virtual void showMessages(uint32_t nodeNum);
    // own chat message
    virtual void handleAddMessage(char *msg);
    // add own message to current chat
    virtual void addMessage(lv_obj_t *container, uint32_t msgTime, uint32_t requestId, char *msg, LogMessage::MsgStatus status);
    // add new message to container
    virtual void newMessage(uint32_t nodeNum, lv_obj_t *container, uint8_t channel, const char *msg);
    // create empty message container for node or group channel
    virtual lv_obj_t *newMessageContainer(uint32_t from, uint32_t to, uint8_t ch);
    // display message alert popup
    virtual void messageAlert(const char *alert, bool show);
    // mark sent message as received
    virtual void handleTextMessageResponse(uint32_t channelOrNode, uint32_t id, bool ack, bool err);
    // set node image based on role
    virtual void setNodeImage(uint32_t nodeNum, eRole role, bool unmessagable, lv_obj_t *img);
    // apply filter and count number of filtered nodes
    virtual void updateNodesFiltered(bool reset, bool forceRebind = false);
    // set last heard to now, update nodes online
    virtual void updateLastHeard(uint32_t nodeNum);
    // update last heard value on all node panels
    virtual void updateAllLastHeard(void);
    // update image and unread messages on home screen
    virtual void updateUnreadMessages(void);
    // update time display on home screen
    virtual void updateTime(void);
    // update the webDAV status on home screen
    virtual void updateTransferStatus(void);
    // update SD card slot info
    virtual bool updateSDCard(void);
    // re-read only the card statistics (a co-processor may compute them in
    // the background), polling a bounded number of times until they arrive
    void refreshSDCardStats(void);
    void armSDCardStatsPoll(void);
    // release the card so it can be pulled safely; a tap mounts it again
    void ejectSDCard(void);
    void formatSDCardLabel(const StorageInfo &info, char *buf, size_t len);
    uint16_t sdStatsPolls = 0;
    // format SD card if invalid
    virtual void formatSDCard(void);
    // update time display on home screen
    virtual void updateFreeMem(void);
    // update distance to other node
    // show map and load tiles
    virtual void loadMap(void);
    // add objects on map
    virtual void addOrUpdateMap(uint32_t nodeNum, int32_t lat, int32_t lon);
    // remove objects from map
    virtual void removeFromMap(uint32_t nodeNum);
    // set url provider and dropdown and return url if present
    virtual std::string setUrlProvider(const char *style);
    // show or hide URL template input
    virtual void showUrlInputArea(bool show);
    // start ftp server for SD card file transfer
    virtual void toggleFtpServer(void);

    std::function<void(uint32_t id, uint16_t x, uint16_t y, uint8_t)> drawObjectCB;

    NodeFilter filter;
    NodeHighlight highlight;

  private:
    // view creation only via ViewFactory
    friend class ViewFactory;
    friend class TFTView_Debug;
    static TFTView_320x240 *instance(void);
    static TFTView_320x240 *instance(const DisplayDriverConfig &cfg);
    TFTView_320x240();
    TFTView_320x240(const DisplayDriverConfig *cfg, DisplayDriver *driver);
    DisplayDriverConfig::scrollbar_mode_t navigationScrollbarMode = DisplayDriverConfig::scrollbar_mode_t::AUTO;

#if defined(ARCH_PORTDUINO) || defined(STANDALONE_UI)
    // ConnectSink: the connect screen hands over a client that is already connected
    void onClientReady(IClientBase *client) override;
    void requestConnectingScreen(const char *target) override;
#endif

    void enterProgrammingMode(void);
    void updateTheme(void);
    void ui_events_init(void);
    void ui_set_active(lv_obj_t *b, lv_obj_t *p, lv_obj_t *tp);
    void showActivePanel(lv_obj_t *b, lv_obj_t *p, lv_obj_t *tp);
    void focusActivePanel(void);
    void restoreActivePanelFocus(void);
    void restoreGroupFocus(lv_group_t *group, lv_obj_t *obj);
    lv_obj_t *activeSettingsPanel(void) const;
    void setPanelInputContext(void);
    void previewMainButton(lv_obj_t *button);
    void setMapInputState(input_policy::FocusSemantic semantic);
    void showMapControls(bool show);
    void showKeyboard(lv_obj_t *textArea);
    void hideKeyboard(lv_obj_t *panel);
    // abort a running slide animation and restore panel/keyboard position at once
    void resetKeyboardSlide(void);
    lv_obj_t *showQrCode(lv_obj_t *parent, const char *data);

    void enablePanel(lv_obj_t *panel);
    void disablePanel(lv_obj_t *panel);
    void setGroupFocus(lv_obj_t *panel);
    void setInputGroup(lv_group_t *group = nullptr, bool restoreFocusState = true);
    void cleanupAllOverlays(void);
    void setInputButtonLabel(void);
    NodeListFilter currentNodeListFilter(void) const;
    NodeListRenderContext nodeListRenderContext(void) const;
    void publishMapFilter();
    void reconcileVirtualNodeListInputGroup(bool enteringNodeScreen);
    bool chatTitleFromModel(uint32_t nodeNum, char *buf, size_t bufSize) const;
    void syncVisibleNodeIndex(void);
    void syncNodeListPresentation(void);
    void syncNodeListPresentation(bool forceRebind);
    void requestNodeListPresentation(const NodeMutation &mutation);
    void flushNodeListPresentation(void);
    void ensureVirtualNodeList(void);
    bool mutationCanRefreshVirtualRow(const NodeMutation &mutation) const;
    bool refreshVirtualNodePresentation(NodeId id);
    void nodeClicked(NodeId id) override;
    void nodeLongPressed(NodeId id) override;
    void nodeFocusBoundary(bool forward) override;
    void nodePositionClicked(NodeId id) override;
    void updateGroupChannel(uint8_t chId);

    void backup(uint32_t option);
    void restore(uint32_t option);

    void scanSignal(uint32_t scanNo);
    void handleTraceRouteResponse(const meshtastic_Routing &routing);
    void addNodeToTraceRoute(uint32_t nodeNum, lv_obj_t *panel);
    void purgeNode(uint32_t nodeNum);
    void removeSpinner(void);
    void *traceRouteNodeCallbackUserData(NodeId id) const;
    void packetDetected(const meshtastic_MeshPacket &p);
    void writePacketLog(const meshtastic_MeshPacket &p);
    void updateStatistics(const meshtastic_MeshPacket &p);
    void syncStatisticsTable(uint32_t updatedNodeId, bool forceFull);
    void updateSignalStrength(int32_t rssi, float snr);
    int32_t signalStrength2Percent(int32_t rx_rssi, float rx_snr);
    void selectNode(NodeId id);
    bool nodeIsMessagable(NodeId id) const;
    uint8_t nodeChannel(NodeId id) const;
    bool nodeHasKey(NodeId id) const;
    bool nodeHasBadKey(NodeId id) const;
    int8_t nodeHops(NodeId id) const;
    const char *nodeDisplayName(NodeId id) const;
    const char *nodeShortName(NodeId id) const;
    NodePosition nodePosition(NodeId id) const;
    NodeId nodePurgeCandidate(NodeId incoming) const;
    uint8_t nodeHopLimit(NodeId id, int8_t unknownHops) const;

    uint32_t preset2val(meshtastic_Config_LoRaConfig_ModemPreset preset);
    meshtastic_Config_LoRaConfig_ModemPreset val2preset(uint32_t val);
    uint32_t region2val(meshtastic_Config_LoRaConfig_RegionCode region);
    meshtastic_Config_LoRaConfig_RegionCode val2region(uint32_t val);
    uint32_t role2val(meshtastic_Config_DeviceConfig_Role role);
    meshtastic_Config_DeviceConfig_Role val2role(uint32_t val);
    Language language2val(meshtastic_Language lang);
    meshtastic_Language val2language(Language lang);
    void setLocale(meshtastic_Language lang);
    void setLanguage(meshtastic_Language lang);
    void setTimeout(uint32_t timeout);
    void setBrightness(uint32_t brightness);
    void setTheme(uint32_t theme);
    void storeNodeOptions(void);
    void eraseChat(uint32_t channelOrNode);
    void clearChatHistory(void);
    void appendChatEntry(lv_obj_t *container, ChatHistory::Entry entry);
    lv_obj_t *createChatBubble(lv_obj_t *container, const ChatHistory::Entry &entry);
    void renderChat(lv_obj_t *container, bool follow = false, size_t previousFirst = SIZE_MAX);
    void updateChatStatus(uint32_t channelOrNode, uint32_t requestId, LogMessage::MsgStatus status);
    void textMessageStatus(uint32_t requestId, LogMessage::MsgStatus status) override;
    void hideChat(lv_obj_t *container);
    bool isDefaultPanelGroupActive(void) const;
    void evacuateChatFocus(lv_obj_t *target, bool suppressFocusEffects);
    void shiftChat(lv_obj_t *container, bool older);
    static void ui_event_chat_history(lv_event_t *event);
    void showLoRaFrequency(const meshtastic_Config_LoRaConfig &cfg);
    void setBellText(bool banner, bool sound);
    void setChannelName(const meshtastic_Channel &ch);
    void syncOwnNodeUser(const meshtastic_User &cfg);
    void applyOwnUserNames(const char *userShort, const char *userLong);
    uint32_t timestamp(char *buf, uint32_t time, bool update);
    void updateLocationMap(uint32_t objects);
    void attribution(std::string url);

    // response callbacks
    void onTextMessageCallback(const ResponseHandler::Request &, ResponseHandler::EventType, int32_t);
    void onPositionCallback(const ResponseHandler::Request &, ResponseHandler::EventType, int32_t);
    void onTracerouteCallback(const ResponseHandler::Request &, ResponseHandler::EventType, int32_t);

    // lvgl timer callbacks
    static void timer_event_reboot(lv_timer_t *timer);
    static void timer_event_shutdown(lv_timer_t *timer);
    static void timer_event_connect_screen(lv_timer_t *timer);
    static void timer_event_programming_mode(lv_timer_t *timer);

    // lvgl event callbacks
    static void ui_event_LogoButton(lv_event_t *e);
    static void ui_event_BluetoothButton(lv_event_t *e);

    // static void ui_event_HomeButton(lv_event_t * e);
    static void ui_event_NodesButton(lv_event_t *e);
    static void ui_event_GroupsButton(lv_event_t *e);
    static void ui_event_MessagesButton(lv_event_t *e);
    static void ui_event_MapButton(lv_event_t *e);
    static void ui_event_SettingsButton(lv_event_t *e);
    static void ui_event_MainButtonFocused(lv_event_t *e);

    static void ui_event_ScreenKey(lv_event_t *e);
    static void ui_event_MapPanel(lv_event_t *e);
    static void ui_event_ButtonPanel(lv_event_t *e);
    static void ui_event_scroll_panel(lv_event_t *e);
    static void ui_event_tab_page(lv_event_t *e);

    static void ui_event_NodeButton(lv_event_t *e);
    static void ui_event_ChannelButton(lv_event_t *e);
    static void ui_event_ChatButton(lv_event_t *e);
    static void ui_event_ChatDelButton(lv_event_t *e);
    static void ui_event_MsgPopupButton(lv_event_t *e);
    static void ui_event_MsgRestoreButton(lv_event_t *e);
    static void ui_event_AlertButton(lv_event_t *e);

    // Home screen
    static void ui_event_EnvelopeButton(lv_event_t *e);
    static void ui_event_OnlineNodesButton(lv_event_t *e);
    static void ui_event_TimeButton(lv_event_t *e);
    static void ui_event_LoRaButton(lv_event_t *e);
    static void ui_event_BellButton(lv_event_t *e);
    static void ui_event_LocationButton(lv_event_t *e);
    static void ui_event_WLANButton(lv_event_t *e);
    static void ui_event_home_transfer_button(lv_event_t *e);
    static void ui_event_MQTTButton(lv_event_t *e);
    static void ui_event_SDCardButton(lv_event_t *e);
    static void ui_event_MemoryButton(lv_event_t *e);
    static void ui_event_QrButton(lv_event_t *e);
    static void ui_event_CancelQrButton(lv_event_t *e);

    // blank screen
    static void ui_event_BlankScreenButton(lv_event_t *e);

    static void ui_event_KeyboardButton(lv_event_t *e);
    static void ui_event_Keyboard(lv_event_t *e);

    static void ui_event_message_ready(lv_event_t *e);
    static void ui_event_quick_chat_button(lv_event_t *e);
    static void ui_event_textarea_edit_mode(lv_event_t *e);

    static void ui_event_user_button(lv_event_t *e);
    static void ui_event_role_button(lv_event_t *e);
    static void ui_event_region_button(lv_event_t *e);
    static void ui_event_preset_button(lv_event_t *e);
    static void ui_event_wifi_button(lv_event_t *e);
    static void ui_event_language_button(lv_event_t *e);
    static void ui_event_channel_button(lv_event_t *e);
    static void ui_event_brightness_button(lv_event_t *e);
    static void ui_event_theme_button(lv_event_t *e);
    static void ui_event_calibration_button(lv_event_t *e);
    static void ui_event_timeout_button(lv_event_t *e);
    static void ui_event_screen_lock_button(lv_event_t *e);
    static void ui_event_input_button(lv_event_t *e);
    static void ui_event_alert_button(lv_event_t *e);
    static void ui_event_backup_button(lv_event_t *e);
    static void ui_event_reset_button(lv_event_t *e);
    static void ui_event_reboot_button(lv_event_t *e);
    static void ui_event_about_button(lv_event_t *e);
    static void ui_event_device_reboot_button(lv_event_t *e);
    static void ui_event_device_progmode_button(lv_event_t *e);
    static void ui_event_device_shutdown_button(lv_event_t *e);
    static void ui_event_device_cancel_button(lv_event_t *e);
    static void ui_event_shutdown_button(lv_event_t *e);
    static void ui_event_modify_channel(lv_event_t *e);
    static void ui_event_delete_channel(lv_event_t *e);
    static void ui_event_generate_psk(lv_event_t *e);
    static void ui_event_qr_code(lv_event_t *e);

    static void ui_event_screen_timeout_slider(lv_event_t *e);
    static void ui_event_brightness_slider(lv_event_t *e);
    static void ui_event_frequency_slot_slider(lv_event_t *e);
    static void ui_event_modem_preset_dropdown(lv_event_t *e);
    static void ui_event_setup_region_dropdown(lv_event_t *e);
    static void ui_event_map_style_dropdown(lv_event_t *e);
    static void ui_event_map_url_dropdown(lv_event_t *e);
    static void ui_event_map_url_textarea(lv_event_t *e);

    static void ui_event_calibration_screen_loaded(lv_event_t *e);

    static void ui_event_mesh_detector(lv_event_t *e);
    static void ui_event_mesh_detector_start(lv_event_t *e);
    static void ui_event_signal_scanner(lv_event_t *e);
    static void ui_event_signal_scanner_node(lv_event_t *e);
    static void ui_event_signal_scanner_start(lv_event_t *e);
    static void ui_event_trace_route(lv_event_t *e);
    static void ui_event_trace_route_to(lv_event_t *e);
    static void ui_event_trace_route_start(lv_event_t *e);
    static void ui_event_trace_route_node(lv_event_t *e);
    static void ui_event_node_details(lv_event_t *e);
    static void ui_event_statistics(lv_event_t *e);
    static void ui_event_packet_log(lv_event_t *e);

    static void ui_event_pin_screen_button(lv_event_t *e);
    static void ui_event_statistics_table(lv_event_t *e);
    static void ui_event_screen_focus_policy(lv_event_t *e);

    static void ui_event_ok(lv_event_t *e);
    static void ui_event_cancel(lv_event_t *e);
    static void ui_event_backup_restore_radio_button(lv_event_t *e);

    // map navigation
    static void ui_screen_event_cb(lv_event_t *e);
    static void ui_event_mapPinch(lv_event_t *e);
    static void ui_event_mapDrag(lv_event_t *e);
    static void ui_event_arrow(lv_event_t *e);
    static void ui_event_navHome(lv_event_t *e);
    static void ui_event_zoomSlider(lv_event_t *e);
    static void ui_event_zoomIn(lv_event_t *e);
    static void ui_event_zoomOut(lv_event_t *e);
    static void ui_event_lockGps(lv_event_t *e);
    static void ui_event_mapBrightnessSlider(lv_event_t *e);
    static void ui_event_mapContrastSlider(lv_event_t *e);
    static void ui_event_mapNodeButton(lv_event_t *e);
    static void ui_event_chatNodeButton(lv_event_t *e);
    static void ui_event_positionButton(lv_event_t *e);

    // animations
    static void ui_anim_radar_cb(void *var, int32_t r);

    lv_obj_t *activeButton = nullptr;
    lv_obj_t *activePanel = nullptr;
    lv_obj_t *activeTopPanel = nullptr;
    lv_obj_t *lastMainButton = nullptr;
    lv_obj_t *activeMsgContainer = nullptr;
    std::unordered_map<lv_obj_t *, ChatHistory> chatHistories;
    bool updatingChat = false;
    bool evacuatingChatFocus = false;
    bool blankedFromLockScreen = false;
    bool pendingFocusRestoreOnMainLoad = false;
    lv_obj_t *activeWidget = nullptr;
    lv_obj_t *activeTextInput = nullptr;
    lv_group_t *defaultPanelGroup = nullptr; // The default LVGL group for panel content widgets

    enum BasicSettings activeSettings = eNone; // active settings menu (used to disable other button presses)

    static TFTView_320x240 *gui; // singleton pattern
    bool screensInitialised;     // true if init_screens is completed
    uint32_t nodesFiltered;      // no. hidden nodes in node list
    bool nodesChanged;           // true if nodes changed (added or purged)
    bool nodeListPresentationForceRebind = false;
    std::set<NodeId> nodeListPresentationRefreshIds;
    bool processingFilter;                           // indicates that filtering is ongoing
    bool packetLogEnabled;                           // display received packets
    bool detectorRunning;                            // meshDetector is active
    bool cardDetected;                               // SD has been detected
    bool formatSD;                                   // offer to format SD card
    IStorage *storage = nullptr;                     // SD card (or host folder)
    bool mapStylesScanned = false;                   // map styles read from the current mount
    uint16_t buttonSize;                             // size of group/chat buttons in pixels
    uint16_t statisticTableRows;                     // number of rows in statistics table
    uint16_t packetCounter;                          // number of packets in packet log
    time_t lastrun60, lastrun10, lastrun5, lastrun1; // timers for task loop
    time_t actTime, uptime, lastHeard;               // actual time and uptime; time last heard a node
    bool hasPosition;                                // if our position is known
    int32_t myLatitude, myLongitude;                 // our current position as reported by firmware
    uint32_t scans;                                  // scanner counter
    lv_anim_t radar;                                 // radar animation
    static uint32_t currentNode;                     // current selected node
    static lv_obj_t *spinnerButton;                  // start button animation
    static time_t startTime;                         // time when start button was pressed
    static uint32_t pinKeys;                         // number of keys pressed (lock screen)
    static bool screenLocked;                        // screen lock active
    static bool screenUnlockRequest;                 // screen unlock request (via button)
    enum KbdSlide { eKbdHidden, eKbdSliding, eKbdShown };
    static KbdSlide kbdSlideState;                        // slide state of the on-screen keyboard
    static int32_t kbdPanelBaseY;                         // messages panel y at rest (INT32_MIN: not captured yet)
    uint32_t selectedHops;                                // remember selected choice
    bool chooseNodeSignalScanner;                         // chose a target node for signal scanner
    bool chooseNodeTraceRoute;                            // chose a target node for trace route
    char old_val1_scratch[64], old_val2_scratch[64];      // temporary scratch buffers for settings strings
    std::array<lv_obj_t *, c_max_channels> ch_label;      // indexable label list for settings
    meshtastic_Channel *channel_scratch;                  // temporary scratch copy of channel db
    lv_obj_t *qr;                                         // qr code
    lv_obj_t *aboutPublicKey = nullptr;                   // public key line in the about panel
    MapPanel *map = nullptr;                              // map
    std::unordered_map<uint32_t, lv_obj_t *> nodeObjects; // nodeObjects displayed on map
    struct ShortName4 {
        char value[5];
    };
    std::unordered_map<uint32_t, ShortName4> nodeShortNames; // 4-char short names + NUL
    // extended default device profile struct with additional required data
    struct meshtastic_DeviceProfile_ext : meshtastic_DeviceProfile {
        char device_str[40];
        meshtastic_User user;
        meshtastic_Channel channel[c_max_channels]; // storage of channel info
        meshtastic_DeviceUIConfig uiConfig;         // storage of persistent UI data
    };

    // additional local ui data (non-persistent)
    struct meshtastic_DeviceProfile_full : meshtastic_DeviceProfile_ext {
        meshtastic_DeviceConnectionStatus connectionStatus; // wifi/bluetooth/ethernet
    };

    meshtastic_DeviceProfile_full db{}; // full copy of the node's configuration db (except nodeinfos) plus ui data
    NodeStore nodeStore;
    VisibleNodeIndex visibleNodes;
    PacketStatistics packetStats{MAX_NUM_NODES_VIEW};
    std::unique_ptr<VirtualNodeList> virtualNodeList;
#if defined(ARCH_PORTDUINO) || defined(STANDALONE_UI)
    std::unique_ptr<ConnectScreen> connectScreen;
#endif
    uint32_t publishedMapFilterGeneration = 0;
    bool mapFilterPublicationValid = false;
    bool virtualNodeListInputVisibilityKnown = false;
    bool virtualNodeListInputHadVisibleNodes = false;
};
