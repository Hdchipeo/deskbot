#pragma once

#include "deskbot_imu_types.h"
#include <cstdint>
#include <driver/i2c_master.h>

namespace deskbot_fw {

// Lightweight I2C driver for Waveshare ESP32-S3-Touch-AMOLED-1.75 QMI8658 6-axis IMU.
// Uses short timeouts (10 ms) on the shared I2C bus and auto-recovers after transient I2C errors.
class DeskbotQmi8658 {
public:
    DeskbotQmi8658() = default;
    ~DeskbotQmi8658();

    DeskbotQmi8658(const DeskbotQmi8658&) = delete;
    DeskbotQmi8658& operator=(const DeskbotQmi8658&) = delete;

    bool Init(i2c_master_bus_handle_t i2c_bus);
    bool ReadSample(deskbot::ImuRawSample& out);
    bool ConfigureWakeOnMotion(bool enable, uint8_t threshold_mg = 80U);

    bool IsReady() const { return ready_; }
    uint8_t GetAddress() const { return addr_; }
    uint32_t GetErrorCount() const { return total_errors_; }

private:
    bool ProbeAndAttach(uint8_t addr);
    bool ConfigureRegisters();
    bool WriteReg(uint8_t reg, uint8_t val);
    bool ReadReg(uint8_t reg, uint8_t& val);
    bool ReadBytes(uint8_t reg, uint8_t* buf, size_t len);

    i2c_master_bus_handle_t i2c_bus_ = nullptr;
    i2c_master_dev_handle_t dev_ = nullptr;
    uint8_t addr_ = 0U;
    bool ready_ = false;
    uint8_t consecutive_errors_ = 0U;
    uint32_t total_errors_ = 0U;
};

} // namespace deskbot_fw
