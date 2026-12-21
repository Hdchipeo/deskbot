#include "deskbot_qmi8658.h"
#include "config.h"
#include "deskbot_orientation.h"

#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace deskbot_fw {

namespace {

constexpr const char* kTag = "DeskbotQMI8658";

constexpr uint8_t kRegWhoAmI   = 0x00U;
constexpr uint8_t kRegRevision = 0x01U;
constexpr uint8_t kRegCtrl1    = 0x02U;
constexpr uint8_t kRegCtrl2    = 0x03U;
constexpr uint8_t kRegCtrl3    = 0x04U;
constexpr uint8_t kRegCtrl5    = 0x06U;
constexpr uint8_t kRegCtrl7    = 0x08U;
constexpr uint8_t kRegCtrl8    = 0x09U;
constexpr uint8_t kRegCal1L    = 0x0BU;
constexpr uint8_t kRegCal1H    = 0x0CU;
constexpr uint8_t kRegTempL    = 0x33U; // Burst 14 bytes: TEMP(2), AX(2), AY(2), AZ(2), GX(2), GY(2), GZ(2)
constexpr uint8_t kRegReset    = 0x60U;

constexpr uint8_t kExpectedWhoAmI = 0x05U;
constexpr float kAccScale4G = 1.0f / 8192.0f;
constexpr float kGyroScale512Dps = 1.0f / 64.0f;

int16_t ReadLe16(const uint8_t* p) {
    return static_cast<int16_t>(static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8U));
}

} // namespace

DeskbotQmi8658::~DeskbotQmi8658() {
    if (dev_ != nullptr) {
        i2c_master_bus_rm_device(dev_);
        dev_ = nullptr;
    }
}

bool DeskbotQmi8658::WriteReg(uint8_t reg, uint8_t val) {
    if (dev_ == nullptr) {
        return false;
    }
    const uint8_t pkt[2] = {reg, val};
    return i2c_master_transmit(dev_, pkt, sizeof(pkt), 10) == ESP_OK;
}

bool DeskbotQmi8658::ReadReg(uint8_t reg, uint8_t& val) {
    return ReadBytes(reg, &val, 1U);
}

bool DeskbotQmi8658::ReadBytes(uint8_t reg, uint8_t* buf, size_t len) {
    if (dev_ == nullptr || buf == nullptr || len == 0U) {
        return false;
    }
    return i2c_master_transmit_receive(dev_, &reg, 1U, buf, len, 10) == ESP_OK;
}

bool DeskbotQmi8658::ProbeAndAttach(uint8_t addr) {
    if (i2c_bus_ == nullptr) {
        return false;
    }
    if (i2c_master_probe(i2c_bus_, addr, 25) != ESP_OK) {
        return false;
    }
    i2c_device_config_t cfg{};
    cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    cfg.device_address = addr;
    cfg.scl_speed_hz = 400000;
    if (i2c_master_bus_add_device(i2c_bus_, &cfg, &dev_) != ESP_OK) {
        dev_ = nullptr;
        return false;
    }
    uint8_t who = 0U;
    if (!ReadReg(kRegWhoAmI, who) || who != kExpectedWhoAmI) {
        ESP_LOGW(kTag, "Unexpected WHO_AM_I=0x%02X at 0x%02X", who, addr);
        i2c_master_bus_rm_device(dev_);
        dev_ = nullptr;
        return false;
    }
    addr_ = addr;
    return true;
}

bool DeskbotQmi8658::ConfigureRegisters() {
    // Soft reset
    WriteReg(kRegReset, 0xB0U);
    vTaskDelay(pdMS_TO_TICKS(15));

    // CTRL1: AddrAI=1 (auto-increment), BE=0 (little-endian), INT2 enabled
    if (!WriteReg(kRegCtrl1, 0x40U)) return false;
    // CTRL2: Accel +/-4g (aFS=001 -> 0x10), ODR=250Hz (aODR=0101 -> 0x05)
    if (!WriteReg(kRegCtrl2, 0x15U)) return false;
    // CTRL3: Gyro +/-512dps (gFS=101 -> 0x50), ODR=250Hz (gODR=0101 -> 0x05)
    if (!WriteReg(kRegCtrl3, 0x55U)) return false;
    // CTRL5: Hardware LPF enabled (~33.4Hz at 250Hz ODR) to suppress NS4150B speaker vibrations
    if (!WriteReg(kRegCtrl5, 0x77U)) return false;
    // CTRL7: Enable Accel (bit0) + Gyro (bit1)
    if (!WriteReg(kRegCtrl7, 0x03U)) return false;

    uint8_t rev = 0U;
    ReadReg(kRegRevision, rev);
    ESP_LOGI(kTag, "QMI8658 ready at 0x%02X (rev=0x%02X, +/-4g, +/-512dps @ 250Hz, LPF=ON)", addr_, rev);
    return true;
}

bool DeskbotQmi8658::Init(i2c_master_bus_handle_t i2c_bus) {
    i2c_bus_ = i2c_bus;
    ready_ = false;
    consecutive_errors_ = 0U;

    if (dev_ != nullptr) {
        i2c_master_bus_rm_device(dev_);
        dev_ = nullptr;
    }

    if (!ProbeAndAttach(DESKBOT_IMU_I2C_ADDR) && !ProbeAndAttach(DESKBOT_IMU_I2C_ADDR_ALT)) {
        ESP_LOGW(kTag, "QMI8658 not detected at 0x%02X or 0x%02X",
                 DESKBOT_IMU_I2C_ADDR, DESKBOT_IMU_I2C_ADDR_ALT);
        return false;
    }

    ready_ = ConfigureRegisters();
    return ready_;
}

bool DeskbotQmi8658::ReadSample(deskbot::ImuRawSample& out) {
    if (!ready_ || dev_ == nullptr) {
        return false;
    }

    uint8_t buf[14]{};
    if (!ReadBytes(kRegTempL, buf, sizeof(buf))) {
        consecutive_errors_++;
        total_errors_++;
        if (consecutive_errors_ >= 5U) {
            ESP_LOGW(kTag, "QMI8658 %u consecutive I2C errors; attempting soft re-init",
                     static_cast<unsigned>(consecutive_errors_));
            consecutive_errors_ = 0U;
            ready_ = ConfigureRegisters();
        }
        return false;
    }
    consecutive_errors_ = 0U;

    const float temp_c = static_cast<float>(ReadLe16(&buf[0])) / 256.0f;
    float ax = static_cast<float>(ReadLe16(&buf[2])) * kAccScale4G;
    float ay = static_cast<float>(ReadLe16(&buf[4])) * kAccScale4G;
    float az = static_cast<float>(ReadLe16(&buf[6])) * kAccScale4G;
    float gx = static_cast<float>(ReadLe16(&buf[8])) * kGyroScale512Dps;
    float gy = static_cast<float>(ReadLe16(&buf[10])) * kGyroScale512Dps;
    float gz = static_cast<float>(ReadLe16(&buf[12])) * kGyroScale512Dps;

    // PCB in-plane mount compensation (NVS deskbot_cfg/orient, live-adjustable).
    const uint16_t imu_rot = g_imu_rotation_deg.load(std::memory_order_relaxed);
    RotateImuXY(ax, ay, imu_rot);
    RotateImuXY(gx, gy, imu_rot);

    // Remap QMI8658 vertical-PCB axes to Deskbot canonical right-handed body frame
    // (+X = Viewer's Left, +Y = Forward toward viewer, +Z = Up; det = +1):
    // Measured hardware: Upright (+0.94,+0.02,-0.11)g, TiltedRight (+0.67,-0.70,-0.12)g.
    out.ax_g = -ay;
    out.ay_g = -az;
    out.az_g = ax;
    out.gx_dps = -gy;
    out.gy_dps = -gz;
    out.gz_dps = gx;
    out.temp_c = temp_c;
    out.timestamp_ms = static_cast<uint32_t>(esp_timer_get_time() / 1000LL);
    return true;
}

bool DeskbotQmi8658::ConfigureWakeOnMotion(bool enable, uint8_t threshold_mg) {
    if (!ready_ || dev_ == nullptr) {
        return false;
    }
    if (!enable) {
        WriteReg(kRegCtrl8, 0x00U);
        return ConfigureRegisters();
    }
    // Disable sensors before configuring WoM threshold (CAL1_L = threshold in mg, CAL1_H = blanking/INT2)
    WriteReg(kRegCtrl7, 0x00U);
    WriteReg(kRegCal1L, threshold_mg);
    WriteReg(kRegCal1H, 0x40U); // Route WoM interrupt to INT2 (GPIO21), initial blanking
    WriteReg(kRegCtrl8, 0x10U); // Enable CTRL9/WoM command handshake
    // Enable Accel-only low-power mode for WoM
    return WriteReg(kRegCtrl2, 0x17U) && WriteReg(kRegCtrl7, 0x01U);
}

} // namespace deskbot_fw
