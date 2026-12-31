#pragma once

#include <stdint.h>
#include <tuple>

namespace NodeListRowPresentation
{
// background and foreground colour that identify a node
inline std::tuple<uint32_t, uint32_t> nodeColors(uint32_t nodeNum)
{
    uint32_t red = (nodeNum & 0xff0000) >> 16;
    uint32_t green = (nodeNum & 0xff00) >> 8;
    uint32_t blue = nodeNum & 0xff;
    while (red + green + blue < 0xF0) {
        red += red / 3 + 10;
        green += green / 3 + 10;
        blue += blue / 3 + 10;
    }
    return std::make_tuple((red << 16) | (green << 8) | blue, (2 * red + 2 * green + blue) > 600 ? 0x000000 : 0xFFFFFF);
}
} // namespace NodeListRowPresentation
