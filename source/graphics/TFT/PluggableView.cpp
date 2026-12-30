#include "graphics/layout/LayoutConfig.h"

#if defined(MUI_PLUGGABLE)

#include "graphics/common/LoRaPresets.h"
#include "graphics/common/ViewController.h"
#include "graphics/driver/DisplayDriver.h"
#include "graphics/driver/DisplayDriverFactory.h"
#include "graphics/layout/AssetSource.h"
#include "graphics/layout/ColorPalette.h"
#include "graphics/layout/EezLayout.h"
#include "graphics/layout/XmlLayout.h"
#include "graphics/plugin/BasicPlugins.h"
#include "graphics/plugin/MapPlugin.h"
#include "graphics/plugin/MessagesPlugin.h"
#include "graphics/plugin/NodesPlugin.h"
#include "graphics/view/TFT/PluggableView.h"
#include "lv_i18n.h"
#include "storage/IStorage.h"
#include "util/ILog.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <stdlib.h>
#if defined(ARCH_PORTDUINO)
#include "util/LinuxHelper.h"
#elif defined(ARDUINO_ARCH_ESP32)
#include <Arduino.h>
#endif

#ifndef MUI_TTF_FONT
#define MUI_TTF_FONT "MontserratZ-Medium.ttf"
#endif

#define VALID_TIME(T) (T > 1000000 && T < UINT32_MAX)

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
    std::vector<std::string> fonts;
#if defined(ARCH_PORTDUINO)
    if (const char *home = getenv("HOME"))
        fonts.push_back(std::string(home) + "/.portduino/default/fonts/" MUI_TTF_FONT);
#else
    fonts.push_back("/littlefs/fonts/" MUI_TTF_FONT);
    fonts.push_back("/sdcard/fonts/" MUI_TTF_FONT);
#endif
    assets.reset(new BundleAssets);
    return new XmlLayout(sizeClass, *assets, "ui", fonts);
#else
    return new EezLayout(sizeClass);
#endif
}

void PluggableView::createPlugins(void)
{
    auto menu = new MenuPlugin();
    menu->setAvailability([this](Route r) { return r == Route::Power || navigator.canShow(r); });
    plugins.emplace_back(menu);
    plugins.emplace_back(new DashboardPlugin());
    plugins.emplace_back(new NodesPlugin(nodeStore));
    plugins.emplace_back(new GroupsPlugin());
    plugins.emplace_back(new MessagesPlugin(chatStore, nodeStore));
    plugins.emplace_back(new ClockPlugin());
    mapPlugin = new MapPlugin(storage);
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
    chatStore.init(model.unreadMessages);

    lv_display_t *disp = lv_display_get_default();
    int32_t w = lv_display_get_horizontal_resolution(disp);
    int32_t h = lv_display_get_vertical_resolution(disp);
    layout.reset(createLayout(w, h));
    ILOG_INFO("PluggableView %dx%d: size class %s, layout %s", (int)w, (int)h, sizeClassName(classifyDisplay(w, h)),
              layout->name());
    layout->init(model);
    navigator.setLayout(layout.get());

    if (lv_obj_t *boot = layout->createBootScreen())
        lv_screen_load(boot);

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
        controller->storeUIConfig(db.uiConfig);
    }
    state = eSetupUIConfig;
    applyColorScheme(static_cast<uint8_t>(db.uiConfig.theme));
    if (!screensInitialised)
        initScreens();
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
    case Intent::Kind::Toggle:
        if (intent.route == Route::Dashboard && intent.arg0 == (uint32_t)DashboardPlugin::Toggle::SdCard)
            updateSDCard();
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
    }
}

void PluggableView::applyColorScheme(uint8_t scheme)
{
    colors::select(static_cast<colors::Scheme>(scheme));
    lv_subject_set_int(model.colorScheme, static_cast<int32_t>(colors::scheme()));
    lv_obj_t *roots[static_cast<size_t>(Route::Count) + 1];
    size_t count = navigator.liveScreens(roots, sizeof(roots) / sizeof(roots[0]));
    layout->applyPalette(roots, count);
}

void PluggableView::sendText(uint32_t to, uint8_t ch, const char *text)
{
    if (!text || !*text)
        return;
    bool pki = to != UINT32_MAX;
    auto callback = [this](const ResponseHandler::Request &req, ResponseHandler::EventType evt, int32_t pass) {
        onTextMessageCallback(req, evt, pass);
    };
    uint32_t requestId;
    if (pki) {
        if (const NodeSummary *n = nodeStore.get(to))
            ch = n->channel;
        requestId = requests.addRequest(to, ResponseHandler::TextMessageRequest, (void *)(uintptr_t)to, callback);
    } else {
        requestId = requests.addRequest(ch, ResponseHandler::TextMessageRequest, (void *)(uintptr_t)ch, callback);
    }
    time_t now;
    time(&now);
    controller->sendTextMessage(to, ch, db.config.lora.hop_limit, (uint32_t)now, requestId, pki, text);

    ChatMessage msg;
    msg.from = ownNode;
    msg.to = to;
    msg.channel = ch;
    msg.time = (uint32_t)now;
    msg.requestId = requestId;
    msg.status = ChatMessage::Status::Pending;
    msg.text = text;
    chatStore.addMessage(msg, ownNode, false);
}

void PluggableView::onTextMessageCallback(const ResponseHandler::Request &req, ResponseHandler::EventType evt, int32_t result)
{
    (void)result;
    if (evt != ResponseHandler::found && evt != ResponseHandler::removed)
        chatStore.setStatus(req.id, ChatMessage::Status::Failed);
}

void PluggableView::handleResponse(uint32_t from, const uint32_t id, const meshtastic_Routing &routing,
                                   const meshtastic_MeshPacket &p)
{
    (void)p;
    ResponseHandler::Request req = from == ownNode ? requests.findRequest(id) : requests.removeRequest(id);
    if (req.type != ResponseHandler::TextMessageRequest || routing.which_variant != meshtastic_Routing_error_reason_tag)
        return;
    bool group = (uintptr_t)req.cookie < c_max_channels;
    if (routing.error_reason == meshtastic_Routing_Error_NONE) {
        // a group message is acknowledged by any rebroadcast, a direct message only by its recipient
        if (from != ownNode || group)
            chatStore.setStatus(id, ChatMessage::Status::Acked);
    } else {
        requests.removeRequest(id);
        chatStore.setStatus(id, ChatMessage::Status::Failed);
    }
}

// ---------------------------------------------------------------- nodes

void PluggableView::setMyInfo(uint32_t nodeNum)
{
    ownNode = nodeNum;
    nodeStore.ownNode = nodeNum;
}

void PluggableView::addOrUpdateNode(uint32_t nodeNum, uint8_t channel, const meshtastic_NodeInfo &nodei,
                                    const meshtastic_User &cfg)
{
    if (!nodeStore.contains(nodeNum)) {
        addNode(nodeNum, channel, cfg.short_name, cfg.long_name, nodei.last_heard, (eRole)cfg.role, cfg.public_key.size != 0,
                nodei.is_favorite, nodei.is_ignored, cfg.has_is_unmessagable && cfg.is_unmessagable);
    } else {
        updateNode(nodeNum, channel, cfg);
    }
}

void PluggableView::addNode(uint32_t nodeNum, uint8_t ch, const char *userShort, const char *userLong, uint32_t lastHeard,
                            eRole role, bool hasKey, bool isFav, bool isIgnored, bool unmessagable)
{
    NodeSummary e;
    e.num = nodeNum;
    e.channel = ch;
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
        e.channel = ch;
        snprintf(e.shortName, sizeof(e.shortName), "%s", cfg.short_name);
        snprintf(e.longName, sizeof(e.longName), "%s", cfg.long_name);
        e.role = (uint8_t)cfg.role;
        e.hasKey = cfg.public_key.size != 0;
    });
    if (nodeNum == ownNode) {
        model.ownShortName.set(cfg.short_name);
        model.ownLongName.set(cfg.long_name);
    }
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
    nodeStore.update(nodeNum, [now](NodeSummary &e) { e.lastHeard = (uint32_t)now; });
}

void PluggableView::updateNodesStatus(void)
{
    lv_subject_set_int(model.nodesOnline, (int32_t)nodesOnline);
    lv_subject_set_int(model.nodesTotal, (int32_t)nodeCount);
    model.nodesText.setf(_("%d of %d nodes online"), (int)nodesOnline, (int)nodeCount);
}

void PluggableView::updatePosition(uint32_t nodeNum, int32_t lat, int32_t lon, int32_t alt, uint32_t sats, uint32_t precision)
{
    (void)precision;
    if (nodeNum != ownNode) {
        nodeStore.update(nodeNum, [lat, lon](NodeSummary &e) {
            e.latitude = lat;
            e.longitude = lon;
        });
        return;
    }
    if (lat == 0 && lon == 0)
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
}

void PluggableView::updateSignalStrength(uint32_t nodeNum, int32_t rssi, float snr)
{
    nodeStore.update(nodeNum, [rssi, snr](NodeSummary &e) {
        e.rssi = rssi;
        e.snr = snr;
    });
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
}

void PluggableView::updatePositionConfig(const meshtastic_Config_PositionConfig &cfg)
{
    db.config.position = cfg;
    db.config.has_position = true;
    if (cfg.gps_mode != meshtastic_Config_PositionConfig_GpsMode_NOT_PRESENT && cfg.fixed_position &&
        db.uiConfig.map_data.has_home) {
        updatePosition(ownNode, db.uiConfig.map_data.home.latitude, db.uiConfig.map_data.home.longitude, 0, 0, 0);
    }
}

void PluggableView::updateDisplayConfig(const meshtastic_Config_DisplayConfig &cfg)
{
    db.config.display = cfg;
    db.config.has_display = true;
    if (cfg.displaymode != meshtastic_Config_DisplayConfig_DisplayMode_COLOR) {
        db.config.display.displaymode = meshtastic_Config_DisplayConfig_DisplayMode_COLOR;
        controller->sendConfig(meshtastic_Config_DisplayConfig{db.config.display}, ownNode);
    }
}

void PluggableView::updateNetworkConfig(const meshtastic_Config_NetworkConfig &cfg)
{
    db.config.network = cfg;
    db.config.has_network = true;
}

void PluggableView::updateMQTTModule(const meshtastic_ModuleConfig_MQTTConfig &cfg)
{
    db.module_config.mqtt = cfg;
    db.module_config.has_mqtt = true;
    model.mqttText.set(cfg.enabled ? _("MQTT enabled") : _("MQTT disabled"));
}

void PluggableView::updateConnectionStatus(const meshtastic_DeviceConnectionStatus &status)
{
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
    m.status = from == ownNode ? ChatMessage::Status::Acked : ChatMessage::Status::Received;
    m.text = msg ? msg : "";
    uint32_t key = chatStore.addMessage(m, ownNode, !restore);
    (void)key;
    int32_t unread = lv_subject_get_int(model.unreadMessages);
    model.mailText.setf(_("%d new message(s)"), (int)unread);
}

void PluggableView::restoreMessage(const LogMessage &msg)
{
    uint32_t time = msg.time;
    newMessage(msg.from, msg.to, msg.ch, (const char *)msg.bytes, time, true);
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
}

void PluggableView::updateFreeMem(void)
{
    uint32_t freeHeap = 0, freeHeapPct = 0;
    lv_mem_monitor_t mon;
    lv_mem_monitor(&mon);
#ifdef ARDUINO_ARCH_ESP32
    freeHeap = ESP.getFreeHeap();
    freeHeapPct = 100 * freeHeap / ESP.getHeapSize();
#elif defined(ARCH_PORTDUINO)
    static uint32_t totalMem = LinuxHelper::getTotalMem();
    if (totalMem != 0) {
        freeHeap = LinuxHelper::getAvailableMem();
        freeHeapPct = 100 * freeHeap / totalMem;
    }
#endif
    model.memText.setf("Heap: %u (%u%%)\nLVGL: %u", (unsigned)freeHeap, (unsigned)freeHeapPct, (unsigned)mon.free_size);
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
    lv_subject_set_int(model.hasSdCard, cardDetected ? 1 : 0);
    return cardDetected;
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
    MeshtasticView::packetReceived(p);
    if (!VALID_TIME(actTime)) {
#ifdef ARCH_PORTDUINO
        updateTime(0);
#endif
        if (VALID_TIME(p.rx_time))
            updateTime(p.rx_time);
    }
    if (p.from != ownNode)
        updateOwnSignal(p.rx_rssi, p.rx_snr);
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
        updateClock();
        navigator.task_handler(curtime);
    }

    if (curtime - lastrun10 >= 10) {
        lastrun10 = curtime;
        updateFreeMem();
        if ((db.config.network.wifi_enabled || db.module_config.mqtt.enabled) && !displaydriver->isPowersaving())
            controller->requestDeviceConnectionStatus();
    }

    if (curtime - lastrun60 >= 60) {
        lastrun60 = curtime;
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
