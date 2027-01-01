---
name: add-ui-plugin
description: Implement a new screen (plugin) for the pluggable device-ui view - route, model subjects, GfxPlugin subclass, registration, XML (VIEW_LARGE) and EEZ (VIEW_480x222) layouts, and how to verify it on native-tft, in the live preview and on hardware. Use whenever adding or replacing a screen of PluggableView.
---

# Adding a UI plugin

A plugin is the business logic of one screen (`Route`). It never knows how the screen is drawn: it finds widgets **by name**, reads state from **model subjects** and asks for anything else by emitting an **Intent**. The layout (EEZ generated C or runtime XML) builds the widgets; the `Navigator` creates the screen on first visit and deletes it when the user leaves.

```text
MeshtasticView callbacks --> PluggableView (presenter) --> UIModel subjects / NodeDirectory / ChatStore
                                     ^                                   |
                                     | Intent                            | bind / observe
                                     |                                   v
                                 GfxPlugin  <-- attach(screen, group) -- Navigator <-- LayoutProvider (EEZ | XML)
```

Only `VIEW_480x222` (EEZ) and `VIEW_LARGE` (XML) use this framework (`MUI_PLUGGABLE`, see `include/graphics/layout/LayoutConfig.h`). `TFTView_320x240` is a separate, monolithic view - do not touch it for plugin work.

## Key files

| What | Where |
| --- | --- |
| Routes, Intents | `include/graphics/plugin/Intent.h`; ids/titles in `source/graphics/layout/LayoutProvider.cpp` (`routeId`, `routeTitle`) |
| Plugin base | `include/graphics/plugin/GfxPlugin.h`, `source/graphics/plugins/GfxPlugin.cpp` |
| Screen stack | `include/graphics/plugin/Navigator.h` |
| Reference plugins | `BasicPlugins.{h,cpp}` (Menu, Clock, Groups, Screen), `DashboardPlugin` (card dashboard: chart, QR, overlay), `NodesPlugin` (virtualized list, details pane, popup menus and dialogs), `MessagesPlugin` (collection + input), `MapPlugin` (`keepAlive`; tiles by `MapPanel`, objects placed with `MapPanel::project()`, drag with `panBy()` since LVGL scrolls one axis only) |
| Models | `include/graphics/model/` - `UIModel` (named scalar subjects), `NodeDirectory` (with local display names), `NodeListQuery` (sort/filter), `ChatStore`, `TraceRouteModel`, `WaypointDirectory`, `MapFilter`, `MapSettings`, `Subjects.h` (`StringSubject`, `ChangePublisher`) |
| Presenter | `source/graphics/TFT/PluggableView.cpp` - `createPlugins()`, `onIntent()`, all `MeshtasticView` overrides |
| Layouts | `source/graphics/layout/XmlLayout.cpp` + `layouts/large/*.xml`; `source/graphics/layout/EezLayout.cpp` + `generated/ui_480x222/` |
| Generators | `tools/gen_ui_bundle.py` (XML+SVG -> `generated/ui_large/ui_bundle.c`), `tools/eez_names.py` (EEZ widget names); both run from `extra_script.py` |
| Live preview | `.lvgl-live-preview.json`, `preview/large_preview.cpp` |

## 1. Route

- **Existing placeholder route** (Music, Statistics, Tools, Apps, Settings are `ScreenPlugin` placeholders): skip to step 2 and replace the `ScreenPlugin(Route::X)` entry in step 4.
- **New route**: add it to `enum class Route` *before* `Count` (the Navigator's plugin table is sized by `Route::Count`), add a `case` to `routeId()` (lower-case, becomes the XML component `screen_<id>` and menu slot `menu_<id>`) and to `routeTitle()` (wrap in `_()` for i18n). To reach it from the main menu, append the route to `menuRoutes[]` and a `"menu_<id>|<eez_button_name>"` entry to `menuSlots[]` in `BasicPlugins.cpp` *before* the trailing `"menu_label"` (a `static_assert` checks the count), then add a tile to the layouts (step 5).

## 2. State: model first

Decide what the screen shows and put it in the model. The plugin must be able to rebuild every widget from the model, because its screen is deleted on leave.

- **Scalar values** (text, counters, flags): add a member to `UIModel` - `StringSubject name{capacity};` for preformatted text, or an `lv_subject_t *` created in `UIModel::init()` for ints. Register it in `UIModel::forEachSubject()` under a stable snake_case name; XML binds to that name (`bind_text="name"`). Format text in the presenter, not in the plugin or the XML, so every layout shows the same string.
- **Collections**: use or write a store like `NodeDirectory`/`ChatStore` - plain C++ containers plus a `ChangePublisher`. Publish *after* mutating (`publisher.publish(Kind::Added|Updated|Removed|Status|Cleared, key, index)`). No LVGL types in a store.
- **Feed it**: write the model in the matching `PluggableView` override (`update*Config`, `addNode`, `newMessage`, `packetReceived`, the 1 s/10 s/60 s ticks in `task_handler`, ...). Add a new `MeshtasticView` virtual only if the data does not arrive yet.
- LVGL 9.6 subject API: `lv_subject_create(type)` + `lv_subject_set_*`. String subjects need caller-owned buffers - use `StringSubject`, which owns them and ignores unchanged text.

## 3. The plugin class

Header in `include/graphics/plugin/`, source in `source/graphics/plugins/`. Pattern (see `NodesPlugin.cpp`):

```cpp
class FooPlugin : public GfxPlugin {
  public:
    explicit FooPlugin(FooStore &store) : GfxPlugin(Route::Foo, "Foo"), store(store) {}
    void setArgs(uint32_t a0, uint32_t a1) override;      // optional, from Intent::navigate(route, a0, a1)
  protected:
    const char *const *slotNames(size_t &count) const override;
    void onAttach(void) override;
    void onDetach(void) override;
  private:
    FooStore &store;
    std::unordered_map<uint32_t, lv_obj_t *> rows;         // widget cache, cleared in onDetach
};

enum class FooSlot : size_t { Back = 0, Title, List, Count };
static const char *const fooSlots[] = {"back_button|top_foo_back_button", "title_label|top_foo_label", "foo_panel"};
static_assert(sizeof(fooSlots) / sizeof(fooSlots[0]) == static_cast<size_t>(FooSlot::Count), "slot table");

void FooPlugin::onAttach(void)
{
    onActivate(slot(FooSlot::Back), Intent::back());
    bindText(slot(FooSlot::Title), model->fooText.subject());
    store.forEach([this](const FooItem &i) { addRow(i); });               // initial content
    observe(store.changes(), [this](const ModelChange &c) { /* add/update/remove one row */ });
}
```

Rules:

- **Slots**: one enum, one name table, one `static_assert`. A name may list alternatives, `"xml_name|eez_name"`; each is resolved with `lv_obj_find_by_name()` *inside the plugin's own screen*. Every slot can be `nullptr`: `onActivate` and `bindText` are null-safe, your own code must check.
- **Out**: only `emit()`/`onActivate()` with an `Intent` (`navigate`, `back`, `openChat`, `sendText`, `toggle(route, id)`, `shutdown`). Never call the Navigator, the controller or another plugin. A new `Intent::Kind` needs a `case` in `PluggableView::onIntent()` and in `PreviewApp::onIntent()`.
- **Activation** is `GfxPlugin::ActivateEvent` (`LV_EVENT_CLICKED`) for touch, mouse, encoder and keypad alike. Do not add per-platform `PRESSED`/`CLICKED` defines.
- **In**:
  - Labels: `bindText(label, subject, fmt)`.
  - Other widget properties: `lv_subject_add_observer_obj(subject, cb, widget, nullptr)`, released with the widget.
  - Collections: `observe(publisher, fn)`. It skips the replay LVGL sends to a new observer, so never put a raw observer on a `ChangePublisher`.
- **Dynamic widgets** (rows, entries):
  - Create them with `GroupScope scope(group); lv_obj_t *w = layout->createWidget("<component>", parent);`, then fill the children via `lv_obj_find_by_name(w, "<child>")`. `GroupScope` puts the new focusable widgets into this screen's input group.
  - Reuse the standard components where they fit; they are documented in `LayoutProvider.h`:
    - `node_entry`: `short_name`, `long_name`
    - `chat_entry`: `chat_id`, `chat_name`
    - `message_container`: no children
    - `sent_message` / `received_message`: `time_label`, `text_label`
  - Components a layout may leave out (check `layout->hasWidget()`), listed in `LayoutProvider.h`: `message_separator`, `reaction_chip`, `tapback_menu`, `virtual_keyboard`.
  - A new component needs an entry in every layout (step 5).
- **Long lists** (hundreds of entries): don't create a widget per entry. Use `VirtualList` (`include/graphics/plugin/VirtualList.h`): give it the panel, a row factory and a bind function, then the keys in display order; rows are equally high and recycled.
- **Lifetime**: `onDetach()` clears every cached `lv_obj_t *`; the widgets are already being deleted. Keep no state in widgets (`user_data`, label text read back), because it is gone after the next visit. `keepAlive()` returning true is for expensive screens only (MapPlugin).
- **Focus**: override `defaultFocus()` if the first focusable slot is the wrong one (encoder/keypad devices).
- **Visibility**: use `lv_obj_set_hidden(obj, bool)`; `lv_obj_add_flag`/`remove_flag`/`set_flag` are deprecated in LVGL 9.6.

## 4. Register

- `PluggableView::createPlugins()`: add `plugins.emplace_back(new FooPlugin(...));` and remove the `ScreenPlugin(Route::Foo)` placeholder if there was one. The loop below it sets the context and registers the plugin with the Navigator.
- To run the plugin in the live preview, add it to `PreviewApp::start()` in `preview/large_preview.cpp` and add its `.cpp` to `dependencies` in `.lvgl-live-preview.json`. Keep heavy dependencies (input drivers, storage, map) out of plugins built for the preview.
- The menu enables a tile only if `navigator.canShow(route)` is true, i.e. the plugin is registered **and** the layout supports the route.

## 5. Layouts

### XML (`VIEW_LARGE`, `layouts/large/`)

- **Sizes.** Design for 1024×600 in plain pixels. On smaller displays `XmlLayout` scales pixel attributes, fonts, icons, images and the theme DPI by `min(w/1024, h/600)` (800×480: 0.78; `LayoutScale.h`). Write sizes as literal values on the attribute (not via a custom const); a prop default is only scaled if the prop is named `*_width`/`*_height`. Leave a few pixels of slack around text, and check new screens at 800×480 as well.
- **Screens.** A screen is a component named `screen_<routeId>.xml`. Without one, the route falls back to `screen_generic` (title, back, "Coming soon").
  - Start the root like the existing screens: `<component><view extends="lv_obj" width="100%" height="100%" flex_flow="column" scrollable="false"><style name="screen"/><status_bar title="Foo"/> ...`.
  - `status_bar` already provides `back_button` and `title_label`.
- **Names.** Give every widget a plugin uses `name="<slot name>"`. For component instances, put the name on the instance tag (`<menu_tile name="menu_foo" .../>`).
- **Binding.** Bind directly with `bind_text="<UIModel subject name>"`, plus `bind_text-fmt="%d ..."` for ints.
- **Colour constants**: one per `ColorPalette` role, e.g. `#ground #surface #raised #selected #text #text_secondary #text_muted #accent #accent_tint #on_accent #focus #signal_good #danger` (full list in the `globals.xml` header). Never write a literal colour in a layout; see section 6.
- **Metric constants** (from `LayoutMetrics`): `#pad #gap #radius #status_h`.
- **Fonts:** `font_small font_normal font_large font_huge font_display` (TrueType sizes from `LayoutMetrics`, bitmap fallback; both draw emojis through the monochrome emoji font `generated/ui_large/ui_font_emoji_20.c`).
- **Clock fonts:** digital 7-segment `font_bar_clock` (status bar), `font_dash_clock[_seconds]` and the screen-filling `font_clock[_seconds]` (with `#clock_spacing`) from `DSEG7Classic-Bold.ttf`, digits and `:` only by design; without the file they fall back to the fonts above.
- **Colour emoji images:** the tapbacks are `tapback_<name>` (40 px) and `tapback_<name>_small` (22 px), rendered at boot from `assets/emoji_u*_2d.svg` (`XmlLayout::registerTapbacks()`); plugins get them with `layout->image()`. LVGL ignores `clipPath`, `gradientTransform` and `opacity` on shapes (use `fill-opacity`), so prepare new artwork accordingly and compare the result with the original.
- **Cards.** `dash_card` (focusable, `lv_button`) and `dash_panel` (read-only) with `card_header title icon` (children go to the right end), `info_row title value=<subject>` and `status_dot subject=<int 0/1/2>`. Containers inside a card need `clickable="false" scrollable="false"`, or they swallow the card's click.
- **Shared styles** in `globals.xml`: `screen`, `bar`, `tile`, `tile_pressed`, `tile_focused`, `tile_disabled`, `tile_checked`, `icon`, `icon_dim`, `plain`, `flat_button`, `row`. Apply state variants with `selector="pressed|focus_key|disabled|checked"`.
- **Transparent containers** take `<style name="plain"/>`, not inline `style_bg_opa="0"`: LVGL's default theme gives every `lv_obj` its own text colour, and `plain` restates `#text` so the palette switch reaches the children.
- **Icons.** Write `src="svg:<asset>@<px>"`, where `assets/<asset>.svg` must exist.
  - Icons are rasterised once to recolourable A8 bitmaps, so colour comes from `style_image_recolor` (the `icon`/`icon_dim` styles), not from the SVG.
  - Colours are written `0xRRGGBB` or `#RRGGBB`; `#name` alone is a constant.
- **Dynamic components.** A new one gets its own `<name>.xml` whose root is the widget (e.g. `extends="lv_button"`) and whose children carry the standard child names.
- **Menu tile** for a new route: `<menu_tile name="menu_<id>" icon="svg:<asset>@96" title="..."/>` in `screen_menu.xml`. The grid is 6×2 at 1024×600; a 13th tile wraps.
- **Bundle.** The build regenerates `generated/ui_large/ui_bundle.c`, embedding only SVGs referenced as `svg:` tokens, the `emoji_u*.svg` files and the boot background `assets/boot-bg-1024x600.png`. A missing file fails the build.
- **Boot screen.** `screen_boot.xml` keeps one fixed look in every colour scheme, so it uses the literal brand green. `svg:<asset>@<n>%` sizes an image to n % of the display width.
- **Flat SVGs.** The SVG renderer recurses once per `<g>` level (~500 bytes of stack each) on the calling task, so flatten downloaded icons before adding them: `npx svgo` with the `collapseGroups` and `removeEmptyContainers` plugins.
- **Registration order.** helix-xml registries (fonts, images, constants) are first-wins; `XmlLayout::init()` registers everything once at boot.

### EEZ (`VIEW_480x222`, `generated/ui_480x222/`)

- Add the screen in the EEZ Studio project (`studio/480x222`, local only), export it, then run `python3 tools/eez_names.py generated/ui_480x222`. The build also reruns it when `screens.c` is newer than `eez_names.c`. Widget names are the EEZ object names; put them as the alternative in your slot table.
- Add `{Route::Foo, create_screen_foo, SCREEN_ID_FOO, &objects.foo}` to `screens[]` in `EezLayout.cpp`. A new dynamic component needs a `widgets[]` entry that maps it to an EEZ user widget and renames its children to the standard names.
- Never hand-edit `generated/`, and never read `objects.*` from a plugin.

## 6. Colours

There are two palette-independent sources of colour, and both come from the single role list `MUI_COLOR_ROLES` in `include/graphics/layout/ColorPalette.h`:

- **In code:** `colors::<role>()`, e.g. `lv_obj_set_style_bg_color(obj, colors::raised(), 0)`. These are functions rather than `constexpr` constants, because the palette changes at runtime. Never write `lv_color_hex(0x...)` in a plugin.
- **In XML:** `#<role>`.

Palettes are Dark (the default; client.meshtastic.org `--mt-*` tokens), Light, and Red (night vision). The `Scheme` values equal `meshtastic_Theme`, so the choice persists in `uiConfig.theme`.

**Switching.** `Intent::setColorScheme(s)` → `PluggableView::applyColorScheme`. This:
- sets `UIModel::colorScheme`;
- calls `layout->applyPalette()`, which in `XmlLayout` replaces the consts, re-inits the LVGL default theme and re-resolves style tokens on live screens;
- saves the UI config.

**Requirements:**
- A plugin that sets colours in code must observe `model->colorScheme` and re-apply them. Screens created later pick up the new palette automatically.
- A new role goes into `MUI_COLOR_ROLES` and needs a value in **all** palettes in `ColorPalette.cpp`.
- EEZ layouts have their colours baked in at export, so `applyPalette` is a no-op there.
- Styles for the `checked`/`pressed` states must set `text_color` explicitly: the LVGL default theme otherwise forces white text, which is invisible on Light.

## 7. Verify

Build and look at it, in this order. Builds happen in the consuming firmware checkout, where device-ui and helix-xml are `symlink://` lib_deps in `[device-ui_base]`.

1. **native-tft** (`VIEW_LARGE`, X11 at 1024×600 per `/etc/meshtasticd/config.yaml`):
   - Build with `pio run -e native-tft`.
   - Start `Xvfb :99 -screen 0 1280x800x24`, then run with a throw-away filesystem so the developer's node state is untouched: `DISPLAY=:99 .pio/build/native-tft/meshtasticd -c /etc/meshtasticd/config.yaml -s -d /tmp/mt-ui`. If the loader can't find libulfius/orcania, add their install directory (e.g. `/usr/local/lib64`) to `LD_LIBRARY_PATH`.
   - Screenshot with `import -window root -crop 1024x600+0+0 shot.png`.
   - Click with a *held* press, because LVGL misses a press and release that arrive within one poll: `xdotool mousemove X Y; sleep .2; xdotool mousedown 1; sleep .25; xdotool mouseup 1`.
   - Expect `XmlLayout: N components, ... icons` at start, and `Navigator: created <routeId> (k focusable)` on every visit. Seeing it again on a second visit confirms the screen was destroyed.
   - `Navigator: layout xml cannot create route` means a broken XML component; check its tags and attributes.
2. **Live preview**: open `preview/large_preview.cpp` and run "LVGL: Start Live Preview". This needs the local lvgl-live-preview build with `lvConf`/`watch`/`embedFiles`. Saving an XML or SVG file hot-reloads. The preview's LVGL heap is set by `lvConf.LV_MEM_SIZE`; the extension's 256 KB default is too small.
3. **EEZ target**, if the plugin also targets it: `pio run -e tlora-pager-tft`.
4. **Hardware** (ThinkNode MX, `VIEW_LARGE`): build with `pio run -e ELECROW-ThinkNode-MX`, then flash the app only: `esptool --baud 921600 --port /dev/ttyUSB0 write-flash 0x10000 .pio/build/ELECROW-ThinkNode-MX/firmware-ELECROW-ThinkNode-MX-<version>.bin`. Read the boot log at 115200 baud and look for the same `XmlLayout`/`Navigator` lines.

Do not write the LittleFS image (`buildfs` + `write-flash 0xe90000 ...littlefs-*.bin`) without asking: it replaces the device's config and NodeDB. The TrueType fonts (`MontserratZ-Medium.ttf`, `DSEG7Classic-Bold.ttf`) are looked up in `/littlefs/fonts/` and `/sdcard/fonts/` on the device, and in `~/.portduino/default/fonts/` on native.

## Pitfalls

- **Name collisions**: device-ui shares one binary with the firmware. `NodeStore`/`NodeRecord` exist in device-ui (`graphics/common/NodeStore.h`) and `NodeEntry` in the firmware (`src/modules/CannedMessageModule.h`). A duplicate struct name is an ODR violation that only shows up as `-Wodr`. Grep both repositories before naming types.
- **Archive linking**: device-ui is a `libArchive`, and a symbol that is only referenced weakly is never pulled in. Reference generated tables strongly (see `BundleAssets.cpp`).
- **EEZ headers in shared code**: `ui.h`, `screens.h`, `images.h` and `fonts.h` don't exist for `VIEW_LARGE`. Guard them with `__has_include`, as `MapPanel.cpp` does.
- **Config**:
  - `LV_USE_OBJ_NAME` (name lookup) is switched on in `include/lv_conf.h` by the `VIEW_*` define, and for `VIEW_LARGE` so are XML, SVG, ThorVG and Tiny TTF.
  - Never include `lv_conf.h` directly; include `lvgl.h`. A direct include skips the RTOS block and breaks the ThorVG stack check.
- **ESP32 toolchains**: LVGL 9.6's ThorVG needs `<string.h>`, which `lv_conf.h` adds. Keep that block.
- **Long text**: `StringSubject` capacity truncates silently; size it for the longest translation.
- **Formatting**: device-ui's style is `.trunk/configs/.clang-format` (4 spaces, 130 columns). A bare `clang-format` without `--style=file:.trunk/configs/.clang-format` falls back to LLVM style and rewraps comments at 80 columns.
