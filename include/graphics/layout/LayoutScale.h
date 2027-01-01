#pragma once

#include <stdint.h>
#include <string>

/**
 * The large XML layout is designed for 1024x600. Smaller displays shrink its pixel sizes, fonts and images
 * by one factor, given in permille; larger ones use it unchanged.
 */
namespace layoutScale
{
constexpr int32_t designWidth = 1024;
constexpr int32_t designHeight = 600;

// factor that fits the design into a width x height display, at most 1000
int32_t permille(int32_t width, int32_t height);

// scaled size, truncated so that a fitting row stays fitting; non-zero sizes stay at least 1 px
int32_t apply(int32_t px, int32_t permille);

// copy of a layout XML with all pixel valued attributes scaled; percentages, consts etc. stay as they are
std::string applyToXml(const char *xml, int32_t permille);
} // namespace layoutScale
