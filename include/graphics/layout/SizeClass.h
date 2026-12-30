#pragma once

#include <stdint.h>

/**
 * Size classes group displays by their short side so that one layout serves a
 * whole range of panels. XS: <= 135 px (e.g. 160x80, 240x135), S: <= 240 px
 * (240x320, 320x170, 480x222), M: <= 480 px (320x480, 410x502, 480x480), L: > 480 px (1024x600).
 */
enum class SizeClass : uint8_t { XS = 0, S, M, L };

inline SizeClass classifyDisplay(int32_t width, int32_t height)
{
    int32_t shortSide = width < height ? width : height;
    if (shortSide <= 135)
        return SizeClass::XS;
    if (shortSide <= 240)
        return SizeClass::S;
    if (shortSide <= 480)
        return SizeClass::M;
    return SizeClass::L;
}

inline const char *sizeClassName(SizeClass c)
{
    switch (c) {
    case SizeClass::XS:
        return "XS";
    case SizeClass::S:
        return "S";
    case SizeClass::M:
        return "M";
    default:
        return "L";
    }
}
