#pragma once

#include "graphics/plugin/GfxPlugin.h"

class SignalHistory;

/**
 * Dashboard - overview of the own node and the mesh. Scalar values are bound by the layout (XML) or here
 * (EEZ labels); the plugin adds navigation and toggles, the RSSI history chart and the contact QR code.
 * Every widget is optional, so layouts show as much of it as they have room for.
 */
class DashboardPlugin : public GfxPlugin
{
  public:
    enum class Toggle : uint32_t { Time = 0, LoRa, Bell, Location, Wlan, Mqtt, SdCard, Memory, Qr, Banner, Sound };

    explicit DashboardPlugin(SignalHistory *history = nullptr) : GfxPlugin(Route::Dashboard, "Dashboard"), history(history) {}

  protected:
    const char *const *slotNames(size_t &count) const override;
    void onAttach(void) override;
    void onDetach(void) override;

  private:
    void attachChart(void);
    void fillChart(void);
    void attachQr(void);
    void showQr(bool show);

    SignalHistory *history;
    void *series = nullptr; // lv_chart_series_t, only with LV_USE_CHART
};
