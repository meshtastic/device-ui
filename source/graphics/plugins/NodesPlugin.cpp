#include "graphics/plugin/NodesPlugin.h"
#include "graphics/common/HardwareModelNames.h"
#include "graphics/common/NodeColors.h"
#include "graphics/common/NodeRoles.h"
#include "graphics/common/QrCode.h"
#include "graphics/common/RoutingErrors.h"
#include "graphics/layout/ColorPalette.h"
#include "graphics/model/UIModel.h"
#include "lv_i18n.h"
#include "util/macaron_Base64.h"
#include <algorithm>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <string>

namespace
{
constexpr uint32_t rebuildDelayMs = 200; // coalesces bursts of node changes
constexpr time_t refreshSeconds = 30;    // keeps "... ago" and online states current
constexpr uint8_t rateLimited = 38;      // meshtastic_Routing_Error_RATE_LIMIT_EXCEEDED

struct FilterOption {
    const char *name;
    bool NodeListQuery::*flag;
};
const FilterOption filterOptions[] = {
    {"filter_infrastructure", &NodeListQuery::excludeInfrastructure},
    {"filter_unknown", &NodeListQuery::includeUnknown},
    {"filter_offline", &NodeListQuery::hideOffline},
    {"filter_direct", &NodeListQuery::onlyDirect},
    {"filter_ignored", &NodeListQuery::onlyIgnored},
    {"filter_signed", &NodeListQuery::onlySigned},
    {"filter_encrypted", &NodeListQuery::onlyEncrypted},
    {"filter_mqtt", &NodeListQuery::excludeMqtt},
    {"filter_unheard", &NodeListQuery::hideUnheard},
};
constexpr size_t filterCount = sizeof(filterOptions) / sizeof(filterOptions[0]);
const char *const sortOptions[] = {"sort_heard",   "sort_name", "sort_distance", "sort_hops",
                                   "sort_channel", "sort_mqtt", "sort_favorite"};
constexpr size_t sortCount = sizeof(sortOptions) / sizeof(sortOptions[0]);
static_assert(sortCount == static_cast<size_t>(NodeSort::Count), "sort options");

lv_obj_t *child(lv_obj_t *root, const char *name)
{
    return root ? lv_obj_find_by_name(root, name) : nullptr;
}

template <typename T> T *owner(lv_event_t *e)
{
    return static_cast<T *>(lv_event_get_user_data(e));
}

void setHidden(lv_obj_t *obj, bool hidden)
{
    if (obj)
        lv_obj_set_hidden(obj, hidden);
}

void setText(lv_obj_t *label, const std::string &text)
{
    if (label)
        lv_label_set_text(label, text.c_str());
}

void setChildText(lv_obj_t *root, const char *name, const std::string &text)
{
    setText(child(root, name), text);
}

// a "detail_field": hidden without a value
void setField(lv_obj_t *root, const char *name, const std::string &value)
{
    lv_obj_t *field = child(root, name);
    setHidden(field, value.empty());
    setChildText(field, "value", value);
}

void onClick(lv_obj_t *obj, lv_event_cb_t cb, void *user)
{
    if (obj)
        lv_obj_add_event_cb(obj, cb, GfxPlugin::ActivateEvent, user);
}

std::string format(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
std::string format(const char *fmt, ...)
{
    char buf[128];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    return buf;
}

std::string nodeIdText(uint32_t num)
{
    return format("!%08x", (unsigned)num);
}

std::string shortNameOf(const NodeSummary &n)
{
    return n.shortName[0] ? std::string(n.shortName) : format("%04x", (unsigned)(n.num & 0xffff));
}

std::string nameOf(const NodeSummary &n)
{
    return n.displayName()[0] ? std::string(n.displayName()) : nodeIdText(n.num);
}

std::string hardwareText(uint16_t model)
{
    const char *name = hardwareModelName(model);
    return name ? std::string(name) : format("HW %u", model);
}

std::string ageText(uint32_t lastHeard, uint32_t now)
{
    if (lastHeard < 1000000)
        return _("never heard");
    uint32_t age = now > lastHeard ? now - lastHeard : 0;
    if (age < 60)
        return _("Now");
    if (age < 3600)
        return format(_("%u min ago"), (unsigned)(age / 60));
    if (age < 86400)
        return format(_("%u h ago"), (unsigned)(age / 3600));
    return format(_("%u d ago"), (unsigned)(age / 86400));
}

// empty if unknown; levels above 100% mean external power
std::string batteryText(const NodeSummary &n)
{
    if (n.batteryLevel > 100)
        return n.voltage > 0 ? format("PWR %.2f V", n.voltage) : std::string("PWR");
    if (n.voltage > 0)
        return format("%u%% %.2f V", (unsigned)n.batteryLevel, n.voltage);
    return n.batteryLevel ? format("%u%%", (unsigned)n.batteryLevel) : std::string();
}

std::string altitudeText(const NodeSummary &n, bool metric)
{
    if (!n.hasPosition())
        return "";
    return metric ? format("%d m MSL", (int)n.altitude) : format("%d ft MSL", (int)(n.altitude * 3.28084f));
}

// empty unless both positions are known
std::string distanceText(const NodeSummary *from, const NodeSummary &to, bool metric)
{
    if (!from || from->num == to.num || !from->hasPosition() || !to.hasPosition())
        return "";
    float m = nodeDistance(from->latitude, from->longitude, to.latitude, to.longitude);
    if (metric)
        return m < 1000 ? format("%d m", (int)m) : format("%.1f km", m / 1000);
    return m < 304.8f ? format("%d ft", (int)(m * 3.28084f)) : format("%.1f mi", m / 1609.344f);
}

std::string signalText(const NodeSummary &n)
{
    if (n.viaMqtt || n.hopsAway < 0)
        return "";
    if (n.hopsAway == 1)
        return _("1 hop away");
    if (n.hopsAway > 1)
        return format(_("%d hops away"), n.hopsAway);
    return n.rssi ? format(_("direct, SNR %.1f dB, RSSI %d dBm"), n.snr, (int)n.rssi) : std::string(_("direct"));
}

// node colours as in the chats; the night vision scheme keeps the palette's colours
void tintChip(lv_obj_t *chip, uint32_t num)
{
    if (!chip)
        return;
    if (colors::scheme() == colors::Scheme::Red) {
        lv_obj_remove_local_style_prop(chip, LV_STYLE_BG_COLOR, 0);
        lv_obj_remove_local_style_prop(chip, LV_STYLE_TEXT_COLOR, 0);
        return;
    }
    uint32_t bg, fg;
    std::tie(bg, fg) = NodeListRowPresentation::nodeColors(num);
    lv_obj_set_style_bg_color(chip, lv_color_hex(bg), 0);
    lv_obj_set_style_text_color(chip, lv_color_hex(fg), 0);
}

void tintCard(lv_obj_t *card, uint32_t num)
{
    if (colors::scheme() == colors::Scheme::Red) {
        lv_obj_remove_local_style_prop(card, LV_STYLE_BG_COLOR, 0);
        lv_obj_remove_local_style_prop(card, LV_STYLE_BG_COLOR, LV_STATE_CHECKED);
        lv_obj_remove_local_style_prop(card, LV_STYLE_BORDER_COLOR, 0);
        return;
    }
    lv_color_t node = lv_color_hex(std::get<0>(NodeListRowPresentation::nodeColors(num)));
    lv_color_t bg = lv_color_mix(node, colors::raised(), 36);
    // the selected card keeps its tint, which the theme's checked style would replace
    lv_obj_set_style_bg_color(card, bg, 0);
    lv_obj_set_style_bg_color(card, bg, LV_STATE_CHECKED);
    lv_obj_set_style_border_color(card, lv_color_mix(node, colors::raised(), 120), 0);
}
} // namespace

enum class NodesSlot : size_t {
    Back = 0,
    Online,
    Panel,
    OwnRow,
    Counts,
    Search,
    FilterButton,
    Placeholder,
    Details,
    Empty,
    KeyboardPanel,
    Count
};
static const char *const nodesSlots[] = {"back_button|top_nodes_back_button",
                                         "nodes_online_label|top_nodes_online_label",
                                         "nodes_panel",
                                         "node_button",
                                         "nodes_counts_label",
                                         "node_search",
                                         "node_filter_button",
                                         "node_placeholder",
                                         "node_details",
                                         "nodes_empty",
                                         "keyboard_panel"};
static_assert(sizeof(nodesSlots) / sizeof(nodesSlots[0]) == static_cast<size_t>(NodesSlot::Count), "slot table");

const char *const *NodesPlugin::slotNames(size_t &count) const
{
    count = static_cast<size_t>(NodesSlot::Count);
    return nodesSlots;
}

void NodesPlugin::onAttach(void)
{
    onClick(slot(NodesSlot::Back), [](lv_event_t *e) { owner<NodesPlugin>(e)->goBack(); }, this);
    if (model)
        bindText(slot(NodesSlot::Online), model->nodesText.subject());
    // EEZ layouts carry a static template row; all rows are generated from the store instead
    setHidden(slot(NodesSlot::OwnRow), true);
    setHidden(slot(NodesSlot::KeyboardPanel), true);
    if (lv_obj_t *search = slot(NodesSlot::Search)) {
        lv_textarea_set_text(search, query.text.c_str());
        lv_obj_add_event_cb(search, searchEvent, LV_EVENT_ALL, this);
    }
    onClick(slot(NodesSlot::FilterButton), [](lv_event_t *e) { owner<NodesPlugin>(e)->openFilter(); }, this);
    updateFilterButton();
    attachDetails();
    list.attach(
        slot(NodesSlot::Panel), [this](lv_obj_t *parent) { return createRow(parent); },
        [this](lv_obj_t *row, uint32_t num) { bindRow(row, num); });
    rebuild();
    list.scrollTo(selected); // back where the user left, if a node is selected
    updateDetails();

    observe(store.changes(), [this](const ModelChange &c) { onNodeChange(c); });
    observe(trace.changes(), [this](const ModelChange &) { updateTrace(); });
    if (model) {
        lv_subject_add_observer_obj(
            model->colorScheme,
            [](lv_observer_t *observer, lv_subject_t *) {
                auto *p = static_cast<NodesPlugin *>(lv_observer_get_user_data(observer));
                p->list.refreshAll();
                p->updateDetails();
            },
            screen, this);
    }
}

void NodesPlugin::onDetach(void)
{
    if (rebuildTimer) {
        lv_timer_delete(rebuildTimer);
        rebuildTimer = nullptr;
    }
    list.detach();
    overlay = keyboard = focusBeforeOverlay = nullptr;
    overlayKind = Overlay::None;
    overlayNode = 0;
    longPressed = false;
}

void NodesPlugin::onShow(void)
{
    closeOverlay();
    closeKeyboard();
    rebuild();
    list.refreshAll();
    updateDetails();
}

void NodesPlugin::task_handler(time_t now)
{
    if (now - lastRefresh < refreshSeconds)
        return;
    lastRefresh = now;
    rebuild();
    list.refreshAll();
    updateDetails();
}

lv_obj_t *NodesPlugin::defaultFocus(void)
{
    lv_obj_t *row = list.rowOf(selected);
    if (!row)
        row = list.rowOf(list.keyAt(0));
    return row ? row : GfxPlugin::defaultFocus();
}

// ---------------------------------------------------------------- list

lv_obj_t *NodesPlugin::createRow(lv_obj_t *parent)
{
    lv_obj_t *row;
    {
        GroupScope scope(group);
        row = layout->createWidget("node_entry", parent);
    }
    if (row) {
        lv_obj_add_event_cb(row, rowEvent, LV_EVENT_ALL, this);
        setOneLine(child(row, "id_text") ? child(row, "long_name") : nullptr);
        setOneLine(child(row, "hw_text"));
    }
    return row;
}

void NodesPlugin::rowEvent(lv_event_t *e)
{
    auto *self = owner<NodesPlugin>(e);
    lv_obj_t *row = lv_event_get_current_target_obj(e);
    switch (lv_event_get_code(e)) {
    case LV_EVENT_PRESSED:
        self->longPressed = false;
        break;
    case LV_EVENT_LONG_PRESSED:
        if (self->layout->hasWidget("node_menu")) {
            self->longPressed = true;
            self->openMenu(self->list.keyOf(row), row);
        }
        break;
    case ActivateEvent:
        if (!self->longPressed)
            self->activate(self->list.keyOf(row));
        self->longPressed = false;
        break;
    default:
        break;
    }
}

void NodesPlugin::bindRow(lv_obj_t *row, uint32_t num)
{
    const NodeSummary *n = store.get(num);
    if (!n)
        return;
    setChildText(row, "long_name", nameOf(*n));
    if (!child(row, "id_text")) { // plain rows show the channel with the short name
        setChildText(row, "short_name", format("%u %s", n->channel, n->shortName));
        return;
    }
    uint32_t now = (uint32_t)time(nullptr);
    bool metric = !model || model->metricUnits;

    setChildText(row, "short_name", shortNameOf(*n));
    setChildText(row, "last_heard", ageText(n->lastHeard, now));
    if (lv_obj_t *heard = child(row, "last_heard"))
        lv_obj_set_style_text_color(heard, query.isOnline(*n, now, store.ownNode) ? colors::online() : colors::text_muted(), 0);
    if (lv_obj_t *name = child(row, "long_name")) {
        if (n->hasUser)
            lv_obj_remove_local_style_prop(name, LV_STYLE_TEXT_COLOR, 0);
        else
            lv_obj_set_style_text_color(name, colors::text_muted(), 0);
    }
    setHidden(child(row, "lock_closed"), !n->hasKey);
    setHidden(child(row, "lock_open"), n->hasKey);
    setHidden(child(row, "favorite_icon"), !n->favorite);
    setHidden(child(row, "unknown_icon"), n->hasUser);
    setHidden(child(row, "ignored_icon"), !n->ignored);
    setHidden(child(row, "mqtt_icon"), !n->viaMqtt);

    std::string power = batteryText(*n);
    setHidden(child(row, "power_row"), power.empty());
    setChildText(row, "power_text", power);
    std::string altitude = altitudeText(*n, metric);
    if (query.sort == NodeSort::Distance) {
        std::string distance = distanceText(store.get(store.ownNode), *n, metric);
        if (!distance.empty())
            altitude = distance + "   " + altitude;
    }
    setHidden(child(row, "altitude_row"), altitude.empty());
    setChildText(row, "altitude_text", altitude);

    setChildText(row, "hw_text", hardwareText(n->hwModel));
    setChildText(row, "role_text", noderole::name(n->role));
    setChildText(row, "id_text", nodeIdText(num));
    tintCard(row, num);
    tintChip(child(row, "short_chip"), num);
    lv_obj_set_state(row, LV_STATE_CHECKED, slot(NodesSlot::Details) && num == selected);
}

void NodesPlugin::activate(uint32_t num)
{
    const NodeSummary *n = store.get(num);
    if (!n)
        return;
    if (slot(NodesSlot::Details))
        select(num);
    else
        emit(Intent::openChat(num, n->channel));
}

void NodesPlugin::select(uint32_t num)
{
    uint32_t previous = selected;
    selected = num;
    if (previous != num)
        list.refresh(previous);
    list.refresh(num);
    updateDetails();
    if (lv_obj_t *details = slot(NodesSlot::Details))
        lv_obj_scroll_to_y(details, 0, LV_ANIM_OFF);
}

void NodesPlugin::rebuild(void)
{
    if (!slot(NodesSlot::Panel))
        return;
    uint32_t now = (uint32_t)time(nullptr);
    std::vector<uint32_t> items = query.select(store, now);
    size_t shown = items.size();
    list.setItems(std::move(items));
    setHidden(slot(NodesSlot::Empty), shown != 0);
    if (lv_obj_t *counts = slot(NodesSlot::Counts)) {
        unsigned online = 0;
        store.forEach([&](const NodeSummary &n) { online += query.isOnline(n, now, store.ownNode); });
        lv_label_set_text_fmt(counts, _("%u online   %u shown   %u total"), online, (unsigned)shown, (unsigned)store.size());
    }
}

void NodesPlugin::scheduleRebuild(void)
{
    if (rebuildTimer)
        return;
    rebuildTimer = lv_timer_create(
        [](lv_timer_t *timer) {
            auto *self = static_cast<NodesPlugin *>(lv_timer_get_user_data(timer));
            self->rebuildTimer = nullptr; // deleted by LVGL after its only run
            self->rebuild();
        },
        rebuildDelayMs, this);
    lv_timer_set_repeat_count(rebuildTimer, 1);
}

// sort, filter or search changed: other rows, possibly with other details, shown from the top
void NodesPlugin::applyQuery(void)
{
    updateFilterButton();
    rebuild();
    list.refreshAll();
    list.scrollTo(list.keyAt(0));
}

// checked while the list is not in its default order or filtered
void NodesPlugin::updateFilterButton(void)
{
    if (lv_obj_t *button = slot(NodesSlot::FilterButton)) {
        const NodeListQuery defaults;
        bool filtered = query.sort != defaults.sort;
        for (const FilterOption &option : filterOptions)
            filtered |= query.*option.flag != defaults.*option.flag;
        lv_obj_set_state(button, LV_STATE_CHECKED, filtered);
    }
}

void NodesPlugin::onNodeChange(const ModelChange &c)
{
    if (c.kind == ModelChange::Kind::Removed) {
        if (overlay && overlayNode == c.key)
            closeOverlay();
        if (selected == c.key) {
            selected = 0;
            updateDetails();
        }
        rebuild();
        return;
    }
    list.refresh(c.key);
    // the own position changes the distances
    if (c.key == selected || c.key == store.ownNode)
        updateDetails();
    scheduleRebuild();
}

// ---------------------------------------------------------------- details

void NodesPlugin::attachDetails(void)
{
    lv_obj_t *details = slot(NodesSlot::Details);
    if (!details)
        return;
    setOneLine(child(details, "details_title"));
    setOneLine(child(details, "details_subtitle"));
    onClick(
        child(details, "details_more"),
        [](lv_event_t *e) {
            auto *self = owner<NodesPlugin>(e);
            self->openMenu(self->selected, lv_event_get_current_target_obj(e));
        },
        this);
    onClick(
        child(details, "action_message"),
        [](lv_event_t *e) {
            auto *self = owner<NodesPlugin>(e);
            if (const NodeSummary *n = self->store.get(self->selected))
                self->emit(Intent::openChat(n->num, n->channel));
        },
        this);
    onClick(
        child(details, "action_share"),
        [](lv_event_t *e) {
            auto *self = owner<NodesPlugin>(e);
            self->openShare(self->selected);
        },
        this);
    onClick(
        child(details, "action_favorite"),
        [](lv_event_t *e) {
            auto *self = owner<NodesPlugin>(e);
            self->emit(Intent::nodeAction(NodeAction::ToggleFavorite, self->selected));
        },
        this);
    if (lv_obj_t *ignore = child(details, "action_ignore")) {
        lv_obj_add_event_cb(
            ignore,
            [](lv_event_t *e) {
                auto *self = owner<NodesPlugin>(e);
                self->emit(Intent::nodeAction(NodeAction::ToggleIgnore, self->selected));
                self->updateDetails(); // shows the state the node really has
            },
            LV_EVENT_VALUE_CHANGED, this);
    }
}

void NodesPlugin::updateDetails(void)
{
    lv_obj_t *details = slot(NodesSlot::Details);
    if (!details)
        return;
    const NodeSummary *n = selected ? store.get(selected) : nullptr;
    setHidden(details, !n);
    setHidden(slot(NodesSlot::Placeholder), n);
    if (!n)
        return;
    uint32_t now = (uint32_t)time(nullptr);
    bool metric = !model || model->metricUnits;
    bool own = n->num == store.ownNode;

    setChildText(details, "details_short", shortNameOf(*n));
    tintChip(child(details, "details_chip"), n->num);
    setChildText(details, "details_title", nameOf(*n));
    std::string subtitle = hardwareText(n->hwModel);
    if (n->alias[0] && n->longName[0])
        subtitle = std::string(n->longName) + ", " + subtitle;
    setChildText(details, "details_subtitle", subtitle);

    setField(details, "field_short", shortNameOf(*n));
    setField(details, "field_role", noderole::name(n->role));
    setField(details, "field_id", nodeIdText(n->num));
    setField(details, "field_number", format("%u", (unsigned)n->num));
    setField(details, "field_heard", own ? std::string() : ageText(n->lastHeard, now));
    setField(details, "field_signal", own ? std::string() : signalText(*n));
    std::string channel = model ? model->channelName[n->channel % UIModel::maxChannels].get() : "";
    if (channel.empty())
        channel = format("%s %u", _("Channel"), n->channel);
    setField(details, "field_channel", channel);
    setField(details, "field_user_id", n->userId[0] ? std::string(n->userId) : nodeIdText(n->num));
    setField(details, "field_transport", n->viaMqtt ? "MQTT" : "LoRa");
    setField(details, "field_security",
             n->licensed      ? _("Licensed (Ham), not encrypted")
             : !n->hasKey     ? _("No public key")
             : n->keyVerified ? _("Public Key Encryption, verified")
                              : _("Public Key Encryption"));
    setField(details, "field_key", n->hasKey ? macaron::Base64::Encode(n->publicKey, sizeof(n->publicKey)) : std::string());
    setField(details, "field_power", batteryText(*n));
    std::string position;
    if (n->hasPosition()) {
        position = format("%.5f, %.5f, %s", n->latitude * 1e-7, n->longitude * 1e-7, altitudeText(*n, metric).c_str());
        std::string distance = distanceText(store.get(store.ownNode), *n, metric);
        if (!distance.empty())
            position += format(_(" (%s away)"), distance.c_str());
    }
    setField(details, "field_position", position);

    setHidden(child(details, "action_message"), own);
    setHidden(child(details, "action_favorite"), own);
    setHidden(child(details, "ignore_row"), own);
    setHidden(child(details, "action_share"), !n->hasUser);
    if (lv_obj_t *message = child(details, "action_message"))
        lv_obj_set_state(message, LV_STATE_DISABLED, n->unmessagable);
    setHidden(child(details, "favorite_on"), !n->favorite);
    setHidden(child(details, "favorite_off"), n->favorite);
    if (lv_obj_t *ignore = child(details, "action_ignore"))
        lv_obj_set_state(ignore, LV_STATE_CHECKED, n->ignored);
}

// ---------------------------------------------------------------- overlays

lv_obj_t *NodesPlugin::openOverlay(Overlay kind, const char *component, uint32_t num)
{
    closeOverlay();
    closeKeyboard();
    if (!layout->hasWidget(component))
        return nullptr;
    lv_obj_t *focused = group ? lv_group_get_focused(group) : nullptr;
    {
        GroupScope scope(group);
        overlay = layout->createWidget(component, screen);
    }
    if (!overlay)
        return nullptr;
    overlayKind = kind;
    overlayNode = num;
    focusBeforeOverlay = focused;
    // a click on the backdrop closes it
    onClick(
        overlay,
        [](lv_event_t *e) {
            if (lv_event_get_target_obj(e) == lv_event_get_current_target_obj(e))
                owner<NodesPlugin>(e)->closeOverlay();
        },
        this);
    return overlay;
}

// once the overlay is filled: Escape closes it from any of its widgets; `name` or the first one gets the focus
void NodesPlugin::focusOverlay(const char *name)
{
    if (!overlay || !group)
        return;
    lv_obj_t *target = child(overlay, name);
    for (uint32_t i = 0; i < lv_group_get_obj_count(group); i++) {
        lv_obj_t *obj = lv_group_get_obj_by_index(group, i);
        lv_obj_t *parent = obj;
        while (parent && parent != overlay)
            parent = lv_obj_get_parent(parent);
        if (!parent)
            continue;
        lv_obj_add_event_cb(obj, keyEvent, LV_EVENT_KEY, this);
        if (!target && !lv_obj_is_hidden(obj))
            target = obj;
    }
    if (target)
        lv_group_focus_obj(target);
}

void NodesPlugin::keyEvent(lv_event_t *e)
{
    if (*static_cast<uint32_t *>(lv_event_get_param(e)) == LV_KEY_ESC)
        owner<NodesPlugin>(e)->closeOverlay();
}

void NodesPlugin::closeOverlay(void)
{
    if (!overlay)
        return;
    closeKeyboard();
    if (focusBeforeOverlay && lv_obj_is_valid(focusBeforeOverlay))
        lv_group_focus_obj(focusBeforeOverlay);
    lv_obj_set_hidden(overlay, true);
    // may be called from one of its own events
    lv_obj_delete_async(overlay);
    overlay = focusBeforeOverlay = nullptr;
    overlayKind = Overlay::None;
    overlayNode = 0;
}

void NodesPlugin::openMenu(uint32_t num, lv_obj_t *anchor)
{
    const NodeSummary *n = store.get(num);
    if (!n)
        return;
    lv_area_t area{};
    if (anchor)
        lv_obj_get_coords(anchor, &area);
    lv_obj_t *card = child(openOverlay(Overlay::Menu, "node_menu", num), "menu_card");
    if (!card)
        return;
    static const char *const items[] = {"menu_favorite", "menu_message", "menu_rename",
                                        "menu_trace",    "menu_ignore",  "menu_remove"};
    static_assert(sizeof(items) / sizeof(items[0]) == static_cast<size_t>(MenuItem::Count), "menu items");
    bool own = num == store.ownNode;
    for (size_t i = 0; i < static_cast<size_t>(MenuItem::Count); i++) {
        lv_obj_t *item = child(card, items[i]);
        if (!item)
            continue;
        lv_obj_set_user_data(item, (void *)(uintptr_t)i);
        onClick(
            item,
            [](lv_event_t *e) {
                auto i = (uintptr_t)lv_obj_get_user_data(lv_event_get_current_target_obj(e));
                owner<NodesPlugin>(e)->onMenu(static_cast<MenuItem>(i));
            },
            this);
        setHidden(item, own && static_cast<MenuItem>(i) != MenuItem::Rename);
    }
    setHidden(child(card, "menu_separator"), own);
    setChildText(child(card, "menu_favorite"), "title", n->favorite ? _("Remove from favorites") : _("Add to favorites"));
    setChildText(child(card, "menu_ignore"), "title", n->ignored ? _("Unignore") : _("Ignore"));
    if (lv_obj_t *message = child(card, "menu_message"))
        lv_obj_set_state(message, LV_STATE_DISABLED, n->unmessagable);

    // over the pressed card or button, but fully on screen
    lv_obj_update_layout(screen);
    int32_t x = std::min<int32_t>(area.x1 + 48, lv_obj_get_width(screen) - lv_obj_get_width(card) - 8);
    int32_t y = std::min<int32_t>(area.y1 + 8, lv_obj_get_height(screen) - lv_obj_get_height(card) - 8);
    lv_obj_set_pos(card, std::max<int32_t>(8, x), std::max<int32_t>(8, y));
    focusOverlay(own ? "menu_rename" : "menu_favorite");
}

void NodesPlugin::onMenu(MenuItem item)
{
    uint32_t num = overlayNode;
    const NodeSummary *n = store.get(num);
    closeOverlay();
    if (!n)
        return;
    switch (item) {
    case MenuItem::Favorite:
        emit(Intent::nodeAction(NodeAction::ToggleFavorite, num));
        break;
    case MenuItem::Message:
        emit(Intent::openChat(num, n->channel));
        break;
    case MenuItem::Rename:
        openRename(num);
        break;
    case MenuItem::Trace:
        emit(Intent::nodeAction(NodeAction::TraceRoute, num));
        openTrace(num);
        break;
    case MenuItem::Ignore:
        emit(Intent::nodeAction(NodeAction::ToggleIgnore, num));
        break;
    case MenuItem::Remove:
        openConfirm(num);
        break;
    default:
        break;
    }
}

void NodesPlugin::openFilter(void)
{
    lv_obj_t *card = child(openOverlay(Overlay::Filter, "node_filter"), "filter_card");
    if (!card)
        return;
    auto onSelect = [](lv_event_t *e) {
        auto option = (uintptr_t)lv_obj_get_user_data(lv_event_get_current_target_obj(e));
        owner<NodesPlugin>(e)->toggleFilter(option);
    };
    for (size_t i = 0; i < sortCount + filterCount; i++) {
        lv_obj_t *item = child(card, i < sortCount ? sortOptions[i] : filterOptions[i - sortCount].name);
        if (!item)
            continue;
        lv_obj_set_user_data(item, (void *)(uintptr_t)i);
        onClick(item, onSelect, this);
    }
    updateFilterMarks();

    // below the filter button
    lv_area_t area{};
    if (lv_obj_t *button = slot(NodesSlot::FilterButton)) {
        lv_obj_get_coords(button, &area);
        lv_obj_update_layout(screen);
        int32_t x = std::min<int32_t>(area.x1, lv_obj_get_width(screen) - lv_obj_get_width(card) - 8);
        int32_t y = std::min<int32_t>(area.y2 + 4, lv_obj_get_height(screen) - lv_obj_get_height(card) - 8);
        lv_obj_set_pos(card, std::max<int32_t>(8, x), std::max<int32_t>(8, y));
    }
    focusOverlay(sortOptions[static_cast<size_t>(query.sort)]);
}

// option: a sort order, followed by the filters
void NodesPlugin::toggleFilter(size_t option)
{
    if (option < sortCount) {
        query.sort = static_cast<NodeSort>(option);
    } else if (option < sortCount + filterCount) {
        bool &flag = query.*filterOptions[option - sortCount].flag;
        flag = !flag;
    }
    updateFilterMarks();
    applyQuery();
}

void NodesPlugin::updateFilterMarks(void)
{
    auto mark = [this](const char *name, bool on) {
        lv_obj_t *item = child(overlay, name);
        setHidden(child(item, "mark_on"), !on);
        setHidden(child(item, "mark_off"), on);
    };
    for (size_t i = 0; i < sortCount; i++)
        mark(sortOptions[i], query.sort == static_cast<NodeSort>(i));
    for (const FilterOption &option : filterOptions)
        mark(option.name, query.*option.flag);
}

void NodesPlugin::openRename(uint32_t num)
{
    const NodeSummary *n = store.get(num);
    lv_obj_t *dialog = n ? openOverlay(Overlay::Rename, "node_rename", num) : nullptr;
    lv_obj_t *input = child(dialog, "rename_input");
    if (!input)
        return;
    lv_textarea_set_max_length(input, sizeof(NodeSummary::alias) - 1);
    lv_textarea_set_placeholder_text(input, n->longName);
    lv_textarea_set_text(input, n->alias);
    lv_obj_set_style_text_color(input, colors::text_muted(), LV_PART_TEXTAREA_PLACEHOLDER);
    lv_obj_add_event_cb(
        input,
        [](lv_event_t *e) {
            auto *self = owner<NodesPlugin>(e);
            if (lv_event_get_code(e) == LV_EVENT_READY)
                self->saveRename();
            else if (lv_event_get_code(e) == ActivateEvent)
                self->openKeyboard(child(self->overlay, "rename_keyboard"), lv_event_get_current_target_obj(e));
        },
        LV_EVENT_ALL, this);
    onClick(child(dialog, "rename_save"), [](lv_event_t *e) { owner<NodesPlugin>(e)->saveRename(); }, this);
    onClick(child(dialog, "rename_cancel"), [](lv_event_t *e) { owner<NodesPlugin>(e)->closeOverlay(); }, this);
    onClick(
        child(dialog, "rename_reset"),
        [](lv_event_t *e) {
            auto *self = owner<NodesPlugin>(e);
            uint32_t num = self->overlayNode;
            self->closeOverlay();
            self->emit(Intent::setNodeAlias(num, ""));
        },
        this);
    setHidden(child(dialog, "rename_reset"), !n->alias[0]);
    focusOverlay("rename_input");
    openKeyboard(child(dialog, "rename_keyboard"), input);
}

void NodesPlugin::saveRename(void)
{
    lv_obj_t *input = child(overlay, "rename_input");
    const NodeSummary *n = store.get(overlayNode);
    if (!input || !n)
        return;
    std::string name = lv_textarea_get_text(input);
    if (name == n->longName)
        name.clear();
    uint32_t num = overlayNode;
    closeOverlay();
    emit(Intent::setNodeAlias(num, name.c_str()));
}

void NodesPlugin::openConfirm(uint32_t num)
{
    const NodeSummary *n = store.get(num);
    lv_obj_t *dialog = n ? openOverlay(Overlay::Confirm, "node_confirm", num) : nullptr;
    if (!dialog)
        return;
    setChildText(dialog, "confirm_title", format(_("Remove %s?"), nameOf(*n).c_str()));
    onClick(child(dialog, "confirm_cancel"), [](lv_event_t *e) { owner<NodesPlugin>(e)->closeOverlay(); }, this);
    onClick(
        child(dialog, "confirm_ok"),
        [](lv_event_t *e) {
            auto *self = owner<NodesPlugin>(e);
            uint32_t num = self->overlayNode;
            self->closeOverlay();
            self->emit(Intent::nodeAction(NodeAction::Remove, num));
        },
        this);
    focusOverlay("confirm_cancel");
}

void NodesPlugin::openTrace(uint32_t num)
{
    lv_obj_t *dialog = openOverlay(Overlay::Trace, "node_trace", num);
    if (!dialog)
        return;
    onClick(child(dialog, "trace_close"), [](lv_event_t *e) { owner<NodesPlugin>(e)->closeOverlay(); }, this);
    setOneLine(child(dialog, "trace_title"));
    if (const NodeSummary *n = store.get(num))
        setChildText(dialog, "trace_title", format(_("Trace route to %s"), nameOf(*n).c_str()));
    updateTrace();
    focusOverlay("trace_close");
}

void NodesPlugin::updateTrace(void)
{
    if (overlayKind != Overlay::Trace || trace.node() != overlayNode)
        return;
    TraceRouteModel::State state = trace.state();
    setHidden(child(overlay, "trace_spinner"), state != TraceRouteModel::State::Pending);
    std::string status;
    if (state == TraceRouteModel::State::Pending)
        status = _("Waiting for a reply...");
    else if (state == TraceRouteModel::State::Failed && trace.error() == rateLimited)
        status = _("Only one trace route every 30 seconds.");
    else if (state == TraceRouteModel::State::Failed && trace.error())
        status = format(_("Trace route failed: %s"), routingErrorText(trace.error()));
    else if (state == TraceRouteModel::State::Failed)
        status = _("No reply.");
    setHidden(child(overlay, "trace_status"), status.empty());
    setChildText(overlay, "trace_status", status);

    auto fill = [this](const char *title, const char *list, const std::vector<TraceHop> &hops) {
        lv_obj_t *container = child(overlay, list);
        setHidden(child(overlay, title), hops.empty());
        setHidden(container, hops.empty());
        if (!container)
            return;
        lv_obj_clean(container);
        for (const TraceHop &hop : hops) {
            lv_obj_t *row = layout->createWidget("trace_hop", container);
            if (!row)
                break;
            const NodeSummary *n = store.get(hop.num);
            std::string name = n ? nameOf(*n) : hop.num == UINT32_MAX ? std::string(_("Unknown")) : nodeIdText(hop.num);
            setChildText(row, "hop_short", n ? shortNameOf(*n) : std::string("?"));
            if (n)
                tintChip(child(row, "hop_chip"), hop.num);
            setChildText(row, "hop_name", name);
            setOneLine(child(row, "hop_name"));
            setChildText(row, "hop_snr", hop.hasSnr ? format("%.1f dB", hop.snr) : std::string());
        }
    };
    fill("trace_towards_title", "trace_towards", trace.towards());
    fill("trace_back_title", "trace_back", trace.back());
}

void NodesPlugin::openShare(uint32_t num)
{
#if LV_USE_QRCODE
    const NodeSummary *n = store.get(num);
    if (!n || !model)
        return;
    emit(Intent::nodeAction(NodeAction::ShareContact, num));
    std::string url = model->contactUrl.get();
    if (url.empty())
        return;
    lv_obj_t *dialog = openOverlay(Overlay::Share, "node_qr", num);
    lv_obj_t *qr = child(dialog, "qr_code");
    if (!qr)
        return;
    setOneLine(child(dialog, "qr_title"));
    setChildText(dialog, "qr_title", nameOf(*n));
    colorQrCode(qr);
    lv_display_t *disp = lv_obj_get_display(screen);
    int32_t room = LV_MIN(lv_display_get_horizontal_resolution(disp), lv_display_get_vertical_resolution(disp)) / 2;
    fitQrCode(qr, url.size(), room);
    lv_qrcode_set_data(qr, url.c_str());
    onClick(child(dialog, "qr_close"), [](lv_event_t *e) { owner<NodesPlugin>(e)->closeOverlay(); }, this);
    focusOverlay("qr_close");
#else
    (void)num;
#endif
}

// ---------------------------------------------------------------- search

void NodesPlugin::openKeyboard(lv_obj_t *panel, lv_obj_t *input)
{
    if (!panel || !input || (physicalKeyboard && physicalKeyboard()))
        return;
    if (keyboard) {
        lv_keyboard_set_textarea(keyboard, input);
        return;
    }
    if (!layout->hasWidget("virtual_keyboard"))
        return;
    {
        GroupScope scope(group);
        keyboard = layout->createWidget("virtual_keyboard", panel);
    }
    if (!keyboard)
        return;
    lv_keyboard_set_textarea(keyboard, input);
    lv_obj_add_event_cb(
        keyboard,
        [](lv_event_t *e) {
            if (lv_event_get_code(e) == LV_EVENT_CANCEL || lv_event_get_code(e) == LV_EVENT_READY)
                owner<NodesPlugin>(e)->closeKeyboard();
        },
        LV_EVENT_ALL, this);
    lv_obj_set_hidden(panel, false);
}

void NodesPlugin::closeKeyboard(void)
{
    if (!keyboard)
        return;
    lv_obj_set_hidden(lv_obj_get_parent(keyboard), true);
    // may be called from one of its own events
    lv_obj_delete_async(keyboard);
    keyboard = nullptr;
}

void NodesPlugin::searchEvent(lv_event_t *e)
{
    auto *self = owner<NodesPlugin>(e);
    lv_obj_t *input = lv_event_get_current_target_obj(e);
    switch (lv_event_get_code(e)) {
    case LV_EVENT_VALUE_CHANGED:
        self->query.text = lv_textarea_get_text(input);
        self->applyQuery();
        break;
    case ActivateEvent:
        self->openKeyboard(self->slot(NodesSlot::KeyboardPanel), input);
        break;
    case LV_EVENT_KEY:
        if (*static_cast<uint32_t *>(lv_event_get_param(e)) == LV_KEY_ESC) {
            lv_textarea_set_text(input, "");
            self->closeKeyboard();
        }
        break;
    case LV_EVENT_READY:
        self->closeKeyboard();
        break;
    default:
        break;
    }
}

void NodesPlugin::goBack(void)
{
    if (overlay)
        closeOverlay();
    else if (keyboard)
        closeKeyboard();
    else
        emit(Intent::back());
}
