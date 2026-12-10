#include "deskbot_servo_hal.h"

#include <esp_log.h>
#include <nvs.h>
#include <nvs_flash.h>
#include <algorithm>

namespace deskbot_fw {

namespace {
constexpr const char* kTag = "DeskbotServoHal";
constexpr const char* kNvsNamespace = "deskbot_cfg";
constexpr const char* kNvsCalKey = "servo_cal_v1";
} // namespace

Esp32ServoHal::Esp32ServoHal(gpio_num_t pan_gpio, gpio_num_t tilt_gpio)
    : gpios_{pan_gpio, tilt_gpio} {}

bool Esp32ServoHal::Init() {
    ledc_timer_config_t timer_cfg = {};
    timer_cfg.speed_mode      = kSpeedMode;
    timer_cfg.duty_resolution = kDutyRes;
    timer_cfg.timer_num       = kTimerNum;
    timer_cfg.freq_hz         = kPwmFreqHz;
    timer_cfg.clk_cfg         = LEDC_AUTO_CLK;
    esp_err_t err = ledc_timer_config(&timer_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "ledc_timer_config failed: %s", esp_err_to_name(err));
        return false;
    }

    for (size_t i = 0; i < 2; ++i) {
        ledc_channel_config_t ch_cfg = {};
        ch_cfg.gpio_num   = gpios_[i];
        ch_cfg.speed_mode = kSpeedMode;
        ch_cfg.channel    = kChannels[i];
        ch_cfg.timer_sel  = kTimerNum;
        ch_cfg.duty       = 0; // Start silent/detached until staggered soft-start commands motion
        ch_cfg.hpoint     = 0;
        err = ledc_channel_config(&ch_cfg);
        if (err != ESP_OK) {
            ESP_LOGE(kTag, "ledc_channel_config[%u] failed: %s", static_cast<unsigned>(i), esp_err_to_name(err));
            return false;
        }
    }

    initialized_ = true;
    ESP_LOGI(kTag, "Initialized MG90S LEDC 50Hz 14-bit HAL (Pan=GPIO%d, Tilt=GPIO%d)",
             static_cast<int>(gpios_[0]), static_cast<int>(gpios_[1]));
    return true;
}

void Esp32ServoHal::SetPulseUs(deskbot::ServoAxis axis, uint16_t pulse_us) {
    const auto idx = static_cast<size_t>(axis);
    if (!initialized_ || idx >= 2) {
        return;
    }
    const uint32_t clamped_us = std::clamp<uint32_t>(pulse_us, 500U, 2500U);
    const uint32_t duty = (clamped_us * kMaxDuty) / kPwmPeriodUs;
    ledc_set_duty(kSpeedMode, kChannels[idx], duty);
    ledc_update_duty(kSpeedMode, kChannels[idx]);
}

void Esp32ServoHal::Detach(deskbot::ServoAxis axis) {
    const auto idx = static_cast<size_t>(axis);
    if (!initialized_ || idx >= 2) {
        return;
    }
    // Stop PWM output cleanly (idle low) to eliminate MG90S acoustic buzz during Listening state
    ledc_stop(kSpeedMode, kChannels[idx], 0);
}

deskbot::ServoCalibrationNvs Esp32ServoHal::LoadCalibrationFromNvs() {
    nvs_handle_t handle = 0;
    esp_err_t err = nvs_open(kNvsNamespace, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        ESP_LOGW(kTag, "NVS namespace '%s' not found (%s); using safe defaults",
                 kNvsNamespace, esp_err_to_name(err));
        return deskbot::MakeDefaultServoCalibration();
    }

    deskbot::ServoCalibrationNvs cal{};
    size_t len = sizeof(cal);
    err = nvs_get_blob(handle, kNvsCalKey, &cal, &len);
    nvs_close(handle);

    if (err != ESP_OK || len != sizeof(cal) || !deskbot::ValidateServoCalibration(cal)) {
        ESP_LOGW(kTag, "Servo calibration missing or CRC32 invalid; falling back to factory defaults");
        return deskbot::MakeDefaultServoCalibration();
    }

    ESP_LOGI(kTag, "Restored NVS servo calibration (Pan=%u us [%d..%d], Tilt=%u us [%d..%d], QuietListen=%u)",
             cal.pan_center_us, cal.pan_min_decideg, cal.pan_max_decideg,
             cal.tilt_center_us, cal.tilt_min_decideg, cal.tilt_max_decideg,
             cal.quiet_listen);
    return cal;
}

bool Esp32ServoHal::SaveCalibrationToNvs(const deskbot::ServoCalibrationNvs& cal) {
    if (!deskbot::ValidateServoCalibration(cal)) {
        ESP_LOGE(kTag, "Refusing to save invalid ServoCalibrationNvs");
        return false;
    }
    nvs_handle_t handle = 0;
    esp_err_t err = nvs_open(kNvsNamespace, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "nvs_open RW failed: %s", esp_err_to_name(err));
        return false;
    }
    err = nvs_set_blob(handle, kNvsCalKey, &cal, sizeof(cal));
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "Failed to persist servo calibration: %s", esp_err_to_name(err));
        return false;
    }
    ESP_LOGI(kTag, "Persisted servo calibration to NVS (CRC32=0x%08lx)", static_cast<unsigned long>(cal.crc32));
    return true;
}

} // namespace deskbot_fw
