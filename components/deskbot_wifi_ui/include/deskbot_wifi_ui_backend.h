#pragma once

#include "deskbot_wifi_ui_types.h"
#include <functional>

namespace deskbot {

class IWifiConfigBackend {
public:
    virtual ~IWifiConfigBackend() = default;

    // Non-blocking requests processed asynchronously by backend worker (e.g. Core 0 on ESP32-S3).
    virtual void RequestScan() = 0;
    virtual void RequestConnect(const char* ssid,
                                const char* password,
                                uint8_t channel_hint,
                                bool use_saved_password) = 0;
    virtual void RequestCancelConnect() = 0;
    virtual void RequestRemoveSaved(int index) = 0;
    virtual void RequestSetDefaultSaved(int index) = 0;
    virtual void RequestStartFallbackAp() = 0;
    virtual void RequestStopFallbackAp() = 0;
    virtual void RequestExit(bool connected) = 0;

    // Thread-safe snapshot polling called on the LVGL thread.
    // Returns true if snapshot generation advanced beyond last_gen and fills `out`.
    virtual bool PollSnapshot(uint32_t last_gen, WifiUiSnapshot& out) = 0;
};

struct IQuickDrawerCallbacks {
    std::function<void(uint8_t)> on_brightness_preview;
    std::function<void(uint8_t)> on_brightness_commit;
    std::function<void(uint8_t)> on_volume_commit;
    std::function<void(bool)> on_subtitle_toggle;
    std::function<void()> on_open_wifi_config;
    std::function<void()> on_open_imu_monitor;
    std::function<void()> on_open_app_pairing;
    std::function<void()> on_closed;
    std::function<void()> on_auto_calibrate;
};

struct IImuMonitorCallbacks {
    std::function<bool(ImuLiveSnapshot&)> poll_snapshot;
    std::function<void()> on_calibrate;
    std::function<void()> on_servo_limits;
    std::function<void()> on_closed;
    bool automatic = false;
};

} // namespace deskbot
