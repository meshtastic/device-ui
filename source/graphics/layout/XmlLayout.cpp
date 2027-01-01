#include "graphics/layout/XmlLayout.h"

#if defined(MUI_XML_LAYOUT)

#include "graphics/common/SvgIconCache.h"
#include "graphics/common/TtfFontProvider.h"
#include "graphics/layout/ColorPalette.h"
#include "graphics/layout/LayoutScale.h"
#include "graphics/model/UIModel.h"
#include "helix_xml.h"
#include "lvgl_private.h" // lv_image_decoder_dsc_t, lv_image_cache_drop()
#include "util/ILog.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

LV_FONT_DECLARE(ui_font_montserrat_12)
LV_FONT_DECLARE(ui_font_montserrat_16)
LV_FONT_DECLARE(ui_font_montserrat_20)
LV_FONT_DECLARE(ui_font_emoji_20)

XmlLayout::XmlLayout(SizeClass c, AssetSource &assets, const char *xmlDir, std::vector<std::string> fontFiles,
                     std::vector<std::string> clockFontFiles)
    : LayoutProvider(c), assets(assets), xmlDir(xmlDir), fontFiles(std::move(fontFiles)),
      clockFontFiles(std::move(clockFontFiles))
{
}

XmlLayout::~XmlLayout()
{
    delete ttf;
    delete clockTtf;
    free(ttfData);
    free(clockTtfData);
}

namespace
{
// provider for the first readable file; `data` keeps the font in memory for it
TtfFontProvider *loadTtf(const std::vector<std::string> &files, char *&data, const lv_font_t *fallback)
{
    for (const std::string &path : files) {
        size_t size = 0;
        data = FileAssets::loadFile(path.c_str(), &size);
        if (data) {
            ILOG_INFO("XmlLayout: TrueType font %s (%u bytes)", path.c_str(), (unsigned)size);
            return new TtfFontProvider(data, size, 256, fallback);
        }
    }
    return nullptr;
}

// bundled by tools/gen_ui_bundle.py
constexpr const char *bootBackground = "assets/boot-bg-1024x600.png";

struct DecodedImage {
    lv_image_dsc_t png;
    lv_image_decoder_dsc_t decoder;
};

// decode once and release with the widget: a full screen bitmap does not fit LVGL's image cache
void showPng(lv_obj_t *img, const char *data, size_t size)
{
    auto *image = new DecodedImage{};
    image->png.header.magic = LV_IMAGE_HEADER_MAGIC;
    image->png.header.cf = LV_COLOR_FORMAT_RAW;
    image->png.data = reinterpret_cast<const uint8_t *>(data);
    image->png.data_size = size;
    lv_image_decoder_args_t args = {};
    args.no_cache = true;
    if (lv_image_decoder_open(&image->decoder, &image->png, &args) != LV_RESULT_OK || !image->decoder.decoded) {
        ILOG_ERROR("XmlLayout: cannot decode PNG");
        delete image;
        return;
    }
    lv_image_set_src(img, image->decoder.decoded);
    // cover the display; inner_align "cover" truncates the scale, which leaves a seam at an edge
    lv_display_t *disp = lv_display_get_default();
    int32_t w = image->decoder.header.w, h = image->decoder.header.h;
    lv_image_set_scale(img, LV_MAX((lv_display_get_horizontal_resolution(disp) * LV_SCALE_NONE + w - 1) / w,
                                   (lv_display_get_vertical_resolution(disp) * LV_SCALE_NONE + h - 1) / h));
    lv_obj_add_event_cb(
        img,
        [](lv_event_t *e) {
            auto *image = static_cast<DecodedImage *>(lv_event_get_user_data(e));
            lv_image_cache_drop(image->decoder.decoded);
            lv_image_decoder_close(&image->decoder);
            delete image;
        },
        LV_EVENT_DELETE, image);
}
} // namespace

void XmlLayout::init(UIModel &model)
{
    if (initialised)
        return;
    initialised = true;
    lv_xml_init();
    lv_display_t *disp = lv_display_get_default();
    scale = layoutScale::permille(lv_display_get_horizontal_resolution(disp), lv_display_get_vertical_resolution(disp));
    tokens = LayoutMetrics::forClass(SizeClass::L).scaled(scale);
    // the default theme derives its paddings and radii from the DPI
    lv_display_set_dpi(disp, layoutScale::apply(lv_display_get_dpi(disp), scale));
    ILOG_INFO("XmlLayout: scale %d/1000", (int)scale);
    registerMetrics();
    registerPalette();
    registerFonts();
    registerTapbacks();
    applyLvglTheme();
    model.forEachSubject([](const char *name, lv_subject_t *subject) { lv_xml_register_subject(NULL, name, subject); });

    std::string globals = xmlDir + "/globals.xml";
    if (const char *xml = assets.read(globals.c_str()))
        registerComponent("globals", xml);
    uint32_t start = lv_tick_get();
    unsigned count = 0;
    assets.list(xmlDir.c_str(), ".xml", [this, &count](const char *path) {
        const char *file = strrchr(path, '/');
        std::string component(file ? file + 1 : path);
        component.resize(component.size() - 4);
        if (component == "globals")
            return;
        const char *xml = assets.read(path);
        if (!xml)
            return;
        if (registerComponent(component.c_str(), xml) == LV_RESULT_OK)
            count++;
        else
            ILOG_ERROR("XmlLayout: component %s failed to register", component.c_str());
    });
    ILOG_INFO("XmlLayout: %u components, %u bytes of icons in %u ms", count, (unsigned)SvgIconCache::instance().bytesUsed(),
              (unsigned)lv_tick_elaps(start));
}

lv_result_t XmlLayout::registerComponent(const char *name, const char *xml)
{
    registerIcons(xml);
    return lv_xml_register_component_from_data(name, layoutScale::applyToXml(xml, scale).c_str());
}

void XmlLayout::registerTapbacks(void)
{
    // colour images of the iOS tapbacks (Noto Emoji): popup button and chip below a message
    static const struct {
        const char *name;
        const char *svg;
    } tapbacks[] = {{"love", "assets/emoji_u2764_2d.svg"},      {"like", "assets/emoji_u1f44d_2d.svg"},
                    {"dislike", "assets/emoji_u1f44e_2d.svg"},  {"laugh", "assets/emoji_u1f602_2d.svg"},
                    {"emphasize", "assets/emoji_u203c_2d.svg"}, {"question", "assets/emoji_u2753_2d.svg"}};
    static const struct {
        const char *suffix;
        int32_t px;
    } sizes[] = {{"", 40}, {"_small", 22}};
    for (const auto &t : tapbacks) {
        const char *svg = assets.read(t.svg);
        for (const auto &s : sizes) {
            int32_t px = layoutScale::apply(s.px, scale);
            const void *img = svg ? SvgIconCache::instance().get(svg, px, px, SvgIconCache::Format::ARGB8888) : nullptr;
            std::string name = std::string("tapback_") + t.name + s.suffix;
            if (img)
                lv_xml_register_image(NULL, name.c_str(), img);
            else
                ILOG_WARN("XmlLayout: image %s not available", name.c_str());
        }
    }
}

void XmlLayout::registerMetrics(void)
{
    char buf[16];
    auto px = [&buf](const char *name, int32_t value) {
        snprintf(buf, sizeof(buf), "%d", (int)value);
        lv_xml_register_const(NULL, name, buf);
    };
    px("pad", tokens.pad);
    px("gap", tokens.gap);
    px("radius", tokens.radius);
    px("status_h", tokens.statusBarH);
}

void XmlLayout::registerPalette(void)
{
    colors::forEachRole(
        [](const char *name, uint32_t rgb, void *) {
            char buf[12];
            snprintf(buf, sizeof(buf), "0x%06x", (unsigned)rgb);
            lv_xml_set_const(NULL, name, buf);
        },
        nullptr);
}

void XmlLayout::applyLvglTheme(void)
{
    // widgets without explicit styles (textarea, dropdown, keyboard, ...) follow LVGL's default theme
    lv_display_t *disp = lv_display_get_default();
    const lv_font_t *f = font(FontRole::Normal);
    lv_theme_t *th = lv_theme_default_init(disp, colors::accent(), colors::accent_hover(), colors::isDark(), f);
    lv_display_set_theme(disp, th);
}

void XmlLayout::applyPalette(lv_obj_t *const *roots, size_t count)
{
    registerPalette();
    applyLvglTheme();
    lv_xml_reapply_style_tokens();
    for (size_t i = 0; i < count; i++)
        lv_xml_reapply_token_styles(roots[i]);
}

void XmlLayout::registerFonts(void)
{
    // emojis and LVGL symbols, which the TrueType font lacks, come from the emoji font and its fallback
    ttf = loadTtf(fontFiles, ttfData, &ui_font_emoji_20);
    const int32_t px[4] = {tokens.fontSmallPx, tokens.fontNormalPx, tokens.fontLargePx, tokens.fontHugePx};
    const lv_font_t *fallback[4] = {&ui_font_montserrat_12, &ui_font_montserrat_16, &ui_font_montserrat_20,
                                    &ui_font_montserrat_20};
    const char *names[4] = {"font_small", "font_normal", "font_large", "font_huge"};
    if (!ttf)
        ILOG_WARN("XmlLayout: no TrueType font found, using bitmap fonts");
    for (int i = 0; i < 4; i++) {
        bitmapFonts[i] = *fallback[i];
        bitmapFonts[i].fallback = &ui_font_emoji_20;
        fonts[i] = ttf ? ttf->get(px[i]) : &bitmapFonts[i];
        lv_xml_register_font(NULL, names[i], fonts[i]);
    }
    lv_xml_register_font(NULL, "font_display", ttf ? ttf->get(tokens.fontDisplayPx) : &ui_font_montserrat_20);
    // the boot screen follows the display width, like its logo, also beyond the design size
    int32_t width = lv_display_get_horizontal_resolution(lv_display_get_default());
    lv_xml_register_font(NULL, "font_boot_url", ttf ? ttf->get(width * 36 / 1024) : &ui_font_montserrat_20);
    lv_xml_register_font(NULL, "font_boot_version", ttf ? ttf->get(width * 24 / 1024) : &ui_font_montserrat_16);
    registerClockFonts();
}

void XmlLayout::registerClockFonts(void)
{
    clockTtf = loadTtf(clockFontFiles, clockTtfData, nullptr);
    if (!clockTtf)
        ILOG_WARN("XmlLayout: no clock font found");

    // "HH:MM" in DSEG7 is 1 em high and, with the letter spacing below, 3.264 em wide: take the full
    // display width, but leave room for the seconds and the timezone on wide displays
    lv_display_t *disp = lv_display_get_default();
    int32_t width = lv_display_get_horizontal_resolution(disp) - 2 * tokens.pad;
    int32_t height = lv_display_get_vertical_resolution(disp);
    int32_t clockPx = LV_MIN(width * 1000 / 3264, height * 55 / 100);

    char spacing[16];
    snprintf(spacing, sizeof(spacing), "%d", (int)(-clockPx / 20));
    lv_xml_register_const(NULL, "clock_spacing", spacing);

    const struct {
        const char *name;
        int32_t px;
    } sizes[] = {{"font_clock", clockPx},
                 {"font_clock_seconds", clockPx / 4},
                 {"font_dash_clock", tokens.fontDisplayPx},
                 {"font_dash_clock_seconds", tokens.fontDisplayPx / 2}};
    for (const auto &s : sizes) {
        const lv_font_t *f = clockTtf ? clockTtf->get(s.px) : nullptr;
        if (!f)
            f = ttf ? ttf->get(s.px) : &bitmapFonts[static_cast<int>(FontRole::Huge)];
        lv_xml_register_font(NULL, s.name, f);
    }
    // DSEG7 digits are 1 em high: fontNormalPx gives about the digit height of font_large
    const lv_font_t *bar = clockTtf ? clockTtf->get(tokens.fontNormalPx) : nullptr;
    lv_xml_register_font(NULL, "font_bar_clock", bar ? bar : font(FontRole::Large));
}

void XmlLayout::registerIcons(const char *xml)
{
    // tokens look like svg:<asset>@<px> (a square icon) or svg:<asset>@<n>% (n % of the display width),
    // terminated by a quote
    for (const char *p = strstr(xml, "svg:"); p; p = strstr(p + 4, "svg:")) {
        const char *at = strchr(p, '@');
        const char *end = strpbrk(p, "\"'");
        if (!at || !end || at > end || end - p > 64)
            continue;
        std::string token(p, end - p);
        std::string asset = "assets/" + std::string(p + 4, at - p - 4) + ".svg";
        const char *svg = assets.read(asset.c_str());
        int32_t w = layoutScale::apply(atoi(at + 1), scale);
        int32_t h = w;
        if (end[-1] == '%') {
            float vw = 0, vh = 0;
            w = lv_display_get_horizontal_resolution(lv_display_get_default()) * atoi(at + 1) / 100;
            h = svg && SvgIconCache::designSize(svg, vw, vh) ? (int32_t)lroundf(w * vh / vw) : 0;
        }
        const void *img = svg && w > 0 && h > 0 ? SvgIconCache::instance().get(svg, w, h) : nullptr;
        if (img)
            lv_xml_register_image(NULL, token.c_str(), img);
        else
            ILOG_WARN("XmlLayout: icon %s not available", token.c_str());
    }
}

bool XmlLayout::hasComponent(const char *name) const
{
    return lv_xml_component_get_scope(name) != nullptr;
}

bool XmlLayout::hasWidget(const char *component) const
{
    return hasComponent(component);
}

lv_obj_t *XmlLayout::createBootScreen(void)
{
    if (!hasComponent("screen_boot"))
        return nullptr;
    auto *screen = static_cast<lv_obj_t *>(lv_xml_create(NULL, "screen_boot", NULL));
    lv_obj_t *background = screen ? lv_obj_find_by_name(screen, "boot_background") : nullptr;
    if (background) {
        size_t size = 0;
        if (const char *png = assets.read(bootBackground, &size))
            showPng(background, png, size);
    }
    return screen;
}

bool XmlLayout::supports(Route route) const
{
    return route != Route::None && route != Route::Power && route != Route::Count;
}

lv_obj_t *XmlLayout::createScreen(Route route)
{
    std::string component = std::string("screen_") + routeId(route);
    if (hasComponent(component.c_str()))
        return static_cast<lv_obj_t *>(lv_xml_create(NULL, component.c_str(), NULL));
    const char *attrs[] = {"title", routeTitle(route), NULL, NULL};
    return static_cast<lv_obj_t *>(lv_xml_create(NULL, "screen_generic", attrs));
}

lv_obj_t *XmlLayout::createWidget(const char *component, lv_obj_t *parent)
{
    if (!hasComponent(component))
        return nullptr;
    return static_cast<lv_obj_t *>(lv_xml_create(parent, component, NULL));
}

const void *XmlLayout::image(const char *name) const
{
    return lv_xml_get_image(NULL, name);
}

const lv_font_t *XmlLayout::font(FontRole role) const
{
    const lv_font_t *f = fonts[static_cast<int>(role)];
    return f ? f : LayoutProvider::font(role);
}

#else

XmlLayout::XmlLayout(SizeClass c, AssetSource &assets, const char *xmlDir, std::vector<std::string> fontFiles,
                     std::vector<std::string> clockFontFiles)
    : LayoutProvider(c), assets(assets), xmlDir(xmlDir), fontFiles(std::move(fontFiles)),
      clockFontFiles(std::move(clockFontFiles))
{
}
XmlLayout::~XmlLayout() {}
void XmlLayout::init(UIModel &) {}
lv_obj_t *XmlLayout::createBootScreen(void)
{
    return nullptr;
}
bool XmlLayout::supports(Route) const
{
    return false;
}
lv_obj_t *XmlLayout::createScreen(Route)
{
    return nullptr;
}
lv_obj_t *XmlLayout::createWidget(const char *, lv_obj_t *)
{
    return nullptr;
}
bool XmlLayout::hasWidget(const char *) const
{
    return false;
}
const void *XmlLayout::image(const char *) const
{
    return nullptr;
}
const lv_font_t *XmlLayout::font(FontRole role) const
{
    return LayoutProvider::font(role);
}
void XmlLayout::applyPalette(lv_obj_t *const *, size_t) {}

#endif
