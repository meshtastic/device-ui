#include "graphics/model/UIModel.h"
#include <stdio.h>

static lv_subject_t *createInt(int32_t value)
{
    lv_subject_t *s = lv_subject_create(LV_SUBJECT_TYPE_INT);
    lv_subject_set_int(s, value);
    return s;
}

void UIModel::init(void)
{
    if (isInitialised())
        return;
    nodesOnline = createInt(1);
    nodesTotal = createInt(1);
    unreadMessages = createInt(0);
    signalPct = createInt(0);
    connected = createInt(0);
    hasSdCard = createInt(0);
    colorScheme = createInt(0);
    bannerOn = createInt(1);
    soundOn = createInt(1);
    radioPower = createInt(0);
    radioRssi = createInt(-130);
    radioSnr = createInt(-20);
    gpsState = createInt(0);
    wifiState = createInt(0);
    mqttState = createInt(0);
    heapPct = createInt(0);
    lvglPct = createInt(0);

    StringSubject *strings[] = {
        &timeText,        &dateText,        &dateTimeText,    &clockTime,     &clockSeconds,   &timezoneText, &nodesText,
        &mailText,        &loraText,        &signalText,      &signalPctText, &locationText,   &wlanText,     &mqttText,
        &sdText,          &memText,         &bellText,        &ownShortName,  &ownLongName,    &uptimeText,   &msgReadText,
        &bannerStateText, &soundStateText,  &ownIdText,       &ownRoleText,   &ownHwText,      &ownFwText,    &shareUrl,
        &radioFreqText,   &radioRegionText, &radioPresetText, &radioSfText,   &radioBwText,    &radioCrText,  &radioPowerText,
        &radioRssiText,   &radioSnrText,    &radioAgeText,    &radioUtilText, &gpsStatusText,  &gpsLatText,   &gpsLonText,
        &gpsAltText,      &wifiStatusText,  &wifiIpText,      &wifiRssiText,  &mqttStatusText, &mqttRootText, &mqttServerText,
        &storageText,     &storageDirsText, &heapText,        &lvglText,      &blankText,      &contactUrl};
    for (StringSubject *s : strings)
        s->init();
    for (StringSubject &s : channelName)
        s.init();
}

void UIModel::forEachSubject(const std::function<void(const char *name, lv_subject_t *subject)> &fn)
{
    fn("nodes_online", nodesOnline);
    fn("nodes_total", nodesTotal);
    fn("unread_messages", unreadMessages);
    fn("signal_pct", signalPct);
    fn("connected", connected);
    fn("has_sd_card", hasSdCard);
    fn("color_scheme", colorScheme);
    fn("time_text", timeText.subject());
    fn("date_text", dateText.subject());
    fn("date_time_text", dateTimeText.subject());
    fn("clock_time", clockTime.subject());
    fn("clock_seconds", clockSeconds.subject());
    fn("timezone_text", timezoneText.subject());
    fn("nodes_text", nodesText.subject());
    fn("mail_text", mailText.subject());
    fn("lora_text", loraText.subject());
    fn("signal_text", signalText.subject());
    fn("signal_pct_text", signalPctText.subject());
    fn("location_text", locationText.subject());
    fn("wlan_text", wlanText.subject());
    fn("mqtt_text", mqttText.subject());
    fn("sd_text", sdText.subject());
    fn("mem_text", memText.subject());
    fn("bell_text", bellText.subject());
    fn("own_short_name", ownShortName.subject());
    fn("own_long_name", ownLongName.subject());

    fn("uptime_text", uptimeText.subject());
    fn("msg_read_text", msgReadText.subject());
    fn("banner_on", bannerOn);
    fn("sound_on", soundOn);
    fn("banner_state_text", bannerStateText.subject());
    fn("sound_state_text", soundStateText.subject());
    fn("own_id_text", ownIdText.subject());
    fn("own_role_text", ownRoleText.subject());
    fn("own_hw_text", ownHwText.subject());
    fn("own_fw_text", ownFwText.subject());
    fn("share_url", shareUrl.subject());
    fn("contact_url", contactUrl.subject());
    fn("radio_freq_text", radioFreqText.subject());
    fn("radio_region_text", radioRegionText.subject());
    fn("radio_preset_text", radioPresetText.subject());
    fn("radio_sf_text", radioSfText.subject());
    fn("radio_bw_text", radioBwText.subject());
    fn("radio_cr_text", radioCrText.subject());
    fn("radio_power_text", radioPowerText.subject());
    fn("radio_power", radioPower);
    fn("radio_rssi_text", radioRssiText.subject());
    fn("radio_snr_text", radioSnrText.subject());
    fn("radio_rssi", radioRssi);
    fn("radio_snr", radioSnr);
    fn("radio_age_text", radioAgeText.subject());
    fn("radio_util_text", radioUtilText.subject());
    fn("gps_state", gpsState);
    fn("gps_status_text", gpsStatusText.subject());
    fn("gps_lat_text", gpsLatText.subject());
    fn("gps_lon_text", gpsLonText.subject());
    fn("gps_alt_text", gpsAltText.subject());
    fn("wifi_state", wifiState);
    fn("wifi_status_text", wifiStatusText.subject());
    fn("wifi_ip_text", wifiIpText.subject());
    fn("wifi_rssi_text", wifiRssiText.subject());
    fn("mqtt_state", mqttState);
    fn("mqtt_status_text", mqttStatusText.subject());
    fn("mqtt_root_text", mqttRootText.subject());
    fn("mqtt_server_text", mqttServerText.subject());
    fn("storage_text", storageText.subject());
    fn("storage_dirs_text", storageDirsText.subject());
    fn("heap_pct", heapPct);
    fn("lvgl_pct", lvglPct);
    fn("heap_text", heapText.subject());
    fn("lvgl_text", lvglText.subject());
    fn("blank_text", blankText.subject());
    static const char *channelNames[maxChannels] = {"channel_name_0", "channel_name_1", "channel_name_2", "channel_name_3",
                                                    "channel_name_4", "channel_name_5", "channel_name_6", "channel_name_7"};
    for (uint8_t i = 0; i < maxChannels; i++)
        fn(channelNames[i], channelName[i].subject());
}
