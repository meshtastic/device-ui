#pragma once

#include "graphics/DeviceGUI.h"
#include "graphics/LVGL/LVGLGraphics.h"
#include <atomic>
#include <cstdint>
#include <functional>

#define H_NORM_PX(h_scr_percent) ((int16_t)((screenWidth / 100.0) * (h_scr_percent)))
#define V_NORM_PX(v_scr_percent) ((int16_t)((screenHeight / 100.0) * (v_scr_percent)))

// finger distance ratio per map zoom level; also the pinch recognition threshold
#ifndef PINCH_ZOOM_STEP
#define PINCH_ZOOM_STEP 1.4f
#endif

typedef lv_display_t LVGLDisplay;
typedef lv_indev_t LVGLTouch;

// Semantic screen orientation for rotatable displays. Display drivers map this to a
// concrete panel rotation relative to the board's factory mounting orientation.
enum class ScreenOrientation : uint8_t { Portrait = 0, Landscape = 1 };

class DisplayDriver
{
  public:
    DisplayDriver(uint16_t width, uint16_t height);
    virtual void init(DeviceGUI *gui);
    virtual bool calibrate(uint16_t parameters[8]) { return false; }
    virtual bool hasTouch(void) { return false; }
    virtual bool hasButton(void) { return false; }
    virtual bool hasLight(void) { return false; }
    virtual void task_handler(void)
    {
        if (toggleRequested.exchange(false))
            displayToggleCb(this);
        lv_timer_periodic_handler();
    }
    virtual void forceWakeup(void) {}
    virtual void setLightSleep(bool sleeping) {}
    virtual bool isPowersaving() { return false; }
    virtual void toggleDisplay(void);
    virtual void printConfig(void) {}
    virtual ~DisplayDriver() {}

    virtual uint8_t getBrightness() { return 255; }
    virtual void setBrightness(uint8_t timeout) {}

    virtual uint16_t getScreenTimeout() { return 0; }
    virtual void setScreenTimeout(uint16_t timeout) {}

    // True when the panel can rotate between portrait and landscape at runtime.
    virtual bool supportsScreenRotation(void) { return false; }
    // Rotate the panel at runtime; updates the LVGL resolution, touch is remapped by the
    // graphics library. False if unsupported.
    virtual bool setOrientation(ScreenOrientation orientation) { (void)orientation; return false; }

    uint16_t getScreenWidth(void) { return screenWidth; }
    uint16_t getScreenHeight(void) { return screenHeight; }

    lv_display_t *getDisplay(void) { return display; }

    // pixels: top-left of the flushed area, rows stride pixels apart; LVGL thread
    using FlushCallback =
        std::function<void(int16_t x, int16_t y, uint16_t width, uint16_t height, const uint16_t *pixels, uint16_t stride)>;

    // set once, before the UI task starts
    void setFlushCB(FlushCallback cb) { flushCB = std::move(cb); }

  protected:
    // subclasses call this from their LVGL flush callback
    void flush(lv_display_t *disp, const lv_area_t *area, const uint8_t *px_map);

    LVGLGraphics lvgl;
    LVGLDisplay *display;
    LVGLTouch *touch;
    DeviceGUI *view;
    uint16_t screenWidth;
    uint16_t screenHeight;
    bool manuallyBlanked = false;

  private:
    std::atomic<bool> toggleRequested{false};
    static void displayToggleCb(void *displayDriver);
    FlushCallback flushCB;
};
