#include "graphics/common/SvgIconCache.h"
#include "lvgl_private.h" // lv_image_cache_drop()
#include "util/ILog.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

SvgIconCache &SvgIconCache::instance(void)
{
    static SvgIconCache cache;
    return cache;
}

const void *SvgIconCache::get(const char *svg, int32_t w, int32_t h, Format fmt)
{
    if (!svg || w <= 0 || h <= 0)
        return nullptr;

    Key key{svg, w, h, fmt};
    auto it = cache.find(key);
    if (it != cache.end())
        return it->second;

    lv_draw_buf_t *buf = render(svg, w, h, fmt);
    if (!buf)
        return nullptr;
    cache.emplace(key, buf);
    bytes += buf->data_size;
    return buf;
}

void SvgIconCache::prerender(const char *const *svgs, size_t count, int32_t w, int32_t h, Format fmt)
{
    uint32_t start = lv_tick_get();
    for (size_t i = 0; i < count; i++)
        get(svgs[i], w, h, fmt);
    ILOG_DEBUG("SvgIconCache: %u icon(s) %dx%d in %u ms, cache %u bytes", (unsigned)count, (int)w, (int)h,
               (unsigned)lv_tick_elaps(start), (unsigned)bytes);
}

void SvgIconCache::clear(void)
{
    for (auto &it : cache)
        lv_draw_buf_destroy(it.second);
    cache.clear();
    bytes = 0;
}

// Reads a numeric attribute value of the root <svg> tag; only unit-less or "px" values are usable as pixels.
static bool svgAttr(const char *tag, const char *tagEnd, const char *name, float &value)
{
    size_t len = strlen(name);
    for (const char *p = tag; p + len + 2 < tagEnd; p++) {
        if ((p[-1] == ' ' || p[-1] == '\t' || p[-1] == '\n' || p[-1] == '\r') && strncmp(p, name, len) == 0 && p[len] == '=' &&
            (p[len + 1] == '"' || p[len + 1] == '\'')) {
            const char *v = p + len + 2;
            char *end = nullptr;
            value = strtof(v, &end);
            if (end == v || value <= 0.0f)
                return false;
            return *end == '"' || *end == '\'' || strncmp(end, "px", 2) == 0;
        }
    }
    return false;
}

bool SvgIconCache::designSize(const char *svg, float &width, float &height)
{
    const char *tag = strstr(svg, "<svg");
    if (!tag)
        return false;
    const char *tagEnd = strchr(tag, '>');
    if (!tagEnd)
        return false;

    float vb[4] = {};
    bool hasViewBox = false;
    const char *p = strstr(tag, "viewBox=");
    if (p && p < tagEnd) {
        p += strlen("viewBox=") + 1;
        int i = 0;
        for (; i < 4; i++) {
            char *end = nullptr;
            vb[i] = strtof(p, &end);
            if (end == p)
                break;
            p = end;
            while (*p == ' ' || *p == ',')
                p++;
        }
        hasViewBox = (i == 4 && vb[2] > 0.0f && vb[3] > 0.0f);
    }

    bool hasW = svgAttr(tag + 4, tagEnd, "width", width);
    bool hasH = svgAttr(tag + 4, tagEnd, "height", height);
    if (!hasW && hasViewBox)
        width = vb[2];
    if (!hasH && hasViewBox)
        height = vb[3];
    return (hasW || hasViewBox) && (hasH || hasViewBox);
}

lv_draw_buf_t *SvgIconCache::render(const char *svg, int32_t w, int32_t h, Format fmt)
{
#if LV_USE_SVG && LV_USE_VECTOR_GRAPHIC
    float vw = 0, vh = 0;
    if (!designSize(svg, vw, vh)) {
        ILOG_WARN("SvgIconCache: no usable width/height/viewBox in svg");
        return nullptr;
    }

    lv_draw_buf_t *argb = lv_draw_buf_create(w, h, LV_COLOR_FORMAT_ARGB8888, LV_STRIDE_AUTO);
    if (!argb) {
        ILOG_ERROR("SvgIconCache: out of memory for %dx%d icon", (int)w, (int)h);
        return nullptr;
    }
    lv_draw_buf_clear(argb, nullptr);

    // the SVG decoder takes the natural size from the descriptor and draws it through the image transform
    lv_image_dsc_t src{};
    src.header.magic = LV_IMAGE_HEADER_MAGIC;
    src.header.w = (uint32_t)ceilf(vw);
    src.header.h = (uint32_t)ceilf(vh);
    src.data_size = strlen(svg);
    src.data = (const uint8_t *)svg;

    float scale = std::min((float)w / vw, (float)h / vh);
    lv_draw_image_dsc_t dsc;
    lv_draw_image_dsc_init(&dsc);
    dsc.src = &src;
    dsc.scale_x = dsc.scale_y = (int32_t)lroundf(scale * LV_SCALE_NONE);
    dsc.pivot.x = 0;
    dsc.pivot.y = 0;

    lv_area_t area;
    area.x1 = (int32_t)lroundf((w - vw * scale) / 2.0f);
    area.y1 = (int32_t)lroundf((h - vh * scale) / 2.0f);
    area.x2 = area.x1 + (int32_t)src.header.w - 1;
    area.y2 = area.y1 + (int32_t)src.header.h - 1;

    lv_obj_t *canvas = lv_canvas_create(lv_layer_top());
    lv_obj_add_flag(canvas, LV_OBJ_FLAG_HIDDEN);
    lv_canvas_set_draw_buf(canvas, argb);
    lv_obj_set_pos(canvas, 0, 0);
    lv_obj_update_layout(canvas);
    // the custom (vector) image draw path clips against the owning widget's area
    dsc.base.obj = canvas;
    lv_layer_t layer;
    lv_canvas_init_layer(canvas, &layer);
    lv_draw_image(&layer, &dsc, &area);
    lv_canvas_finish_layer(canvas, &layer);
    // LVGL 9.6's canvas destructor passes &draw_buf (not draw_buf) to lv_image_cache_drop(); detach first
    reinterpret_cast<lv_canvas_t *>(canvas)->draw_buf = nullptr;
    lv_obj_delete(canvas);
    // the descriptor lives on this stack frame; its parsed SVG must not stay in the image cache
    lv_image_cache_drop(&src);

    if (fmt == Format::ARGB8888)
        return argb;

    lv_draw_buf_t *a8 = lv_draw_buf_create(w, h, LV_COLOR_FORMAT_A8, LV_STRIDE_AUTO);
    if (a8) {
        for (int32_t y = 0; y < h; y++) {
            const uint8_t *s = argb->data + y * argb->header.stride;
            uint8_t *d = a8->data + y * a8->header.stride;
            for (int32_t x = 0; x < w; x++)
                d[x] = s[x * 4 + 3];
        }
    } else {
        ILOG_ERROR("SvgIconCache: out of memory for %dx%d A8 icon", (int)w, (int)h);
    }
    lv_draw_buf_destroy(argb);
    return a8;
#else
    (void)svg;
    (void)w;
    (void)h;
    (void)fmt;
    return nullptr;
#endif
}
