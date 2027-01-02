// Pins the factory-relative screen rotation mapping used by LGFXDriver::setOrientation.
//
// Regression guarded: PR #518 originally mapped Portrait/Landscape to absolute LovyanGFX
// rotations 0/1, which is only correct for panels with offset_rotation == 0 and native
// portrait geometry (e.g. CrowPanel Adv 3.5). Boards such as the T-Deck (offset_rotation 1,
// factory 320x240 landscape) rendered the wrong aspect — "Portrait" stayed landscape and
// "Landscape" came out rotated 180 degrees. The mapping below is derived from the panel
// config instead, so every Panel_LCD-class board gets the correct aspect at both settings.
//
// The property sweep reproduces LovyanGFX Panel_LCD::setRotation semantics (axes swap iff
// ((r + offset_rotation) & 3) is odd) and asserts the requested aspect is achieved for
// every offset value found in include/graphics/LGFX, that mirror rotations 4..7 are never
// produced, and that square/zero panels report unsupported.

#include "graphics/driver/ScreenRotation.h"
#include <doctest.h>

namespace
{
// Logical panel size at LovyanGFX rotation r. The mirror bit (4..7) does not affect
// aspect, so only the quarter-turn component ((r + offset) & 3) is simulated.
void logicalSize(uint8_t r, uint16_t panelWidth, uint16_t panelHeight, uint8_t offsetRotation, uint16_t &w,
                 uint16_t &h)
{
    const bool swap = (((r + offsetRotation) & 3) & 1) != 0;
    w = swap ? panelHeight : panelWidth;
    h = swap ? panelWidth : panelHeight;
}
} // namespace

TEST_CASE("screenRotationFor: concrete board geometries")
{
    SUBCASE("CrowPanel Adv 3.5: ILI9488 320x480 native portrait, offset 0 -> factory portrait")
    {
        CHECK(screenRotationFor(false, 320, 480, 0) == 0);
        CHECK(screenRotationFor(true, 320, 480, 0) == 1);
    }
    SUBCASE("T-Deck: ST7789 240x320 native, offset 1 -> factory 320x240 landscape")
    {
        CHECK(screenRotationFor(true, 240, 320, 1) == 0);
        CHECK(screenRotationFor(false, 240, 320, 1) == 1);
    }
    SUBCASE("offset 2 (T-Watch S3 style): even offset, no swap at r=0 -> factory portrait")
    {
        CHECK(screenRotationFor(false, 240, 320, 2) == 0);
        CHECK(screenRotationFor(true, 240, 320, 2) == 1);
    }
    SUBCASE("offset 3: odd offset, swapped at r=0")
    {
        CHECK(screenRotationFor(true, 240, 320, 3) == 0);
        CHECK(screenRotationFor(false, 240, 320, 3) == 1);
    }
    SUBCASE("offset 6 (UNPHONE style): mirror bit set, quarter-turn component 2")
    {
        CHECK(screenRotationFor(false, 240, 320, 6) == 0);
        CHECK(screenRotationFor(true, 240, 320, 6) == 1);
    }
    SUBCASE("native landscape panel, offset 0")
    {
        CHECK(screenRotationFor(true, 480, 320, 0) == 0);
        CHECK(screenRotationFor(false, 480, 320, 0) == 1);
    }
}

TEST_CASE("screenRotationFor: unsupported panels")
{
    SUBCASE("square panels cannot change aspect")
    {
        CHECK(screenRotationFor(true, 360, 360, 0) == UINT8_MAX);
        CHECK(screenRotationFor(false, 480, 480, 1) == UINT8_MAX);
        CHECK(screenRotationFor(true, 240, 240, 3) == UINT8_MAX);
    }
    SUBCASE("zero dimensions")
    {
        CHECK(screenRotationFor(true, 0, 320, 0) == UINT8_MAX);
        CHECK(screenRotationFor(false, 320, 0, 0) == UINT8_MAX);
    }
}

TEST_CASE("screenRotationFor: aspect property over the in-tree offset inventory")
{
    // Offsets observed in include/graphics/LGFX: 0, 1, 2, 3, 4, 6 (plus LGFX_GENERIC taking
    // LGFX_ROTATION). Mirror-bit variants 5 and 7 are included for completeness.
    const uint8_t offsets[] = {0, 1, 2, 3, 4, 5, 6, 7};
    const uint16_t dims[][2] = {
        {320, 480}, {480, 320}, {240, 320}, {320, 240}, {135, 240}, {800, 480}, {360, 360},
    };
    for (const uint8_t offset : offsets) {
        for (const auto &d : dims) {
            const uint16_t pw = d[0];
            const uint16_t ph = d[1];
            for (const bool wantLandscape : {false, true}) {
                INFO("offset=" << (int)offset << " panel=" << pw << "x" << ph << " wantLandscape=" << wantLandscape);
                const uint8_t r = screenRotationFor(wantLandscape, pw, ph, offset);
                if (pw == ph) {
                    CHECK(r == UINT8_MAX);
                    continue;
                }
                const bool quarterTurn = (r == 0) || (r == 1);
                REQUIRE(quarterTurn); // never mirror rotations 4..7
                uint16_t w, h;
                logicalSize(r, pw, ph, offset, w, h);
                CHECK((w > h) == wantLandscape); // requested aspect achieved
            }
        }
    }
}