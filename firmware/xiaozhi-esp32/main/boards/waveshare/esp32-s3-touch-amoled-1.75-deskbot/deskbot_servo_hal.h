#pragma once

#include "deskbot_motion_types.h"
#include <driver/gpio.h>
#include <driver/ledc.h>
#include <cstdint>

namespace deskbot_fw {

// Deterministic ESP-IDF LEDC 50 Hz 14-bit MG90S Servo HAL (~1.22 us resolution)
// with NVS CRC32 calibration persistence and Quiet-Listen PWM detach.
class Esp32ServoHal : public deskbot::IServoHal {
public:
    Esp32ServoHal(gpio_num_t pan_gpio, gpio_num_t tilt_gpio);
    ~Esp32ServoHal() override = default;

    bool Init();
    void SetPulseUs(deskbot::ServoAxis axis, uint16_t pulse_us) override;
    void Detach(deskbot::ServoAxis axis) override;

    // Persist and restore versioned + CRC32-checked calibration across reboots/OTA
    static deskbot::ServoCalibrationNvs LoadCalibrationFromNvs(bool* restored = nullptr);
    static bool SaveCalibrationToNvs(const deskbot::ServoCalibrationNvs& cal);

private:
    static constexpr uint32_t kPwmFreqHz = 50U;
    static constexpr uint32_t kPwmPeriodUs = 20000U;
    static constexpr ledc_timer_bit_t kDutyRes = LEDC_TIMER_14_BIT;
    static constexpr uint32_t kMaxDuty = (1U << 14U) - 1U;
    static constexpr ledc_mode_t kSpeedMode = LEDC_LOW_SPEED_MODE;
    static constexpr ledc_timer_t kTimerNum = LEDC_TIMER_1;
    static constexpr ledc_channel_t kChannels[2] = {LEDC_CHANNEL_2, LEDC_CHANNEL_3};

    gpio_num_t gpios_[2];
    bool initialized_ = false;
};

} // namespace deskbot_fw
