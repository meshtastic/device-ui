#pragma once

#include "lvgl.h"
#include <cstddef>
#include <cstdint>
#include <map>

/**
 * TtfFontProvider - scalable fonts from one TrueType blob via LVGL's Tiny TTF engine (LV_USE_TINY_TTF).
 *
 * Intended for large displays where a set of pre-converted bitmap fonts per size would cost more flash
 * than a single TTF. Each pixel size gets its own lv_font_t with its own glyph cache; the TTF data is
 * shared and not copied, so it must outlive the provider (e.g. a const array in flash, or a buffer
 * loaded from SD into PSRAM).
 *
 * Without LV_USE_TINY_TTF, get() returns the fallback font so layouts keep working.
 */
class TtfFontProvider
{
  public:
    // cacheGlyphs: rendered-glyph cache entries per font size; larger = fewer re-rasterisations, more RAM.
    // fallback: font used for glyphs missing in the TTF, e.g. a bitmap font carrying LV_SYMBOL_* icons.
    TtfFontProvider(const void *ttfData, size_t ttfSize, size_t cacheGlyphs = 256, const lv_font_t *fallback = nullptr);
    ~TtfFontProvider();

    TtfFontProvider(const TtfFontProvider &) = delete;
    TtfFontProvider &operator=(const TtfFontProvider &) = delete;

    // font for the given line height in px; created on first request and kept until clear()
    const lv_font_t *get(int32_t px);

    // destroy all created sizes; widgets must not reference them any more
    void clear(void);

  private:
    const void *data;
    size_t size;
    size_t cacheGlyphs;
    const lv_font_t *fallback;
    std::map<int32_t, lv_font_t *> fonts;
};
