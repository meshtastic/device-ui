/**
 * Live preview of the large (L size class) XML layout with the real plugins,
 * navigator and models, fed with demo data. Used by the "LVGL Live Preview" VS
 * Code extension (see .lvgl-live-preview.json), which embeds layouts/large as
 * /ui, assets as /assets and the TrueType font as /fonts.
 */
#include "graphics/layout/AssetSource.h"
#include "graphics/layout/ColorPalette.h"
#include "graphics/layout/XmlLayout.h"
#include "graphics/model/ChatStore.h"
#include "graphics/model/NodeDirectory.h"
#include "graphics/model/UIModel.h"
#include "graphics/plugin/BasicPlugins.h"
#include "graphics/plugin/Navigator.h"
#include "graphics/plugin/NodesPlugin.h"
#include "lvgl.h"
#include <memory>
#include <stdio.h>
#include <time.h>
#include <vector>

#ifndef PREVIEW_ROOT
#define PREVIEW_ROOT "" // embedded files are mounted at /ui, /assets, /fonts
#endif
#ifndef PREVIEW_FONT
#define PREVIEW_FONT PREVIEW_ROOT "/fonts/MontserratZ-Medium.ttf"
#endif

namespace
{
class PreviewApp : public IIntentSink
{
  public:
    PreviewApp() : assets(PREVIEW_ROOT), layout(SizeClass::L, assets, "ui", {PREVIEW_FONT}) {}

    void start(void)
    {
        model.init();
        nodes.init();
        chats.init(model.unreadMessages);
        demoData();
        layout.init(model);
        navigator.setLayout(&layout);

        auto *menu = new MenuPlugin();
        menu->setAvailability([this](Route r) { return r == Route::Power || navigator.canShow(r); });
        plugins.emplace_back(menu);
        plugins.emplace_back(new NodesPlugin(nodes));
        plugins.emplace_back(new ClockPlugin());
        plugins.emplace_back(new GroupsPlugin());
        plugins.emplace_back(new DashboardPlugin());
        plugins.emplace_back(new SettingsPlugin());
        for (Route r : {Route::Chats, Route::Map, Route::Music, Route::Statistics, Route::Tools, Route::Apps})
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
        case Intent::Kind::SetColorScheme: {
            colors::select(static_cast<colors::Scheme>(intent.arg0));
            lv_subject_set_int(model.colorScheme, static_cast<int32_t>(colors::scheme()));
            lv_obj_t *roots[static_cast<size_t>(Route::Count) + 1];
            layout.applyPalette(roots, navigator.liveScreens(roots, sizeof(roots) / sizeof(roots[0])));
            break;
        }
        default:
            printf("preview: intent %d ignored\n", (int)intent.kind);
            break;
        }
    }

  private:
    void demoData(void)
    {
        const char *names[][2] = {{"MX1", "ThinkNode MX"},
                                  {"PGR", "T-Lora Pager"},
                                  {"RAK", "RAK4631 Base"},
                                  {"T1K", "T1000-E Tracker"},
                                  {"HV4", "Heltec V4 Roof"}};
        nodes.ownNode = 0x1001;
        for (uint32_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
            NodeSummary n;
            n.num = 0x1001 + i;
            snprintf(n.shortName, sizeof(n.shortName), "%s", names[i][0]);
            snprintf(n.longName, sizeof(n.longName), "%s", names[i][1]);
            nodes.upsert(n);
        }
        lv_subject_set_int(model.nodesOnline, 3);
        lv_subject_set_int(model.nodesTotal, (int32_t)nodes.size());
        model.nodesText.setf("3 of %u nodes online", (unsigned)nodes.size());
        model.channelName[0].set("LongFast");
        model.channelName[1].set("Admin");
        lv_subject_set_int(model.unreadMessages, 2);
        tick();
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
    }

    FileAssets assets;
    XmlLayout layout;
    UIModel model;
    NodeDirectory nodes;
    ChatStore chats;
    Navigator navigator;
    std::vector<std::unique_ptr<GfxPlugin>> plugins;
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
