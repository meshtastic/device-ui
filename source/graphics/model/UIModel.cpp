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

    StringSubject *strings[] = {&timeText, &dateText, &dateTimeText, &clockTime,     &clockSeconds, &timezoneText, &nodesText,
                                &mailText, &loraText, &signalText,   &signalPctText, &locationText, &wlanText,     &mqttText,
                                &sdText,   &memText,  &bellText,     &ownShortName,  &ownLongName};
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
    static const char *channelNames[maxChannels] = {"channel_name_0", "channel_name_1", "channel_name_2", "channel_name_3",
                                                    "channel_name_4", "channel_name_5", "channel_name_6", "channel_name_7"};
    for (uint8_t i = 0; i < maxChannels; i++)
        fn(channelNames[i], channelName[i].subject());
}
