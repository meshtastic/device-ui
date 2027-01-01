#pragma once

#include "graphics/layout/AssetSource.h"
#include "graphics/layout/LayoutProvider.h"
#include <string>
#include <vector>

class TtfFontProvider;

/**
 * Declarative layout: XML components (helix-xml) loaded at runtime from an AssetSource.
 *
 * - Every XML file in <dir> becomes a component named after the file; "globals.xml" is loaded first.
 * - Screens are components named "screen_<route>"; routes without one use "screen_generic" with a `title` prop.
 *   "screen_boot" is the boot screen.
 * - The files are designed for 1024x600. On smaller displays their pixel sizes, the fonts, icons, images and
 *   LVGL's theme are scaled down by one factor at load time (LayoutScale.h).
 * - Image names of the form "svg:<asset>@<px>" are rasterised from "assets/<asset>.svg" at <px> as recolourable
 *   A8 icons (SvgIconCache) and registered under that name; "svg:<asset>@<n>%" makes it n % of the display width.
 * - The boot screen's "boot_background" image shows assets/boot-bg-1024x600.png, decoded on creation and freed
 *   with it; its text fonts font_boot_url/version are sized by the display width.
 * - Colour roles of the active ColorPalette (#ground, #accent, ...) and LayoutMetrics (#pad, #gap, #radius,
 *   #status_h) are registered as consts, fonts as font_small/normal/large/huge/display
 *   (TrueType from the first readable `fontFiles` entry, else the built-in bitmap fonts, both with the
 *   monochrome emoji font as fallback), the colour tapback images (from assets/emoji_u*.svg) as
 *   tapback_<name>[_small], and all model subjects under their UIModel names.
 * - The digital clock fonts font_clock[_seconds] (clock screen, sized to the display),
 *   font_dash_clock[_seconds] and font_bar_clock (status bar) come from the first readable
 *   `clockFontFiles` entry, else the fonts above. #clock_spacing is the letter spacing of font_clock.
 */
class XmlLayout : public LayoutProvider
{
  public:
    XmlLayout(SizeClass c, AssetSource &assets, const char *xmlDir, std::vector<std::string> fontFiles,
              std::vector<std::string> clockFontFiles);
    ~XmlLayout() override;

    const char *name(void) const override { return "xml"; }
    void init(UIModel &model) override;
    lv_obj_t *createBootScreen(void) override;
    bool supports(Route route) const override;
    lv_obj_t *createScreen(Route route) override;
    lv_obj_t *createWidget(const char *component, lv_obj_t *parent) override;
    bool hasWidget(const char *component) const override;
    const void *image(const char *name) const override;
    const lv_font_t *font(FontRole role) const override;
    void applyPalette(lv_obj_t *const *roots, size_t count) override;

  private:
    void registerMetrics(void);
    void registerPalette(void);
    void applyLvglTheme(void);
    void registerFonts(void);
    void registerClockFonts(void);
    void registerTapbacks(void);
    void registerIcons(const char *xml);
    lv_result_t registerComponent(const char *name, const char *xml);
    bool hasComponent(const char *name) const;

    AssetSource &assets;
    std::string xmlDir;
    std::vector<std::string> fontFiles;
    std::vector<std::string> clockFontFiles;
    TtfFontProvider *ttf = nullptr;
    TtfFontProvider *clockTtf = nullptr;
    char *ttfData = nullptr;
    char *clockTtfData = nullptr;
    const lv_font_t *fonts[4] = {};
    lv_font_t bitmapFonts[4] = {}; // fallbacks without TrueType, extended by the emoji font
    int32_t scale = 1000;          // permille of the 1024x600 design
    bool initialised = false;
};
