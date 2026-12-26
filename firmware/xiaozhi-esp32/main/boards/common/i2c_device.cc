#include "i2c_device.h"

#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <stdlib.h>
#include <string.h>

#define TAG "I2cDevice"

namespace {
esp_err_t I2cTransferWithRetry(i2c_master_bus_handle_t bus,
                               i2c_master_dev_handle_t dev,
                               const uint8_t* tx_buf,
                               size_t tx_len,
                               uint8_t* rx_buf,
                               size_t rx_len) {
    constexpr int kTimeoutMs = 200;
    for (int attempt = 0; attempt < 2; ++attempt) {
        const esp_err_t err = (rx_buf != nullptr)
            ? i2c_master_transmit_receive(dev, tx_buf, tx_len, rx_buf, rx_len, kTimeoutMs)
            : i2c_master_transmit(dev, tx_buf, tx_len, kTimeoutMs);
        if (err == ESP_OK || err != ESP_ERR_TIMEOUT || attempt != 0) {
            return err;
        }
        // Recover from transient bus stall caused by concurrent multi-task I2C contention
        i2c_master_bus_reset(bus);
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    return ESP_ERR_TIMEOUT;
}
}  // namespace

I2cDevice::I2cDevice(i2c_master_bus_handle_t i2c_bus, uint8_t addr)
    : i2c_bus_(i2c_bus), device_address_(addr) {
    i2c_device_config_t i2c_device_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = 400 * 1000,
        .scl_wait_us = 0,
        .flags =
            {
                .disable_ack_check = 0,
            },
    };
    ESP_ERROR_CHECK(i2c_master_bus_add_device(i2c_bus, &i2c_device_cfg, &i2c_device_));
    assert(i2c_device_ != NULL);
}

void I2cDevice::WriteReg(uint8_t reg, uint8_t value) {
    uint8_t buffer[2] = {reg, value};
    const esp_err_t err = I2cTransferWithRetry(i2c_bus_, i2c_device_, buffer, 2, nullptr, 0);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "WriteReg failed (addr=0x%02x reg=0x%02x): %s",
                 device_address_, reg, esp_err_to_name(err));
    }
}

void I2cDevice::WriteRegs(uint8_t reg, const uint8_t* buffer, size_t length) {
    uint8_t* tx = (uint8_t*)malloc(length + 1);
    if (tx == nullptr) {
        return;
    }
    tx[0] = reg;
    memcpy(tx + 1, buffer, length);
    const esp_err_t err = I2cTransferWithRetry(i2c_bus_, i2c_device_, tx, length + 1, nullptr, 0);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "WriteRegs failed (addr=0x%02x reg=0x%02x): %s",
                 device_address_, reg, esp_err_to_name(err));
    }
    free(tx);
}

uint8_t I2cDevice::ReadReg(uint8_t reg) {
    uint8_t buffer[1] = {0};
    const esp_err_t err = I2cTransferWithRetry(i2c_bus_, i2c_device_, &reg, 1, buffer, 1);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "ReadReg failed (addr=0x%02x reg=0x%02x): %s",
                 device_address_, reg, esp_err_to_name(err));
        return 0;
    }
    return buffer[0];
}

void I2cDevice::ReadRegs(uint8_t reg, uint8_t* buffer, size_t length) {
    const esp_err_t err = I2cTransferWithRetry(i2c_bus_, i2c_device_, &reg, 1, buffer, length);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "ReadRegs failed (addr=0x%02x reg=0x%02x): %s",
                 device_address_, reg, esp_err_to_name(err));
        if (buffer != nullptr && length > 0) {
            memset(buffer, 0, length);
        }
    }
}

esp_err_t I2cDevice::ResetBus(const char* reason) {
    ESP_LOGW(TAG, "Resetting I2C bus: %s", reason ? reason : "unspecified");
    return i2c_master_bus_reset(i2c_bus_);
}
