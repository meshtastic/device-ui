#include "graphics/plugin/DashboardPlugin.h"
#include "graphics/layout/ColorPalette.h"
#include "graphics/model/SignalHistory.h"
#include "graphics/model/UIModel.h"
#include <string.h>

// Slot names: the XML layout uses the dash_* names, EEZ generated screens the home_* ones.

enum class DashSlot : size_t {
    Back = 0,
    MailButton,
    MailLabel,
    NodesButton,
    NodesLabel,
    TimeButton,
    TimeLabel,
    LoraButton,
    LoraLabel,
    SignalButton,
    SignalLabel,
    SignalPctLabel,
    BellButton,
    BellLabel,
    LocationButton,
    LocationLabel,
    WlanButton,
    WlanLabel,
    MqttButton,
    MqttLabel,
    SdButton,
    SdLabel,
    MemoryButton,
    MemoryLabel,
    QrButton,
    QrLabel,
    GpsCard,
    BannerButton,
    SoundButton,
    Chart,
    QrCard,
    Qr,
    QrOverlay,
    QrBig,
    Count
};

static const char *const dashSlots[] = {
    "back_button|top_home_back_button",
    "dash_messages|home_mail_button",
    "home_mail_label",
    "dash_node|home_nodes_button",
    "home_nodes_label",
    "dash_time|home_time_button",
    "home_time_label",
    "home_lora_button",
    "home_lora_label",
    "home_signal_button",
    "home_signal_label",
    "home_signal_pct_label",
    "home_bell_button",
    "home_bell_label",
    "home_location_button",
    "home_location_label",
    "home_wlan_button",
    "home_wlan_label",
    "home_mqtt_button",
    "home_mqtt_label",
    "dash_storage|home_sd_card_button",
    "home_sd_card_label",
    "dash_memory|home_memory_button",
    "home_memory_label",
    "home_qr_button",
    "home_qr_label",
    "dash_gps",
    "dash_banner",
    "dash_sound",
    "dash_rssi_chart",
    "dash_qr_button",
    "dash_qr",
    "dash_qr_overlay",
    "dash_qr_big",
};
static_assert(sizeof(dashSlots) / sizeof(dashSlots[0]) == static_cast<size_t>(DashSlot::Count), "slot table");

// plotted RSSI range in dBm
static constexpr int32_t rssiMin = -130;
static constexpr int32_t rssiMax = -40;

#if LV_USE_QRCODE
// lv_qrcode pads what its canvas has beyond whole modules with white, which makes a thick frame:
// size the canvas to the code itself and draw a two module quiet zone as border instead
static void fitQr(lv_obj_t *qr, size_t len, int32_t room)
{
    // byte mode capacity of QR versions 1..13 at error correction level M, which lv_qrcode uses
    static constexpr uint16_t capacity[] = {14, 26, 42, 62, 84, 106, 122, 152, 180, 213, 251, 287, 331};
    int32_t modules = 21;
    for (uint16_t c : capacity) {
        if (len <= c)
            break;
        modules += 4;
    }
    constexpr int32_t quietModules = 2;
    int32_t scale = LV_MAX(room / (modules + 2 * quietModules), 1);
    lv_qrcode_set_size(qr, modules * scale);
    lv_obj_set_style_border_width(qr, quietModules * scale, 0);
}
#endif

const char *const *DashboardPlugin::slotNames(size_t &count) const
{
    count = static_cast<size_t>(DashSlot::Count);
    return dashSlots;
}

void DashboardPlugin::onAttach(void)
{
    onActivate(slot(DashSlot::Back), Intent::back());
    onActivate(slot(DashSlot::MailButton), Intent::navigate(Route::Chats));
    onActivate(slot(DashSlot::NodesButton), Intent::navigate(Route::Nodes));
    onActivate(slot(DashSlot::TimeButton), Intent::navigate(Route::Clock));
    onActivate(slot(DashSlot::GpsCard), Intent::navigate(Route::Map));
    onActivate(slot(DashSlot::LoraButton), Intent::toggle(route, (uint32_t)Toggle::LoRa));
    onActivate(slot(DashSlot::BellButton), Intent::toggle(route, (uint32_t)Toggle::Bell));
    onActivate(slot(DashSlot::BannerButton), Intent::toggle(route, (uint32_t)Toggle::Banner));
    onActivate(slot(DashSlot::SoundButton), Intent::toggle(route, (uint32_t)Toggle::Sound));
    onActivate(slot(DashSlot::LocationButton), Intent::toggle(route, (uint32_t)Toggle::Location));
    onActivate(slot(DashSlot::WlanButton), Intent::toggle(route, (uint32_t)Toggle::Wlan));
    onActivate(slot(DashSlot::MqttButton), Intent::toggle(route, (uint32_t)Toggle::Mqtt));
    onActivate(slot(DashSlot::SdButton), Intent::toggle(route, (uint32_t)Toggle::SdCard));
    onActivate(slot(DashSlot::MemoryButton), Intent::toggle(route, (uint32_t)Toggle::Memory));
    onActivate(slot(DashSlot::QrButton), Intent::toggle(route, (uint32_t)Toggle::Qr));

    if (!model)
        return;
    bindText(slot(DashSlot::MailLabel), model->mailText.subject());
    bindText(slot(DashSlot::NodesLabel), model->nodesText.subject());
    bindText(slot(DashSlot::TimeLabel), model->dateTimeText.subject());
    bindText(slot(DashSlot::LoraLabel), model->loraText.subject());
    bindText(slot(DashSlot::SignalLabel), model->signalText.subject());
    bindText(slot(DashSlot::SignalPctLabel), model->signalPctText.subject());
    bindText(slot(DashSlot::BellLabel), model->bellText.subject());
    bindText(slot(DashSlot::LocationLabel), model->locationText.subject());
    bindText(slot(DashSlot::WlanLabel), model->wlanText.subject());
    bindText(slot(DashSlot::MqttLabel), model->mqttText.subject());
    bindText(slot(DashSlot::SdLabel), model->sdText.subject());
    bindText(slot(DashSlot::MemoryLabel), model->memText.subject());

    attachChart();
    attachQr();
}

void DashboardPlugin::onDetach(void)
{
    series = nullptr;
}

void DashboardPlugin::attachChart(void)
{
#if LV_USE_CHART
    lv_obj_t *chart = slot(DashSlot::Chart);
    if (!chart || !history)
        return;
    lv_chart_set_type(chart, LV_CHART_TYPE_BAR);
    lv_chart_set_point_count(chart, SignalHistory::bucketCount);
    lv_chart_set_axis_range(chart, LV_CHART_AXIS_PRIMARY_Y, rssiMin, rssiMax);
    series = lv_chart_add_series(chart, colors::accent(), LV_CHART_AXIS_PRIMARY_Y);
    fillChart();
    observe(history->changes(), [this](const ModelChange &) { fillChart(); });

    // the series colour is set from code, so it has to follow the palette itself
    lv_subject_add_observer_obj(
        model->colorScheme,
        [](lv_observer_t *observer, lv_subject_t *) {
            lv_obj_t *obj = lv_observer_get_target_obj(observer);
            if (lv_chart_series_t *s = lv_chart_get_series_next(obj, nullptr))
                lv_chart_set_series_color(obj, s, colors::accent());
        },
        chart, nullptr);
#endif
}

void DashboardPlugin::fillChart(void)
{
#if LV_USE_CHART
    lv_obj_t *chart = slot(DashSlot::Chart);
    if (!chart || !series)
        return;
    auto *s = static_cast<lv_chart_series_t *>(series);
    for (uint32_t i = 0; i < SignalHistory::bucketCount; i++) {
        int16_t rssi = history->at(i);
        // keep packets at the noise floor visible as a short bar
        int32_t value = rssi == SignalHistory::none ? LV_CHART_POINT_NONE : LV_CLAMP(rssiMin + 3, rssi, rssiMax);
        lv_chart_set_series_value_by_id(chart, s, i, value);
    }
#endif
}

void DashboardPlugin::attachQr(void)
{
#if LV_USE_QRCODE
    lv_obj_t *card = slot(DashSlot::QrCard);
    lv_obj_t *overlay = slot(DashSlot::QrOverlay);
    lv_obj_t *qrs[] = {slot(DashSlot::Qr), slot(DashSlot::QrBig)};
    if (!qrs[0] && !qrs[1])
        return;

    // the room for each code including its border: what the layout leaves, and most of the screen
    int32_t room[2] = {0, 0};
    if (qrs[0]) {
        lv_obj_t *box = lv_obj_get_parent(qrs[0]);
        lv_obj_update_layout(screen);
        room[0] = LV_MIN(lv_obj_get_content_width(box), lv_obj_get_content_height(box));
    }
    if (qrs[1]) {
        lv_display_t *disp = lv_obj_get_display(screen);
        room[1] = LV_MIN(lv_display_get_horizontal_resolution(disp), lv_display_get_vertical_resolution(disp)) * 2 / 3;
    }

    for (size_t i = 0; i < 2; i++) {
        lv_obj_t *qr = qrs[i];
        if (!qr)
            continue;
        lv_subject_add_observer_obj(
            model->shareUrl.subject(),
            [](lv_observer_t *observer, lv_subject_t *subject) {
                lv_obj_t *obj = lv_observer_get_target_obj(observer);
                const char *url = lv_subject_get_string(subject);
                if (url && *url) {
                    fitQr(obj, strlen(url),
                          static_cast<int32_t>(reinterpret_cast<intptr_t>(lv_observer_get_user_data(observer))));
                    lv_qrcode_set_data(obj, url);
                }
                lv_obj_set_hidden(obj, !url || !*url);
            },
            qr, reinterpret_cast<void *>(static_cast<intptr_t>(room[i])));
        // scanners want dark on light; night vision keeps the light side red
        lv_subject_add_observer_obj(
            model->colorScheme,
            [](lv_observer_t *observer, lv_subject_t *subject) {
                lv_obj_t *obj = lv_observer_get_target_obj(observer);
                bool red = lv_subject_get_int(subject) == static_cast<int32_t>(colors::Scheme::Red);
                lv_qrcode_set_dark_color(obj, lv_color_black());
                lv_qrcode_set_light_color(obj, red ? colors::accent() : lv_color_white());
                lv_obj_set_style_border_color(obj, red ? colors::accent() : lv_color_white(), 0);
                lv_obj_invalidate(obj);
            },
            qr, nullptr);
    }

    if (!card || !overlay)
        return;
    lv_obj_add_event_cb(
        card, [](lv_event_t *e) { static_cast<DashboardPlugin *>(lv_event_get_user_data(e))->showQr(true); }, ActivateEvent,
        this);
    lv_obj_add_event_cb(
        overlay, [](lv_event_t *e) { static_cast<DashboardPlugin *>(lv_event_get_user_data(e))->showQr(false); }, ActivateEvent,
        this);
#endif
}

void DashboardPlugin::showQr(bool show)
{
    lv_obj_t *overlay = slot(DashSlot::QrOverlay);
    if (!overlay)
        return;
    lv_obj_set_hidden(overlay, !show);
    // keyboard and encoder users close it with the same key that opened it
    if (lv_obj_t *target = show ? overlay : slot(DashSlot::QrCard)) {
        if (group && lv_obj_get_group(target) == group)
            lv_group_focus_obj(target);
    }
}
