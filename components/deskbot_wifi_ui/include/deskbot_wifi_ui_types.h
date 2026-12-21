#pragma once

#include <cstdint>
#include <lvgl.h>

namespace deskbot {

enum class WifiUiPhase : uint8_t {
    kClosed = 0,
    kScanning,
    kScanReady,
    kConnecting,
    kConnected,
    kFailed,
    kFallbackAp,
};

enum class WifiConnectError : uint8_t {
    kNone = 0,
    kWrongPassword,
    kApNotFound,
    kDhcpTimeout,
    kEnterpriseUnsupported,
    kDriverError,
    kCancelled,
};

struct WifiScanEntry {
    char ssid[33]{};
    int8_t rssi = -100;
    uint8_t channel = 0;
    bool secured = true;
    bool enterprise = false;
    bool is_saved = false;
    bool is_active = false;
};

struct WifiSavedEntry {
    char ssid[33]{};
    uint8_t channel = 0;
    int8_t index = -1;
};

struct WifiUiSnapshot {
    uint32_t generation = 0;
    WifiUiPhase phase = WifiUiPhase::kClosed;
    WifiConnectError last_error = WifiConnectError::kNone;
    uint8_t scan_count = 0;
    WifiScanEntry scan_list[20]{};
    uint8_t saved_count = 0;
    WifiSavedEntry saved_list[10]{};
    char target_ssid[33]{};
    char connected_ip[16]{};
    char fallback_ap_ssid[33]{};
    char fallback_ap_url[32]{};
    bool can_cancel_to_idle = false;
};

struct QuickDrawerState {
    uint8_t brightness_pct = 75;
    uint8_t volume_pct = 70;
    bool subtitle_enabled = true;
    bool wifi_connected = false;
    int8_t wifi_rssi = -100;
    char wifi_ssid[33]{};
    int8_t battery_pct = -1;
    bool battery_charging = false;
};

struct DeskbotUiFonts {
    const lv_font_t* text_sm = nullptr;
    const lv_font_t* text_md = nullptr;
    const lv_font_t* icon = nullptr;
};

struct ImuLiveSnapshot {
    bool ready = false;
    uint8_t i2c_addr = 0U;
    uint32_t error_count = 0U;
    float ax_g = 0.0f;
    float ay_g = 0.0f;
    float az_g = 0.0f;
    float gx_dps = 0.0f;
    float gy_dps = 0.0f;
    float gz_dps = 0.0f;
    float pitch_deg = 0.0f;
    float roll_deg = 0.0f;
    float temp_c = 0.0f;
    bool calibrating = false;
    bool automatic = false;
    const char* hint = nullptr;
    const char* instruction = nullptr;
    const char* action = nullptr;
    char measurement[80]{};
    bool can_confirm = false;
    char last_event[24]{"none"};
};

} // namespace deskbot
