#pragma once

#include "lvgl.h"
#include <cstddef>
#include <cstdint>
#include <unordered_map>

/**
 * SvgIconCache - rasterises SVG strings once (e.g. at boot) into lv_draw_buf_t bitmaps.
 *
 * LVGL's SVG image decoder re-runs the vector renderer (ThorVG) on every redraw. Rendering each
 * icon once at the size the active layout needs keeps the resolution independence of SVG while
 * drawing as cheaply as a pre-converted bitmap.
 *
 * Requires LV_USE_SVG, LV_USE_VECTOR_GRAPHIC, LV_USE_THORVG(_INTERNAL) and LV_USE_MATRIX. Without them
 * get() returns nullptr, so callers can fall back to a compiled-in image.
 *
 * The svg pointer is the cache key: pass strings with static storage duration (e.g. constexpr char[]).
 */
class SvgIconCache
{
  public:
    // A8: alpha mask, 1 byte/px, drawn in the widget's image_recolor style colour (monochrome icons).
    // ARGB8888: 4 byte/px, keeps the SVG's own colours (multi-colour icons, logos).
    enum class Format : uint8_t { A8 = 0, ARGB8888 };

    static SvgIconCache &instance(void);

    // Returns an image source for lv_image_set_src(), rendered to fit w x h with preserved aspect ratio.
    const void *get(const char *svg, int32_t w, int32_t h, Format fmt = Format::A8);

    // Render a list of icons up front (boot time) so later get() calls are cache hits.
    void prerender(const char *const *svgs, size_t count, int32_t w, int32_t h, Format fmt = Format::A8);

    // Release all bitmaps (e.g. after a theme or size class change). Widgets must not use them any more.
    void clear(void);

    size_t bytesUsed(void) const { return bytes; }

    // Extracts the SVG design size the same way LVGL does: width/height attributes, else the viewBox size.
    static bool designSize(const char *svg, float &width, float &height);

  private:
    SvgIconCache() = default;
    SvgIconCache(const SvgIconCache &) = delete;
    SvgIconCache &operator=(const SvgIconCache &) = delete;

    static lv_draw_buf_t *render(const char *svg, int32_t w, int32_t h, Format fmt);

    struct Key {
        const char *svg;
        int32_t w;
        int32_t h;
        Format fmt;
        bool operator==(const Key &o) const { return svg == o.svg && w == o.w && h == o.h && fmt == o.fmt; }
    };
    struct KeyHash {
        size_t operator()(const Key &k) const
        {
            size_t hash = reinterpret_cast<size_t>(k.svg);
            hash ^= (static_cast<size_t>(k.w) << 1) ^ (static_cast<size_t>(k.h) << 17) ^ (static_cast<size_t>(k.fmt) << 29);
            return hash;
        }
    };

    std::unordered_map<Key, lv_draw_buf_t *, KeyHash> cache;
    size_t bytes = 0;
};
