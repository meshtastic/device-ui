#pragma once

#include "graphics/layout/ColorPalette.h"
#include "lvgl.h"
#include <stddef.h>
#include <stdint.h>

#if LV_USE_QRCODE
// lv_qrcode pads what its canvas has beyond whole modules with white, which makes a thick frame:
// size the canvas to the code itself and draw a two module quiet zone as border instead
inline void fitQrCode(lv_obj_t *qr, size_t len, int32_t room)
{
    // byte mode capacity of QR versions 1..13 at error correction level M, which lv_qrcode uses
    static constexpr uint16_t capacity[] = {14, 26, 42, 62, 84, 106, 122, 152, 180, 213, 251, 287, 331};
    int32_t modules = 21;
    for (uint16_t c : capacity) {
        if (len <= c)
            break;
        modules += 4;
    }
    constexpr int32_t quietModules = 2;
    int32_t scale = LV_MAX(room / (modules + 2 * quietModules), 1);
    lv_qrcode_set_size(qr, modules * scale);
    lv_obj_set_style_border_width(qr, quietModules * scale, 0);
}

// scanners want dark on light; night vision keeps the light side red
inline void colorQrCode(lv_obj_t *qr)
{
    bool red = colors::scheme() == colors::Scheme::Red;
    lv_qrcode_set_dark_color(qr, lv_color_black());
    lv_qrcode_set_light_color(qr, red ? colors::accent() : lv_color_white());
    lv_obj_set_style_border_color(qr, red ? colors::accent() : lv_color_white(), 0);
    lv_obj_invalidate(qr);
}
#endif
