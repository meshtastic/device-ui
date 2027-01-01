#include "graphics/layout/LayoutConfig.h"

#if defined(MUI_PLUGGABLE)

#include "graphics/common/HardwareModelNames.h"
#include "graphics/common/LoRaPresets.h"
#include "graphics/common/NodeRoles.h"
#include "graphics/common/Ringtones.h"
#include "graphics/common/ViewController.h"
#include "graphics/driver/DisplayDriver.h"
#include "graphics/driver/DisplayDriverFactory.h"
#include "graphics/layout/AssetSource.h"
#include "graphics/layout/ColorPalette.h"
#include "graphics/layout/EezLayout.h"
#include "graphics/layout/XmlLayout.h"
#include "graphics/plugin/BasicPlugins.h"
#include "graphics/plugin/DashboardPlugin.h"
#include "graphics/plugin/MapPlugin.h"
#include "graphics/plugin/MessagesPlugin.h"
#include "graphics/plugin/NodesPlugin.h"
#include "graphics/view/TFT/PluggableView.h"
#include "input/InputDriver.h"
#include "lv_i18n.h"
#include "mesh-pb-constants.h"
#include "meshtastic/admin.pb.h"
#include "storage/IStorage.h"
#include "util/ILog.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <stdlib.h>
#include <string>
#include <vector>
#if defined(ARCH_PORTDUINO)
#include "util/LinuxHelper.h"
#elif defined(ARDUINO_ARCH_ESP32)
#include <Arduino.h>
#endif

#ifndef MUI_TTF_FONT
#define MUI_TTF_FONT "MontserratZ-Medium.ttf"
#endif
#ifndef MUI_CLOCK_FONT
#define MUI_CLOCK_FONT "DSEG7Classic-Bold.ttf"
#endif

#define VALID_TIME(T) (T > 1000000 && T < UINT32_MAX)

extern const char *firmware_version;

namespace
{
constexpr uint32_t traceCooldownMs = 30 * 1000; // the firmware accepts one trace route per 30 s from a client

void formatBytes(char *buf, size_t len, uint64_t bytes)
{
    if (bytes >= 1024ULL * 1024 * 1024)
        snprintf(buf, len, "%.1f GB", bytes / (1024.0 * 1024 * 1024));
    else if (bytes >= 1024ULL * 1024)
        snprintf(buf, len, "%.1f MB", bytes / (1024.0 * 1024));
    else
        snprintf(buf, len, "%u KB", (unsigned)(bytes / 1024));
}
} // namespace

PluggableView *PluggableView::gui = nullptr;

PluggableView *PluggableView::instance(void)
{
    if (!gui)
#if defined(LGFX_SCREEN_WIDTH) && defined(LGFX_SCREEN_HEIGHT)
        gui = new PluggableView(nullptr, DisplayDriverFactory::create(LGFX_SCREEN_WIDTH, LGFX_SCREEN_HEIGHT));
#elif defined(VIEW_480x222)
        gui = new PluggableView(nullptr, DisplayDriverFactory::create(480, 222));
#else
        gui = new PluggableView(nullptr, DisplayDriverFactory::create(1024, 600));
#endif
    return gui;
}

PluggableView *PluggableView::instance(const DisplayDriverConfig &cfg)
{
    if (!gui)
        gui = new PluggableView(&cfg, DisplayDriverFactory::create(cfg));
    return gui;
}

PluggableView::PluggableView(const DisplayDriverConfig *cfg, DisplayDriver *driver)
    : MeshtasticView(cfg, driver, new ViewController)
{
}

LayoutProvider *PluggableView::createLayout(int32_t width, int32_t height)
{
    SizeClass sizeClass = classifyDisplay(width, height);
#if defined(MUI_XML_LAYOUT)
    std::vector<std::string> dirs;
#if defined(ARCH_PORTDUINO)
    if (const char *home = getenv("HOME"))
        dirs.push_back(std::string(home) + "/.portduino/default/fonts/");
#else
    dirs.push_back("/littlefs/fonts/");
    dirs.push_back("/sdcard/fonts/");
#endif
    std::vector<std::string> fonts, clockFonts;
    for (const std::string &dir : dirs) {
        fonts.push_back(dir + MUI_TTF_FONT);
        clockFonts.push_back(dir + MUI_CLOCK_FONT);
    }
    assets.reset(new BundleAssets);
    return new XmlLayout(sizeClass, *assets, "ui", fonts, clockFonts);
#else
    return new EezLayout(sizeClass);
#endif
}

void PluggableView::createPlugins(void)
{
    auto menu = new MenuPlugin();
    menu->setAvailability([this](Route r) { return r == Route::Power || navigator.canShow(r); });
    plugins.emplace_back(menu);
    plugins.emplace_back(new DashboardPlugin(&signalHistory));
    auto nodesPlugin = new NodesPlugin(nodeStore, traceRouteModel);
    nodesPlugin->setPhysicalKeyboard([] { return InputDriver::instance()->hasKeyboardDevice(); });
    plugins.emplace_back(nodesPlugin);
    plugins.emplace_back(new GroupsPlugin());
    auto messages = new MessagesPlugin(chatStore, nodeStore);
    messages->setPhysicalKeyboard([] { return InputDriver::instance()->hasKeyboardDevice(); });
    plugins.emplace_back(messages);
    plugins.emplace_back(new ClockPlugin());
    mapPlugin = new MapPlugin(storage, nodeStore, waypointDirectory, mapSettings);
    plugins.emplace_back(mapPlugin);
    plugins.emplace_back(new SettingsPlugin());
    for (Route r : {Route::Music, Route::Statistics, Route::Tools, Route::Apps})
        plugins.emplace_back(new ScreenPlugin(r));

    for (auto &p : plugins) {
        p->setContext(this, layout.get(), &model);
        navigator.add(p.get());
    }
}

void PluggableView::init(IClientBase *client)
{
    ILOG_DEBUG("PluggableView init...");
    MeshtasticView::init(client);

    model.init();
    nodeStore.init();
    nodeStore.loadAliases(controller->loadNodeAliases());
    traceRouteModel.init();
    chatStore.init(model.unreadMessages);
    signalHistory.init();
    waypointDirectory.init();
    // reading messages changes the unread counter, and with it the number of read ones
    lv_subject_add_observer(
        model.unreadMessages,
        [](lv_observer_t *observer, lv_subject_t *) {
            static_cast<PluggableView *>(lv_observer_get_user_data(observer))->updateMessageStats();
        },
        this);

    lv_display_t *disp = lv_display_get_default();
    int32_t w = lv_display_get_horizontal_resolution(disp);
    int32_t h = lv_display_get_vertical_resolution(disp);
    layout.reset(createLayout(w, h));
    ILOG_INFO("PluggableView %dx%d: size class %s, layout %s", (int)w, (int)h, sizeClassName(classifyDisplay(w, h)),
              layout->name());
    layout->init(model);
    navigator.setLayout(layout.get());

    if (lv_obj_t *boot = layout->createBootScreen()) {
        if (lv_obj_t *version = lv_obj_find_by_name(boot, "boot_version"))
            lv_label_set_text(version, firmware_version);
        lv_screen_load(boot);
    }

    time(&lastrun60);
    time(&lastrun10);
    time(&lastrun1);

    lv_timer_create(
        [](lv_timer_t *timer) {
            if (gui->state == eBooting)
                gui->state = eBootScreenDone;
            lv_timer_delete(timer);
        },
        3000, NULL);
}

bool PluggableView::setupUIConfig(const meshtastic_DeviceUIConfig &uiconfig)
{
    if (uiconfig.version == 1) {
        db.uiConfig = uiconfig;
        if (db.uiConfig.screen_timeout == 1) {
            db.uiConfig.screen_timeout = 30;
            controller->storeUIConfig(db.uiConfig);
        }
    } else {
        ILOG_WARN("invalid uiconfig version %d, reset UI settings to default", uiconfig.version);
        db.uiConfig.version = 1;
        db.uiConfig.screen_brightness = 153;
        db.uiConfig.screen_timeout = 30;
        db.uiConfig.alert_enabled = true;
        db.uiConfig.banner_enabled = true;
        controller->storeUIConfig(db.uiConfig);
    }
    state = eSetupUIConfig;
    if (db.uiConfig.has_map_data) {
        const meshtastic_Map &map = db.uiConfig.map_data;
        mapSettings.hasHome = map.has_home;
        if (map.has_home) {
            mapSettings.homeLatitude = map.home.latitude;
            mapSettings.homeLongitude = map.home.longitude;
            mapSettings.homeZoom = map.home.zoom;
        }
        mapSettings.style = map.style;
        mapSettings.followGps = map.follow_gps;
    }
    applyColorScheme(static_cast<uint8_t>(db.uiConfig.theme));
    if (!screensInitialised)
        initScreens();
    updateAlertState();
    updateSDCard();
    lv_disp_trig_activity(NULL);
    return true;
}

void PluggableView::initScreens(void)
{
    state = eInitScreens;
    createPlugins();
    navigator.reset(Route::Menu);
    screensInitialised = true;
    state = eInitDone;
    updateNodesStatus();
    updateClock();
    refreshDashboard();
}

void PluggableView::refreshDashboard(void)
{
    updateRadio();
    updateGpsStatus();
    updateNetworkStatus();
    updateMqttStatus();
    updateAlertState();
    updateMessageStats();
    updateUptime();
    updateFreeMem();
    if (!packetSeen) {
        model.radioRssiText.set("--- dBm");
        model.radioSnrText.set("--- dB");
    }
    if (!*model.ownRoleText.get())
        model.ownRoleText.set("---");
    if (!*model.ownHwText.get())
        model.ownHwText.set("---");
    if (!*model.ownFwText.get())
        model.ownFwText.set("---");
}

// ---------------------------------------------------------------- intents

void PluggableView::onIntent(const Intent &intent)
{
    switch (intent.kind) {
    case Intent::Kind::Navigate:
        navigator.push(intent.route, intent.arg0, intent.arg1);
        break;
    case Intent::Kind::Back:
        navigator.back();
        break;
    case Intent::Kind::Home:
        navigator.home();
        break;
    case Intent::Kind::OpenChat:
        navigator.push(Route::Chats, intent.arg0, intent.arg1);
        break;
    case Intent::Kind::SendText:
        sendText(intent.arg0, (uint8_t)intent.arg1, intent.text);
        break;
    case Intent::Kind::SendReaction:
        sendText(intent.arg0, (uint8_t)intent.arg1, intent.text, intent.replyId, true);
        break;
    case Intent::Kind::Toggle:
        if (intent.route == Route::Dashboard)
            onDashboardToggle(intent.arg0);
        else
            ILOG_DEBUG("toggle %s/%u not implemented", routeId(intent.route), (unsigned)intent.arg0);
        break;
    case Intent::Kind::Shutdown:
        controller->requestShutdown(5, ownNode);
        break;
    case Intent::Kind::SetColorScheme:
        applyColorScheme(static_cast<uint8_t>(intent.arg0));
        if (db.uiConfig.theme != (meshtastic_Theme)colors::scheme()) {
            db.uiConfig.theme = (meshtastic_Theme)colors::scheme();
            controller->storeUIConfig(db.uiConfig);
        }
        break;
    case Intent::Kind::NodeAction:
        onNodeAction(intent.arg0, static_cast<NodeAction>(intent.arg1));
        break;
    case Intent::Kind::SetNodeAlias:
        nodeStore.setAlias(intent.arg0, intent.text);
        controller->storeNodeAliases(nodeStore.serializeAliases());
        break;
    case Intent::Kind::SetMapHome:
        setMapHome(static_cast<int32_t>(intent.arg0), static_cast<int32_t>(intent.arg1), static_cast<uint8_t>(intent.replyId));
        break;
    case Intent::Kind::SetMapStyle:
        mapSettings.style = intent.text ? intent.text : "";
        db.uiConfig.has_map_data = true;
        snprintf(db.uiConfig.map_data.style, sizeof(db.uiConfig.map_data.style), "%s", mapSettings.style.c_str());
        controller->storeUIConfig(db.uiConfig);
        break;
    case Intent::Kind::SetMapFollow:
        mapSettings.followGps = intent.arg0;
        db.uiConfig.has_map_data = true;
        db.uiConfig.map_data.follow_gps = intent.arg0;
        controller->storeUIConfig(db.uiConfig);
        break;
    }
}

void PluggableView::setMapHome(int32_t lat, int32_t lon, uint8_t zoom)
{
    mapSettings.hasHome = true;
    mapSettings.homeLatitude = lat;
    mapSettings.homeLongitude = lon;
    mapSettings.homeZoom = zoom;
    db.uiConfig.has_map_data = true;
    db.uiConfig.map_data.has_home = true;
    db.uiConfig.map_data.home.latitude = lat;
    db.uiConfig.map_data.home.longitude = lon;
    db.uiConfig.map_data.home.zoom = zoom;
    controller->storeUIConfig(db.uiConfig);

    const meshtastic_Config_PositionConfig &position = db.config.position;
    if (!db.config.has_position || !position.fixed_position)
        return;
    updatePosition(ownNode, lat, lon, 0, 0, 0);
    if (position.gps_mode != meshtastic_Config_PositionConfig_GpsMode_NOT_PRESENT) {
        controller->sendConfig(meshtastic_Position{.latitude_i = lat,
                                                   .longitude_i = lon,
                                                   .time = uint32_t(VALID_TIME(actTime) ? actTime : 0),
                                                   .location_source = meshtastic_Position_LocSource_LOC_MANUAL});
    }
}

void PluggableView::updateWaypoint(uint32_t from, const meshtastic_Waypoint &waypoint)
{
    WaypointInfo w;
    w.id = waypoint.id;
    w.from = from;
    w.expire = waypoint.expire;
    w.lockedTo = waypoint.locked_to;
    w.icon = waypoint.icon;
    // an update without coordinates (a deletion) keeps no position
    w.latitude = waypoint.has_latitude_i ? waypoint.latitude_i : 0;
    w.longitude = waypoint.has_longitude_i ? waypoint.longitude_i : 0;
    snprintf(w.name, sizeof(w.name), "%.*s", (int)sizeof(waypoint.name), waypoint.name);
    snprintf(w.description, sizeof(w.description), "%.*s", (int)sizeof(waypoint.description), waypoint.description);
    w.geofenceRadius = waypoint.geofence_radius;
    w.hasBox = waypoint.has_bounding_box;
    if (w.hasBox) {
        w.west = waypoint.bounding_box.longitude_west_i;
        w.south = waypoint.bounding_box.latitude_south_i;
        w.east = waypoint.bounding_box.longitude_east_i;
        w.north = waypoint.bounding_box.latitude_north_i;
    }
    waypointDirectory.apply(w, VALID_TIME(actTime) ? (uint32_t)actTime : 0);
}

void PluggableView::onNodeAction(uint32_t nodeNum, NodeAction action)
{
    const NodeSummary *node = nodeStore.get(nodeNum);
    if (!node)
        return;
    switch (action) {
    case NodeAction::ToggleFavorite: {
        bool favorite = !node->favorite;
        if (controller->setFavoriteNode(nodeNum, favorite))
            nodeStore.update(nodeNum, [favorite](NodeSummary &e) { e.favorite = favorite; });
        break;
    }
    case NodeAction::ToggleIgnore: {
        bool ignored = !node->ignored;
        if (controller->setIgnoredNode(nodeNum, ignored))
            nodeStore.update(nodeNum, [ignored](NodeSummary &e) { e.ignored = ignored; });
        break;
    }
    case NodeAction::Remove:
        if (nodeNum != ownNode && controller->removeNodeFromDB(nodeNum))
            removeNode(nodeNum);
        break;
    case NodeAction::TraceRoute:
        startTraceRoute(nodeNum);
        break;
    case NodeAction::ShareContact: {
        meshtastic_User user = db.user;
        if (nodeNum != ownNode) {
            user = meshtastic_User_init_zero;
            if (node->userId[0])
                snprintf(user.id, sizeof(user.id), "%s", node->userId);
            else
                snprintf(user.id, sizeof(user.id), "!%08x", (unsigned)nodeNum);
            snprintf(user.long_name, sizeof(user.long_name), "%s", node->longName);
            snprintf(user.short_name, sizeof(user.short_name), "%s", node->shortName);
            user.role = (meshtastic_Config_DeviceConfig_Role)node->role;
            user.hw_model = (meshtastic_HardwareModel)node->hwModel;
            user.is_licensed = node->licensed;
            user.has_is_unmessagable = node->unmessagable;
            user.is_unmessagable = node->unmessagable;
            if (node->hasKey) {
                user.public_key.size = sizeof(node->publicKey);
                memcpy(user.public_key.bytes, node->publicKey, sizeof(node->publicKey));
            }
        }
        model.contactUrl.set(contactUrl(nodeNum, user).c_str());
        break;
    }
    }
}

void PluggableView::startTraceRoute(uint32_t nodeNum)
{
    const NodeSummary *node = nodeStore.get(nodeNum);
    if (!node || nodeNum == ownNode)
        return;
    TraceRouteModel::State state = traceRouteModel.state();
    if (traceSent && lv_tick_elaps(traceTick) < traceCooldownMs) {
        // keep showing the running or finished trace of this node
        if (traceRouteModel.node() != nodeNum || state == TraceRouteModel::State::Failed)
            traceRouteModel.fail(nodeNum, meshtastic_Routing_Error_RATE_LIMIT_EXCEEDED);
        return;
    }
    int hops = node->hopsAway < 0 ? 5 : node->hopsAway;
    if (hops < (int)db.config.lora.hop_limit)
        hops++;
    uint8_t hopLimit = (uint8_t)std::clamp(hops, 1, 7);
    uint8_t channel = node->channel;
    uint32_t requestId = requests.addRequest(nodeNum, ResponseHandler::TraceRouteRequest);
    traceRouteModel.start(nodeNum, requestId);
    traceSent = true;
    traceTick = lv_tick_get();
    controller->traceRoute(nodeNum, channel, hopLimit, requestId);
}

void PluggableView::handleResponse(uint32_t from, uint32_t id, const meshtastic_Routing &routing, const meshtastic_MeshPacket &p)
{
    (void)p;
    if (routing.which_variant == meshtastic_Routing_route_reply_tag)
        handleResponse(from, id, routing.route_reply);
}

void PluggableView::handleResponse(uint32_t from, uint32_t id, const meshtastic_RouteDiscovery &route)
{
    if (traceRouteModel.state() != TraceRouteModel::State::Pending || id != traceRouteModel.request())
        return;
    // `via` lists the intermediate nodes, `snr` what each receiver measured (INT8_MIN unknown, dB * 4)
    auto hops = [](uint32_t first, const uint32_t *via, size_t count, uint32_t last, const int8_t *snr, size_t snrCount) {
        std::vector<TraceHop> out{{first, false, 0}};
        for (size_t i = 0; i <= count; i++) {
            TraceHop hop{i < count ? via[i] : last, false, 0};
            if (i < snrCount && snr[i] != INT8_MIN) {
                hop.hasSnr = true;
                hop.snr = snr[i] / 4.0f;
            }
            out.push_back(hop);
        }
        return out;
    };
    auto towards = hops(ownNode, route.route, route.route_count, from, route.snr_towards, route.snr_towards_count);
    std::vector<TraceHop> back;
    if (route.snr_back_count)
        back = hops(from, route.route_back, route.route_back_count, ownNode, route.snr_back, route.snr_back_count);
    requests.removeRequest(id);
    traceRouteModel.finish(std::move(towards), std::move(back));
}

void PluggableView::onDashboardToggle(uint32_t id)
{
    bool &banner = db.uiConfig.banner_enabled;
    bool &sound = db.uiConfig.alert_enabled;
    switch (static_cast<DashboardPlugin::Toggle>(id)) {
    case DashboardPlugin::Toggle::Banner:
        banner = !banner;
        storeAlertSettings();
        break;
    case DashboardPlugin::Toggle::Sound:
        sound = !sound;
        storeAlertSettings();
        break;
    case DashboardPlugin::Toggle::Bell:
        // one button for both: banner & sound -> sound only -> banner only -> banner & sound
        if (banner && sound) {
            banner = false;
        } else if (sound) {
            banner = true;
            sound = false;
        } else {
            banner = sound = true;
        }
        storeAlertSettings();
        break;
    case DashboardPlugin::Toggle::SdCard:
        updateSDCard();
        break;
    case DashboardPlugin::Toggle::Memory:
        updateFreeMem();
        break;
    default:
        ILOG_DEBUG("toggle dashboard/%u not implemented", (unsigned)id);
        break;
    }
}

void PluggableView::updateAlertState(void)
{
    bool banner = db.uiConfig.banner_enabled, sound = db.uiConfig.alert_enabled;
    lv_subject_set_int(model.bannerOn, banner);
    lv_subject_set_int(model.soundOn, sound);
    model.bannerStateText.set(banner ? _("on") : _("off"));
    model.soundStateText.set(sound ? _("on") : _("off"));
    model.bellText.set(banner && sound ? _("Banner & Sound") : banner ? _("Banner only") : sound ? _("Sound only") : _("silent"));
}

void PluggableView::storeAlertSettings(void)
{
    if (db.uiConfig.ring_tone_id == 0 || db.uiConfig.ring_tone_id >= numRingtones)
        db.uiConfig.ring_tone_id = 1;
    // the firmware plays the ringtone, so "sound off" means installing the silent one
    controller->sendConfig(ringtone[db.uiConfig.alert_enabled ? db.uiConfig.ring_tone_id : 0].rtttl, ownNode);
    controller->storeUIConfig(db.uiConfig);
    updateAlertState();
}

void PluggableView::applyColorScheme(uint8_t scheme)
{
    colors::select(static_cast<colors::Scheme>(scheme));
    lv_subject_set_int(model.colorScheme, static_cast<int32_t>(colors::scheme()));
    lv_obj_t *roots[static_cast<size_t>(Route::Count) + 1];
    size_t count = navigator.liveScreens(roots, sizeof(roots) / sizeof(roots[0]));
    layout->applyPalette(roots, count);
}

void PluggableView::sendText(uint32_t to, uint8_t ch, const char *text, uint32_t replyId, bool reaction)
{
    if (!text || !*text)
        return;
    bool direct = to != UINT32_MAX;
    bool pki = false;
    auto callback = [this](const ResponseHandler::Request &req, ResponseHandler::EventType evt, int32_t pass) {
        onTextMessageCallback(req, evt, pass);
    };
    uint32_t requestId;
    if (direct) {
        if (const NodeSummary *n = nodeStore.get(to)) {
            ch = n->channel;
            pki = n->hasKey;
        }
        requestId = requests.addRequest(to, ResponseHandler::TextMessageRequest, (void *)(uintptr_t)to, callback);
    } else {
        requestId = requests.addRequest(ch, ResponseHandler::TextMessageRequest, (void *)(uintptr_t)ch, callback);
    }
    time_t now;
    time(&now);

    ChatMessage msg;
    msg.from = ownNode;
    msg.to = to;
    msg.channel = ch;
    msg.time = (uint32_t)now;
    msg.id = requestId;
    msg.replyId = replyId;
    msg.status = ChatMessage::Status::Pending;
    msg.text = text;
    // add before sending: an immediate failure is reported from within sendTextMessage
    storeMessage(msg, reaction, false);
    controller->sendTextMessage(to, ch, db.config.lora.hop_limit, (uint32_t)now, requestId, pki, text, replyId, reaction);
}

void PluggableView::storeMessage(const ChatMessage &msg, bool reaction, bool restore)
{
    if (reaction && chatStore.addReaction(msg.replyId, {msg.from, msg.id, msg.status == ChatMessage::Status::Failed, msg.text}))
        return;
    chatStore.addMessage(msg, ownNode, !restore && msg.from != ownNode);
}

void PluggableView::onTextMessageCallback(const ResponseHandler::Request &req, ResponseHandler::EventType evt, int32_t result)
{
    (void)result;
    if (evt == ResponseHandler::timeout)
        chatStore.expire(req.packetId, meshtastic_Routing_Error_TIMEOUT);
}

void PluggableView::textMessageStatus(uint32_t requestId, LogMessage::MsgStatus status)
{
    textMessageDelivery(requestId, status, meshtastic_Routing_Error_NONE, 0);
}

void PluggableView::textMessageDelivery(uint32_t requestId, LogMessage::MsgStatus status, meshtastic_Routing_Error error,
                                        int32_t rssi)
{
    if (traceRouteModel.state() == TraceRouteModel::State::Pending && requestId == traceRouteModel.request()) {
        // only failures matter, the route arrives with its own reply
        if (status == LogMessage::eFailed || status == LogMessage::eNoResponse) {
            requests.removeRequest(requestId);
            traceRouteModel.fail(traceRouteModel.node(), (uint8_t)error);
        }
        return;
    }
    switch (status) {
    case LogMessage::eHeard:
        chatStore.setDelivery(requestId, ChatMessage::Status::Heard, 0, (int16_t)rssi);
        break;
    case LogMessage::eAcked:
        chatStore.setDelivery(requestId, ChatMessage::Status::Acked, 0, (int16_t)rssi);
        requests.removeRequest(requestId);
        break;
    case LogMessage::eFailed:
    case LogMessage::eNoResponse:
        chatStore.setDelivery(requestId, ChatMessage::Status::Failed, (uint8_t)error, (int16_t)rssi);
        requests.removeRequest(requestId);
        break;
    default:
        break;
    }
}

// ---------------------------------------------------------------- nodes

void PluggableView::setMyInfo(uint32_t nodeNum, meshtastic_MyNodeInfo_device_id_t device_id)
{
    (void)device_id;
    ownNode = nodeNum;
    nodeStore.ownNode = nodeNum;
    model.ownIdText.setf("!%08x", (unsigned)nodeNum);
}

void PluggableView::setDeviceMetaData(int hw_model, const char *version, bool has_bluetooth, bool has_wifi, bool has_eth,
                                      bool can_shutdown)
{
    (void)has_bluetooth;
    (void)has_wifi;
    (void)has_eth;
    (void)can_shutdown;
    hasMetadata = true;
    if (const char *name = hardwareModelName(hw_model))
        model.ownHwText.set(name);
    else
        model.ownHwText.setf("HW %d", hw_model);
    model.ownFwText.set(version);
}

void PluggableView::setOwnUser(const meshtastic_User &user)
{
    db.user = user;
    model.ownShortName.set(user.short_name);
    model.ownLongName.set(user.long_name);
    if (!hasMetadata) {
        if (const char *name = hardwareModelName(user.hw_model))
            model.ownHwText.set(name);
    }
    if (!db.config.has_device)
        model.ownRoleText.set(noderole::name(user.role));
    updateShareUrl();
}

void PluggableView::updateShareUrl(void)
{
    model.shareUrl.set(ownNode ? contactUrl(ownNode, db.user).c_str() : "");
}

std::string PluggableView::contactUrl(uint32_t nodeNum, const meshtastic_User &user)
{
    meshtastic_SharedContact contact = meshtastic_SharedContact_init_zero;
    contact.node_num = nodeNum;
    contact.has_user = true;
    contact.user = user;

    meshtastic_Data_payload_t payload;
    payload.size = pb_encode_to_bytes(payload.bytes, sizeof(payload.bytes), &meshtastic_SharedContact_msg, &contact);
    std::string data = pskToBase64(payload.bytes, payload.size);
    std::replace(data.begin(), data.end(), '+', '-');
    std::replace(data.begin(), data.end(), '/', '_');
    data.erase(data.find_last_not_of('=') + 1);
    return data.empty() ? "" : "https://meshtastic.org/v/#" + data;
}

void PluggableView::applyUser(NodeSummary &node, const meshtastic_User &user)
{
    snprintf(node.shortName, sizeof(node.shortName), "%s", user.short_name);
    snprintf(node.longName, sizeof(node.longName), "%s", user.long_name);
    snprintf(node.userId, sizeof(node.userId), "%s", user.id);
    node.role = (uint8_t)user.role;
    node.hwModel = (uint16_t)user.hw_model;
    node.hasKey = user.public_key.size != 0;
    memset(node.publicKey, 0, sizeof(node.publicKey));
    memcpy(node.publicKey, user.public_key.bytes, std::min<size_t>(user.public_key.size, sizeof(node.publicKey)));
    node.licensed = user.is_licensed;
    node.unmessagable = user.has_is_unmessagable ? user.is_unmessagable : noderole::isUnmessagable(node.role);
    node.hasUser = true;
}

void PluggableView::applyNodeInfo(NodeSummary &node, const meshtastic_NodeInfo &info)
{
    node.lastHeard = std::max<uint32_t>(node.lastHeard, info.last_heard);
    node.viaMqtt = info.via_mqtt;
    node.favorite = info.is_favorite;
    node.ignored = info.is_ignored;
    node.keyVerified = info.is_key_manually_verified;
    node.signsPackets = info.has_xeddsa_signed;
    node.heardOnCurrentLora = info.heard_on_current_lora;
    node.hopsAway = info.has_hops_away ? (int8_t)info.hops_away : -1;
    node.snr = info.snr;
}

void PluggableView::addOrUpdateNode(uint32_t nodeNum, uint8_t channel, const meshtastic_NodeInfo &node)
{
    // without user info a known node keeps the name it has
    if (!nodeStore.contains(nodeNum))
        MeshtasticView::addOrUpdateNode(nodeNum, channel, node);
    nodeStore.update(nodeNum, [&node](NodeSummary &e) { applyNodeInfo(e, node); });
}

void PluggableView::addOrUpdateNode(uint32_t nodeNum, uint8_t channel, uint32_t lastHeard, eRole role, bool hasKey, bool viaMqtt)
{
    bool known = nodeStore.contains(nodeNum);
    MeshtasticView::addOrUpdateNode(nodeNum, channel, lastHeard, role, hasKey, viaMqtt);
    // created from a packet alone: the name is a placeholder
    if (!known)
        nodeStore.update(nodeNum, [](NodeSummary &e) { e.hasUser = false; });
}

void PluggableView::addOrUpdateNode(uint32_t nodeNum, uint8_t channel, const meshtastic_NodeInfo &nodei,
                                    const meshtastic_User &cfg)
{
    if (!nodeStore.contains(nodeNum)) {
        addNode(nodeNum, channel, cfg.short_name, cfg.long_name, nodei.last_heard, (eRole)cfg.role, cfg.public_key.size != 0,
                nodei.is_favorite, nodei.is_ignored, cfg.has_is_unmessagable && cfg.is_unmessagable);
        if (nodeNum == ownNode)
            setOwnUser(cfg);
    } else {
        updateNode(nodeNum, channel, cfg);
    }
    nodeStore.update(nodeNum, [&](NodeSummary &e) {
        applyUser(e, cfg);
        applyNodeInfo(e, nodei);
    });
}

void PluggableView::addNode(uint32_t nodeNum, uint8_t ch, const char *userShort, const char *userLong, uint32_t lastHeard,
                            eRole role, bool hasKey, bool isFav, bool isIgnored, bool unmessagable)
{
    NodeSummary e;
    e.num = nodeNum;
    e.channel = ch < c_max_channels ? ch : 0;
    snprintf(e.shortName, sizeof(e.shortName), "%s", userShort ? userShort : "");
    snprintf(e.longName, sizeof(e.longName), "%s", userLong ? userLong : "");
    e.lastHeard = lastHeard;
    e.role = (uint8_t)role;
    e.hasKey = hasKey;
    e.favorite = isFav;
    e.ignored = isIgnored;
    e.unmessagable = unmessagable;
    if (nodeStore.upsert(e))
        nodes[nodeNum] = nullptr; // MeshtasticView bookkeeping of known nodes
    nodeCount = nodeStore.size();
    if (nodeNum == ownNode) {
        model.ownShortName.set(e.shortName);
        model.ownLongName.set(e.longName);
    }
    updateNodesStatus();
}

void PluggableView::updateNode(uint32_t nodeNum, uint8_t ch, const meshtastic_User &cfg)
{
    nodeStore.update(nodeNum, [&](NodeSummary &e) {
        // NodeInfo packets carry no channel index (-1): keep the known one
        if (ch < c_max_channels)
            e.channel = ch;
        applyUser(e, cfg);
    });
    if (nodeNum == ownNode)
        setOwnUser(cfg);
}

void PluggableView::removeNode(uint32_t nodeNum)
{
    if (nodeStore.remove(nodeNum)) {
        nodes.erase(nodeNum);
        nodeCount = nodeStore.size();
        updateNodesStatus();
    }
}

void PluggableView::updateLastHeard(uint32_t nodeNum)
{
    time_t now;
    time(&now);
    // packets replayed after a sync carry the time the node was really heard
    uint32_t heard = packetTime && packetTime < (uint32_t)now ? packetTime : (uint32_t)now;
    nodeStore.update(nodeNum, [heard](NodeSummary &e) { e.lastHeard = std::max(e.lastHeard, heard); });
}

void PluggableView::updateNodesStatus(void)
{
    lv_subject_set_int(model.nodesOnline, (int32_t)nodesOnline);
    lv_subject_set_int(model.nodesTotal, (int32_t)nodeCount);
    model.nodesText.setf(_("%d of %d nodes online"), (int)nodesOnline, (int)nodeCount);
}

void PluggableView::updatePosition(uint32_t nodeNum, int32_t lat, int32_t lon, int32_t alt, uint32_t sats, uint32_t precision)
{
    if (lat || lon) {
        nodeStore.update(nodeNum, [lat, lon, alt, precision](NodeSummary &e) {
            e.latitude = lat;
            e.longitude = lon;
            e.altitude = alt;
            e.precisionBits = (uint8_t)std::min<uint32_t>(precision, 32);
        });
    }
    if (nodeNum != ownNode || (lat == 0 && lon == 0))
        return;
    if (mapPlugin)
        mapPlugin->setOwnPosition(lat, lon);

    bool metric = db.config.display.units == meshtastic_Config_DisplayConfig_DisplayUnits_METRIC;
    int32_t altU = abs(alt) < 10000 ? alt : 0;
    if (!metric)
        altU = int32_t(float(altU) * 3.28084);
    auto dms = [](int32_t v, int &deg, int &min, int &sec) {
        int s = (int)round(v * 1e-7 * 3600);
        deg = s / 3600;
        s = abs(s % 3600);
        min = s / 60;
        sec = s % 60;
    };
    int latD, latM, latS, lonD, lonM, lonS;
    dms(lat, latD, latM, latS);
    dms(lon, lonD, lonM, lonS);
    model.locationText.setf("%c %02d°%02d'%02d\"  %c %03d°%02d'%02d\"\n%d%s MSL  %u sats", lat > 0 ? 'N' : 'S', abs(latD), latM,
                            latS, lon > 0 ? 'E' : 'W', abs(lonD), lonM, lonS, (int)altU, metric ? "m" : "ft", (unsigned)sats);
    model.gpsLatText.setf("%c %02d°%02d'%02d\"", lat > 0 ? 'N' : 'S', abs(latD), latM, latS);
    model.gpsLonText.setf("%c %03d°%02d'%02d\"", lon > 0 ? 'E' : 'W', abs(lonD), lonM, lonS);
    model.gpsAltText.setf("%d %s MSL", (int)altU, metric ? "m" : "ft");
    hasOwnFix = true;
    ownSats = sats;
    updateGpsStatus();
}

void PluggableView::updateGpsStatus(void)
{
    const meshtastic_Config_PositionConfig &pos = db.config.position;
    int32_t state = hasOwnFix ? 2 : 1;
    if (db.config.has_position && pos.gps_mode != meshtastic_Config_PositionConfig_GpsMode_ENABLED && !pos.fixed_position)
        state = 0;

    if (db.config.has_position && pos.fixed_position && hasOwnFix)
        model.gpsStatusText.set(_("fixed position"));
    else if (state == 0)
        model.gpsStatusText.set(pos.gps_mode == meshtastic_Config_PositionConfig_GpsMode_NOT_PRESENT ? _("no GPS")
                                                                                                     : _("GPS off"));
    else if (state == 1)
        model.gpsStatusText.set(_("searching..."));
    else if (ownSats)
        model.gpsStatusText.setf(_("%u satellites"), (unsigned)ownSats);
    else
        model.gpsStatusText.set(_("position known"));
    lv_subject_set_int(model.gpsState, state);

    if (!hasOwnFix) {
        model.gpsLatText.set("---");
        model.gpsLonText.set("---");
        model.gpsAltText.set("--- MSL");
    }
}

void PluggableView::updateMetrics(uint32_t nodeNum, const meshtastic_DeviceMetrics &metrics)
{
    if (metrics.has_battery_level || metrics.has_voltage) {
        nodeStore.update(nodeNum, [&metrics](NodeSummary &e) {
            if (metrics.has_battery_level)
                e.batteryLevel = metrics.battery_level;
            if (metrics.has_voltage)
                e.voltage = metrics.voltage;
        });
    }
    if (nodeNum != ownNode)
        return;
    // during the initial sync this can be the copy persisted before the last reboot
    if (configComplete && metrics.has_uptime_seconds && metrics.uptime_seconds) {
        reportedUptime = metrics.uptime_seconds;
        reportedUptimeTick = lv_tick_get();
    }
    if (metrics.has_channel_utilization || metrics.has_air_util_tx)
        model.radioUtilText.setf("ChUtil %.1f%%  Air TX %.1f%%", metrics.channel_utilization, metrics.air_util_tx);
}

void PluggableView::updateSignalStrength(uint32_t nodeNum, int32_t rssi, float snr)
{
    // only called for direct neighbours
    nodeStore.update(nodeNum, [rssi, snr](NodeSummary &e) {
        e.rssi = rssi;
        e.snr = snr;
        e.hopsAway = 0;
    });
}

void PluggableView::updateHopsAway(uint32_t nodeNum, uint8_t hopsAway)
{
    nodeStore.update(nodeNum, [hopsAway](NodeSummary &e) { e.hopsAway = (int8_t)hopsAway; });
}

void PluggableView::updateOwnSignal(int32_t rssi, float snr)
{
    time(&lastHeard);
    if (rssi == 0 && snr == 0.0f)
        return;
    int32_t pct = signalStrength2Percent(rssi, snr);
    lv_subject_set_int(model.signalPct, pct);
    model.signalText.setf("SNR: %.1f\nRSSI: %d", snr, (int)rssi);
    model.signalPctText.setf("(%d%%)", (int)pct);

    // packets that did not arrive over the radio (MQTT, UDP) carry no RSSI
    if (rssi == 0)
        return;
    packetSeen = true;
    lastPacketTick = lv_tick_get();
    model.radioRssiText.setf("%d dBm", (int)rssi);
    model.radioSnrText.setf("%.1f dB", snr);
    lv_subject_set_int(model.radioRssi, rssi);
    lv_subject_set_int(model.radioSnr, (int32_t)lroundf(snr));
    signalHistory.add(rssi, lastPacketTick);
}

int32_t PluggableView::signalStrength2Percent(int32_t rx_rssi, float rx_snr)
{
#if defined(USE_SX127x)
    int p_snr = ((std::max<int32_t>(rx_snr, -19.0f) + 19.0f) / 33.0f) * 100.0f;
    int p_rssi = ((std::max<int32_t>(rx_rssi, -145L) + 145) * 100) / 90;
#else
    int p_snr = ((std::max<int32_t>(rx_snr, -18.0f) + 18.0f) / 26.0f) * 100.0f;
    int p_rssi = ((std::max<int32_t>(rx_rssi, -125) + 125) * 100) / 100;
#endif
    return std::min<int32_t>((p_snr + p_rssi * 2) / 3, 100);
}

// ---------------------------------------------------------------- config

void PluggableView::updateChannelConfig(const meshtastic_Channel &ch)
{
    if (ch.index < 0 || ch.index >= (int)c_max_channels)
        return;
    db.channel[ch.index] = ch;
    const char *name = "";
    if (ch.role != meshtastic_Channel_Role_DISABLED) {
        name = ch.settings.name;
        if (!*name && ch.role == meshtastic_Channel_Role_PRIMARY)
            name = LoRaPresets::modemPresetToString(db.config.lora.modem_preset);
    }
    model.channelName[ch.index].set(name);
}

void PluggableView::updateLoRaConfig(const meshtastic_Config_LoRaConfig &cfg)
{
    db.config.lora = cfg;
    db.config.has_lora = true;
    if (!db.config.lora.channel_num)
        db.config.lora.channel_num = LoRaPresets::getDefaultSlot(cfg.region, cfg.modem_preset, db.channel[0].settings.name);
    if (cfg.region != meshtastic_Config_LoRaConfig_RegionCode_UNSET) {
        float frequency =
            LoRaPresets::getRadioFreq(cfg.region, cfg.modem_preset, db.config.lora.channel_num) + cfg.frequency_offset;
        model.loraText.setf("LoRa %g MHz\n[%s kHz]", frequency, LoRaPresets::getBandwidthString(cfg.modem_preset));
    } else {
        model.loraText.set(_("region unset"));
    }
    if (db.channel[0].role == meshtastic_Channel_Role_PRIMARY && !db.channel[0].settings.name[0])
        model.channelName[0].set(LoRaPresets::modemPresetToString(cfg.modem_preset));
    updateRadio();
}

void PluggableView::updateRadio(void)
{
    const meshtastic_Config_LoRaConfig &lora = db.config.lora;
    if (!db.config.has_lora) {
        model.radioFreqText.set("---");
        return;
    }
    bool wide = lora.region == meshtastic_Config_LoRaConfig_RegionCode_LORA_24;
    float bwKHz;
    unsigned sf, cr;
    if (lora.use_preset) {
        // 2.4 GHz uses the wide variant of each preset's bandwidth
        bwKHz = LoRaPresets::getBandwidth(lora.modem_preset) * 1000.0f * (wide ? 3.25f : 1.0f);
        sf = LoRaPresets::getSpreadFactor(lora.modem_preset);
        cr = LoRaPresets::getCodingRate(lora.modem_preset);
        // the firmware lets a higher custom coding rate override the preset's
        if (lora.coding_rate <= 8 && lora.coding_rate > cr)
            cr = lora.coding_rate;
        model.radioPresetText.set(LoRaPresets::modemPresetToString(lora.modem_preset));
        if (wide)
            model.radioBwText.setf("BW %g", bwKHz);
        else
            model.radioBwText.setf("BW %s", LoRaPresets::getBandwidthString(lora.modem_preset));
    } else {
        bwKHz = LoRaPresets::bandwidthCodeToKHz(lora.bandwidth);
        sf = lora.spread_factor;
        cr = lora.coding_rate;
        model.radioPresetText.set(_("custom"));
        model.radioBwText.setf("BW %g", bwKHz);
    }
    model.radioSfText.setf("SF%u", sf);
    model.radioCrText.setf("CR 4/%u", cr);

    float frequency = 0;
    if (lora.override_frequency > 0)
        frequency = lora.override_frequency + lora.frequency_offset;
    else if (lora.region != meshtastic_Config_LoRaConfig_RegionCode_UNSET)
        frequency = (lora.use_preset ? LoRaPresets::getRadioFreq(lora.region, lora.modem_preset, lora.channel_num)
                                     : LoRaPresets::getFrequencyStart(lora.region) + bwKHz / 2000.0f +
                                           (lora.channel_num - 1) * bwKHz / 1000.0f) +
                    lora.frequency_offset;
    if (frequency > 0)
        model.radioFreqText.setf("%.3f", frequency);
    else
        model.radioFreqText.set("---");
    model.radioRegionText.set(lora.region == meshtastic_Config_LoRaConfig_RegionCode_UNSET
                                  ? _("region unset")
                                  : LoRaPresets::loRaRegionToString(lora.region));
    if (lora.tx_power)
        model.radioPowerText.setf("%d dBm", (int)lora.tx_power);
    else
        model.radioPowerText.set(_("max"));
    lv_subject_set_int(model.radioPower, lora.tx_power ? lora.tx_power : 30);
}

void PluggableView::updateDeviceConfig(const meshtastic_Config_DeviceConfig &cfg)
{
    db.config.device = cfg;
    db.config.has_device = true;
    model.ownRoleText.set(noderole::name(cfg.role));
}

void PluggableView::updatePositionConfig(const meshtastic_Config_PositionConfig &cfg)
{
    db.config.position = cfg;
    db.config.has_position = true;
    mapSettings.hasGps = cfg.gps_mode != meshtastic_Config_PositionConfig_GpsMode_NOT_PRESENT;
    if (cfg.gps_mode != meshtastic_Config_PositionConfig_GpsMode_NOT_PRESENT && cfg.fixed_position &&
        db.uiConfig.map_data.has_home) {
        updatePosition(ownNode, db.uiConfig.map_data.home.latitude, db.uiConfig.map_data.home.longitude, 0, 0, 0);
    }
    updateGpsStatus();
}

void PluggableView::updateDisplayConfig(const meshtastic_Config_DisplayConfig &cfg)
{
    db.config.display = cfg;
    db.config.has_display = true;
    model.use12hClock = cfg.use_12h_clock;
    model.metricUnits = cfg.units == meshtastic_Config_DisplayConfig_DisplayUnits_METRIC;
    if (cfg.displaymode != meshtastic_Config_DisplayConfig_DisplayMode_COLOR) {
        db.config.display.displaymode = meshtastic_Config_DisplayConfig_DisplayMode_COLOR;
        controller->sendConfig(meshtastic_Config_DisplayConfig{db.config.display}, ownNode);
    }
}

void PluggableView::updateNetworkConfig(const meshtastic_Config_NetworkConfig &cfg)
{
    db.config.network = cfg;
    db.config.has_network = true;
    updateNetworkStatus();
}

void PluggableView::updateMQTTModule(const meshtastic_ModuleConfig_MQTTConfig &cfg)
{
    db.module_config.mqtt = cfg;
    db.module_config.has_mqtt = true;
    model.mqttText.set(cfg.enabled ? _("MQTT enabled") : _("MQTT disabled"));
    updateMqttStatus();
}

void PluggableView::updateNetworkStatus(void)
{
    const meshtastic_Config_NetworkConfig &net = db.config.network;
    bool wifiOn = db.config.has_network && net.wifi_enabled;
    bool ethOn = db.config.has_network && net.eth_enabled;

    const meshtastic_DeviceConnectionStatus &s = connectionStatus;
    bool wifiUp = wifiOn && s.has_wifi && s.wifi.has_status && s.wifi.status.is_connected;
    bool ethUp = ethOn && s.has_ethernet && s.ethernet.has_status && s.ethernet.status.is_connected;
    int32_t state = !(wifiOn || ethOn) ? 0 : (wifiUp || ethUp) ? 2 : 1;
    lv_subject_set_int(model.wifiState, state);
    model.wifiStatusText.set(state == 0 ? _("off") : state == 1 ? _("offline") : _("connected"));

    uint32_t ip = wifiUp ? s.wifi.status.ip_address : ethUp ? s.ethernet.status.ip_address : 0;
    if (ip)
        model.wifiIpText.setf("%u.%u.%u.%u", (unsigned)(ip & 0xff), (unsigned)((ip >> 8) & 0xff), (unsigned)((ip >> 16) & 0xff),
                              (unsigned)(ip >> 24));
    else
        model.wifiIpText.set("---");

    const char *ssid = wifiUp && s.wifi.ssid[0] ? s.wifi.ssid : wifiOn ? net.wifi_ssid : "";
    if (wifiUp)
        model.wifiRssiText.setf("%s  RSSI %d dBm", ssid, (int)s.wifi.rssi);
    else if (ethUp)
        model.wifiRssiText.set("Ethernet");
    else
        model.wifiRssiText.set(ssid);
}

void PluggableView::updateMqttStatus(void)
{
    const meshtastic_ModuleConfig_MQTTConfig &mqtt = db.module_config.mqtt;
    const meshtastic_DeviceConnectionStatus &s = connectionStatus;
    bool connected = (s.has_wifi && s.wifi.has_status && s.wifi.status.is_mqtt_connected) ||
                     (s.has_ethernet && s.ethernet.has_status && s.ethernet.status.is_mqtt_connected);
    int32_t state = !mqtt.enabled ? 0 : connected ? 2 : 1;
    lv_subject_set_int(model.mqttState, state);
    model.mqttStatusText.set(state == 0                                      ? _("off")
                             : state == 2                                    ? _("connected")
                             : mqtt.proxy_to_client_enabled                  ? _("via phone proxy")
                             : hasConnectionStatus || !db.config.has_network ? _("offline")
                                                                             : _("enabled"));
    model.mqttRootText.setf(_("Root: %s"), mqtt.root[0] ? mqtt.root : "msh");
    model.mqttServerText.set(mqtt.address[0] ? mqtt.address : "mqtt.meshtastic.org");
}

void PluggableView::updateConnectionStatus(const meshtastic_DeviceConnectionStatus &status)
{
    connectionStatus = status;
    hasConnectionStatus = true;
    if (status.has_wifi && status.wifi.has_status && (db.config.network.wifi_enabled || db.config.network.eth_enabled)) {
        uint32_t ip = status.wifi.status.ip_address;
        if (status.wifi.status.is_connected)
            model.wlanText.setf("%u.%u.%u.%u", (unsigned)(ip & 0xff), (unsigned)((ip >> 8) & 0xff), (unsigned)((ip >> 16) & 0xff),
                                (unsigned)(ip >> 24));
        else
            model.wlanText.set(_("WLAN offline"));
        model.mqttText.set(status.wifi.status.is_mqtt_connected ? _("MQTT online") : _("MQTT offline"));
    } else {
        model.wlanText.set(status.has_wifi ? _("WLAN disabled") : "");
    }
    updateNetworkStatus();
    updateMqttStatus();
}

// ---------------------------------------------------------------- messages

void PluggableView::newMessage(uint32_t from, uint32_t to, uint8_t ch, const char *msg, uint32_t &msgtime, bool restore)
{
    if (!msgtime) {
        time_t now;
        time(&now);
        msgtime = (uint32_t)now;
    }
    ChatMessage m;
    m.from = from;
    m.to = to;
    m.channel = ch;
    m.time = msgtime;
    m.status = from == ownNode ? ChatMessage::Status::Sent : ChatMessage::Status::Received;
    m.text = msg ? msg : "";
    storeMessage(m, false, restore);
    int32_t unread = lv_subject_get_int(model.unreadMessages);
    model.mailText.setf(_("%d new message(s)"), (int)unread);
    updateMessageStats();
}

void PluggableView::receiveMessage(const meshtastic_MeshPacket &p, uint32_t &msgtime)
{
    if (!msgtime) {
        time_t now;
        time(&now);
        msgtime = (uint32_t)now;
    }
    ChatMessage m;
    m.from = p.from;
    m.to = p.to;
    m.channel = p.channel;
    m.time = msgtime;
    m.id = p.id;
    m.replyId = p.decoded.reply_id;
    m.status = p.from == ownNode ? ChatMessage::Status::Sent : ChatMessage::Status::Received;
    m.text.assign((const char *)p.decoded.payload.bytes, strnlen((const char *)p.decoded.payload.bytes, p.decoded.payload.size));
    storeMessage(m, p.decoded.emoji != 0, false);
    model.mailText.setf(_("%d new message(s)"), (int)lv_subject_get_int(model.unreadMessages));
    updateMessageStats();
}

void PluggableView::updateMessageStats(void)
{
    uint32_t incoming = 0;
    chatStore.forEach([this, &incoming](const Chat &chat) {
        for (const ChatMessage &m : chat.messages) {
            if (m.from != ownNode)
                incoming++;
        }
    });
    uint32_t unread = (uint32_t)lv_subject_get_int(model.unreadMessages);
    model.msgReadText.setf("%u", (unsigned)(incoming > unread ? incoming - unread : 0));
}

void PluggableView::restoreMessage(const LogMessage &msg)
{
    if (msg.trashFlag) {
        uint32_t peer = msg.from == ownNode ? msg.to : msg.from;
        chatStore.remove(msg.to == UINT32_MAX ? msg.ch : peer);
        updateMessageStats();
        return;
    }
    ChatMessage m;
    m.from = msg.from;
    m.to = msg.to;
    m.channel = msg.ch;
    m.time = (uint32_t)msg.time;
    m.text.assign((const char *)msg.bytes, msg.textLength());
    LogMessageMeta meta;
    bool reaction = false;
    if (msg.getMeta(meta)) {
        m.id = meta.packetId;
        m.replyId = meta.replyId;
        m.ackRssi = meta.rssi;
        reaction = meta.reaction;
    }
    if (m.from == ownNode) {
        switch (msg.status) {
        case LogMessage::eHeard:
            m.status = ChatMessage::Status::Heard;
            break;
        case LogMessage::eAcked:
            m.status = ChatMessage::Status::Acked;
            break;
        case LogMessage::eFailed:
            m.status = ChatMessage::Status::Failed;
            m.error = meta.error;
            break;
        case LogMessage::eNoResponse:
            m.status = ChatMessage::Status::Failed;
            m.error = meta.error ? meta.error : (uint8_t)meshtastic_Routing_Error_TIMEOUT;
            break;
        default:
            m.status = ChatMessage::Status::Sent;
            break;
        }
    }
    storeMessage(m, reaction, true);
    updateMessageStats();
}

// ---------------------------------------------------------------- misc state

void PluggableView::updateTime(uint32_t timeVal)
{
    time_t localtime;
    time(&localtime);
    if (VALID_TIME(localtime)) {
        actTime = localtime;
    } else if (timeVal > (uint32_t)actTime) {
        actTime = timeVal;
    }
}

void PluggableView::updateClock(void)
{
    time_t t;
#ifdef ARCH_PORTDUINO
    time(&t);
#else
    t = actTime;
#endif
    char hm[16], sec[8], date[32], tz[40];
    if (VALID_TIME(t)) {
        tm local{};
        localtime_r(&t, &local);
        strftime(hm, sizeof(hm), db.config.display.use_12h_clock ? "%I:%M" : "%H:%M", &local);
        strftime(sec, sizeof(sec), "%S", &local);
        strftime(date, sizeof(date), "%a %d-%b-%y", &local);
        strftime(tz, sizeof(tz), "Timezone: %Z%z", &local);
    } else {
        uint32_t up = lv_tick_get() / 1000;
        snprintf(hm, sizeof(hm), "%02u:%02u", (unsigned)(up / 3600), (unsigned)((up / 60) % 60));
        snprintf(sec, sizeof(sec), "%02u", (unsigned)(up % 60));
        snprintf(date, sizeof(date), "%s", _("uptime"));
        snprintf(tz, sizeof(tz), "%s", _("Uptime"));
    }
    model.timeText.set(hm);
    model.clockTime.set(hm);
    model.clockSeconds.set(sec);
    model.dateText.set(date);
    model.timezoneText.set(tz);
    model.dateTimeText.setf("%s:%s\n%s", hm, sec, date);
    updateUptime();
}

void PluggableView::updateUptime(void)
{
    // the UI starts with the device; our own telemetry is exact when the UI drives a remote radio
    uint32_t up = reportedUptime ? reportedUptime + lv_tick_elaps(reportedUptimeTick) / 1000 : lv_tick_get() / 1000;
    unsigned days = up / 86400, hours = (up / 3600) % 24, mins = (up / 60) % 60, secs = up % 60;
    if (days)
        model.uptimeText.setf("%ud %02u:%02u:%02u", days, hours, mins, secs);
    else
        model.uptimeText.setf("%02u:%02u:%02u", hours, mins, secs);

    if (!packetSeen) {
        model.radioAgeText.set(_("no packets yet"));
        return;
    }
    uint32_t age = lv_tick_elaps(lastPacketTick) / 1000;
    if (age < 60)
        model.radioAgeText.setf(_("%u s ago"), (unsigned)age);
    else if (age < 3600)
        model.radioAgeText.setf(_("%u min ago"), (unsigned)(age / 60));
    else
        model.radioAgeText.setf(_("%u h ago"), (unsigned)(age / 3600));
}

void PluggableView::updateFreeMem(void)
{
    uint32_t freeHeap = 0, freeHeapPct = 0;
    uint64_t freeBytes = 0, totalBytes = 0;
    lv_mem_monitor_t mon;
    lv_mem_monitor(&mon);
#ifdef ARDUINO_ARCH_ESP32
    freeHeap = ESP.getFreeHeap();
    freeHeapPct = 100 * freeHeap / ESP.getHeapSize();
    freeBytes = freeHeap;
    totalBytes = ESP.getHeapSize();
#elif defined(ARCH_PORTDUINO)
    static uint32_t totalMem = LinuxHelper::getTotalMem();
    if (totalMem != 0) {
        freeHeap = LinuxHelper::getAvailableMem();
        freeHeapPct = 100 * freeHeap / totalMem;
    }
    // /proc/meminfo counts in kB
    freeBytes = 1024ULL * freeHeap;
    totalBytes = 1024ULL * totalMem;
#endif
    model.memText.setf("Heap: %u (%u%%)\nLVGL: %u", (unsigned)freeHeap, (unsigned)freeHeapPct, (unsigned)mon.free_size);

    char used[16];
    if (totalBytes) {
        formatBytes(used, sizeof(used), totalBytes - freeBytes);
        model.heapText.set(used);
        lv_subject_set_int(model.heapPct, (int32_t)(100 - 100 * freeBytes / totalBytes));
    } else {
        model.heapText.set("---");
    }
    formatBytes(used, sizeof(used), mon.total_size - mon.free_size);
    model.lvglText.set(used);
    lv_subject_set_int(model.lvglPct, mon.used_pct);
}

bool PluggableView::updateSDCard(void)
{
    sdStatsPolls = 0;
    if (!storage)
        storage = createStorage().release();
    IStorage::Status status = storage->mount();
    cardDetected = status == IStorage::Status::Ok;
    if (mapPlugin)
        mapPlugin->rescan();
    if (!storage->hasSlot()) {
        model.sdText.set("");
        model.storageText.set(cardDetected ? _("Host storage") : _("no card slot"));
        updateStorageDirs(cardDetected);
        lv_subject_set_int(model.hasSdCard, 0);
        return cardDetected;
    }
    char buf[96];
    StorageInfo info;
    if (cardDetected && storage->info(info)) {
        formatSDCardLabel(info, buf, sizeof(buf));
        if (!info.statsValid)
            armSDCardStatsPoll();
    } else {
        cardDetected = false;
        snprintf(buf, sizeof(buf), "%s",
                 status == IStorage::Status::SlotEmpty      ? _("SD slot empty")
                 : status == IStorage::Status::NoFilesystem ? _("SD invalid format")
                                                            : _("SD card error"));
    }
    model.sdText.set(buf);
    model.storageText.set(buf);
    updateStorageDirs(cardDetected);
    lv_subject_set_int(model.hasSdCard, cardDetected ? 1 : 0);
    return cardDetected;
}

void PluggableView::updateStorageDirs(bool mounted)
{
    std::vector<std::string> dirs;
    if (mounted) {
        storage->list("/", [&dirs](const char *name, bool isDir) {
            // hidden and Windows housekeeping folders are noise
            if (isDir && name[0] != '.' && strcmp(name, "System Volume Information") != 0)
                dirs.emplace_back(name);
        });
    }
    std::sort(dirs.begin(), dirs.end());
    std::string text;
    for (const std::string &d : dirs)
        text += (text.empty() ? "/" : "  /") + d;
    model.storageDirsText.set(mounted && text.empty() ? _("no folders") : text.c_str());
}

void PluggableView::armSDCardStatsPoll(void)
{
    static bool pollPending = false;
    if (pollPending || ++sdStatsPolls > 30)
        return;
    lv_timer_t *poll = lv_timer_create(
        [](lv_timer_t *) {
            pollPending = false;
            gui->refreshSDCardStats();
        },
        10 * 1000, NULL);
    if (!poll)
        return;
    pollPending = true;
    lv_timer_set_repeat_count(poll, 1);
}

void PluggableView::refreshSDCardStats(void)
{
    if (!storage || !cardDetected)
        return;
    StorageInfo info;
    if (!storage->info(info)) {
        updateSDCard();
        return;
    }
    if (!info.statsValid) {
        armSDCardStatsPoll();
        return;
    }
    char buf[96];
    formatSDCardLabel(info, buf, sizeof(buf));
    model.sdText.set(buf);
    model.storageText.set(buf);
}

void PluggableView::formatSDCardLabel(const StorageInfo &info, char *buf, size_t len)
{
    uint32_t usedSpace = info.used / (1024 * 1024);
    uint32_t totalSpace = info.size / (1024 * 1024);
    uint32_t totalSpaceGB = (info.size + 500000000ULL) / (1000ULL * 1000ULL * 1000ULL);
    const char *cardType = info.card == StorageInfo::eMMC    ? "MMC"
                           : info.card == StorageInfo::eSD   ? "SDSC"
                           : info.card == StorageInfo::eSDHC ? "SDHC"
                           : info.card == StorageInfo::eSDXC ? "SDXC"
                                                             : "UNKN";
    const char *fatType = info.fat == StorageInfo::eExFat   ? "exFAT"
                          : info.fat == StorageInfo::eFat32 ? "FAT32"
                          : info.fat == StorageInfo::eFat16 ? "FAT16"
                                                            : "???";
    if (info.statsValid)
        snprintf(buf, len, _("%s: %d GB (%s)\nUsed: %0.2f GB (%d%%)"), cardType, (int)totalSpaceGB, fatType,
                 float(info.used) / 1024.0f / 1024.0f / 1024.0f,
                 totalSpace ? (int)(((usedSpace * 100) + totalSpace / 2) / totalSpace) : 0);
    else
        snprintf(buf, len, "%s: %d GB (%s)\n%s", cardType, (int)totalSpaceGB, fatType, _("Used: ..."));
}

void PluggableView::packetReceived(const meshtastic_MeshPacket &p)
{
    packetTime = p.rx_time; // for updateLastHeard()
    MeshtasticView::packetReceived(p);
    if (!VALID_TIME(actTime)) {
#ifdef ARCH_PORTDUINO
        updateTime(0);
#endif
        if (VALID_TIME(p.rx_time))
            updateTime(p.rx_time);
    }
    if (p.from != ownNode) {
        updateOwnSignal(p.rx_rssi, p.rx_snr);
        const NodeSummary *node = nodeStore.get(p.from);
        if (node && (node->viaMqtt != p.via_mqtt || (!p.via_mqtt && !node->heardOnCurrentLora))) {
            nodeStore.update(p.from, [&p](NodeSummary &e) {
                e.viaMqtt = p.via_mqtt;
                if (!p.via_mqtt)
                    e.heardOnCurrentLora = true;
            });
        }
    }
}

void PluggableView::notifyConnected(const char *info)
{
    (void)info;
    if (state != eBooting) {
        if (state == eDisconnected)
            controller->setConfigRequested(true);
        state = eRunning;
    }
    lv_subject_set_int(model.connected, 1);
}

void PluggableView::notifyDisconnected(const char *info)
{
    (void)info;
    if (state != eBooting)
        state = eDisconnected;
    lv_subject_set_int(model.connected, 0);
}

void PluggableView::task_handler(void)
{
    MeshtasticView::task_handler();
    if (!screensInitialised)
        return;

    if (curtime - lastrun1 >= 1) {
        lastrun1 = curtime;
        actTime++;
        signalHistory.advance(lv_tick_get());
        updateClock();
        navigator.task_handler(curtime);
        if (traceRouteModel.state() == TraceRouteModel::State::Pending && lv_tick_elaps(traceTick) >= c_request_timeout) {
            requests.removeRequest(traceRouteModel.request());
            traceRouteModel.fail(traceRouteModel.node(), 0);
        }
    }

    if (curtime - lastrun10 >= 10) {
        lastrun10 = curtime;
        updateFreeMem();
        if ((db.config.network.wifi_enabled || db.config.network.eth_enabled || db.module_config.mqtt.enabled) &&
            !displaydriver->isPowersaving())
            controller->requestDeviceConnectionStatus();
    }

    if (curtime - lastrun60 >= 60) {
        lastrun60 = curtime;
        if (VALID_TIME(actTime))
            waypointDirectory.expire((uint32_t)actTime);
        uint32_t online = 0;
        nodeStore.forEach([&](const NodeSummary &e) {
            if (e.num == ownNode || (e.lastHeard && (uint32_t)curtime - e.lastHeard < secs_until_offline))
                online++;
        });
        nodesOnline = online;
        updateNodesStatus();
        if (curtime - lastHeard > secs_until_offline) {
            model.signalText.set(_("no signal"));
            model.signalPctText.set("");
            lv_subject_set_int(model.signalPct, 0);
        }
    }
}

#endif
