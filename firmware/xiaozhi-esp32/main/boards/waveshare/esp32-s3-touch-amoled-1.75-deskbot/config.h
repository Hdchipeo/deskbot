#pragma once

#include <driver/gpio.h>

// =============================================================================
// Deskbot-2 Hardware Configuration — Waveshare ESP32-S3-Touch-AMOLED-1.75 (Std)
// Verified against waveshareteam/ESP32-S3-Touch-AMOLED-1.75 HARDWARE_REFERENCE.md
// =============================================================================

#define AUDIO_INPUT_SAMPLE_RATE  24000
#define AUDIO_OUTPUT_SAMPLE_RATE 24000
#define AUDIO_INPUT_REFERENCE    true

// I2S Audio (ES8311 DAC + ES7210 4-slot TDM Dual-Mic + Echo Ref)
#define AUDIO_I2S_GPIO_MCLK      GPIO_NUM_42
#define AUDIO_I2S_GPIO_WS        GPIO_NUM_45
#define AUDIO_I2S_GPIO_BCLK      GPIO_NUM_9
#define AUDIO_I2S_GPIO_DIN       GPIO_NUM_10
#define AUDIO_I2S_GPIO_DOUT      GPIO_NUM_8
#define AUDIO_CODEC_PA_PIN       GPIO_NUM_46

// Shared I2C Bus (CST9217, AXP2101, ES8311, ES7210, TCA9554, QMI8658, PCF85063)
#define AUDIO_CODEC_I2C_SDA_PIN  GPIO_NUM_15
#define AUDIO_CODEC_I2C_SCL_PIN  GPIO_NUM_14
#define AUDIO_CODEC_ES8311_ADDR  ES8311_CODEC_DEFAULT_ADDR
#define AUDIO_CODEC_ES7210_ADDR  ES7210_CODEC_DEFAULT_ADDR
#define I2C_ADDRESS              ESP_IO_EXPANDER_I2C_TCA9554_ADDRESS_000

// Onboard Buttons
#define BOOT_BUTTON_GPIO         GPIO_NUM_0

// Display: CO5300 QSPI Round AMOLED 466x466 (even-pixel alignment required)
#define EXAMPLE_PIN_NUM_LCD_CS    GPIO_NUM_12
#define EXAMPLE_PIN_NUM_LCD_PCLK  GPIO_NUM_38
#define EXAMPLE_PIN_NUM_LCD_DATA0 GPIO_NUM_4
#define EXAMPLE_PIN_NUM_LCD_DATA1 GPIO_NUM_5
#define EXAMPLE_PIN_NUM_LCD_DATA2 GPIO_NUM_6
#define EXAMPLE_PIN_NUM_LCD_DATA3 GPIO_NUM_7
#define EXAMPLE_PIN_NUM_LCD_RST   GPIO_NUM_39

// Capacitive Touch: CST9217
#define PIN_NUM_TOUCH_RST        GPIO_NUM_40
#define PIN_NUM_TOUCH_INT        GPIO_NUM_11

// 6-Axis IMU: QMI8658 on shared I2C bus
#define DESKBOT_IMU_I2C_ADDR     0x6B
#define DESKBOT_IMU_I2C_ADDR_ALT 0x6A
#define DESKBOT_IMU_INT2_GPIO    GPIO_NUM_21

// Screen/touch/IMU rotation is runtime: NVS deskbot_cfg/orient, see deskbot_orientation.{h,cc}
// (default 90 deg CW = legacy 180 turned 90 deg counter-clockwise; tool self.deskbot.display_rotation).
// CO5300 native GRAM is 480 cols wide; active 466px glass sits at physical cols [6..471].
#define DISPLAY_GRAM_WIDTH       480
#define DISPLAY_WIDTH            466
#define DISPLAY_HEIGHT           466
// Boot-time CASET window only; real per-rotation gaps (6 or 8, both even) are set at runtime.
#define DISPLAY_INIT_X_GAP       0x06
#define DISPLAY_OFFSET_X         0
#define DISPLAY_OFFSET_Y         0
#define DISPLAY_BACKLIGHT_PIN    GPIO_NUM_NC
#define DISPLAY_BACKLIGHT_OUTPUT_INVERT false

// 2-DOF MG90S Servos on 8-pin Expansion Header H2 (Standard 1.75 / 1.75-B ONLY)
// Power MUST come from an external 5V >= 2.5A rail + 470-1000uF cap + common GND (H2 Pin 2).
#define DESKBOT_SERVO_PAN_GPIO   GPIO_NUM_16  // H2 Pin 8 — Yaw (horizontal rotation)
#define DESKBOT_SERVO_TILT_GPIO  GPIO_NUM_17  // H2 Pin 6 — Pitch (nod up/down)
#define DESKBOT_SPARE_GPIO       GPIO_NUM_18  // H2 Pin 7 — Reserved spare

// microSD TF Card Slot (1-bit SDMMC on Waveshare ESP32-S3-Touch-AMOLED-1.75)
// D3/CS (GPIO41) must be driven HIGH before SDMMC mount to prevent cards latching into SPI mode.
#define DESKBOT_SDMMC_CMD_GPIO   GPIO_NUM_1
#define DESKBOT_SDMMC_CLK_GPIO   GPIO_NUM_2
#define DESKBOT_SDMMC_D0_GPIO    GPIO_NUM_3
#define DESKBOT_SDMMC_D3_GPIO    GPIO_NUM_41
#define DESKBOT_SD_MOUNT_POINT   "/sdcard"

static_assert(DESKBOT_SERVO_PAN_GPIO != AUDIO_I2S_GPIO_MCLK,
              "GPIO16 conflicts with Audio MCLK on 1.75C — Deskbot-2 requires Standard 1.75 board!");
static_assert(DESKBOT_SERVO_TILT_GPIO != AUDIO_I2S_GPIO_MCLK,
              "GPIO17 conflicts with Audio MCLK!");
static_assert(DESKBOT_SDMMC_CMD_GPIO != EXAMPLE_PIN_NUM_LCD_DATA0 &&
              DESKBOT_SDMMC_CLK_GPIO != EXAMPLE_PIN_NUM_LCD_DATA1 &&
              DESKBOT_SDMMC_D0_GPIO  != EXAMPLE_PIN_NUM_LCD_DATA2 &&
              DESKBOT_SDMMC_D3_GPIO  != PIN_NUM_TOUCH_RST,
              "SDMMC pins conflict with LCD or Touch GPIOs!");
static_assert((DISPLAY_INIT_X_GAP % 2) == 0,
              "CO5300 QSPI requires even x_gap and y_gap for 2-pixel alignment!");
static_assert(DESKBOT_IMU_INT2_GPIO != PIN_NUM_TOUCH_INT &&
              DESKBOT_IMU_INT2_GPIO != DESKBOT_SERVO_PAN_GPIO &&
              DESKBOT_IMU_INT2_GPIO != DESKBOT_SERVO_TILT_GPIO &&
              DESKBOT_IMU_INT2_GPIO != AUDIO_I2S_GPIO_DIN,
              "QMI8658 INT2 GPIO conflicts with existing board pins!");
