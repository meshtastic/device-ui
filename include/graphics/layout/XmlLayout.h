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
 * - Image names of the form "svg:<asset>@<px>" are rasterised from "assets/<asset>.svg" at <px> as recolourable
 *   A8 icons (SvgIconCache) and registered under that name.
 * - Colour roles of the active ColorPalette (#ground, #accent, ...) and LayoutMetrics (#pad, #gap, #radius,
 *   #status_h) are registered as consts, fonts as font_small/normal/large/huge/display
 *   (TrueType from the first readable `fontFiles` entry, else the built-in bitmap fonts, both with the
 *   monochrome emoji font as fallback), the colour tapback images as tapback_<name>[_small], and all model
 *   subjects under their UIModel names.
 */
class XmlLayout : public LayoutProvider
{
  public:
    XmlLayout(SizeClass c, AssetSource &assets, const char *xmlDir, std::vector<std::string> fontFiles);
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
    void registerIcons(const char *xml);
    bool hasComponent(const char *name) const;

    AssetSource &assets;
    std::string xmlDir;
    std::vector<std::string> fontFiles;
    TtfFontProvider *ttf = nullptr;
    char *ttfData = nullptr;
    const lv_font_t *fonts[4] = {};
    lv_font_t bitmapFonts[4] = {}; // fallbacks without TrueType, extended by the emoji font
    bool initialised = false;
};
