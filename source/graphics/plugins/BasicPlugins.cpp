#include "graphics/plugin/BasicPlugins.h"
#include "graphics/model/UIModel.h"
#include "lv_i18n.h"

// Slot names: the XML layouts use the first name, EEZ generated screens the alternative.

static const Route menuRoutes[] = {Route::Dashboard, Route::Nodes, Route::Groups,   Route::Chats,
                                   Route::Map,       Route::Clock, Route::Music,    Route::Statistics,
                                   Route::Tools,     Route::Apps,  Route::Settings, Route::Power};
static constexpr size_t menuRouteCount = sizeof(menuRoutes) / sizeof(menuRoutes[0]);

static const char *const menuSlots[] = {
    "menu_dashboard|home_button",
    "menu_nodes|nodes_button",
    "menu_groups|groups_button",
    "menu_chats|messages_button",
    "menu_map|map_button",
    "menu_clock|clock_button",
    "menu_music|music_button",
    "menu_statistics|statistics_button",
    "menu_tools|tools_button",
    "menu_apps|apps_button",
    "menu_settings|settings_button",
    "menu_power|power_button",
    "menu_label",
};
static_assert(sizeof(menuSlots) / sizeof(menuSlots[0]) == menuRouteCount + 1, "one slot per menu route plus label");

const char *const *MenuPlugin::slotNames(size_t &count) const
{
    count = sizeof(menuSlots) / sizeof(menuSlots[0]);
    return menuSlots;
}

void MenuPlugin::onAttach(void)
{
    lv_obj_t *label = slot(menuRouteCount);
    for (size_t i = 0; i < menuRouteCount; i++) {
        lv_obj_t *item = slot(i);
        if (!item)
            continue;
        Route r = menuRoutes[i];
        if (available && !available(r)) {
            lv_obj_add_state(item, LV_STATE_DISABLED);
            continue;
        }
        lv_obj_set_hidden(item, false);
        onActivate(item, r == Route::Power ? Intent::shutdown() : Intent::navigate(r));
        if (label) {
            lv_obj_add_event_cb(
                item,
                [](lv_event_t *e) {
                    auto *lbl = static_cast<lv_obj_t *>(lv_event_get_user_data(e));
                    Route route = static_cast<Route>((uintptr_t)lv_obj_get_user_data(lv_event_get_target_obj(e)));
                    lv_label_set_text(lbl, routeTitle(route));
                },
                LV_EVENT_FOCUSED, label);
            lv_obj_set_user_data(item, (void *)(uintptr_t)r);
        }
    }
}

lv_obj_t *MenuPlugin::defaultFocus(void)
{
    for (size_t i = 0; i < menuRouteCount; i++) {
        lv_obj_t *item = slot(i);
        if (item && !lv_obj_has_state(item, LV_STATE_DISABLED))
            return item;
    }
    return nullptr;
}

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
    Count
};

static const char *const dashSlots[] = {
    "back_button|top_home_back_button",
    "home_mail_button",
    "home_mail_label",
    "home_nodes_button",
    "home_nodes_label",
    "home_time_button",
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
    "home_sd_card_button",
    "home_sd_card_label",
    "home_memory_button",
    "home_memory_label",
    "home_qr_button",
    "home_qr_label",
};
static_assert(sizeof(dashSlots) / sizeof(dashSlots[0]) == static_cast<size_t>(DashSlot::Count), "slot table");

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
    onActivate(slot(DashSlot::LoraButton), Intent::toggle(route, (uint32_t)Toggle::LoRa));
    onActivate(slot(DashSlot::BellButton), Intent::toggle(route, (uint32_t)Toggle::Bell));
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
}

static const char *const clockSlots[] = {"back_button|top_clock_back_button", "clock_time|clock_time_label",
                                         "clock_seconds|clock_seconds_label", "timezone_label|top_clock_label"};

const char *const *ClockPlugin::slotNames(size_t &count) const
{
    count = sizeof(clockSlots) / sizeof(clockSlots[0]);
    return clockSlots;
}

void ClockPlugin::onAttach(void)
{
    onActivate(slot(0), Intent::back());
    if (!model)
        return;
    bindText(slot(1), model->clockTime.subject());
    bindText(slot(2), model->clockSeconds.subject());
    bindText(slot(3), model->timezoneText.subject());
}

static const char *const groupSlots[] = {
    "back_button|top_groups_back_button",
    "group_button_0",
    "group_button_1",
    "group_button_2",
    "group_button_3",
    "group_button_4",
    "group_button_5",
    "group_button_6",
    "group_button_7",
    "group_name_0",
    "group_name_1",
    "group_name_2",
    "group_name_3",
    "group_name_4",
    "group_name_5",
    "group_name_6",
    "group_name_7",
};

const char *const *GroupsPlugin::slotNames(size_t &count) const
{
    count = sizeof(groupSlots) / sizeof(groupSlots[0]);
    return groupSlots;
}

void GroupsPlugin::onAttach(void)
{
    onActivate(slot(0), Intent::back());
    for (uint8_t ch = 0; ch < UIModel::maxChannels; ch++) {
        lv_obj_t *button = slot(1 + ch);
        onActivate(button, Intent::openChat(0, ch));
        if (!model)
            continue;
        bindText(slot(1 + UIModel::maxChannels + ch), model->channelName[ch].subject());
        if (button) {
            // a channel without a name is disabled: hide its button
            lv_subject_add_observer_obj(
                model->channelName[ch].subject(),
                [](lv_observer_t *observer, lv_subject_t *subject) {
                    lv_obj_t *btn = lv_observer_get_target_obj(observer);
                    const char *text = lv_subject_get_string(subject);
                    lv_obj_set_hidden(btn, !text || !*text);
                },
                button, nullptr);
        }
    }
}

static const char *const settingsSlots[] = {"back_button|top_settings_back_button", "title_label|top_settings_label",
                                            "scheme_dark", "scheme_light", "scheme_red"};
static constexpr size_t settingsSchemeSlot = 2;

const char *const *SettingsPlugin::slotNames(size_t &count) const
{
    count = sizeof(settingsSlots) / sizeof(settingsSlots[0]);
    return settingsSlots;
}

void SettingsPlugin::onAttach(void)
{
    onActivate(slot(0), Intent::back());
    if (lv_obj_t *title = slot(1))
        lv_label_set_text(title, routeTitle(route));
    for (uint8_t scheme = 0; scheme < 3; scheme++) {
        lv_obj_t *button = slot(settingsSchemeSlot + scheme);
        if (!button)
            continue;
        onActivate(button, Intent::colorScheme(scheme));
        if (!model)
            continue;
        lv_obj_set_user_data(button, (void *)(uintptr_t)scheme);
        lv_subject_add_observer_obj(
            model->colorScheme,
            [](lv_observer_t *observer, lv_subject_t *subject) {
                lv_obj_t *btn = lv_observer_get_target_obj(observer);
                bool active = lv_subject_get_int(subject) == (int32_t)(uintptr_t)lv_obj_get_user_data(btn);
                lv_obj_set_state(btn, LV_STATE_CHECKED, active);
            },
            button, nullptr);
    }
}

static const char *const screenSlots[] = {"back_button|top_settings_back_button|top_map_back_button",
                                          "title_label|top_settings_label"};

const char *const *ScreenPlugin::slotNames(size_t &count) const
{
    count = sizeof(screenSlots) / sizeof(screenSlots[0]);
    return screenSlots;
}

void ScreenPlugin::onAttach(void)
{
    onActivate(slot(0), Intent::back());
    if (lv_obj_t *title = slot(1))
        lv_label_set_text(title, routeTitle(route));
}
