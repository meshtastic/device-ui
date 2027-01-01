#include "graphics/layout/XmlLayout.h"

#if defined(MUI_XML_LAYOUT)

#include "graphics/common/SvgIconCache.h"
#include "graphics/common/TtfFontProvider.h"
#include "graphics/layout/ColorPalette.h"
#include "graphics/model/UIModel.h"
#include "helix_xml.h"
#include "util/ILog.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

LV_FONT_DECLARE(ui_font_montserrat_12)
LV_FONT_DECLARE(ui_font_montserrat_16)
LV_FONT_DECLARE(ui_font_montserrat_20)
LV_FONT_DECLARE(ui_font_emoji_20)

extern "C" {
struct ui_image_entry_t {
    const char *name;
    const lv_image_dsc_t *image;
};
// tools/gen_tapback_icons.py output (generated/ui_large/ui_image_tapback.c)
extern const ui_image_entry_t ui_tapback_images[];
extern const unsigned int ui_tapback_image_count;
}

XmlLayout::XmlLayout(SizeClass c, AssetSource &assets, const char *xmlDir, std::vector<std::string> fontFiles)
    : LayoutProvider(c), assets(assets), xmlDir(xmlDir), fontFiles(std::move(fontFiles))
{
}

XmlLayout::~XmlLayout()
{
    delete ttf;
    free(ttfData);
}

void XmlLayout::init(UIModel &model)
{
    if (initialised)
        return;
    initialised = true;
    lv_xml_init();
    registerMetrics();
    registerPalette();
    registerFonts();
    for (unsigned i = 0; i < ui_tapback_image_count; i++)
        lv_xml_register_image(NULL, ui_tapback_images[i].name, ui_tapback_images[i].image);
    applyLvglTheme();
    model.forEachSubject([](const char *name, lv_subject_t *subject) { lv_xml_register_subject(NULL, name, subject); });

    std::string globals = xmlDir + "/globals.xml";
    if (const char *xml = assets.read(globals.c_str())) {
        registerIcons(xml);
        lv_xml_register_component_from_data("globals", xml);
    }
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
        registerIcons(xml);
        if (lv_xml_register_component_from_data(component.c_str(), xml) == LV_RESULT_OK)
            count++;
        else
            ILOG_ERROR("XmlLayout: component %s failed to register", component.c_str());
    });
    ILOG_INFO("XmlLayout: %u components, %u bytes of icons in %u ms", count, (unsigned)SvgIconCache::instance().bytesUsed(),
              (unsigned)lv_tick_elaps(start));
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
    for (const std::string &path : fontFiles) {
        size_t size = 0;
        ttfData = FileAssets::loadFile(path.c_str(), &size);
        if (ttfData) {
            ILOG_INFO("XmlLayout: TrueType font %s (%u bytes)", path.c_str(), (unsigned)size);
            // emojis and LVGL symbols, which the TrueType font lacks, come from the emoji font and its fallback
            ttf = new TtfFontProvider(ttfData, size, 256, &ui_font_emoji_20);
            break;
        }
    }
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
}

void XmlLayout::registerIcons(const char *xml)
{
    // tokens look like svg:<asset>@<px>, terminated by a quote
    for (const char *p = strstr(xml, "svg:"); p; p = strstr(p + 4, "svg:")) {
        const char *at = strchr(p, '@');
        const char *end = strpbrk(p, "\"'");
        if (!at || !end || at > end || end - p > 64)
            continue;
        std::string token(p, end - p);
        std::string asset = "assets/" + std::string(p + 4, at - p - 4) + ".svg";
        int32_t size = atoi(at + 1);
        const char *svg = assets.read(asset.c_str());
        const void *img = svg && size > 0 ? SvgIconCache::instance().get(svg, size, size) : nullptr;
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
    return static_cast<lv_obj_t *>(lv_xml_create(NULL, "screen_boot", NULL));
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

XmlLayout::XmlLayout(SizeClass c, AssetSource &assets, const char *xmlDir, std::vector<std::string> fontFiles)
    : LayoutProvider(c), assets(assets), xmlDir(xmlDir), fontFiles(std::move(fontFiles))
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
