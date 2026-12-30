#include "graphics/common/ViewFactory.h"
#if defined(VIEW_128x64) || defined(ARCH_PORTDUINO)
#include "graphics/view/OLED/OLEDView_128x64.h"
#endif
#if defined(VIEW_240x240) || defined(ARCH_PORTDUINO)
#include "graphics/view/TFT/TFTView_240x240.h"
#endif
#if defined(VIEW_320x240) || defined(VIEW_240x320) || defined(ARCH_PORTDUINO)
#include "graphics/view/TFT/TFTView_320x240.h"
#endif
#include "graphics/layout/LayoutConfig.h"
#if defined(MUI_PLUGGABLE)
#include "graphics/view/TFT/PluggableView.h"
#endif
#include "util/ILog.h"
#include <assert.h>

ViewFactory::ViewFactory(void) {}

/**
 * @brief Compile-time fix view creation
 *
 * @return DeviceGUI*
 */
DeviceGUI *ViewFactory::create(void)
{
#if defined(VIEW_128x64)
    return OLEDView_128x64::instance();
#elif defined(VIEW_240x240)
    return TFTView_240x240::instance();
#elif defined(MUI_PLUGGABLE)
    return PluggableView::instance();
#elif defined(VIEW_320x240) || defined(VIEW_240x320)
    return TFTView_320x240::instance();
#endif
    ILOG_CRIT("ViewFactory: VIEW is not defined and no config provided");
    assert(false);
    return nullptr;
}

/**
 * @brief Run-time view creation
 *
 * @param cfg
 * @return DeviceGUI*
 */
DeviceGUI *ViewFactory::create(const DisplayDriverConfig &cfg)
{
#if defined(VIEW_128x64)
    if (cfg.width() == 128 && cfg.height() == 64) {
        return OLEDView_128x64::instance(cfg);
    }
#endif
#if defined(VIEW_240x240)
    if (cfg.width() == 240 && cfg.height() == 240) {
        return TFTView_240x240::instance(cfg);
    }
#endif
#if defined(MUI_PLUGGABLE)
    // the pluggable view adapts to any size through its size-class layouts
    return PluggableView::instance(cfg);
#endif
#if defined(VIEW_320x240) || defined(VIEW_240x320)
    // default if nothing else matches
    return TFTView_320x240::instance(cfg);
#endif
    ILOG_CRIT("ViewFactory: did not find suitable view for creation with config %dx%d", cfg.width(), cfg.height());
    assert(false);
    return nullptr;
}
