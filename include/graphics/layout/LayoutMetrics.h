#pragma once

#include "graphics/layout/SizeClass.h"
#include <stdint.h>

/**
 * Geometry and type sizes of one size class. Layouts take spacing, icon and font sizes from here so a
 * layout can be re-tuned for a whole class in one place. Colours are not part of it: see ColorPalette.
 */
struct LayoutMetrics {
    SizeClass sizeClass;
    int32_t pad;         // outer padding
    int32_t gap;         // spacing between tiles/rows
    int32_t radius;      // corner radius of tiles and panels
    int32_t statusBarH;  // height of the top bar
    int32_t iconPx;      // menu tile icon size
    int32_t smallIconPx; // status bar / list icon size
    int32_t fontSmallPx;
    int32_t fontNormalPx;
    int32_t fontLargePx;
    int32_t fontHugePx;
    int32_t fontDisplayPx; // headline values on dashboards

    static const LayoutMetrics &forClass(SizeClass c);
    // all sizes times permille / 1000 (see LayoutScale.h)
    LayoutMetrics scaled(int32_t permille) const;
};
