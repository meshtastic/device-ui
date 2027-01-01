#include "graphics/layout/LayoutMetrics.h"
#include "graphics/layout/LayoutScale.h"

static const LayoutMetrics metrics[] = {
    {SizeClass::XS, 2, 2, 4, 16, 24, 12, 10, 12, 16, 24, 16},
    {SizeClass::S, 4, 4, 6, 24, 40, 16, 12, 14, 20, 40, 24},
    {SizeClass::M, 8, 8, 10, 36, 64, 24, 14, 18, 28, 64, 36},
    {SizeClass::L, 16, 16, 16, 56, 96, 32, 18, 24, 32, 96, 48},
};

const LayoutMetrics &LayoutMetrics::forClass(SizeClass c)
{
    return metrics[static_cast<uint8_t>(c)];
}

LayoutMetrics LayoutMetrics::scaled(int32_t permille) const
{
    LayoutMetrics m = *this;
    for (int32_t *size : {&m.pad, &m.gap, &m.radius, &m.statusBarH, &m.iconPx, &m.smallIconPx, &m.fontSmallPx, &m.fontNormalPx,
                          &m.fontLargePx, &m.fontHugePx, &m.fontDisplayPx})
        *size = layoutScale::apply(*size, permille);
    return m;
}
