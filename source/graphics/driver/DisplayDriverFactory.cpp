#include "graphics/driver/DisplayDriverFactory.h"
#include "graphics/LGFX/LGFXConfig.h"
#include <assert.h>
#if defined(LGFX_DRIVER) || defined(ARCH_PORTDUINO)
#include "graphics/driver/LGFXDriver.h"
#endif
#if defined(OLED_DRIVER) || defined(ARCH_PORTDUINO)
#include "graphics/driver/OLEDDriver.h"
#endif
#if defined(EINK_DRIVER) || defined(ARCH_PORTDUINO)
// TODO #include "graphics/driver/EINKDriver.h"
#endif
#if defined(USE_FRAMEBUFFER)
#include "graphics/driver/FBDriver.h"
#endif
#if defined(USE_X11) && USE_X11
#include "graphics/driver/X11Driver.h"
#endif
#if defined(USE_SDL) && USE_SDL
#include "graphics/driver/SDLDriver.h"
#endif

#ifndef ARCH_PORTDUINO
#ifdef LGFX_DRIVER_TEMPLATE
#include "graphics/LGFX/LGFX_GENERIC.h"
#endif
#ifdef T_HMI
#include "graphics/LGFX/LGFX_T_HMI.h"
#endif
#ifdef SENSECAP_INDICATOR
#include "graphics/LGFX/LGFX_INDICATOR.h"
#endif
#ifdef ESP_4848S040
#include "graphics/LGFX/LGFX_4848S040.h"
#endif
#ifdef MAKERFABS_480X480
#include "graphics/LGFX/LGFX_MAKERFABS480X480.h"
#endif
#ifdef T_DECK
#include "graphics/LGFX/LGFX_T_DECK.h"
#endif
#ifdef T_LORA_PAGER
#include "graphics/LGFX/LGFX_T_LORA_PAGER.h"
#endif
#ifdef T_DISPLAY_S3_PRO
#include "graphics/LGFX/LGFX_T_DISPLAY_S3_PRO.h"
#endif
#ifdef PICOMPUTER_S3
#include "graphics/LGFX/LGFX_PICOMPUTER_S3.h"
#endif
#ifdef T_WATCH_S3
#include "graphics/LGFX/LGFX_T_WATCH_S3.h"
#endif
#ifdef T_WATCH_ULTRA
#include "graphics/LGFX/LGFX_T_WATCH_ULTRA.h"
#endif
#ifdef UNPHONE
#include "graphics/LGFX/LGFX_UNPHONE.h"
#endif
#ifdef ELECROW_PANEL
#include "graphics/LGFX/LGFX_ELECROW70.h"
#endif
#ifdef CROWPANEL_ADV_P4_50
#include "graphics/LGFX/LGFX_ELECROW_P4_50.h"
#endif
#ifdef CROWPANEL_ADV_P4_70_90_101
#include "graphics/LGFX/LGFX_ELECROW_P4_70_90_101.h"
#endif
#ifdef ELECROW_MX
#include "graphics/LGFX/LGFX_ELECROW_MX.h"
#endif
#ifdef ESP32_2432S022
#include "graphics/LGFX/LGFX_ESP2432S022.h"
#endif
#ifdef ESP32_NM_CYD_C5
#include "graphics/LGFX/LGFX_ESP_NM_CYD_C5.h"
#endif
#ifdef ESP32_2432S028RV1
#include "graphics/LGFX/LGFX_ESP2432S028RV1.h"
#endif
#ifdef ESP32_2432S028RV2
#include "graphics/LGFX/LGFX_ESP2432S028RV2.h"
#endif
#ifdef JC4827W543C
#include "graphics/LGFX/LGFX_JC4827W543C.h"
#endif
#ifdef WT32_SC01
#include "graphics/LGFX/LGFX_WT_SC01PLUS.h"
#endif
#if defined(HELTEC_TRACKER) || defined(HELTEC_WIRELESS_TRACKER_V2)
#include "graphics/LGFX/LGFX_HELTEC_TRACKER.h"
#endif
#ifdef HELTEC_VISION_MASTER_T190
#include "graphics/LGFX/LGFX_VISION_MASTER_T190.h"
#endif
#ifdef SEEED_WIO_TRACKER_L2
#include "graphics/LGFX/LGFX_WIO_TRACKER_L2.h"
#endif
#ifdef NODEMCU_32S
#include "graphics/LGFX/LGFX_ESPILI9341XPT2046.h"
#endif
#if defined(HELTEC_V4_TFT) || defined(HELTEC_V4_R8_TFT)
#include "graphics/LGFX/LGFX_HELTEC_V4_TFT.h"
#endif
#endif

DisplayDriverFactory::DisplayDriverFactory() {}

DisplayDriver *DisplayDriverFactory::create(uint16_t width, uint16_t height)
{
#if defined(USE_FRAMEBUFFER)
    return &FBDriver::create(width, height);
#endif
#if defined(USE_X11) && USE_X11
    return &X11Driver::create(width, height);
#elif defined(USE_SDL) && USE_SDL
    return &SDLDriver::create(width, height);
#elif defined(LGFX_DRIVER)
    return new LGFXDriver<LGFX_DRIVER>(width, height);
#endif
    ILOG_CRIT("DisplayDriverFactory: missing or wrong configuration");
    assert(false);
    return nullptr;
}

DisplayDriver *DisplayDriverFactory::create(const DisplayDriverConfig &cfg)
{
#if defined(LGFXConfig) || defined(ARCH_PORTDUINO)
    if (cfg._device == DisplayDriverConfig::device_t::CUSTOM_TFT) {
        // for now assume LGFX driver, but could be also TFT_eSPI if implemented
        return new LGFXDriver<LGFXConfig>(cfg);
    }
#endif
#if defined(OLEDConfig) || defined(ARCH_PORTDUINO)
    if (cfg._device == DisplayDriverConfig::device_t::CUSTOM_OLED) {
        // TODO return new OLEDDriver<OLEDConfig>(cfg);
    }
#endif
#if defined(EINKConfig) || defined(ARCH_PORTDUINO)
    if (cfg._device == DisplayDriverConfig::device_t::CUSTOM_EINK) {
        // TODO return new EINKDriver<EINKConfig>(cfg);
    }
#endif
#if defined(USE_FRAMEBUFFER)
    if (cfg._device == DisplayDriverConfig::device_t::FB) {
        return &FBDriver::create(cfg);
    }
#endif
#if defined(USE_X11) && USE_X11
    if (cfg._device == DisplayDriverConfig::device_t::X11) {
        return &X11Driver::create(cfg.width(), cfg.height());
    }
#endif
#if defined(USE_SDL) && USE_SDL
    if (cfg._device == DisplayDriverConfig::device_t::SDL) {
        return &SDLDriver::create(cfg.width(), cfg.height(), cfg.zoom());
    }
#endif
    switch (cfg._device) {
#ifndef ARCH_PORTDUINO
#if !defined(LGFX_DRIVER)
#error "LGFX_DRIVER must be defined!"
#endif
#if defined(T_HMI)
    case DisplayDriverConfig::device_t::THMI:
        return new LGFXDriver<LGFX_T_HMI>(cfg.width(), cfg.height());
        break;
#elif defined(T_DECK)
    case DisplayDriverConfig::device_t::TDECK:
        return new LGFXDriver<LGFX_TDECK>(cfg.width(), cfg.height());
        break;
#elif defined(T_LORA_PAGER)
    case DisplayDriverConfig::device_t::TLORA_PAGER:
        return new LGFXDriver<LGFX_TLORA_PAGER>(cfg.width(), cfg.height());
        break;
#elif defined(T_DISPLAY_S3_PRO)
    case DisplayDriverConfig::device_t::TDISPLAY_S3PRO:
        return new LGFXDriver<LGFX_TDISPLAY_S3PRO>(cfg.width(), cfg.height());
        break;
#elif defined(SENSECAP_INDICATOR)
    case DisplayDriverConfig::device_t::INDICATOR:
        return new LGFXDriver<LGFX_INDICATOR>(cfg.width(), cfg.height());
        break;
#elif defined(ESP_4848S040)
    case DisplayDriverConfig::device_t::ESP4848S040:
        return new LGFXDriver<LGFX_4848S040>(cfg.width(), cfg.height());
        break;
#elif defined(MAKERFABS_480X480)
    case DisplayDriverConfig::device_t::MAKERFABS480X480:
        return new LGFXDriver<LGFX_MAKERFABS480X480>(cfg.width(), cfg.height());
        break;
#elif defined(PICOMPUTER_S3)
    case DisplayDriverConfig::device_t::BPICOMPUTER_S3:
        return new LGFXDriver<LGFX_PICOMPUTER_S3>(cfg.width(), cfg.height());
        break;
#elif defined(TWATCH_S3)
    case DisplayDriverConfig::device_t::TWATCH_S3:
        return new LGFXDriver<LGFX_TWATCH_S3>(cfg.width(), cfg.height());
        break;
#elif defined(TWATCH_ULTRA)
    case DisplayDriverConfig::device_t::TWATCH_ULTRA:
        return new LGFXDriver<LGFX_TWATCH_ULTRA>(cfg.width(), cfg.height());
        break;
#elif defined(UNPHONE)
    case DisplayDriverConfig::device_t::UNPHONE_V9:
        return new LGFXDriver<LGFX_UNPHONE_V9>(cfg.width(), cfg.height());
        break;
#elif defined(ELECROW_PANEL)
    case DisplayDriverConfig::device_t::ELECROW_ADV:
        return new LGFXDriver<LGFX_ELECROW70>(cfg.width(), cfg.height());
        break;
#elif defined(ELECROW_MX)
    case DisplayDriverConfig::device_t::ELECROW_P4_MX:
        return new LGFXDriver<LGFX_ELECROW_MX>(cfg.width(), cfg.height());
        break;
#elif defined(HELTEC_TRACKER) || defined(HELTEC_WIRELESS_TRACKER_V2)
    case DisplayDriverConfig::device_t::HELTEC_TRACKER:
        return new LGFXDriver<LGFX_HELTEC_TRACKER>(cfg.width(), cfg.height());
        break;
#elif defined(HELTEC_VISION_MASTER_T190)
    case DisplayDriverConfig::device_t::VISION_MASTER_T190:
        return new LGFXDriver<LGFX_VISION_MASTER_T190>(cfg.width(), cfg.height());
        break;
#elif defined(HELTEC_VISION_MASTER_T190)
    case DisplayDriverConfig::device_t::VISION_MASTER_T190:
        return new LGFXDriver<LGFX_VISION_MASTER_T190>(cfg.width(), cfg.height());
        break;
#elif defined(WT_SC01_PLUS)
    case DisplayDriverConfig::device_t::WT32_SC01_PLUS:
        return new LGFXDriver<LGFX_WT_SC01_PLUS>(cfg.width(), cfg.height());
        break;
#elif defined(ESP32_NM_CYD_C5)
    case DisplayDriverConfig::device_t::NM_CYD_C5:
        return new LGFXDriver<LGFX_ESP_NM_CYD_C5>(cfg.width(), cfg.height());
        break;
#elif defined(ESP2432S028RV1)
    case DisplayDriverConfig::device_t::ESP2432S028RV1:
        return new LGFXDriver<LGFX_ESP2432S028RV1>(cfg.width(), cfg.height());
        break;
#elif defined(ESP2432S028RV2)
    case DisplayDriverConfig::device_t::ESP2432S028RV2:
        return new LGFXDriver<LGFX_ESP2432S028RV2>(cfg.width(), cfg.height());
        break;
#elif defined(JC4827W543C)
    case DisplayDriverConfig::device_t::ESPJC4827W543C:
        return new LGFXDriver<LGFX_JC4827W543C>(cfg.width(), cfg.height());
        break;
#elif defined(HELTEC_V4_TFT) || defined(HELTEC_V4_R8_TFT)
    case DisplayDriverConfig::device_t::HELTECV4_TFT:
        return new LGFXDriver<LGFX_HELTEC_V4_TFT>(cfg.width(), cfg.height());
        break;
#elif defined(SEEED_WIO_TRACKER_L2)
    case DisplayDriverConfig::device_t::WIO_TRACKER_L2:
        return new LGFXDriver<LGFX_WIO_TRACKER_L2>(cfg.width(), cfg.height());
        break;
#endif
#endif
#if defined(USE_FRAMEBUFFER)
    case DisplayDriverConfig::device_t::FB:
        return &FBDriver::create(cfg);
        break;
#endif
#if defined(USE_X11) && USE_X11
    case DisplayDriverConfig::device_t::X11:
        return &X11Driver::create(cfg.width(), cfg.height());
        break;
#endif
#if defined(USE_SDL) && USE_SDL
    case DisplayDriverConfig::device_t::SDL:
        return &SDLDriver::create(cfg.width(), cfg.height(), cfg.zoom());
        break;
#endif
    default:
        ILOG_CRIT("LGFX device_t config not implemented: %d", cfg._device);
        assert(false);
        break;
    }
    return nullptr;
}
