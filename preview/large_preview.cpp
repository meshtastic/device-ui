/**
 * Live preview of the large (L size class) XML layout with the real plugins,
 * navigator and models, fed with demo data. Used by the "LVGL Live Preview" VS
 * Code extension (see .lvgl-live-preview.json), which embeds layouts/large as
 * /ui, assets as /assets and the TrueType font as /fonts.
 */
#include "graphics/common/NodeRoles.h"
#include "graphics/layout/AssetSource.h"
#include "graphics/layout/ColorPalette.h"
#include "graphics/layout/XmlLayout.h"
#include "graphics/model/ChatStore.h"
#include "graphics/model/NodeDirectory.h"
#include "graphics/model/SignalHistory.h"
#include "graphics/model/TraceRouteModel.h"
#include "graphics/model/UIModel.h"
#include "graphics/plugin/BasicPlugins.h"
#include "graphics/plugin/DashboardPlugin.h"
#include "graphics/plugin/MessagesPlugin.h"
#include "graphics/plugin/Navigator.h"
#include "graphics/plugin/NodesPlugin.h"
#include "lvgl.h"
#include <memory>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <time.h>
#include <vector>

#ifndef PREVIEW_ROOT
#define PREVIEW_ROOT "" // embedded files are mounted at /ui, /assets, /fonts
#endif
#ifndef PREVIEW_FONT
#define PREVIEW_FONT PREVIEW_ROOT "/fonts/MontserratZ-Medium.ttf"
#endif
#ifndef PREVIEW_CLOCK_FONT
#define PREVIEW_CLOCK_FONT PREVIEW_ROOT "/fonts/DSEG7Classic-Bold.ttf"
#endif

namespace
{
class PreviewApp : public IIntentSink
{
  public:
    PreviewApp() : assets(PREVIEW_ROOT), layout(SizeClass::L, assets, "ui", {PREVIEW_FONT}, {PREVIEW_CLOCK_FONT}) {}

    void start(void)
    {
        model.init();
        nodes.init();
        trace.init();
        chats.init(model.unreadMessages);
        history.init();
        demoData();
        layout.init(model);
        navigator.setLayout(&layout);

        auto *menu = new MenuPlugin();
        menu->setAvailability([this](Route r) { return r == Route::Power || navigator.canShow(r); });
        plugins.emplace_back(menu);
        plugins.emplace_back(new NodesPlugin(nodes, trace)); // no physical keyboard: shows the virtual one
        plugins.emplace_back(new ClockPlugin());
        plugins.emplace_back(new GroupsPlugin());
        plugins.emplace_back(new MessagesPlugin(chats, nodes)); // no physical keyboard: shows the virtual one
        plugins.emplace_back(new DashboardPlugin(&history));
        plugins.emplace_back(new SettingsPlugin());
        for (Route r : {Route::Map, Route::Music, Route::Statistics, Route::Tools, Route::Apps})
            plugins.emplace_back(new ScreenPlugin(r));
        for (auto &p : plugins) {
            p->setContext(this, &layout, &model);
            navigator.add(p.get());
        }
        navigator.reset(Route::Menu);
        lv_timer_create([](lv_timer_t *t) { static_cast<PreviewApp *>(lv_timer_get_user_data(t))->tick(); }, 1000, this);
    }

    void onIntent(const Intent &intent) override
    {
        switch (intent.kind) {
        case Intent::Kind::Navigate:
        case Intent::Kind::OpenChat:
            navigator.push(intent.kind == Intent::Kind::OpenChat ? Route::Chats : intent.route, intent.arg0, intent.arg1);
            break;
        case Intent::Kind::Back:
            navigator.back();
            break;
        case Intent::Kind::Toggle:
            if (intent.route == Route::Dashboard && intent.arg0 == (uint32_t)DashboardPlugin::Toggle::Banner)
                setAlerts(!lv_subject_get_int(model.bannerOn), lv_subject_get_int(model.soundOn));
            else if (intent.route == Route::Dashboard && intent.arg0 == (uint32_t)DashboardPlugin::Toggle::Sound)
                setAlerts(lv_subject_get_int(model.bannerOn), !lv_subject_get_int(model.soundOn));
            else
                printf("preview: toggle %u ignored\n", (unsigned)intent.arg0);
            break;
        case Intent::Kind::SetColorScheme: {
            colors::select(static_cast<colors::Scheme>(intent.arg0));
            lv_subject_set_int(model.colorScheme, static_cast<int32_t>(colors::scheme()));
            lv_obj_t *roots[static_cast<size_t>(Route::Count) + 1];
            layout.applyPalette(roots, navigator.liveScreens(roots, sizeof(roots) / sizeof(roots[0])));
            break;
        }
        case Intent::Kind::SendText:
            send(intent.arg0, (uint8_t)intent.arg1, intent.text);
            break;
        case Intent::Kind::SendReaction:
            chats.addReaction(intent.replyId, {nodes.ownNode, 0, false, intent.text});
            break;
        case Intent::Kind::NodeAction:
            nodeAction(intent.arg0, static_cast<NodeAction>(intent.arg1));
            break;
        case Intent::Kind::SetNodeAlias:
            nodes.setAlias(intent.arg0, intent.text);
            break;
        default:
            printf("preview: intent %d ignored\n", (int)intent.kind);
            break;
        }
    }

  private:
    struct Delivery {
        PreviewApp *app;
        uint32_t id;
        ChatMessage::Status status;
        int16_t rssi;
    };

    // answer like the mesh would: heard, then confirmed; a text containing "fail" fails
    void send(uint32_t to, uint8_t channel, const char *text)
    {
        ChatMessage m = message(nodes.ownNode, to, channel, (uint32_t)time(nullptr), text, ChatMessage::Status::Pending);
        chats.addMessage(m, nodes.ownNode, false);
        if (m.text.find("fail") != std::string::npos) {
            deliver(m.id, ChatMessage::Status::Failed, 0, 2500);
            return;
        }
        deliver(m.id, ChatMessage::Status::Heard, -88, 900);
        if (to != UINT32_MAX)
            deliver(m.id, ChatMessage::Status::Acked, -94, 2400);
    }

    void deliver(uint32_t id, ChatMessage::Status status, int16_t rssi, uint32_t delay)
    {
        lv_timer_t *timer = lv_timer_create(
            [](lv_timer_t *t) {
                auto *d = static_cast<Delivery *>(lv_timer_get_user_data(t));
                d->app->chats.setDelivery(d->id, d->status, d->status == ChatMessage::Status::Failed ? 5 : 0, d->rssi);
                delete d;
            },
            delay, new Delivery{this, id, status, rssi});
        lv_timer_set_repeat_count(timer, 1);
    }

    ChatMessage message(uint32_t from, uint32_t to, uint8_t channel, uint32_t time, const char *text, ChatMessage::Status status)
    {
        ChatMessage m;
        m.from = from;
        m.to = to;
        m.channel = channel;
        m.time = time;
        m.id = ++lastId;
        m.status = status;
        m.text = text;
        return m;
    }

    void demoChats(void)
    {
        using Status = ChatMessage::Status;
        const uint32_t now = (uint32_t)time(nullptr), day = 86400, own = nodes.ownNode, all = UINT32_MAX;
        auto add = [this](ChatMessage m, bool unread = false) {
            chats.addMessage(m, nodes.ownNode, unread);
            return m.id;
        };
        add(message(0x1003, all, 0, now - day - 3600, "Good morning mesh! Base station is up again.", Status::Received));
        uint32_t ok = add(message(own, all, 0, now - day - 3500, "Nice, I can hear you from the hill.", Status::Heard));
        chats.setDelivery(ok, Status::Heard, 0, -101);
        chats.addReaction(ok, {0x1003, 0, false, "\xF0\x9F\x91\x8D"});
        chats.addReaction(ok, {0x1004, 0, false, "\xF0\x9F\x91\x8D"});
        chats.addReaction(ok, {0x1005, 0, false, "\xE2\x9D\xA4\xEF\xB8\x8F"});
        chats.addReaction(ok, {0x1002, 0, false, "\xF0\x9F\x8E\x89"}); // not one of the iOS tapbacks: shown as text
        add(message(0x1005, all, 0, now - 1800, "Anyone up for a range test this afternoon? \xF0\x9F\x9A\xB6", Status::Received),
            true);
        add(message(0x1004, all, 0, now - 900, "Count me in \xF0\x9F\x98\x82", Status::Received), true);
        add(message(0x1002, all, 1, now - 3 * day, "Admin channel test", Status::Received));

        add(message(0x1002, own, 0, now - day - 7200, "Are you there?", Status::Received));
        uint32_t a = add(message(own, 0x1002, 0, now - day - 7100, "Yes, just got back.", Status::Pending));
        chats.setDelivery(a, Status::Acked, 0, -92);
        add(message(0x1002, own, 0, now - 1200,
                    "I'll bring the spare antenna and a power bank. Meet at the parking lot "
                    "below the tower at 3 pm, ok?",
                    Status::Received));
        uint32_t b = add(message(own, 0x1002, 0, now - 1100, "Perfect \xF0\x9F\x91\x8D", Status::Pending));
        chats.setDelivery(b, Status::Heard, 0, -110);
        uint32_t c = add(message(own, 0x1002, 0, now - 600, "Leaving now", Status::Pending));
        chats.setDelivery(c, Status::Failed, 5, 0);
        add(message(own, 0x1002, 0, now - 60, "Still there?", Status::Pending));

        add(message(0x1004, own, 0, now - 2 * day, "Tracker battery at 80%", Status::Received));
    }

    void demoData(void)
    {
        demoNodes();
        lv_subject_set_int(model.nodesOnline, 3);
        lv_subject_set_int(model.nodesTotal, (int32_t)nodes.size());
        model.nodesText.setf("3 of %u nodes online", (unsigned)nodes.size());
        model.channelName[0].set("LongFast");
        model.channelName[1].set("Admin");
        demoChats();
        demoDashboard();
        tick();
    }

    // a few nodes with everything the list and details can show, and many plain ones to scroll through
    void demoNodes(void)
    {
        struct Demo {
            uint32_t num;
            const char *shortName, *longName;
            uint8_t role;
            uint16_t hw;
            uint32_t age, battery;
            float voltage;
            int32_t alt;
            bool key, mqtt, favorite;
            int8_t hops;
        };
        const Demo demo[] = {
            {0x1001, "MX1", "ThinkNode MX", 12, 95, 0, 101, 4.23f, 520, true, false, false, 0},
            {0x1002, "PGR", "T-Lora Pager", 0, 50, 40, 87, 4.02f, 512, true, false, true, 0},
            {0x1003, "RAK", "RAK4631 Base", 2, 9, 900, 101, 4.18f, 560, true, false, false, 1},
            {0x1004, "T1K", "T1000-E Tracker", 5, 71, 3600, 64, 3.81f, 498, false, false, false, 2},
            {0x1005, "HV4", "Heltec V4 Roof", 0, 110, 6 * 3600, 0, 0, 431, true, true, false, 3},
            {0x9e5bfd29, "hill", "Hilltop Router (MQTT)", 2, 31, 17 * 3600, 0, 0, 1411, true, true, false, -1},
            {0x69827b28, "7b28", "Meshtastic 7b28", 0, 0, 6 * 3600, 101, 4.28f, 115, false, true, false, -1},
            {0x30326db8, "Lake", "Lakeside (MQTT)", 0, 43, 6 * 3600, 101, 4.23f, 335, true, true, false, -1},
        };
        uint32_t now = (uint32_t)time(nullptr);
        nodes.ownNode = 0x1001;
        for (const Demo &d : demo) {
            NodeSummary n;
            n.num = d.num;
            snprintf(n.shortName, sizeof(n.shortName), "%s", d.shortName);
            snprintf(n.longName, sizeof(n.longName), "%s", d.longName);
            n.role = d.role;
            n.hwModel = d.hw;
            n.lastHeard = now - d.age;
            n.batteryLevel = d.battery;
            n.voltage = d.voltage;
            n.latitude = 481370000 + (int32_t)(d.num % 97) * 20000;
            n.longitude = 115750000 + (int32_t)(d.num % 89) * 30000;
            n.altitude = d.alt;
            n.hasKey = d.key;
            for (size_t i = 0; d.key && i < sizeof(n.publicKey); i++)
                n.publicKey[i] = (uint8_t)(d.num * 31 + i * 17);
            n.viaMqtt = d.mqtt;
            n.favorite = d.favorite;
            n.hopsAway = d.hops;
            n.rssi = d.hops == 0 ? -92 : 0;
            n.snr = d.hops == 0 ? 6.25f : 0;
            n.hasUser = d.hw != 0;
            n.unmessagable = noderole::isUnmessagable(d.role);
            nodes.upsert(n);
        }
        for (uint32_t i = 0; i < 150; i++) {
            NodeSummary n;
            n.num = 0x20000000u + i * 0x1357;
            snprintf(n.shortName, sizeof(n.shortName), "%04x", (unsigned)(n.num & 0xffff));
            snprintf(n.longName, sizeof(n.longName), "Mesh node %03u", (unsigned)i);
            n.lastHeard = now - 86400 - i * 600;
            n.hwModel = 43;
            n.hopsAway = 1 + i % 5;
            n.channel = i % 7 == 0;
            n.viaMqtt = i % 3 == 0;
            n.hasKey = i % 4 != 0;
            n.ignored = i == 5;
            nodes.upsert(n);
        }
    }

    void nodeAction(uint32_t num, NodeAction action)
    {
        const NodeSummary *node = nodes.get(num);
        if (!node)
            return;
        switch (action) {
        case NodeAction::ToggleFavorite:
            nodes.update(num, [](NodeSummary &e) { e.favorite = !e.favorite; });
            break;
        case NodeAction::ToggleIgnore:
            nodes.update(num, [](NodeSummary &e) { e.ignored = !e.ignored; });
            break;
        case NodeAction::Remove:
            nodes.remove(num);
            break;
        case NodeAction::ShareContact:
            model.contactUrl.set("https://meshtastic.org/v/#CNSHy40KEkgKCSFhMWIyYzNkNBIMVGhpbmtOb2RlIE1YGgNNWDEiBsqy7tMJWChoMD"
                                 "giIKfQhkZKnJ0ztP0sGyOeXpQ1mLw8bN4sVfHxXc9dQ2aA");
            break;
        case NodeAction::TraceRoute: {
            trace.start(num, ++lastId);
            lv_timer_t *timer = lv_timer_create(
                [](lv_timer_t *t) {
                    auto *app = static_cast<PreviewApp *>(lv_timer_get_user_data(t));
                    app->finishTrace();
                },
                1500, this);
            lv_timer_set_repeat_count(timer, 1);
            break;
        }
        }
    }

    // nodes of unknown distance do not answer
    void finishTrace(void)
    {
        if (trace.state() != TraceRouteModel::State::Pending)
            return;
        const NodeSummary *node = nodes.get(trace.node());
        if (!node || node->hopsAway < 0) {
            trace.fail(trace.node(), 0);
            return;
        }
        std::vector<TraceHop> to{{nodes.ownNode}};
        if (node->hopsAway > 0)
            to.push_back({0x1003, true, 5.75f});
        to.push_back({node->num, true, -3.25f});
        std::vector<TraceHop> back{{node->num}};
        if (node->hopsAway > 0)
            back.push_back({UINT32_MAX, false, 0});
        back.push_back({nodes.ownNode, true, 4.5f});
        trace.finish(to, back);
    }

    void setAlerts(bool banner, bool sound)
    {
        lv_subject_set_int(model.bannerOn, banner);
        lv_subject_set_int(model.soundOn, sound);
        model.bannerStateText.set(banner ? "on" : "off");
        model.soundStateText.set(sound ? "on" : "off");
    }

    void demoDashboard(void)
    {
        model.msgReadText.set("15");
        setAlerts(true, false);

        model.ownShortName.set("MX1");
        model.ownLongName.set("ThinkNode MX");
        model.ownIdText.set("!a1b2c3d4");
        model.ownRoleText.set("Client Base");
        model.ownHwText.set("THINKNODE_M9");
        model.ownFwText.set("2.7.16.abc1234");
        model.shareUrl.set("https://meshtastic.org/v/#CNSHy40KEkgKCSFhMWIyYzNkNBIMVGhpbmtOb2RlIE1YGgNNWDEiBsqy7tMJWChoMD"
                           "giIKfQhkZKnJ0ztP0sGyOeXpQ1mLw8bN4sVfHxXc9dQ2aA");

        model.radioFreqText.set("869.525");
        model.radioRegionText.set("EU_868");
        model.radioPresetText.set("LongFast");
        model.radioSfText.set("SF11");
        model.radioBwText.set("BW 250");
        model.radioCrText.set("CR 4/5");
        model.radioPowerText.set("27 dBm");
        lv_subject_set_int(model.radioPower, 27);
        model.radioUtilText.set("ChUtil 14.0%  Air TX 1.3%");
        // a few packets spread over the last ten minutes
        for (uint32_t i = 0; i < SignalHistory::bucketCount; i++) {
            if (i % 7 != 3)
                history.add(-105 + (int)((i * 37) % 31) - (i % 5) * 3, i * SignalHistory::bucketMs);
        }
        showPacket(-92, 6.25f);

        lv_subject_set_int(model.gpsState, 2);
        model.gpsStatusText.set("12 satellites");
        model.gpsLatText.set("N 48°08'14\"");
        model.gpsLonText.set("E 011°34'32\"");
        model.gpsAltText.set("520 m MSL");

        lv_subject_set_int(model.wifiState, 2);
        model.wifiStatusText.set("connected");
        model.wifiIpText.set("192.168.178.42");
        model.wifiRssiText.set("meshhome  RSSI -56 dBm");
        lv_subject_set_int(model.mqttState, 1);
        model.mqttStatusText.set("offline");
        model.mqttRootText.set("Root: msh/EU_868");
        model.mqttServerText.set("mqtt.meshtastic.org");

        model.storageText.set("SDHC: 32 GB (FAT32)\nUsed: 1.42 GB (4%)");
        model.storageDirsText.set("/fonts  /maps  /messages");

        model.heapText.set("2.2 MB");
        lv_subject_set_int(model.heapPct, 28);
        model.lvglText.set("2.4 MB");
        lv_subject_set_int(model.lvglPct, 20);
    }

    // packets are fed on a tick that continues after the demo history above
    uint32_t historyNow(void) const { return lv_tick_get() + (SignalHistory::bucketCount - 1) * SignalHistory::bucketMs; }

    void showPacket(int32_t rssi, float snr)
    {
        lv_subject_set_int(model.radioRssi, rssi);
        lv_subject_set_int(model.radioSnr, (int32_t)snr);
        model.radioRssiText.setf("%d dBm", (int)rssi);
        model.radioSnrText.setf("%.1f dB", snr);
        model.radioAgeText.set("just now");
        history.add(rssi, historyNow());
    }

    void tick(void)
    {
        time_t now = time(nullptr);
        tm local{};
        localtime_r(&now, &local);
        char hm[8], sec[4];
        strftime(hm, sizeof(hm), "%H:%M", &local);
        strftime(sec, sizeof(sec), "%S", &local);
        model.timeText.set(hm);
        model.clockTime.set(hm);
        model.clockSeconds.set(sec);
        model.timezoneText.set("Preview");
        char date[32];
        strftime(date, sizeof(date), "%a %d-%b-%y", &local);
        model.dateText.set(date);
        uint32_t up = 273905 + lv_tick_get() / 1000;
        model.uptimeText.setf("%ud %02u:%02u:%02u", (unsigned)(up / 86400), (unsigned)(up / 3600 % 24), (unsigned)(up / 60 % 60),
                              (unsigned)(up % 60));
        history.advance(historyNow());
        if (up % 15 == 0)
            showPacket(-110 + rand() % 45, (float)(rand() % 40) / 4.0f - 5.0f);
    }

    FileAssets assets;
    XmlLayout layout;
    UIModel model;
    NodeDirectory nodes;
    TraceRouteModel trace;
    ChatStore chats;
    SignalHistory history;
    Navigator navigator;
    std::vector<std::unique_ptr<GfxPlugin>> plugins;
    uint32_t lastId = 0x1000;
};
} // namespace

extern "C" void large_preview_start(void)
{
    static PreviewApp *app = new PreviewApp();
    app->start();
}

#ifdef LVGL_LIVE_PREVIEW
extern "C" void lvgl_live_preview_init(void)
{
    large_preview_start();
}
#endif
