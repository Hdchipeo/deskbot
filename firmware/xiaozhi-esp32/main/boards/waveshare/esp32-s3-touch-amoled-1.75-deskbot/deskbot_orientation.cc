#include "deskbot_orientation.h"

#include "config.h"
#include "deskbot_nvs.h"

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <nvs.h>

namespace deskbot_fw {
namespace {
constexpr const char* kTag = "DeskbotOrient";
constexpr const char* kNs = "deskbot_cfg";
constexpr const char* kKey = "orient";
// Active 466 px glass sits at physical GRAM columns [6..471] of 480.
constexpr int kColGapNormal = 6;
}  // namespace

std::atomic<uint16_t> g_imu_rotation_deg{kDefaultDisplayDeg};

bool IsValidQuarterTurn(int deg) {
    return deg == 0 || deg == 90 || deg == 180 || deg == 270;
}

OrientationConfig LoadOrientationFromNvs() {
    OrientationConfig cfg{kOrientMagic, kDefaultDisplayDeg, kDefaultDisplayDeg, 0};
    nvs_handle_t h = 0;
    if (nvs_open(kNs, NVS_READONLY, &h) == ESP_OK) {
        OrientationConfig stored{};
        size_t len = sizeof(stored);
        const esp_err_t err = nvs_get_blob(h, kKey, &stored, &len);
        nvs_close(h);
        if (err == ESP_OK && len == sizeof(stored) && stored.magic == kOrientMagic && stored.pending_rest <= 1 &&
            IsValidQuarterTurn(stored.display_deg) && IsValidQuarterTurn(stored.imu_deg)) {
            cfg = stored;
        } else if (err != ESP_ERR_NVS_NOT_FOUND) {
            // Corrupt/foreign blob: never trust it, boot with defaults and say so.
            ESP_LOGW(kTag, "orient blob invalid (%s, len=%u); using defaults",
                     esp_err_to_name(err), static_cast<unsigned>(len));
        }
    }
    ESP_LOGI(kTag, "Orientation: display=%u imu=%u", cfg.display_deg, cfg.imu_deg);
    return cfg;
}

bool SaveOrientationToNvs(const OrientationConfig& cfg) {
    if (cfg.magic != kOrientMagic || cfg.pending_rest > 1 || !IsValidQuarterTurn(cfg.display_deg) ||
        !IsValidQuarterTurn(cfg.imu_deg)) {
        return false;
    }
    return SaveVerifiedNvsBlob(kNs, kKey, cfg);
}

// Keep the controller in native scan order. The last transfer must finish
// before the clear buffer goes out of scope (disp_on_off sends a blocking command).
void InitializeNativePanel(esp_lcd_panel_handle_t panel) {
    ESP_ERROR_CHECK(esp_lcd_panel_swap_xy(panel, false));
    ESP_ERROR_CHECK(esp_lcd_panel_mirror(panel, false, false));
    ESP_ERROR_CHECK(esp_lcd_panel_set_gap(panel, 0, 0));
    void* black = heap_caps_calloc(DISPLAY_GRAM_WIDTH * 2, sizeof(uint16_t), MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    ESP_ERROR_CHECK(black ? ESP_OK : ESP_ERR_NO_MEM);
    static_assert(DISPLAY_HEIGHT % 2 == 0);
    for (int y = 0; y < DISPLAY_HEIGHT; y += 2) {
        ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(panel, 0, y, DISPLAY_GRAM_WIDTH, y + 2, black));
    }
    ESP_ERROR_CHECK(esp_lcd_panel_set_gap(panel, kColGapNormal, 0));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel, true));
    heap_caps_free(black);
}

void RotateImuXY(float& x, float& y, uint16_t deg) {
    const float ox = x, oy = y;
    switch (deg) {
        case 90:  x = -oy; y = ox;  break;
        case 180: x = -ox; y = -oy; break;  // identical to legacy DISPLAY_ROTATE_180
        case 270: x = oy;  y = -ox; break;
        default: break;
    }
}

} // namespace deskbot_fw
