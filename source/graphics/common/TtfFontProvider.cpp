#include "graphics/common/TtfFontProvider.h"
#include "util/ILog.h"

TtfFontProvider::TtfFontProvider(const void *ttfData, size_t ttfSize, size_t cacheGlyphs, const lv_font_t *fallback)
    : data(ttfData), size(ttfSize), cacheGlyphs(cacheGlyphs), fallback(fallback)
{
}

TtfFontProvider::~TtfFontProvider()
{
    clear();
}

const lv_font_t *TtfFontProvider::get(int32_t px)
{
#if LV_USE_TINY_TTF
    auto it = fonts.find(px);
    if (it != fonts.end())
        return it->second;

    if (!data || size == 0 || px <= 0)
        return fallback;

    lv_font_t *font = lv_tiny_ttf_create_data_ex(data, size, px, LV_FONT_KERNING_NORMAL, cacheGlyphs);
    if (!font) {
        ILOG_ERROR("TtfFontProvider: cannot create %d px font", (int)px);
        return fallback;
    }
    font->fallback = fallback;
    fonts.emplace(px, font);
    return font;
#else
    (void)px;
    return fallback;
#endif
}

void TtfFontProvider::clear(void)
{
#if LV_USE_TINY_TTF
    for (auto &it : fonts)
        lv_tiny_ttf_destroy(it.second);
#endif
    fonts.clear();
}
