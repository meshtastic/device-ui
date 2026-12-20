#if defined(ARCH_PORTDUINO) || defined(STANDALONE_UI)

#include "graphics/view/TFT/ConnectScreen.h"

#include "comms/ConnectorFactory.h"
#include "comms/IClientBase.h"
#include "fonts.h"
#include "ui.h"
#include "util/ConnParamsStore.h"
#include "util/ILog.h"

#if defined(ARCH_ESP32) || defined(HAS_FREE_RTOS)
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#endif
#if defined(ARCH_PORTDUINO)
#include <chrono>
#include <thread>
#endif

#include <algorithm>
#include <array>
#include <cstring>

namespace
{
// wide enough for the longest parameter label ("Serial device", "Passkey") at 14px
constexpr int32_t LABEL_WIDTH = 92;
constexpr int32_t ROW_HEIGHT = 26;
constexpr uint32_t CONNECT_STACK = 12288;
// how long the final connect stage waits for the link to actually come up before
// giving up, so an unreachable endpoint returns to the form instead of hanging
constexpr uint32_t LINK_POLL_MS = 100;
constexpr uint32_t LINK_WAIT_ITERS = 200; // ~20 s

// sleep used only inside the off-UI connect job while waiting for a link
void connectWait(uint32_t ms)
{
#if defined(ARCH_ESP32) || defined(HAS_FREE_RTOS)
    vTaskDelay(pdMS_TO_TICKS(ms));
#elif defined(ARCH_PORTDUINO)
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
#else
    (void)ms;
#endif
}

const std::string *findParam(const NVL &params, const char *key)
{
    if (!key)
        return nullptr;
    for (const auto &entry : params) {
        if (entry.first == key)
            return &entry.second;
    }
    return nullptr;
}

std::string storedValue(const NVL &stored, const ParamSpec &spec)
{
    const std::string *value = findParam(stored, spec.key);
    if (value)
        return *value;
    return spec.defaultValue ? spec.defaultValue : "";
}

bool endsWith(const std::string &value, const char *suffix)
{
    const size_t len = strlen(suffix);
    return value.size() > len && value.compare(value.size() - len, len, suffix) == 0;
}

std::string valueOf(const NVL &params, const std::string &key)
{
    const std::string *value = findParam(params, key.c_str());
    return value ? *value : std::string();
}

// the endpoint is named by the first of these that carries a value
constexpr const char *ENDPOINT_SUFFIXES[] = {".host", ".name", ".address", ".mac", ".ssid"};

// move a dropdown to the option holding this value, leaving it alone when absent
void selectOption(lv_obj_t *dropdown, const std::string &value)
{
    if (!dropdown || value.empty())
        return;
    const int32_t index = lv_dropdown_get_option_index(dropdown, value.c_str());
    if (index >= 0)
        lv_dropdown_set_selected(dropdown, static_cast<uint32_t>(index));
}

// The picker is drawn with fixed colours from generated/ui_320x240/screens.c while
// lv_theme_default_init() (generated/ui_320x240/ui.c) installs the light theme, so
// every widget of the panel has to set its colours explicitly - otherwise the
// widgets come out white with dark text and blue buttons.
constexpr uint32_t COLOR_PANEL = 0x303030;  // same as the picker card
constexpr uint32_t COLOR_FIELD = 0x202020;  // same as the connect screen
constexpr uint32_t COLOR_BUTTON = 0x606060; // same as the picker buttons
constexpr uint32_t COLOR_BORDER = 0xe6e5b4; // same as the picker buttons
constexpr uint32_t COLOR_ACCENT = 0x67ea94; // same as the picker card border
constexpr uint32_t COLOR_SHADOW = 0xbbad16; // same as the picker button shadow
constexpr uint32_t COLOR_TEXT = 0xf0f0f0;
constexpr uint32_t COLOR_HEADER = 0xaafbff;
constexpr uint32_t COLOR_ON_ACCENT = 0x000000;

constexpr lv_style_selector_t sel(lv_part_t part, lv_state_t state)
{
    return static_cast<lv_style_selector_t>(static_cast<uint32_t>(part) | static_cast<uint32_t>(state));
}

// container that must not draw anything of its own
void stylePlain(lv_obj_t *obj)
{
    lv_obj_set_style_bg_opa(obj, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(obj, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(obj, 0, LV_PART_MAIN);
    lv_obj_set_style_text_color(obj, lv_color_hex(COLOR_TEXT), LV_PART_MAIN);
}

void styleSurface(lv_obj_t *obj, uint32_t bg, uint32_t border, lv_coord_t border_width)
{
    lv_obj_set_style_bg_color(obj, lv_color_hex(bg), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_color(obj, lv_color_hex(border), LV_PART_MAIN);
    lv_obj_set_style_border_opa(obj, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(obj, border_width, LV_PART_MAIN);
    lv_obj_set_style_radius(obj, 4, LV_PART_MAIN);
    lv_obj_set_style_text_color(obj, lv_color_hex(COLOR_TEXT), LV_PART_MAIN);
}

void styleButton(lv_obj_t *btn)
{
    styleSurface(btn, COLOR_BUTTON, COLOR_BORDER, 1);
    lv_obj_set_style_shadow_width(btn, 4, LV_PART_MAIN);
    lv_obj_set_style_shadow_color(btn, lv_color_hex(COLOR_SHADOW), LV_PART_MAIN);
    lv_obj_set_style_shadow_opa(btn, LV_OPA_50, LV_PART_MAIN);
    lv_obj_set_style_outline_color(btn, lv_color_hex(COLOR_ACCENT), sel(LV_PART_MAIN, LV_STATE_PRESSED));
    lv_obj_set_style_outline_width(btn, 2, sel(LV_PART_MAIN, LV_STATE_PRESSED));
    lv_obj_set_style_bg_color(btn, lv_color_hex(COLOR_FIELD), sel(LV_PART_MAIN, LV_STATE_PRESSED));
    lv_obj_set_style_opa(btn, LV_OPA_40, sel(LV_PART_MAIN, LV_STATE_DISABLED));
}

// text fields and the option lists share the recessed look
void styleField(lv_obj_t *field)
{
    styleSurface(field, COLOR_FIELD, COLOR_BORDER, 0);
    lv_obj_set_style_pad_left(field, 4, LV_PART_MAIN);
    lv_obj_set_style_pad_right(field, 4, LV_PART_MAIN);
    lv_obj_set_style_text_color(field, lv_color_hex(COLOR_TEXT), LV_PART_MAIN);
    lv_obj_set_style_text_color(field, lv_color_hex(COLOR_ACCENT), LV_PART_CURSOR);
}

void styleDropdown(lv_obj_t *dd)
{
    styleField(dd);
    lv_obj_set_style_bg_color(dd, lv_color_hex(COLOR_PANEL), LV_PART_ITEMS);
    lv_obj_set_style_bg_opa(dd, LV_OPA_COVER, LV_PART_ITEMS);
    lv_obj_set_style_text_color(dd, lv_color_hex(COLOR_TEXT), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(dd, lv_color_hex(COLOR_ACCENT), sel(LV_PART_ITEMS, LV_STATE_CHECKED));
    lv_obj_set_style_text_color(dd, lv_color_hex(COLOR_ON_ACCENT), sel(LV_PART_ITEMS, LV_STATE_CHECKED));
    lv_obj_set_style_bg_color(dd, lv_color_hex(COLOR_PANEL), LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(dd, LV_OPA_COVER, LV_PART_SCROLLBAR);
}

void styleCheckbox(lv_obj_t *box)
{
    lv_obj_set_style_text_color(box, lv_color_hex(COLOR_TEXT), LV_PART_MAIN);
    lv_obj_set_style_bg_color(box, lv_color_hex(COLOR_FIELD), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_border_color(box, lv_color_hex(COLOR_BORDER), LV_PART_INDICATOR);
    lv_obj_set_style_border_width(box, 1, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(box, lv_color_hex(COLOR_ACCENT), sel(LV_PART_INDICATOR, LV_STATE_CHECKED));
    lv_obj_set_style_text_color(box, lv_color_hex(COLOR_ON_ACCENT), sel(LV_PART_INDICATOR, LV_STATE_CHECKED));
}

void styleKeyboard(lv_obj_t *kb)
{
    // the keyboard draws LV_SYMBOL_* on backspace/enter/mode keys; only the LVGL
    // built-in montserrat_16 (LV_FONT_MONTSERRAT_16) embeds those FontAwesome glyphs -
    // the SquareLine ui_font_montserrat_16 does not, so use the built-in one here
    lv_obj_set_style_text_font(kb, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_font(kb, &lv_font_montserrat_16, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(kb, lv_color_hex(COLOR_PANEL), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(kb, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_text_color(kb, lv_color_hex(COLOR_TEXT), LV_PART_MAIN);
    lv_obj_set_style_bg_color(kb, lv_color_hex(COLOR_BUTTON), LV_PART_ITEMS);
    lv_obj_set_style_bg_opa(kb, LV_OPA_COVER, LV_PART_ITEMS);
    lv_obj_set_style_text_color(kb, lv_color_hex(COLOR_TEXT), LV_PART_ITEMS);
    lv_obj_set_style_radius(kb, 3, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(kb, lv_color_hex(COLOR_ACCENT), sel(LV_PART_ITEMS, LV_STATE_PRESSED));
    lv_obj_set_style_text_color(kb, lv_color_hex(COLOR_ON_ACCENT), sel(LV_PART_ITEMS, LV_STATE_PRESSED));
}

// button labels are drawn by a child label, which needs the colour too
void styleLabel(lv_obj_t *label)
{
    lv_obj_set_style_text_color(label, lv_color_hex(COLOR_TEXT), LV_PART_MAIN);
}

lv_obj_t *makeButton(lv_obj_t *parent, lv_coord_t width, lv_coord_t height, const char *text)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_size(btn, width, height);
    styleButton(btn);
    lv_obj_t *label = lv_label_create(btn);
    lv_label_set_text(label, text);
    // LV_SYMBOL_* glyphs (back arrow, OK check) are only embedded in the LVGL built-in
    // montserrat_16 - the SquareLine ui_font_montserrat_16 does not contain them
    lv_obj_set_style_text_font(label, &lv_font_montserrat_16, LV_PART_MAIN);
    styleLabel(label);
    lv_obj_center(label);
    return btn;
}
} // namespace

ConnectScreen::ConnectScreen(ConnectSink &sink) : sink(sink) {}

ConnectScreen::~ConnectScreen()
{
    // never delete the client while the pre-connect worker is still using it
    connectJob.waitForEnd();
    connecting = false;
    destroyPanel();
    if (scanning && pending)
        pending->cancelScan();
    // leave a station link that was only joined for a stage, the view has no use for it
    if (pending)
        pending->disconnect();
    // connectJob is destroyed before pending (declaration order), so the worker
    // has left the client by the time it is deleted
    pending.reset();
}

void ConnectScreen::attach(void)
{
    if (!objects.connect_screen)
        return;

    if (!hint) {
        hint = lv_label_create(objects.connect_screen);
        lv_obj_set_style_text_font(hint, &ui_font_montserrat_12, 0);
        lv_obj_set_style_text_color(hint, lv_color_hex(0xff8080), 0);
        lv_label_set_text(hint, "");
        lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -4);
    }

    struct Wiring {
        lv_obj_t *button;
        const char *kind;
    };

    const Wiring wiring[] = {
        {objects.connect_wifi_button, "wifi"}, {objects.connect_bluetooth_button, "bt"}, {objects.connect_serial_button, "uart"},
        {objects.connect_usb_button, "usb"},   {objects.connect_network_button, "net"},
    };

    size_t used = 0;
    for (const Wiring &w : wiring) {
        if (!w.button)
            continue;
        const ConnectorFactory::Info *info = ConnectorFactory::find(w.kind);
        if (!info) {
            lv_obj_set_hidden(w.button, true);
            continue;
        }
        if (used >= pickerTags.size())
            break;
        PickerTag &tag = pickerTags[used++];
        tag.self = this;
        tag.info = info;

        lv_obj_add_event_cb(w.button, pickerCallback, LV_EVENT_CLICKED, &tag);

        const char *reason = nullptr;
        if (!ConnectorFactory::isAvailable(info->kind, &reason)) {
            lv_obj_set_style_opa(w.button, LV_OPA_30, 0);
            lv_obj_set_style_bg_color(w.button, lv_color_hex(0x404040), 0);
        }
    }
}

void ConnectScreen::open(const std::string &connectorKind)
{
    if (connecting)
        return;

    destroyPanel();

    kind = connectorKind;
    const ConnectorFactory::Info *info = ConnectorFactory::find(kind);
    kindLabel = info ? info->label : kind.c_str();

    destroyPending();
    pending.reset(ConnectorFactory::create(kind));
    if (!pending) {
        const char *reason = nullptr;
        ConnectorFactory::isAvailable(kind, &reason);
        if (hint)
            lv_label_set_text(hint, reason ? reason : "not available");
        ILOG_WARN("connect: %s cannot be created on this platform", kind.c_str());
        return;
    }

    values = ConnParamsStore::load(kind);
    stage = 0;
    stageTotal = pending->stageCount();

    lv_obj_t *screen = objects.connect_screen;
    if (!screen)
        return;

    panel = lv_obj_create(screen);
    // same geometry as the picker card (obj29 in generated/ui_320x240/screens.c):
    // fill most of the display but stay centred and capped on large screens
    lv_obj_set_size(panel, LV_PCT(95), LV_PCT(95));
    lv_obj_align(panel, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_max_width(panel, 400, LV_PART_MAIN);
    lv_obj_set_style_max_height(panel, 300, LV_PART_MAIN);
    styleSurface(panel, COLOR_PANEL, COLOR_ACCENT, 3);
    lv_obj_set_style_radius(panel, 12, LV_PART_MAIN);
    // 4 px (was 6): keeps the buttons row's left/right margins symmetric while leaving
    // the Connect button enough room at the right edge
    lv_obj_set_style_pad_all(panel, 4, LV_PART_MAIN);
    lv_obj_remove_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(panel, 2, LV_PART_MAIN);

    lv_obj_t *header = lv_obj_create(panel);
    lv_obj_set_size(header, LV_PCT(100), 24);
    stylePlain(header);
    lv_obj_set_style_pad_all(header, 0, LV_PART_MAIN);
    lv_obj_remove_flag(header, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(header, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(header, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(header, 6, 0);

    lv_obj_t *back = makeButton(header, 34, 22, LV_SYMBOL_LEFT);
    lv_obj_add_event_cb(back, cancelButtonCallback, LV_EVENT_CLICKED, this);

    titleArea = lv_label_create(header);
    lv_label_set_text_fmt(titleArea, "%s", kindLabel);
    styleLabel(titleArea);
    lv_obj_set_style_text_font(titleArea, &ui_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(titleArea, lv_color_hex(COLOR_HEADER), LV_PART_MAIN);

    content = lv_obj_create(panel);
    // base height 0 + grow: content takes exactly the space left by header/status/
    // buttons/keyboard, so it shrinks when the keyboard appears instead of overflowing
    lv_obj_set_size(content, LV_PCT(100), 0);
    lv_obj_set_flex_grow(content, 1);
    stylePlain(content);
    lv_obj_set_style_pad_all(content, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_row(content, 3, LV_PART_MAIN);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(content, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(content, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_bg_color(content, lv_color_hex(COLOR_BUTTON), LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(content, LV_OPA_COVER, LV_PART_SCROLLBAR);

    status = lv_label_create(panel);
    lv_label_set_text(status, "");
    lv_obj_set_size(status, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_text_font(status, &ui_font_montserrat_12, LV_PART_MAIN);
    lv_obj_set_style_text_color(status, lv_color_hex(0xc0c0c0), LV_PART_MAIN);
    lv_label_set_long_mode(status, LV_LABEL_LONG_WRAP);

    buttons = lv_obj_create(panel);
    lv_obj_set_size(buttons, LV_PCT(100), 30);
    stylePlain(buttons);
    lv_obj_set_style_pad_all(buttons, 0, LV_PART_MAIN);
    lv_obj_remove_flag(buttons, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(buttons, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(buttons, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(buttons, 4, 0);

    scanButton = makeButton(buttons, LV_SIZE_CONTENT, 26, "Scan");
    lv_obj_add_event_cb(scanButton, scanCallback, LV_EVENT_CLICKED, this);
    // a scanner that is not available stays visible but disabled: removing the button left the
    // "Scan subnet" field without any visible trigger, so nobody could start a scan
    updateScanButton();

    remember = lv_checkbox_create(buttons);
    lv_checkbox_set_text(remember, "Save");
    lv_obj_set_style_text_font(remember, &ui_font_montserrat_12, LV_PART_MAIN);
    styleCheckbox(remember);
    // nudge the checkbox+label 2 px left so the text does not crowd the Connect button
    lv_obj_set_style_translate_x(remember, 2, LV_PART_MAIN);
    if (findParam(values, "wifi.psk") || findParam(values, "bt.passkey"))
        lv_obj_add_state(remember, LV_STATE_CHECKED);

    okButton = makeButton(buttons, LV_SIZE_CONTENT, 26, LV_SYMBOL_OK " Connect");
    okLabel = lv_obj_get_child(okButton, 0);
    lv_obj_add_event_cb(okButton, okCallback, LV_EVENT_CLICKED, this);

    lv_obj_move_foreground(panel);

    // once per open: tells from the log whether the explicit colours resolve and
    // how big the panel became on this display
    lv_color_t bg = lv_obj_get_style_bg_color(panel, LV_PART_MAIN);
    ILOG_INFO("connect panel: bg=%02x%02x%02x screen=%dx%d", (unsigned)bg.red, (unsigned)bg.green, (unsigned)bg.blue,
              (int)lv_obj_get_width(screen), (int)lv_obj_get_height(screen));

    buildForm();
    startStageScan();
}

void ConnectScreen::buildForm(void)
{
    if (!content || !pending)
        return;

    // the keyboard outlives the rows, so it must forget the text area that is about to go
    // away - the next lv_keyboard_set_textarea() would otherwise touch the freed object
    hideKeyboard();
    if (keyboard)
        lv_keyboard_set_textarea(keyboard, nullptr);

    // a staged connector shows only what its current stage asks for
    lv_obj_clean(content);
    fields.clear();
    results.clear();
    endpoint = nullptr;
    endpointLabel = nullptr;
    endpointField = -1;

    if (titleArea) {
        if (stageTotal > 1)
            lv_label_set_text_fmt(titleArea, "%s %u/%u", kindLabel, (unsigned)(stage + 1), (unsigned)stageTotal);
        else
            lv_label_set_text_fmt(titleArea, "%s", kindLabel);
    }

    for (const ParamSpec &spec : pending->paramSpec()) {
        if (spec.stage != stage)
            continue;
        buildRow(content, spec, storedValue(values, spec), false);
    }

    bool hasListField = endpointField >= 0;
    if (pending->scanSupported() && !hasListField) {
        // no list parameter to attach the results to: add a generic endpoint chooser
        lv_obj_t *row = lv_obj_create(content);
        lv_obj_set_size(row, LV_PCT(100), ROW_HEIGHT);
        stylePlain(row);
        lv_obj_set_style_pad_all(row, 0, LV_PART_MAIN);
        lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(row, 4, 0);

        endpointLabel = lv_label_create(row);
        lv_label_set_text(endpointLabel, "Found");
        lv_obj_set_style_text_font(endpointLabel, &ui_font_montserrat_14, LV_PART_MAIN);
        styleLabel(endpointLabel);
        lv_obj_set_width(endpointLabel, LABEL_WIDTH);

        endpoint = lv_dropdown_create(row);
        lv_obj_set_flex_grow(endpoint, 1);
        lv_obj_set_size(endpoint, LV_PCT(100), ROW_HEIGHT);
        lv_obj_set_style_text_font(endpoint, &ui_font_montserrat_14, LV_PART_MAIN);
        styleDropdown(endpoint);
        lv_dropdown_set_options(endpoint, "-");
        lv_obj_add_event_cb(endpoint, endpointCallback, LV_EVENT_VALUE_CHANGED, this);
    }

    updateScanButton();
    updateActionLabel();
}

void ConnectScreen::startStageScan(void)
{
    if (!pending)
        return;

    updateScanButton();
    if (!pending->scanSupported())
        return;

    NVL entered;
    collectParams(entered);
    if (pending->startScanWithParams(entered)) {
        scanning = true;
        setStatus("Scanning ...", false);
        setFormEnabled(false);
    } else {
        const char *error = pending->scanError();
        setStatus(error ? error : "Scan not started", true);
    }
}

void ConnectScreen::updateScanButton(void)
{
    if (!scanButton || !pending)
        return;

    bool possible = pending->scanSupported();
    if (possible) {
        lv_obj_remove_state(scanButton, LV_STATE_DISABLED);
    } else {
        lv_obj_add_state(scanButton, LV_STATE_DISABLED);
        const char *reason = pending->scanReason();
        setStatus(reason ? reason : "Scan not available", false);
    }
    // the label is its own object, so the fade has to be applied to it as well
    lv_obj_t *label = lv_obj_get_child(scanButton, 0);
    if (label)
        lv_obj_set_style_opa(label, possible ? LV_OPA_COVER : LV_OPA_40, LV_PART_MAIN);
}

void ConnectScreen::updateActionLabel(void)
{
    if (!okLabel)
        return;

    const char *action = (pending && stage + 1 < stageTotal) ? pending->stageActionLabel() : nullptr;
    lv_label_set_text(okLabel, action ? action : LV_SYMBOL_OK " Connect");
}

void ConnectScreen::previousStage(void)
{
    if (stage == 0 || connecting || !pending)
        return;

    // the link of the earlier stages belongs to the client, so drop it with the client
    destroyPending();
    pending.reset(ConnectorFactory::create(kind));
    stage = 0;
    if (!pending) {
        setStatus("Connector unavailable on this platform", true);
        return;
    }
    buildForm();
    startStageScan();
}

void ConnectScreen::buildRow(lv_obj_t *parent, const ParamSpec &spec, const std::string &value, bool asEndpoint)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_set_size(row, LV_PCT(100), ROW_HEIGHT);
    stylePlain(row);
    lv_obj_set_style_pad_all(row, 0, LV_PART_MAIN);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, 4, 0);

    lv_obj_t *label = lv_label_create(row);
    lv_label_set_text(label, spec.label ? spec.label : spec.key);
    lv_obj_set_style_text_font(label, &ui_font_montserrat_14, LV_PART_MAIN);
    styleLabel(label);
    lv_obj_set_width(label, LABEL_WIDTH);
    lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);

    Field field;
    field.spec = spec;

    if (spec.type == ParamType::list) {
        field.dropdown = lv_dropdown_create(row);
        lv_obj_set_size(field.dropdown, LV_PCT(100), ROW_HEIGHT);
        lv_obj_set_flex_grow(field.dropdown, 1);
        lv_obj_set_style_text_font(field.dropdown, &ui_font_montserrat_14, LV_PART_MAIN);
        styleDropdown(field.dropdown);
        const bool fixed = spec.options && *spec.options;
        if (fixed) {
            // option set given by the connector itself (compile time), independent of any scan
            lv_dropdown_set_options(field.dropdown, spec.options);
            selectOption(field.dropdown, value);
        } else {
            lv_dropdown_set_options(field.dropdown, value.empty() ? "-" : value.c_str());
        }
        field.listValue = value;
        lv_obj_add_event_cb(field.dropdown, endpointCallback, LV_EVENT_VALUE_CHANGED, this);
        if (!fixed && !asEndpoint && endpointField < 0 && pending && pending->scanSupported()) {
            // first list parameter becomes the endpoint chooser
            endpoint = field.dropdown;
            endpointLabel = label;
            endpointField = static_cast<int>(fields.size());
        }
    } else {
        field.area = lv_textarea_create(row);
        lv_obj_set_size(field.area, LV_PCT(100), ROW_HEIGHT);
        lv_obj_set_flex_grow(field.area, 1);
        lv_obj_set_style_text_font(field.area, &ui_font_montserrat_14, LV_PART_MAIN);
        styleField(field.area);
        lv_textarea_set_one_line(field.area, true);
        lv_textarea_set_max_length(field.area, spec.type == ParamType::secret ? 64 : 48);
        lv_textarea_set_password_mode(field.area, spec.type == ParamType::secret);
        lv_textarea_set_text(field.area, value.c_str());
        lv_obj_add_event_cb(field.area, focusCallback, LV_EVENT_FOCUSED, this);
    }

    fields.push_back(field);
}

void ConnectScreen::collectParams(NVL &values) const
{
    for (const Field &field : fields) {
        std::string value;
        if (field.dropdown)
            value = field.listValue;
        else if (field.area)
            value = lv_textarea_get_text(field.area);
        values.emplace_back(field.spec.key, value);
    }
}

void ConnectScreen::applyEndpoint(size_t index)
{
    if (index >= results.size())
        return;

    for (Field &field : fields) {
        const std::string *value = findParam(results[index].params, field.spec.key);
        if (!value)
            continue;
        if (field.dropdown)
            field.listValue = *value;
        else if (field.area)
            lv_textarea_set_text(field.area, value->c_str());
    }
}

bool ConnectScreen::endpointSelection(std::string &key, std::string &value) const
{
    if (endpointField >= 0 && endpointField < static_cast<int>(fields.size())) {
        const Field &chosen = fields[endpointField];
        if (chosen.dropdown && !chosen.listValue.empty()) {
            key = chosen.spec.key;
            value = chosen.listValue;
            return true;
        }
    }

    // without a list parameter the chooser stands for the endpoint that was scanned for
    for (const char *suffix : ENDPOINT_SUFFIXES) {
        for (const Field &field : fields) {
            const std::string name = field.spec.key;
            if (!endsWith(name, suffix))
                continue;
            const std::string current =
                field.dropdown ? field.listValue : (field.area ? lv_textarea_get_text(field.area) : std::string());
            if (current.empty())
                continue;
            key = name;
            value = current;
            return true;
        }
    }
    return false;
}

NVL ConnectScreen::mergedValues(void) const
{
    NVL merged = values;
    for (const Field &field : fields) {
        const std::string current =
            field.dropdown ? field.listValue : (field.area ? lv_textarea_get_text(field.area) : std::string());
        const std::string *stored = findParam(merged, field.spec.key);
        if (stored) {
            // findParam returns a pointer into the list, so the write has to be explicit
            for (auto &entry : merged) {
                if (entry.first == field.spec.key) {
                    entry.second = current;
                    break;
                }
            }
        } else {
            merged.emplace_back(field.spec.key, current);
        }
    }
    return merged;
}

std::string ConnectScreen::connectTargetText(void) const
{
    const NVL merged = mergedValues();
    for (const char *suffix : ENDPOINT_SUFFIXES) {
        for (const auto &entry : merged) {
            if (entry.second.empty() || !endsWith(entry.first, suffix))
                continue;
            if (strcmp(suffix, ".host") != 0)
                return entry.second;
            const std::string port = valueOf(merged, entry.first.substr(0, entry.first.size() - 4) + "port");
            return port.empty() ? entry.second : entry.second + ":" + port;
        }
    }
    return std::string();
}

void ConnectScreen::setEndpointOptions(const std::vector<ScanResult> &found)
{
    // a scan lists only the endpoints that answered now; it must not replace what was
    // entered or remembered. The remembered endpoint is highlighted only when it is
    // actually present - an offline remembered address is left out of the list and the
    // typed value is kept untouched, so the dropdown count always equals the scan count.
    std::string endpointKey;
    std::string saved;
    const bool hadSaved = endpointSelection(endpointKey, saved);

    results = found;
    if (!endpoint)
        return;

    size_t selected = 0;
    bool applySelected = !hadSaved; // fresh form: preselect the first answer
    if (hadSaved) {
        bool foundSaved = false;
        for (size_t i = 0; i < results.size(); i++) {
            const std::string *value = findParam(results[i].params, endpointKey.c_str());
            if (value && *value == saved) {
                selected = i;
                applySelected = true;
                foundSaved = true;
                break;
            }
        }
        if (!foundSaved && !saved.empty()) {
            results.insert(results.begin(), ScanResult{saved, {{endpointKey, saved}}});
            selected = 0;
            applySelected = true;
        }
    }

    std::string options;
    for (const ScanResult &result : results) {
        if (!options.empty())
            options.push_back('\n');
        options.append(result.label);
    }
    lv_dropdown_set_options(endpoint, options.empty() ? "none" : options.c_str());
    if (!results.empty()) {
        lv_dropdown_set_selected(endpoint, selected);
        if (applySelected)
            applyEndpoint(selected);
    }
}

void ConnectScreen::setStatus(const char *text, bool isError)
{
    if (!status)
        return;
    lv_label_set_text(status, text ? text : "");
    lv_obj_set_style_text_color(status, lv_color_hex(isError ? 0xff8080 : 0x80ffa0), 0);
}

void ConnectScreen::setFormEnabled(bool enabled)
{
    if (scanButton)
        lv_obj_set_style_opa(scanButton, enabled ? LV_OPA_COVER : LV_OPA_40, 0);
    if (okButton)
        lv_obj_set_style_opa(okButton, enabled ? LV_OPA_COVER : LV_OPA_40, 0);
    if (endpoint)
        lv_obj_set_style_opa(endpoint, enabled ? LV_OPA_COVER : LV_OPA_40, 0);
    // the scan button may be disabled independent of the form being active
    updateScanButton();
}

void ConnectScreen::showKeyboardFor(lv_obj_t *textarea)
{
    if (!keyboard || !textarea)
        return;

    lv_keyboard_set_textarea(keyboard, textarea);
    for (const Field &field : fields) {
        if (field.area == textarea) {
            lv_keyboard_set_mode(keyboard,
                                 field.spec.type == ParamType::integer ? LV_KEYBOARD_MODE_NUMBER : LV_KEYBOARD_MODE_TEXT_LOWER);
            break;
        }
    }
    lv_obj_set_hidden(keyboard, false);
    lv_obj_move_foreground(keyboard);
    // the keyboard just took space at the bottom of the panel column: reflow so the
    // parameter area has actually shrunk, then bring the edited field back into view
    lv_obj_update_layout(panel);
    lv_obj_scroll_to_view(textarea, LV_ANIM_OFF);
}

void ConnectScreen::hideKeyboard(void)
{
    if (keyboard)
        lv_obj_set_hidden(keyboard, true);
}

void ConnectScreen::detachPointers(void)
{
    panel = nullptr;
    titleArea = nullptr;
    endpoint = nullptr;
    endpointLabel = nullptr;
    scanButton = nullptr;
    status = nullptr;
    content = nullptr;
    remember = nullptr;
    buttons = nullptr;
    okButton = nullptr;
    okLabel = nullptr;
    cancelButton = nullptr;
    keyboard = nullptr;
    connectPanel = nullptr;
    connectLabel = nullptr;
}

void ConnectScreen::destroyPending(void)
{
    if (connecting)
        return;
    if (scanning && pending)
        pending->cancelScan();
    scanning = false;
    if (pending)
        pending->disconnect(); // e.g. an access point joined in an earlier stage
    pending.reset();
}

void ConnectScreen::destroyPanel(void)
{
    if (connecting)
        return;

    if (scanning && pending)
        pending->cancelScan();
    scanning = false;

    // the keyboard is part of the panel, one delete covers both
    lv_obj_t *dead = panel;
    detachPointers();
    fields.clear();
    results.clear();
    endpointField = -1;

    if (dead && lv_obj_is_valid(dead))
        lv_obj_delete(dead);

    destroyPending();
}

void ConnectScreen::close(void)
{
    destroyPanel();
}

void ConnectScreen::tick(void)
{
    if (handoverDone)
        return;

    if (connectJob.running())
        return;

    if (connecting) {
        finishConnect();
        return;
    }

    if (scanning && pending) {
        if (pending->scanRunning())
            return;
        scanning = false;
        std::vector<ScanResult> found = pending->scanResults();
        setFormEnabled(true);
        if (const char *error = pending->scanError()) {
            setStatus(error, true);
        } else {
            setEndpointOptions(found);
            char buf[48];
            snprintf(buf, sizeof(buf), "%d found", static_cast<int>(found.size()));
            setStatus(buf, found.empty());
        }
    }
}

void ConnectScreen::finishConnect(void)
{
    connecting = false;
    std::vector<ScanResult> out = connectJob.takeResults();
    if (cancelRequested)
        out.clear();

    if (connectPanel && lv_obj_is_valid(connectPanel)) {
        lv_obj_delete(connectPanel);
        connectPanel = nullptr;
        connectLabel = nullptr;
    }

    if (!out.empty()) {
        if (stage + 1 < stageTotal) {
            // only the link of this stage is up: continue with the next stage's parameters
            pending->advanceStage();
            stage++;
            ILOG_INFO("connect: %s stage %u up", kind.c_str(), (unsigned)(stage + 1));
            buildForm();
            startStageScan();
            return;
        }

        IClientBase *ready = pending.release();
        handoverDone = true;

        ILOG_INFO("connect: %s connected", kind.c_str());
        lv_obj_t *screen = objects.connect_screen;
        const std::string target = connectTargetText();
        // the picker must be gone before its objects are deleted (ui_tick keeps running)
        sink.requestConnectingScreen(target.c_str());
        detachPointers();
        fields.clear();
        results.clear();
        hint = nullptr;
        if (screen && lv_obj_is_valid(screen))
            lv_obj_delete(screen);

        sink.onClientReady(ready);
        return;
    }

    // keep the panel usable: without a client Scan/Connect would do nothing, so
    // hand out a fresh one and let the user fix the values and retry in place.
    // Drop the old client first - only one transport may exist per process. A later stage
    // keeps its client: the link of the earlier stages belongs to it and would have to be
    // brought up again after a re-creation.
    bool keepClient = pending && stage > 0;
    if (!keepClient) {
        if (pending)
            pending->disconnect();
        pending.reset();
        pending.reset(ConnectorFactory::create(kind));
        stageTotal = pending ? pending->stageCount() : 1;
    }
    if (pending) {
        setStatus(cancelRequested ? "Cancelled" : "Connection failed", true);
    } else {
        setStatus("Connector unavailable on this platform", true);
    }
    updateScanButton();
    cancelRequested = false;
    setFormEnabled(true);
}

void ConnectScreen::pickerCallback(lv_event_t *e)
{
    PickerTag *tag = static_cast<PickerTag *>(lv_event_get_user_data(e));
    if (!tag || !tag->self || !tag->info)
        return;

    const char *reason = nullptr;
    if (!ConnectorFactory::isAvailable(tag->info->kind, &reason)) {
        if (tag->self->hint)
            lv_label_set_text(tag->self->hint, reason ? reason : "not available");
        return;
    }
    tag->self->open(tag->info->kind);
}

void ConnectScreen::endpointCallback(lv_event_t *e)
{
    ConnectScreen *self = static_cast<ConnectScreen *>(lv_event_get_user_data(e));
    if (!self)
        return;

    lv_obj_t *target = lv_event_get_target_obj(e);
    if (target != self->endpoint) {
        // not the endpoint chooser: a list with options of its own, so the picked option
        // is the value - applying a scan result here would write unrelated parameters
        for (Field &field : self->fields) {
            if (field.dropdown != target)
                continue;
            char option[48];
            lv_dropdown_get_selected_str(target, option, sizeof(option));
            field.listValue = option;
            return;
        }
        return;
    }

    if (!self->endpoint)
        return;

    uint32_t index = lv_dropdown_get_selected(self->endpoint);
    if (self->endpointField >= 0 && index < self->results.size()) {
        const std::string key = self->fields[self->endpointField].spec.key;
        const std::string *value = findParam(self->results[index].params, key.c_str());
        if (value)
            self->fields[self->endpointField].listValue = *value;
        for (size_t i = 0; i < self->fields.size(); ++i) {
            if (static_cast<int>(i) == self->endpointField)
                continue;
            const std::string *other = findParam(self->results[index].params, self->fields[i].spec.key);
            if (other && self->fields[i].area)
                lv_textarea_set_text(self->fields[i].area, other->c_str());
        }
    } else {
        self->applyEndpoint(index);
    }
}

void ConnectScreen::scanCallback(lv_event_t *e)
{
    ConnectScreen *self = static_cast<ConnectScreen *>(lv_event_get_user_data(e));
    if (!self || !self->pending || self->connecting || self->scanning)
        return;

    self->startStageScan();
}

void ConnectScreen::okCallback(lv_event_t *e)
{
    ConnectScreen *self = static_cast<ConnectScreen *>(lv_event_get_user_data(e));
    if (!self || !self->pending || self->connecting)
        return;
    if (self->scanning) {
        self->setStatus("Wait for the scan to finish", true);
        return;
    }

    NVL entered;
    self->collectParams(entered);

    bool missing = false;
    for (const ParamSpec &spec : self->pending->paramSpec()) {
        if (!spec.required || spec.stage != self->stage)
            continue;
        const std::string *value = findParam(entered, spec.key);
        if (!value || value->empty()) {
            missing = true;
            break;
        }
    }
    if (missing) {
        self->setStatus("Missing required value", true);
        return;
    }

    // a staged connector has already collected the parameters of the earlier stages, and
    // they are not on screen anymore - keep them, otherwise saving would drop them
    for (const auto &entered2 : self->values) {
        if (std::none_of(self->fields.begin(), self->fields.end(), [&](const Field &f) { return entered2.first == f.spec.key; }))
            entered.push_back(entered2);
    }

    if (!self->pending->setParams(entered)) {
        self->setStatus("Invalid parameters", true);
        return;
    }
    self->values = entered;

    bool remember = self->remember && lv_obj_has_state(self->remember, LV_STATE_CHECKED);
    ConnParamsStore::save(self->kind, entered, self->pending->paramSpec(), remember);

    IClientBase *target = self->pending.get();
    self->cancelRequested = false;
    self->connecting = true;
    self->setFormEnabled(false);
    self->hideKeyboard();

    if (self->connectPanel == nullptr && self->panel) {
        // floating child of the panel: ignored by its flex layout, deleted with the panel.
        // kept as a strip at the bottom so the entered values stay visible while connecting
        self->connectPanel = lv_obj_create(self->panel);
        lv_obj_set_size(self->connectPanel, LV_PCT(100), 56);
        lv_obj_align(self->connectPanel, LV_ALIGN_BOTTOM_MID, 0, 0);
        lv_obj_add_flag(self->connectPanel, LV_OBJ_FLAG_FLOATING);
        styleSurface(self->connectPanel, COLOR_FIELD, COLOR_ACCENT, 3);
        lv_obj_set_style_radius(self->connectPanel, 12, LV_PART_MAIN);
        lv_obj_remove_flag(self->connectPanel, LV_OBJ_FLAG_SCROLLABLE);
        // the theme's default padding shifts BOTTOM_MID-aligned children up (LVGL aligns
        // inside the padded content box), which put the cancel button on top of the label
        lv_obj_set_style_pad_all(self->connectPanel, 0, LV_PART_MAIN);

        self->connectLabel = lv_label_create(self->connectPanel);
        lv_obj_set_style_text_font(self->connectLabel, &ui_font_montserrat_14, LV_PART_MAIN);
        styleLabel(self->connectLabel);
        lv_obj_align(self->connectLabel, LV_ALIGN_TOP_MID, 0, 4);

        lv_obj_t *cancel = makeButton(self->connectPanel, 70, 22, "Cancel");
        lv_obj_align(cancel, LV_ALIGN_BOTTOM_MID, 0, 0);
        lv_obj_add_event_cb(cancel, connectCancelCallback, LV_EVENT_CLICKED, self);
        lv_obj_move_foreground(self->connectPanel);
    }
    if (self->connectLabel) {
        const char *action = self->pending->stageActionLabel();
        lv_label_set_text(self->connectLabel, (action && *action) ? action : "Connecting ...");
    }

    const bool lastStage = (self->stage + 1 >= self->stageTotal);
    if (!self->connectJob.start(
            [target, lastStage](std::vector<ScanResult> &out, const std::atomic<bool> &cancel) {
                target->init();
                if (cancel)
                    return;
                if (!target->connect())
                    return;
                // connect() may only start an async attempt (BLE pairing, TCP): on the
                // final stage wait for the link to really come up, so an unreachable
                // endpoint fails out here instead of handing over to a boot screen that
                // retries forever. Intermediate stages (e.g. WiFi association) succeed on
                // connect() alone and are scanned for endpoints afterwards.
                if (lastStage) {
                    for (uint32_t i = 0; i < LINK_WAIT_ITERS; i++) {
                        if (cancel)
                            return;
                        if (target->isConnected()) {
                            out.emplace_back(ScanResult{"connected", NVL{}});
                            return;
                        }
                        connectWait(LINK_POLL_MS);
                    }
                    if (!cancel && target->isConnected())
                        out.emplace_back(ScanResult{"connected", NVL{}});
                    return;
                }
                out.emplace_back(ScanResult{"connected", NVL{}});
            },
            CONNECT_STACK)) {
        self->connecting = false;
        if (self->connectPanel && lv_obj_is_valid(self->connectPanel)) {
            lv_obj_delete(self->connectPanel);
            self->connectPanel = nullptr;
            self->connectLabel = nullptr;
        }
        self->setFormEnabled(true);
        self->setStatus("No worker available", true);
    }
}

void ConnectScreen::connectCancelCallback(lv_event_t *e)
{
    ConnectScreen *self = static_cast<ConnectScreen *>(lv_event_get_user_data(e));
    if (!self || !self->connecting)
        return;
    self->cancelRequested = true;
    self->connectJob.cancel();
    self->setStatus("Cancelling ...", false);
}

void ConnectScreen::cancelButtonCallback(lv_event_t *e)
{
    ConnectScreen *self = static_cast<ConnectScreen *>(lv_event_get_user_data(e));
    if (!self || self->connecting)
        return;
    if (self->stage > 0) {
        self->previousStage();
        return;
    }
    self->destroyPanel();
}

void ConnectScreen::focusCallback(lv_event_t *e)
{
    ConnectScreen *self = static_cast<ConnectScreen *>(lv_event_get_user_data(e));
    lv_obj_t *target = lv_event_get_target_obj(e);
    if (!self || !target)
        return;
    if (self->keyboard == nullptr && self->panel) {
        // last item of the panel column: showing it shrinks the scrollable
        // parameter area instead of covering the Connect button
        self->keyboard = lv_keyboard_create(self->panel);
        // generated keyboard (screens.c) uses 45% of the screen height
        lv_obj_set_size(self->keyboard, LV_PCT(100), LV_PCT(45));
        styleKeyboard(self->keyboard);
        lv_obj_add_event_cb(self->keyboard, keyboardCallback, LV_EVENT_READY, self);
        lv_obj_add_event_cb(self->keyboard, keyboardCallback, LV_EVENT_CANCEL, self);
    }
    self->showKeyboardFor(target);
}

void ConnectScreen::keyboardCallback(lv_event_t *e)
{
    ConnectScreen *self = static_cast<ConnectScreen *>(lv_event_get_user_data(e));
    if (!self)
        return;
    self->hideKeyboard();
    lv_obj_t *target = lv_event_get_target_obj(e);
    if (target)
        lv_keyboard_set_textarea(target, nullptr);
}

#endif