#include "wifi_board.h"
#include "config.h"
#include "deskbot_audio_codec.h"
#include "deskbot_audio_manager.h"
#include "deskbot_cloud_bridge.h"
#include "deskbot_dance_engine.h"
#include "deskbot_display.h"
#include "deskbot_mic_recorder.h"
#include "deskbot_motion.h"
#include "deskbot_music_jukebox.h"
#include "deskbot_music_manager.h"
#include "deskbot_music_types.h"
#include "deskbot_rtc_scheduler.h"
#include "deskbot_scenario_types.h"
#include "deskbot_sd_assets.h"
#include "deskbot_sd_scenarios.h"
#include "deskbot_sd_storage.h"
#include "deskbot_servo_hal.h"

#include "application.h"
#include "axp2101.h"
#include "button.h"
#include "esp_io_expander_tca9554.h"
#include "esp_lcd_co5300.h"
#include "i2c_device.h"
#include "mcp_server.h"
#include "power_save_timer.h"
#include "settings.h"

#include <driver/i2c_master.h>
#include <driver/spi_master.h>
#include <esp_heap_caps.h>
#include <esp_lcd_panel_vendor.h>
#include <esp_lcd_touch_cst9217.h>
#include <esp_log.h>
#include <esp_lvgl_port.h>
#include <nvs.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <lvgl.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#define TAG "Deskbot2Board"

namespace {

class DeskbotPmic : public Axp2101 {
public:
    DeskbotPmic(i2c_master_bus_handle_t i2c_bus, uint8_t addr) : Axp2101(i2c_bus, addr) {
        WriteReg(0x22, 0b110); // PWRON > OFFLEVEL as POWEROFF Source enable
        WriteReg(0x27, 0x10);  // hold 4s to power off
        WriteReg(0x80, 0x01);  // Enable DC1 only
        WriteReg(0x90, 0x00);
        WriteReg(0x91, 0x00);
        WriteReg(0x82, (3300 - 1500) / 100); // DC1 = 3.3V
        WriteReg(0x92, (3300 - 500) / 100);  // ALDO1 = 3.3V (MIC)
        WriteReg(0x90, 0x01);                // Enable ALDO1
        WriteReg(0x64, 0x02);                // CV charge voltage 4.1V
        WriteReg(0x61, 0x02);                // Precharge 50mA
        WriteReg(0x62, 0x08);                // Charge current 200mA
        WriteReg(0x63, 0x01);                // Termination 25mA
    }
};

#define LCD_OPCODE_WRITE_CMD (0x02ULL)

static const co5300_lcd_init_cmd_t kCo5300InitCmds[] = {
    {0xFE, (uint8_t[]){0x20}, 1, 0},
    {0x19, (uint8_t[]){0x10}, 1, 0},
    {0x1C, (uint8_t[]){0xA0}, 1, 0},
    {0xFE, (uint8_t[]){0x00}, 1, 0},
    {0xC4, (uint8_t[]){0x80}, 1, 0},
    // Note: DCS 0x3A (RGB565) is already issued by esp_lcd_co5300 based on bits_per_pixel = 16
    {0x35, (uint8_t[]){0x00}, 1, 0},
    {0x53, (uint8_t[]){0x20}, 1, 0},
    {0x51, (uint8_t[]){0xFF}, 1, 0},
    {0x63, (uint8_t[]){0xFF}, 1, 0},
    {0x2A, (uint8_t[]){static_cast<uint8_t>((DISPLAY_X_GAP >> 8) & 0xFF),
                       static_cast<uint8_t>(DISPLAY_X_GAP & 0xFF),
                       static_cast<uint8_t>(((DISPLAY_X_GAP + DISPLAY_WIDTH - 1) >> 8) & 0xFF),
                       static_cast<uint8_t>((DISPLAY_X_GAP + DISPLAY_WIDTH - 1) & 0xFF)}, 4, 0},
    {0x2B, (uint8_t[]){0x00, 0x00, 0x01, 0xD1}, 4, 600},
    {0x11, NULL, 0, 600},
    {0x29, NULL, 0, 0},
};

class Co5300Backlight : public Backlight {
public:
    explicit Co5300Backlight(esp_lcd_panel_io_handle_t panel_io) : Backlight(), panel_io_(panel_io) {}

protected:
    void SetBrightnessImpl(uint8_t brightness) override {
        auto display = Board::GetInstance().GetDisplay();
        DisplayLockGuard lock(display);
        uint8_t data[1] = {static_cast<uint8_t>((255U * brightness) / 100U)};
        int lcd_cmd = 0x51;
        lcd_cmd &= 0xff;
        lcd_cmd <<= 8;
        lcd_cmd |= LCD_OPCODE_WRITE_CMD << 24;
        esp_lcd_panel_io_tx_param(panel_io_, lcd_cmd, &data, sizeof(data));
    }

private:
    esp_lcd_panel_io_handle_t panel_io_;
};

deskbot::DeviceUiState MapXiaozhiState(DeviceState st) {
    switch (st) {
        case kDeviceStateListening:       return deskbot::DeviceUiState::kListening;
        case kDeviceStateSpeaking:        return deskbot::DeviceUiState::kSpeaking;
        case kDeviceStateConnecting:
        case kDeviceStateWifiConfiguring:
        case kDeviceStateActivating:
        case kDeviceStateUpgrading:       return deskbot::DeviceUiState::kConnecting;
        case kDeviceStateFatalError:      return deskbot::DeviceUiState::kError;
        case kDeviceStateIdle:
        default:                          return deskbot::DeviceUiState::kIdle;
    }
}

} // namespace

class WaveshareAmoled175Deskbot : public WifiBoard {
private:
    i2c_master_bus_handle_t i2c_bus_ = nullptr;
    DeskbotPmic* pmic_ = nullptr;
    Button boot_button_;
    deskbot_fw::DeskbotLcdDisplay* display_ = nullptr;
    Co5300Backlight* backlight_ = nullptr;
    esp_io_expander_handle_t io_expander_ = nullptr;
    PowerSaveTimer* power_save_timer_ = nullptr;

    deskbot_fw::Esp32ServoHal servo_hal_{DESKBOT_SERVO_PAN_GPIO, DESKBOT_SERVO_TILT_GPIO};
    deskbot::MotionEngine motion_{};
    SemaphoreHandle_t motion_mutex_ = nullptr;
    TaskHandle_t motion_task_ = nullptr;
    deskbot_fw::DeskbotAudioCodec* audio_codec_ = nullptr;
    deskbot_fw::DeskbotAudioManager audio_mgr_{};
    deskbot_fw::DeskbotMicRecorder mic_recorder_{};
    deskbot_fw::DeskbotMusicManager music_mgr_{};
    deskbot::DanceEngine dance_engine_{};
    deskbot_fw::DeskbotSdStorage sd_storage_{};
    deskbot_fw::DeskbotSdScenarioCatalog sd_scenarios_{};
    deskbot_fw::DeskbotSdAssets sd_assets_{};
    deskbot_fw::DeskbotMusicJukebox jukebox_{};
    deskbot_fw::DeskbotRtcScheduler rtc_scheduler_{};
    deskbot_fw::DeskbotCloudBridge cloud_bridge_{};
    std::unique_ptr<deskbot::ScenarioDef> mcp_scenario_buf_{};
    std::atomic<bool> music_in_sleep_mode_{false};
    esp_lcd_touch_handle_t touch_handle_ = nullptr;

    void InitializePowerSaveTimer() {
        // Idle 5 minutes (300 s) -> Power Save Mode (50% brightness); 30 minutes (1800 s) -> battery shutdown
        power_save_timer_ = new PowerSaveTimer(-1, 300, 1800);
        power_save_timer_->OnEnterSleepMode([this]() {
            music_in_sleep_mode_.store(true, std::memory_order_release);
            music_mgr_.SetSuspended(true);
            audio_mgr_.SetExternalMusicActive(false);
            if (display_ != nullptr) {
                display_->SetDeviceUiState(deskbot::DeviceUiState::kSleepy);
                display_->SetEmotion("sleepy");
                display_->SetPowerSaveMode(true);
            }
            if (motion_mutex_ && xSemaphoreTake(motion_mutex_, pdMS_TO_TICKS(15)) == pdTRUE) {
                dance_engine_.Reset(false);
                motion_.ClearMusicDanceOverride();
                motion_.SetDeviceState(deskbot::DeviceUiState::kSleepy);
                xSemaphoreGive(motion_mutex_);
            }
            audio_mgr_.SetDeviceState(deskbot::DeviceUiState::kSleepy);
            audio_mgr_.SetSleepMode(true);
            if (backlight_ != nullptr) {
                backlight_->SetBrightness(50);
            }
        });
        power_save_timer_->OnExitSleepMode([this]() {
            music_in_sleep_mode_.store(false, std::memory_order_release);
            if (display_ != nullptr) {
                display_->SetPowerSaveMode(false);
                display_->SetDeviceUiState(deskbot::DeviceUiState::kIdle);
                display_->SetEmotion("neutral");
            }
            if (motion_mutex_ && xSemaphoreTake(motion_mutex_, pdMS_TO_TICKS(15)) == pdTRUE) {
                motion_.SetDeviceState(deskbot::DeviceUiState::kIdle);
                xSemaphoreGive(motion_mutex_);
            }
            audio_mgr_.SetDeviceState(deskbot::DeviceUiState::kIdle);
            audio_mgr_.SetSleepMode(false);
            if (backlight_ != nullptr) {
                backlight_->RestoreBrightness();
            }
        });
        power_save_timer_->OnShutdownRequest([this]() {
            mic_recorder_.StopRecording(true);
            sd_storage_.Deinit();
            if (pmic_ != nullptr) {
                pmic_->PowerOff();
            }
        });
        power_save_timer_->SetEnabled(true);
    }

    void InitializeI2c() {
        i2c_master_bus_config_t cfg = {};
        cfg.i2c_port = I2C_NUM_0;
        cfg.sda_io_num = AUDIO_CODEC_I2C_SDA_PIN;
        cfg.scl_io_num = AUDIO_CODEC_I2C_SCL_PIN;
        cfg.clk_source = I2C_CLK_SRC_DEFAULT;
        cfg.flags.enable_internal_pullup = 1;
        ESP_ERROR_CHECK(i2c_new_master_bus(&cfg, &i2c_bus_));
    }

    void InitializeTca9554() {
        esp_err_t ret = esp_io_expander_new_i2c_tca9554(i2c_bus_, I2C_ADDRESS, &io_expander_);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "TCA9554 init failed: %s", esp_err_to_name(ret));
            return;
        }
        ESP_ERROR_CHECK(esp_io_expander_set_dir(io_expander_, IO_EXPANDER_PIN_NUM_4, IO_EXPANDER_INPUT));
    }

    void InitializeAxp2101() {
        ESP_LOGI(TAG, "Initializing AXP2101 PMIC");
        pmic_ = new DeskbotPmic(i2c_bus_, 0x34);
    }

    static bool SdExternalScenarioPicker(uint32_t rng_val,
                                         deskbot::ScenarioDef& out_def,
                                         void* user_data) {
        auto* self = static_cast<WaveshareAmoled175Deskbot*>(user_data);
        if (self == nullptr || !self->sd_storage_.IsMounted()) {
            return false;
        }
        return self->sd_scenarios_.PickWeightedIdle(rng_val, out_def);
    }

    void InitializeSdStorage() {
        mcp_scenario_buf_ = std::make_unique<deskbot::ScenarioDef>();
        sd_storage_.Init();
        sd_scenarios_.Init(&sd_storage_);
        sd_assets_.Init(&sd_storage_);
        if (sd_storage_.IsMounted()) {
            sd_scenarios_.Scan();
        }
    }

    bool BackupConfigsToSd() {
        if (!sd_storage_.IsMounted()) {
            return false;
        }
        const auto mcfg = music_mgr_.GetConfig();
        const auto acfg = audio_mgr_.GetConfig();
        const auto wcfg = LoadWeatherFromNvs();
        char json_buf[384]{};
        const int n = std::snprintf(
            json_buf, sizeof(json_buf),
            "{\n"
            "  \"audio\": {\"enabled\":%u,\"volume_pct\":%u,\"idle_sfx\":%u,\"idle_vol\":%u,\"quiet_sleep\":%u,\"sd_pack\":\"%s\"},\n"
            "  \"music\": {\"enabled\":%u,\"auto_detect\":%u,\"sens\":%u,\"intensity\":%u,\"style\":%u},\n"
            "  \"weather\": {\"condition\":\"%s\",\"temp_c\":%d}\n"
            "}\n",
            static_cast<unsigned>(acfg.enabled),
            static_cast<unsigned>(acfg.volume_pct),
            static_cast<unsigned>(acfg.idle_sfx_enabled),
            static_cast<unsigned>(acfg.idle_volume_pct),
            static_cast<unsigned>(acfg.quiet_in_sleep),
            audio_mgr_.GetSoundPackName(),
            static_cast<unsigned>(mcfg.enabled),
            static_cast<unsigned>(mcfg.auto_detect),
            static_cast<unsigned>(mcfg.sensitivity_pct),
            static_cast<unsigned>(mcfg.dance_intensity_pct),
            static_cast<unsigned>(mcfg.preferred_style),
            deskbot::WeatherToName(static_cast<deskbot::WeatherCondition>(wcfg.condition)),
            static_cast<int>(wcfg.temp_c));
        if (n <= 0 || static_cast<size_t>(n) >= sizeof(json_buf)) {
            return false;
        }
        return sd_storage_.WriteFileAtomic("backup/nvs_config.json", json_buf, static_cast<size_t>(n));
    }

    void InitializeSpi() {
        spi_bus_config_t buscfg = {};
        buscfg.sclk_io_num = EXAMPLE_PIN_NUM_LCD_PCLK;
        buscfg.data0_io_num = EXAMPLE_PIN_NUM_LCD_DATA0;
        buscfg.data1_io_num = EXAMPLE_PIN_NUM_LCD_DATA1;
        buscfg.data2_io_num = EXAMPLE_PIN_NUM_LCD_DATA2;
        buscfg.data3_io_num = EXAMPLE_PIN_NUM_LCD_DATA3;
        // Unused Octal SPI data lines MUST be -1 (GPIO_NUM_NC), never 0 (GPIO0 = BOOT button)
        buscfg.data4_io_num = -1;
        buscfg.data5_io_num = -1;
        buscfg.data6_io_num = -1;
        buscfg.data7_io_num = -1;
        buscfg.max_transfer_sz = DISPLAY_WIDTH * DISPLAY_HEIGHT * sizeof(uint16_t);
        buscfg.flags = SPICOMMON_BUSFLAG_QUAD;
        ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &buscfg, SPI_DMA_CH_AUTO));
    }

    void InitializeDisplay() {
        esp_lcd_panel_io_handle_t panel_io = nullptr;
        esp_lcd_panel_handle_t panel = nullptr;

        esp_lcd_panel_io_spi_config_t io_config = {};
        io_config.cs_gpio_num = EXAMPLE_PIN_NUM_LCD_CS;
        io_config.dc_gpio_num = GPIO_NUM_NC;
        io_config.spi_mode = 0;
        io_config.pclk_hz = 40 * 1000 * 1000;
        io_config.trans_queue_depth = 10;
        io_config.lcd_cmd_bits = 32;
        io_config.lcd_param_bits = 8;
        io_config.flags.quad_mode = true;
        ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(SPI2_HOST, &io_config, &panel_io));

        const co5300_vendor_config_t vendor_config = {
            .init_cmds = &kCo5300InitCmds[0],
            .init_cmds_size = sizeof(kCo5300InitCmds) / sizeof(co5300_lcd_init_cmd_t),
            .flags = {.use_qspi_interface = 1},
        };

        esp_lcd_panel_dev_config_t panel_config = {};
        panel_config.reset_gpio_num = EXAMPLE_PIN_NUM_LCD_RST;
        panel_config.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
        panel_config.bits_per_pixel = 16;
        panel_config.vendor_config = const_cast<co5300_vendor_config_t*>(&vendor_config);
        ESP_ERROR_CHECK(esp_lcd_new_panel_co5300(panel_io, &panel_config, &panel));
        esp_lcd_panel_reset(panel);
        esp_lcd_panel_init(panel);
        esp_lcd_panel_invert_color(panel, false);
        ESP_ERROR_CHECK(esp_lcd_panel_mirror(panel, DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y));

        // Clear full native CO5300 GRAM width (480x466) to black so unwritten margin columns never glow green.
        {
            ESP_ERROR_CHECK(esp_lcd_panel_set_gap(panel, 0, 0));
            constexpr int kClearLines = 16;
            std::vector<uint16_t> black_strip(static_cast<size_t>(DISPLAY_GRAM_WIDTH) * kClearLines, 0x0000);
            for (int y = 0; y < DISPLAY_HEIGHT; y += kClearLines) {
                const int y_end = std::min(DISPLAY_HEIGHT, y + kClearLines);
                esp_lcd_panel_draw_bitmap(panel, 0, y, DISPLAY_GRAM_WIDTH, y_end, black_strip.data());
            }
        }
        ESP_ERROR_CHECK(esp_lcd_panel_set_gap(panel, DISPLAY_X_GAP, DISPLAY_Y_GAP));
        ESP_LOGI(TAG, "CO5300 panel ready (mirror=(%d,%d), gap=(%d,%d))",
                 DISPLAY_MIRROR_X ? 1 : 0, DISPLAY_MIRROR_Y ? 1 : 0,
                 DISPLAY_X_GAP, DISPLAY_Y_GAP);
        esp_lcd_panel_disp_on_off(panel, true);

        display_ = new deskbot_fw::DeskbotLcdDisplay(
            panel_io, panel, DISPLAY_WIDTH, DISPLAY_HEIGHT,
            DISPLAY_OFFSET_X, DISPLAY_OFFSET_Y,
            DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y, DISPLAY_SWAP_XY);
        display_->SetSdStorage(&sd_storage_);
        display_->SetAssetsAppliedCallback([this]() {
            sd_assets_.ApplyBootOverrides(display_);
        });

        display_->SetEmotionCallback([this](deskbot::EmotionId emo) {
            if (motion_mutex_ && xSemaphoreTake(motion_mutex_, pdMS_TO_TICKS(15)) == pdTRUE) {
                motion_.PlayEmotion(emo);
                xSemaphoreGive(motion_mutex_);
            }
            audio_mgr_.PlayEmotion(emo);
        });

        backlight_ = new Co5300Backlight(panel_io);
        backlight_->RestoreBrightness();

        const auto saved_weather = LoadWeatherFromNvs();
        if (saved_weather.condition != static_cast<uint8_t>(deskbot::WeatherCondition::kUnknown)) {
            display_->SetWeather(static_cast<deskbot::WeatherCondition>(saved_weather.condition),
                                 saved_weather.temp_c, false);
        }
        const auto saved_ui = LoadUiConfigFromNvs();
        auto theme = deskbot::GetBuiltinEyeTheme(saved_ui.eye_theme);
        theme.blink_sound = (saved_ui.blink_sound_enabled != 0U);
        theme.blink_vol_pct = saved_ui.blink_vol_pct;
        display_->ApplyEyeTheme(theme);

        if (sd_storage_.IsMounted() && sd_scenarios_.Count() > 0U) {
            display_->SetExternalScenarioPicker(&WaveshareAmoled175Deskbot::SdExternalScenarioPicker, this, 50U);
        }
    }

    void InitializeTouch() {
        esp_lcd_touch_config_t tp_cfg = {};
        tp_cfg.x_max = DISPLAY_WIDTH - 1;
        tp_cfg.y_max = DISPLAY_HEIGHT - 1;
        tp_cfg.rst_gpio_num = PIN_NUM_TOUCH_RST;
        tp_cfg.int_gpio_num = PIN_NUM_TOUCH_INT;
        tp_cfg.levels.reset = 0;
        tp_cfg.levels.interrupt = 0;
        // CST9217 digitizer is natively mounted 180 deg opposite CO5300 0-deg GRAM:
        // 0 deg display (mirror=false) -> touch mirror=1; 180 deg display (mirror=true) -> touch mirror=0.
        tp_cfg.flags.swap_xy  = DISPLAY_SWAP_XY ? 1 : 0;
        tp_cfg.flags.mirror_x = DISPLAY_MIRROR_X ? 0 : 1;
        tp_cfg.flags.mirror_y = DISPLAY_MIRROR_Y ? 0 : 1;

        esp_lcd_panel_io_handle_t tp_io_handle = nullptr;
        esp_lcd_panel_io_i2c_config_t tp_io_config = ESP_LCD_TOUCH_IO_I2C_CST9217_CONFIG();
        tp_io_config.scl_speed_hz = 400 * 1000;
        ESP_ERROR_CHECK(esp_lcd_new_panel_io_i2c(i2c_bus_, &tp_io_config, &tp_io_handle));
        ESP_ERROR_CHECK(esp_lcd_touch_new_i2c_cst9217(tp_io_handle, &tp_cfg, &touch_handle_));

        const lvgl_port_touch_cfg_t touch_cfg = {
            .disp = lv_display_get_default(),
            .handle = touch_handle_,
        };
        lvgl_port_add_touch(&touch_cfg);
        ESP_LOGI(TAG, "CST9217 touch panel initialized (mirror_x=%u, mirror_y=%u, rot180=%d)",
                 static_cast<unsigned>(tp_cfg.flags.mirror_x),
                 static_cast<unsigned>(tp_cfg.flags.mirror_y),
                 DISPLAY_ROTATE_180);
    }

    void InitializeButtons() {
        boot_button_.OnClick([this]() {
            auto& app = Application::GetInstance();
            if (app.GetDeviceState() == kDeviceStateStarting) {
                EnterWifiConfigMode();
                return;
            }
            app.ToggleChatState();
        });

#if CONFIG_USE_DEVICE_AEC
        boot_button_.OnDoubleClick([this]() {
            auto& app = Application::GetInstance();
            if (app.GetDeviceState() == kDeviceStateIdle) {
                app.SetAecMode(app.GetAecMode() == kAecOff ? kAecOnDeviceSide : kAecOff);
            }
        });
#endif
    }

    void InitializeMotionSubsystem() {
        motion_mutex_ = xSemaphoreCreateMutex();
        if (servo_hal_.Init()) {
            const auto cal = deskbot_fw::Esp32ServoHal::LoadCalibrationFromNvs();
            motion_.Init(&servo_hal_, cal);
        }
        xTaskCreatePinnedToCore(MotionTaskEntry, "deskbot_motion", 6144, this, 4, &motion_task_, 1);
    }

    void InitializeAudioSubsystem() {
        audio_codec_ = static_cast<deskbot_fw::DeskbotAudioCodec*>(GetAudioCodec());
        if (!audio_mgr_.Init(audio_codec_, display_, &sd_storage_)) {
            return;
        }
        if (display_ != nullptr) {
            display_->SetScenarioAudioCallback(
                [this](deskbot::SoundCueId cue, uint8_t vol_pct, int8_t pitch_semi, bool is_idle) {
                    audio_mgr_.PlayCue(cue, vol_pct, pitch_semi, is_idle, is_idle ? 14U : 20U);
                });
            display_->SetScenarioAudioAssetCallback(
                [this](deskbot::SoundCueId fallback_cue,
                       const char* asset_path,
                       uint8_t vol_pct,
                       int8_t pitch_semi,
                       bool is_idle) {
                    audio_mgr_.PlayScenarioAudio(fallback_cue, asset_path, vol_pct, pitch_semi, is_idle);
                });
            display_->SetTouchAudioCallback(
                [this](int32_t x, int32_t y, bool pressed, int32_t screen_sz) {
                    audio_mgr_.OnTouch(x, y, pressed, screen_sz);
                });
            display_->SetBlinkAudioCallback(
                [this](deskbot::BlinkKind kind) {
                    audio_mgr_.OnEyeBlink(kind);
                });
        }
        const auto saved_ui = LoadUiConfigFromNvs();
        audio_mgr_.SetBlinkSoundConfig(saved_ui.blink_sound_enabled != 0U, saved_ui.blink_vol_pct);
        jukebox_.Init(&sd_storage_, &audio_mgr_);
        mic_recorder_.Init(audio_codec_, &sd_storage_);
    }

    void InitializeMusicSubsystem() {
        if (audio_codec_ == nullptr) {
            audio_codec_ = static_cast<deskbot_fw::DeskbotAudioCodec*>(GetAudioCodec());
        }
        if (music_mgr_.Init(audio_codec_)) {
            const auto mcfg = music_mgr_.GetConfig();
            if (motion_mutex_ && xSemaphoreTake(motion_mutex_, pdMS_TO_TICKS(15)) == pdTRUE) {
                dance_engine_.Init(mcfg);
                xSemaphoreGive(motion_mutex_);
            } else {
                dance_engine_.Init(mcfg);
            }
        }
    }

    static void MotionTaskEntry(void* arg) {
        auto* self = static_cast<WaveshareAmoled175Deskbot*>(arg);
        self->RunMotionLoop();
    }

    void RunMotionLoop() {
        // Staggered power-on delay to let 5V rail & Wi-Fi boot current settle before moving MG90S
        vTaskDelay(pdMS_TO_TICKS(800));

        TickType_t last_wake = xTaskGetTickCount();
        DeviceState last_app_state = kDeviceStateUnknown;
        bool deferred_audio_listening = false;
        uint32_t tick_counter = 0;
        bool last_gaze_lead = false;
        float last_gaze_x = 0.0f;
        float last_gaze_y = 0.0f;

        while (true) {
            vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(20)); // Deterministic 50 Hz servo period
            tick_counter++;

            const DeviceState app_state = Application::GetInstance().GetDeviceState();
            if (app_state == kDeviceStateActivating) {
                sd_assets_.ApplyBootOverrides(display_);
            }
            if (app_state != last_app_state) {
                const DeviceState prev_app_state = last_app_state;
                last_app_state = app_state;
                const auto ui_state = MapXiaozhiState(app_state);
                if (display_ != nullptr) {
                    display_->SetDeviceUiState(ui_state);
                }
                if (xSemaphoreTake(motion_mutex_, pdMS_TO_TICKS(10)) == pdTRUE) {
                    motion_.SetDeviceState(ui_state);
                    if (prev_app_state == kDeviceStateIdle && app_state == kDeviceStateConnecting) {
                        motion_.PlayGesture(deskbot::GestureId::kWakeUp);
                    }
                    xSemaphoreGive(motion_mutex_);
                }
                if (prev_app_state == kDeviceStateIdle && app_state == kDeviceStateConnecting) {
                    audio_mgr_.PlayWakeAck();
                }
                if (ui_state == deskbot::DeviceUiState::kListening && audio_mgr_.IsWakeAckInGrace()) {
                    deferred_audio_listening = true;
                } else {
                    deferred_audio_listening = false;
                    audio_mgr_.SetDeviceState(ui_state);
                }
            } else if (deferred_audio_listening && !audio_mgr_.IsWakeAckInGrace()) {
                deferred_audio_listening = false;
                audio_mgr_.SetDeviceState(MapXiaozhiState(app_state));
            }

            // Any touch on the AMOLED screen wakes PowerSaveTimer cleanly outside the LVGL lock
            if (display_ != nullptr && display_->ConsumeTouchWakeRequest()) {
                if (power_save_timer_ != nullptr) {
                    power_save_timer_->WakeUp();
                }
                if (rtc_scheduler_.IsRinging()) {
                    rtc_scheduler_.Dismiss();
                    audio_mgr_.StopBgm();
                }
            }

            // 1 Hz Jukebox auto-advance & PCF85063 RTC Alarm/Routine Scheduler
            if ((tick_counter % 50U) == 0U) {
                char next_fam[24]{};
                if (jukebox_.Tick(next_fam, sizeof(next_fam)) && next_fam[0] != '\0' &&
                    MapXiaozhiState(app_state) == deskbot::DeviceUiState::kIdle &&
                    display_ != nullptr && sd_storage_.IsMounted() && mcp_scenario_buf_) {
                    if (sd_scenarios_.LoadByNameOrFamily(next_fam, *mcp_scenario_buf_, false)) {
                        display_->PlayCustomScenario(*mcp_scenario_buf_, 12000U, 20);
                    }
                }
                deskbot_fw::RtcTriggerEvent rtc_ev{};
                rtc_scheduler_.Tick1Hz(rtc_ev);
                if (rtc_ev.triggered) {
                    if (power_save_timer_ != nullptr) {
                        power_save_timer_->WakeUp();
                    }
                    if (rtc_ev.kind == 1U) {
                        audio_mgr_.PlaySdFile(rtc_ev.sound_path, rtc_ev.volume_pct, false, 30U);
                    } else if (rtc_ev.kind == 2U) {
                        audio_mgr_.StartBgm(rtc_ev.sound_path, rtc_ev.volume_pct, true, 1800000U);
                    } else {
                        audio_mgr_.StartBgm(rtc_ev.sound_path, rtc_ev.volume_pct, true, 180000U);
                    }
                    if (rtc_ev.scenario_family[0] != '\0' && display_ != nullptr &&
                        sd_storage_.IsMounted() && mcp_scenario_buf_) {
                        if (sd_scenarios_.LoadByNameOrFamily(rtc_ev.scenario_family, *mcp_scenario_buf_, false)) {
                            display_->PlayCustomScenario(*mcp_scenario_buf_, 12000U, 28);
                        }
                    }
                }
            }

            // Music detection & Beat-locked dance state bridge (auto-dances only in Idle, mutes EMO SFX)
            const auto ui_now = MapXiaozhiState(app_state);
            const deskbot::MusicConfigNvs mcfg = music_mgr_.GetConfig();
            const bool in_sleep = music_in_sleep_mode_.load(std::memory_order_acquire);
            const bool idle_ready =
                (ui_now == deskbot::DeviceUiState::kIdle) && !in_sleep && (mcfg.enabled != 0U);
            music_mgr_.SetSuspended(!idle_ready);

            const bool self_audio =
                (audio_codec_ != nullptr && audio_codec_->HasRecentTts(250000LL)) ||
                audio_mgr_.IsPlaying();
            music_mgr_.SetExternalSelfAudio(self_audio);

            const auto& mot_pre = motion_.GetTelemetry();
            const float servo_act = std::min(
                1.0f,
                (std::fabs(mot_pre.pan_vel_dps) + std::fabs(mot_pre.tilt_vel_dps)) / 200.0f);
            music_mgr_.SetServoActivity(servo_act);

            deskbot::MusicFrame mf = music_mgr_.GetLatestFrame();
            if (!idle_ready) {
                mf.external_music_active = false;
                mf.state = deskbot::MusicDetectState::kSuspended;
            }
            audio_mgr_.SetExternalMusicActive(mf.external_music_active);
            if (display_ != nullptr) {
                display_->SetMusicFrame(mf, mcfg.show_bpm_badge != 0U);
            }

            // Forward any ScenarioEngine motion keyframes to MotionEngine safely under motion_mutex_
            float sc_pan = 0.0f, sc_tilt = 0.0f, sc_dur = 400.0f;
            deskbot::EaseType sc_ease = deskbot::EaseType::kMinJerk;
            const bool has_sc_motion =
                (display_ != nullptr && display_->ConsumePendingMotion(sc_pan, sc_tilt, sc_dur, sc_ease));

            float gaze_x = 0.0f, gaze_y = 0.0f;
            bool gaze_lead = false;
            if (xSemaphoreTake(motion_mutex_, pdMS_TO_TICKS(10)) == pdTRUE) {
                if (has_sc_motion) {
                    motion_.SetTargetPose(sc_pan, sc_tilt, sc_dur, sc_ease);
                }
                if (idle_ready) {
                    const auto dpose = dance_engine_.Step(mf, motion_.GetEstimatedCurrentMa(), 20U);
                    motion_.SetMusicDanceOverride(dpose.blend_alpha > 0.001f,
                                                 dpose.pan_deg,
                                                 dpose.tilt_deg,
                                                 dpose.gaze_x,
                                                 dpose.gaze_y,
                                                 dpose.blend_alpha);
                } else {
                    dance_engine_.Reset(false);
                    motion_.ClearMusicDanceOverride();
                }
                motion_.Tick(20);
                gaze_lead = motion_.HasGazeLead();
                gaze_x = motion_.GetCoupledGazeX();
                gaze_y = motion_.GetCoupledGazeY();
                xSemaphoreGive(motion_mutex_);
            }
            if (display_ != nullptr) {
                const bool gaze_moved = gaze_lead && ((tick_counter % 2U) == 0U) &&
                                        (std::fabs(gaze_x - last_gaze_x) > 0.01f ||
                                         std::fabs(gaze_y - last_gaze_y) > 0.01f);
                if (gaze_lead != last_gaze_lead || gaze_moved) {
                    display_->SetGazeLead(gaze_x, gaze_y, gaze_lead);
                    last_gaze_lead = gaze_lead;
                    last_gaze_x = gaze_x;
                    last_gaze_y = gaze_y;
                }
            }

            // Periodic 30-second health & memory watermark telemetry (every 1500 ticks @ 50Hz)
            if ((tick_counter % 1500U) == 0U) {
                const auto& tel = motion_.GetTelemetry();
                deskbot_fw::DisplayPerfStats pstats{};
                if (display_ != nullptr) {
                    pstats = display_->GetPerfStats();
                }
                const auto mdbg = music_mgr_.GetDebugMetrics();
                const unsigned long dsp_max = static_cast<unsigned long>(music_mgr_.TakeDspMaxUs());
                const auto sd_info = sd_storage_.GetInfo();
                ESP_LOGI(TAG,
                         "Health | FreeHeap=%lu MinHeap=%lu DMAFree=%lu PSRAM=%lu MotionStackFree=%u SfxStackFree=%u MusicStackFree=%u | "
                         "FPS=%.1f TAvg=%.1fms RAvg=%.1fms RMax=%.1fms FWait=%.1fms (dbl=%d,lines=%u) | "
                         "Pan=%.1f(%u,%s) Tilt=%.1f(%u,%s) | SD=%s(%lluMB,sc=%u,pack=%s,mdl=%s,fnt=%s) | Music=%s(%.1fbpm,meter=%s,bar=%u/%u,sub=%s,vibe=%s,sc=%.2f,mic=%.3f,nf=%.5f,ref=%.3f,agc=%.0fx,per=%.2f,ton=%.2f,bas=%.2f,dsp=%lu/%luus,drops=%lu,psram=%d,therm=%.2f)",
                         static_cast<unsigned long>(esp_get_free_heap_size()),
                         static_cast<unsigned long>(esp_get_minimum_free_heap_size()),
                         static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_DMA)),
                         static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),
                         static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)),
                         static_cast<unsigned>(audio_mgr_.GetStackHighWaterMark()),
                         static_cast<unsigned>(music_mgr_.GetStackHighWaterMark()),
                         static_cast<double>(pstats.fps),
                         static_cast<double>(pstats.tick_avg_ms),
                         static_cast<double>(pstats.render_avg_ms),
                         static_cast<double>(pstats.render_max_ms),
                         static_cast<double>(pstats.flush_wait_avg_ms),
                         pstats.double_buffered ? 1 : 0,
                         static_cast<unsigned>(pstats.buf_lines),
                         static_cast<double>(tel.pan_deg), tel.pan_pulse_us, tel.pan_attached ? "ON" : "OFF",
                         static_cast<double>(tel.tilt_deg), tel.tilt_pulse_us, tel.tilt_attached ? "ON" : "OFF",
                         sd_info.mounted ? "OK" : "OFF",
                         static_cast<unsigned long long>(sd_info.free_bytes / (1024ULL * 1024ULL)),
                         static_cast<unsigned>(sd_scenarios_.Count()),
                         audio_mgr_.GetSoundPackName(),
                         sd_assets_.IsSdModelLoaded() ? sd_assets_.GetActiveModelName() : "flash",
                         sd_assets_.IsSdFontLoaded() ? sd_assets_.GetActiveFontName() : "flash",
                         deskbot::MusicDetectStateToName(mf.state),
                         static_cast<double>(mf.bpm),
                         deskbot::TimeSignatureToName(mf.meter),
                         static_cast<unsigned>(mf.bar_beat + 1U),
                         static_cast<unsigned>(mf.beats_per_bar),
                         deskbot::BeatSubdivisionToName(mf.subdivision),
                         deskbot::MusicVibeToName(mf.vibe),
                         static_cast<double>(mf.music_score),
                         static_cast<double>(music_mgr_.GetLatestMicRms()),
                         static_cast<double>(mdbg.noise_floor_rms),
                         static_cast<double>(music_mgr_.GetLatestRefRms()),
                         static_cast<double>(mdbg.agc_gain),
                         static_cast<double>(mdbg.periodicity),
                         static_cast<double>(mdbg.tonality),
                         static_cast<double>(mdbg.bass),
                         static_cast<unsigned long>(music_mgr_.GetDspAvgUs()),
                         dsp_max,
                         static_cast<unsigned long>(music_mgr_.GetRingDropCount()),
                         mdbg.psram_backed ? 1 : 0,
                         static_cast<double>(dance_engine_.GetThermalScale()));
            }
        }
    }

    __attribute__((noinline)) void InitializeJukeboxTool(McpServer& mcp) {
        mcp.AddTool("self.deskbot.music_jukebox",
                    "Control Deskbot-2 microSD Music Jukebox (genres: lofi, chiptune, synthwave, ambient, acoustic, holiday). "
                    "Actions: list, play, next, prev, pause, resume, stop, volume, status.",
                    PropertyList({
                        Property("action", kPropertyTypeString, std::string("status")),
                        Property("query", kPropertyTypeString, std::string("")),
                        Property("genre", kPropertyTypeString, std::string("all")),
                        Property("volume_pct", kPropertyTypeInteger, 72, 10, 100),
                        Property("shuffle", kPropertyTypeBoolean, false),
                        Property("repeat_one", kPropertyTypeBoolean, false),
                        Property("sleep_min", kPropertyTypeInteger, 0, 0, 180),
                    }),
                    [this](const PropertyList& props) -> ReturnValue {
                        const std::string action = props["action"].value<std::string>();
                        const std::string query = props["query"].value<std::string>();
                        const std::string genre = props["genre"].value<std::string>();
                        const int vol = props["volume_pct"].value<int>();
                        const bool shuffle = props["shuffle"].value<bool>();
                        const bool repeat_one = props["repeat_one"].value<bool>();
                        const int sleep_min = props["sleep_min"].value<int>();
                        if (action == "list") {
                            return std::string("{\"tracks\":") + jukebox_.ListTracksJson(genre.c_str(), 48U) + "}";
                        }
                        if (action == "stop") {
                            jukebox_.Stop();
                            return jukebox_.GetStatusJson();
                        }
                        if (action == "pause") {
                            jukebox_.Pause();
                            return jukebox_.GetStatusJson();
                        }
                        if (action == "resume") {
                            jukebox_.Resume();
                            return jukebox_.GetStatusJson();
                        }
                        if (action == "volume") {
                            jukebox_.SetVolume(static_cast<uint8_t>(vol));
                            return jukebox_.GetStatusJson();
                        }
                        char sc_fam[24]{};
                        bool ok = false;
                        if (action == "play") {
                            if (!sd_storage_.IsMounted()) {
                                return std::string("microSD is not mounted");
                            }
                            ok = jukebox_.Play(query.c_str(), genre.c_str(), static_cast<uint8_t>(vol),
                                               shuffle, repeat_one, static_cast<uint32_t>(std::max(0, sleep_min)),
                                               sc_fam, sizeof(sc_fam));
                        } else if (action == "next") {
                            ok = jukebox_.Next(sc_fam, sizeof(sc_fam));
                        } else if (action == "prev") {
                            ok = jukebox_.Prev(sc_fam, sizeof(sc_fam));
                        } else {
                            return jukebox_.GetStatusJson();
                        }
                        if (ok && sc_fam[0] != '\0' && display_ != nullptr && sd_storage_.IsMounted() && mcp_scenario_buf_) {
                            const bool is_speaking =
                                (Application::GetInstance().GetDeviceState() == kDeviceStateSpeaking);
                            if (!is_speaking && sd_scenarios_.LoadByNameOrFamily(sc_fam, *mcp_scenario_buf_, false)) {
                                display_->PlayCustomScenario(*mcp_scenario_buf_, 12000U, 22);
                            }
                        }
                        return ok ? jukebox_.GetStatusJson()
                                  : std::string("No matching music track found on microSD");
                    });
    }

    __attribute__((noinline)) void InitializeAlarmTool(McpServer& mcp) {
        PropertyList alarm_props;
        alarm_props.AddProperty(Property("action", kPropertyTypeString, std::string("list")));
        alarm_props.AddProperty(Property("id", kPropertyTypeInteger, 0, 0, 8));
        alarm_props.AddProperty(Property("hour", kPropertyTypeInteger, 7, 0, 23));
        alarm_props.AddProperty(Property("minute", kPropertyTypeInteger, 0, 0, 59));
        alarm_props.AddProperty(Property("days", kPropertyTypeInteger, 127, 0, 127));
        alarm_props.AddProperty(Property("kind", kPropertyTypeString, std::string("alarm")));
        alarm_props.AddProperty(Property("label", kPropertyTypeString, std::string("")));
        alarm_props.AddProperty(Property("sound", kPropertyTypeString, std::string("")));
        alarm_props.AddProperty(Property("scenario", kPropertyTypeString, std::string("")));
        alarm_props.AddProperty(Property("volume_pct", kPropertyTypeInteger, 85, 10, 100));
        alarm_props.AddProperty(Property("snooze_min", kPropertyTypeInteger, 5, 1, 60));
        alarm_props.AddProperty(Property("timer_min", kPropertyTypeInteger, 0, 0, 1440));
        alarm_props.AddProperty(Property("tz_offset_hr", kPropertyTypeInteger, 7, -12, 14));
        alarm_props.AddProperty(Property("epoch_utc", kPropertyTypeInteger, 0, 0, 2147483647));

        mcp.AddTool("self.deskbot.alarm_scheduler",
                    "Manage Deskbot-2 PCF85063 RTC alarms, daily reminders, relax timers, snooze & countdown timer. "
                    "Actions: list, set, delete, enable, disable, snooze, dismiss, timer, time, set_time.",
                    std::move(alarm_props),
                    [this](const PropertyList& props) -> ReturnValue {
                        const std::string action = props["action"].value<std::string>();
                        const int id = props["id"].value<int>();
                        if (action == "set") {
                            deskbot_fw::AlarmSlot slot{};
                            slot.id = static_cast<uint8_t>(id);
                            slot.hour = static_cast<uint8_t>(props["hour"].value<int>());
                            slot.minute = static_cast<uint8_t>(props["minute"].value<int>());
                            slot.days_mask = static_cast<uint8_t>(props["days"].value<int>());
                            const std::string kind_s = props["kind"].value<std::string>();
                            slot.kind = (kind_s == "reminder") ? 1U : ((kind_s == "relax") ? 2U : 0U);
                            slot.volume_pct = static_cast<uint8_t>(props["volume_pct"].value<int>());
                            std::snprintf(slot.label, sizeof(slot.label), "%.23s", props["label"].value<std::string>().c_str());
                            std::snprintf(slot.sound_path, sizeof(slot.sound_path), "%.47s", props["sound"].value<std::string>().c_str());
                            std::snprintf(slot.scenario_family, sizeof(slot.scenario_family), "%.23s", props["scenario"].value<std::string>().c_str());
                            rtc_scheduler_.SetAlarm(slot);
                        } else if (action == "delete") {
                            rtc_scheduler_.DeleteAlarm(static_cast<uint8_t>(id));
                        } else if (action == "enable") {
                            rtc_scheduler_.EnableAlarm(static_cast<uint8_t>(id), true);
                        } else if (action == "disable") {
                            rtc_scheduler_.EnableAlarm(static_cast<uint8_t>(id), false);
                        } else if (action == "snooze") {
                            rtc_scheduler_.Snooze(static_cast<uint8_t>(props["snooze_min"].value<int>()));
                            audio_mgr_.StopBgm();
                        } else if (action == "dismiss") {
                            rtc_scheduler_.Dismiss();
                            audio_mgr_.StopBgm();
                        } else if (action == "timer") {
                            const int tmin = props["timer_min"].value<int>();
                            if (tmin > 0) {
                                rtc_scheduler_.SetCountdownTimer(
                                    static_cast<uint32_t>(tmin),
                                    props["label"].value<std::string>().c_str(),
                                    props["sound"].value<std::string>().c_str());
                            }
                        } else if (action == "set_time") {
                            const int tz_hr = props["tz_offset_hr"].value<int>();
                            rtc_scheduler_.SetTimezoneOffsetMin(static_cast<int16_t>(tz_hr * 60));
                            const int ep = props["epoch_utc"].value<int>();
                            if (ep > 1704067200) {
                                rtc_scheduler_.SetUtcEpoch(static_cast<int64_t>(ep));
                            }
                        }
                        return rtc_scheduler_.GetStatusJson();
                    });
    }

    __attribute__((noinline)) void InitializeCloudTool(McpServer& mcp) {
        PropertyList p;
        p.AddProperty(Property("action", kPropertyTypeString, std::string("status")));
        p.AddProperty(Property("ws_url", kPropertyTypeString, std::string("")));
        p.AddProperty(Property("pull_base_url", kPropertyTypeString, std::string("")));
        p.AddProperty(Property("device_id", kPropertyTypeString, std::string("")));
        p.AddProperty(Property("secret", kPropertyTypeString, std::string("")));
        p.AddProperty(Property("enabled", kPropertyTypeBoolean, true));
        mcp.AddTool("self.deskbot.cloud_bridge",
                    "Configure Deskbot-2 Cloudflare remote Web Dashboard connection (deskbot.chotdiy.store). "
                    "Actions: status, configure, enable, disable, reconnect.",
                    std::move(p),
                    [this](const PropertyList& props) -> ReturnValue {
                        const std::string action = props["action"].value<std::string>();
                        if (action == "configure") {
                            cloud_bridge_.Configure(
                                props["enabled"].value<bool>(),
                                props["ws_url"].value<std::string>().c_str(),
                                props["pull_base_url"].value<std::string>().c_str(),
                                props["device_id"].value<std::string>().c_str(),
                                props["secret"].value<std::string>().c_str());
                        } else if (action == "enable") {
                            cloud_bridge_.SetEnabled(true);
                        } else if (action == "disable") {
                            cloud_bridge_.SetEnabled(false);
                        } else if (action == "reconnect") {
                            cloud_bridge_.RequestReconnect();
                        }
                        return cloud_bridge_.GetStatusJson();
                    });
    }

    __attribute__((noinline)) void InitializeMicDebugTool(McpServer& mcp) {
        PropertyList p;
        p.AddProperty(Property("action", kPropertyTypeString, std::string("status")));
        p.AddProperty(Property("duration_sec", kPropertyTypeInteger, 15, 1, 300));
        p.AddProperty(Property("mode", kPropertyTypeString, std::string("mic")));
        p.AddProperty(Property("filename", kPropertyTypeString, std::string("")));
        mcp.AddTool("self.deskbot.mic_recorder",
                    "Record ES7210 microphone audio to /sdcard/recordings/*.wav or inspect live mic levels. "
                    "Actions: status, start, stop, list.",
                    std::move(p),
                    [this](const PropertyList& props) -> ReturnValue {
                        const std::string action = props["action"].value<std::string>();
                        if (action == "list") {
                            return std::string("{\"recordings\":") + mic_recorder_.ListRecordingsJson(40U) + "}";
                        }
                        if (action == "start") {
                            if (power_save_timer_ != nullptr) {
                                power_save_timer_->WakeUp();
                            }
                            const int dur = props["duration_sec"].value<int>();
                            const std::string mode_s = props["mode"].value<std::string>();
                            const std::string fname = props["filename"].value<std::string>();
                            std::string out_path, out_err;
                            const bool ok = mic_recorder_.StartRecording(
                                static_cast<uint32_t>(std::max(1, dur)),
                                deskbot_fw::DeskbotMicRecorder::ModeFromName(mode_s.c_str()),
                                fname.c_str(),
                                out_path,
                                out_err);
                            if (!ok) {
                                return std::string("{\"ok\":false,\"error\":\"") + out_err + "\"}";
                            }
                            return mic_recorder_.GetStatusJson();
                        }
                        if (action == "stop") {
                            mic_recorder_.StopRecording(true);
                            return mic_recorder_.GetStatusJson();
                        }
                        return mic_recorder_.GetStatusJson();
                    });
    }

    std::string BuildCloudStatusPayload(bool with_type_telemetry) {
        int batt = 0;
        bool chg = false, dis = false;
        GetBatteryLevel(batt, chg, dis);
        sd_storage_.RefreshSpaceInfo();
        const auto sd_info = sd_storage_.GetInfo();
        const char* theme = (display_ != nullptr) ? display_->GetEyeThemeName() : "emo_classic";
        char buf[320]{};
        std::snprintf(buf, sizeof(buf),
                      "{%s\"batt\":%d,\"chg\":%s,\"heap\":%lu,\"psram\":%lu,"
                      "\"sd_mounted\":%s,\"sd_free_mb\":%llu,\"scenarios\":%u,"
                      "\"pack\":\"%.31s\",\"theme\":\"%.23s\",\"mic_rec\":%s}",
                      with_type_telemetry ? "\"type\":\"telemetry\"," : "",
                      batt,
                      chg ? "true" : "false",
                      static_cast<unsigned long>(esp_get_free_heap_size()),
                      static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),
                      sd_info.mounted ? "true" : "false",
                      static_cast<unsigned long long>(sd_info.free_bytes / (1024ULL * 1024ULL)),
                      static_cast<unsigned>(sd_scenarios_.Count()),
                      audio_mgr_.GetSoundPackName(),
                      theme,
                      mic_recorder_.IsRecording() ? "true" : "false");
        return std::string(buf);
    }

    bool HandleCloudRpc(const char* cmd, const cJSON* params, std::string& out_data, std::string& out_err) {
        if (std::strcmp(cmd, "get_status") == 0) {
            out_data = BuildCloudStatusPayload(false);
            return true;
        }
        if (std::strcmp(cmd, "sd_rescan") == 0) {
            sd_storage_.RefreshSpaceInfo();
            const size_t sc_cnt = sd_scenarios_.Scan();
            if (display_ != nullptr && sd_storage_.IsMounted() && sc_cnt > 0U) {
                display_->SetExternalScenarioPicker(
                    &WaveshareAmoled175Deskbot::SdExternalScenarioPicker, this, 50U);
            }
            audio_mgr_.SetSoundPack(audio_mgr_.GetSoundPackName(), false);
            jukebox_.Scan();
            out_data = BuildCloudStatusPayload(false);
            return true;
        }
        if (std::strcmp(cmd, "list_scenarios") == 0) {
            const cJSON* cat = cJSON_GetObjectItemCaseSensitive(params, "category");
            const cJSON* tag = cJSON_GetObjectItemCaseSensitive(params, "tag");
            out_data = std::string("{\"sd_families\":") +
                       sd_scenarios_.ListFamiliesJson(
                           cJSON_IsString(cat) ? cat->valuestring : "all",
                           cJSON_IsString(tag) ? tag->valuestring : "",
                           64U) +
                       "}";
            return true;
        }
        if (std::strcmp(cmd, "play_scenario") == 0 && display_ != nullptr) {
            const cJSON* nm = cJSON_GetObjectItemCaseSensitive(params, "name");
            const cJSON* dur = cJSON_GetObjectItemCaseSensitive(params, "duration_sec");
            const char* name = cJSON_IsString(nm) ? nm->valuestring : "";
            const uint32_t dms = static_cast<uint32_t>(std::max(0, cJSON_IsNumber(dur) ? dur->valueint : 12)) * 1000U;
            if (sd_storage_.IsMounted() && mcp_scenario_buf_ &&
                sd_scenarios_.LoadByNameOrFamily(name, *mcp_scenario_buf_, false)) {
                out_data = "{\"ok\":true}";
                return display_->PlayCustomScenario(*mcp_scenario_buf_, dms, 25);
            }
            if (display_->PlayScenario(name, dms)) {
                out_data = "{\"ok\":true}";
                return true;
            }
            out_err = "Scenario not found";
            return false;
        }
        if (std::strcmp(cmd, "stop_scenario") == 0 && display_ != nullptr) {
            display_->StopScenario(true);
            out_data = "{\"ok\":true}";
            return true;
        }
        if (std::strcmp(cmd, "set_eye_theme") == 0) {
            const cJSON* th = cJSON_GetObjectItemCaseSensitive(params, "theme");
            const cJSON* bs = cJSON_GetObjectItemCaseSensitive(params, "blink_sound");
            auto theme = deskbot::GetBuiltinEyeTheme(cJSON_IsString(th) ? th->valuestring : "emo_classic");
            if (cJSON_IsBool(bs)) {
                theme.blink_sound = cJSON_IsTrue(bs);
            }
            if (display_ != nullptr) {
                display_->ApplyEyeTheme(theme);
            }
            audio_mgr_.SetBlinkSoundConfig(theme.blink_sound, theme.blink_vol_pct);
            auto ui_cfg = MakeDefaultUiConfig();
            std::snprintf(ui_cfg.eye_theme, sizeof(ui_cfg.eye_theme), "%s", theme.name);
            ui_cfg.blink_sound_enabled = theme.blink_sound ? 1U : 0U;
            ui_cfg.blink_vol_pct = theme.blink_vol_pct;
            FinalizeUiConfig(ui_cfg);
            SaveUiConfigToNvs(ui_cfg);
            out_data = std::string("{\"theme\":\"") + theme.name + "\"}";
            return true;
        }
        if (std::strcmp(cmd, "set_sound_pack") == 0) {
            const cJSON* pk = cJSON_GetObjectItemCaseSensitive(params, "pack");
            const bool ok = audio_mgr_.SetSoundPack(cJSON_IsString(pk) ? pk->valuestring : "deskbot_core", true);
            out_data = std::string("{\"pack\":\"") + audio_mgr_.GetSoundPackName() + "\"}";
            return ok;
        }
        if (std::strcmp(cmd, "show_media") == 0 && display_ != nullptr) {
            const cJSON* mp = cJSON_GetObjectItemCaseSensitive(params, "path");
            const cJSON* ly = cJSON_GetObjectItemCaseSensitive(params, "layer");
            const cJSON* dur = cJSON_GetObjectItemCaseSensitive(params, "duration_sec");
            const char* path = cJSON_IsString(mp) ? mp->valuestring : "";
            if (std::strcmp(path, "hide_all") == 0) {
                display_->HideAllSdMedia();
                out_data = "{\"ok\":true}";
                return true;
            }
            const auto layer = (cJSON_IsString(ly) && std::strcmp(ly->valuestring, "background") == 0)
                                   ? deskbot_fw::MediaLayer::kBackground
                                   : deskbot_fw::MediaLayer::kForeground;
            const uint32_t dms = static_cast<uint32_t>(std::max(0, cJSON_IsNumber(dur) ? dur->valueint : 12)) * 1000U;
            const bool ok = display_->ShowSdMedia(path, layer, 1U, dms,
                                                  (layer == deskbot_fw::MediaLayer::kBackground) ? 185U : 255U);
            if (!ok) out_err = "Failed to display SD media";
            out_data = "{\"ok\":true}";
            return ok;
        }
        if (std::strcmp(cmd, "jukebox") == 0) {
            const cJSON* ac = cJSON_GetObjectItemCaseSensitive(params, "action");
            const char* act = cJSON_IsString(ac) ? ac->valuestring : "status";
            const cJSON* gr = cJSON_GetObjectItemCaseSensitive(params, "genre");
            const char* genre = cJSON_IsString(gr) ? gr->valuestring : "all";
            if (std::strcmp(act, "list") == 0) {
                out_data = std::string("{\"tracks\":") + jukebox_.ListTracksJson(genre, 48U) + "}";
                return true;
            }
            if (std::strcmp(act, "stop") == 0) jukebox_.Stop();
            else if (std::strcmp(act, "pause") == 0) jukebox_.Pause();
            else if (std::strcmp(act, "resume") == 0) jukebox_.Resume();
            else if (std::strcmp(act, "next") == 0) jukebox_.Next();
            else if (std::strcmp(act, "prev") == 0) jukebox_.Prev();
            else if (std::strcmp(act, "volume") == 0) {
                const cJSON* v = cJSON_GetObjectItemCaseSensitive(params, "volume_pct");
                jukebox_.SetVolume(static_cast<uint8_t>(cJSON_IsNumber(v) ? v->valueint : 72));
            } else if (std::strcmp(act, "play") == 0) {
                const cJSON* q = cJSON_GetObjectItemCaseSensitive(params, "query");
                const cJSON* v = cJSON_GetObjectItemCaseSensitive(params, "volume_pct");
                const cJSON* sh = cJSON_GetObjectItemCaseSensitive(params, "shuffle");
                const cJSON* rp = cJSON_GetObjectItemCaseSensitive(params, "repeat_one");
                jukebox_.Play(cJSON_IsString(q) ? q->valuestring : "",
                              genre,
                              static_cast<uint8_t>(cJSON_IsNumber(v) ? v->valueint : 72),
                              cJSON_IsBool(sh) && cJSON_IsTrue(sh),
                              cJSON_IsBool(rp) && cJSON_IsTrue(rp),
                              0U);
            }
            out_data = jukebox_.GetStatusJson();
            return true;
        }
        if (std::strcmp(cmd, "alarm") == 0) {
            const cJSON* ac = cJSON_GetObjectItemCaseSensitive(params, "action");
            const char* act = cJSON_IsString(ac) ? ac->valuestring : "list";
            const cJSON* id_o = cJSON_GetObjectItemCaseSensitive(params, "id");
            const uint8_t id = static_cast<uint8_t>(cJSON_IsNumber(id_o) ? id_o->valueint : 0);
            if (std::strcmp(act, "set") == 0) {
                deskbot_fw::AlarmSlot s{};
                s.id = id;
                const cJSON* hr = cJSON_GetObjectItemCaseSensitive(params, "hour");
                const cJSON* mn = cJSON_GetObjectItemCaseSensitive(params, "minute");
                const cJSON* dy = cJSON_GetObjectItemCaseSensitive(params, "days");
                const cJSON* kd = cJSON_GetObjectItemCaseSensitive(params, "kind");
                const cJSON* lb = cJSON_GetObjectItemCaseSensitive(params, "label");
                const cJSON* sd = cJSON_GetObjectItemCaseSensitive(params, "sound");
                const cJSON* sc = cJSON_GetObjectItemCaseSensitive(params, "scenario");
                s.hour = static_cast<uint8_t>(cJSON_IsNumber(hr) ? hr->valueint : 7);
                s.minute = static_cast<uint8_t>(cJSON_IsNumber(mn) ? mn->valueint : 0);
                s.days_mask = static_cast<uint8_t>(cJSON_IsNumber(dy) ? dy->valueint : 127);
                if (cJSON_IsString(kd)) {
                    s.kind = (std::strcmp(kd->valuestring, "reminder") == 0) ? 1U
                             : ((std::strcmp(kd->valuestring, "relax") == 0) ? 2U : 0U);
                }
                if (cJSON_IsString(lb)) std::snprintf(s.label, sizeof(s.label), "%.23s", lb->valuestring);
                if (cJSON_IsString(sd)) std::snprintf(s.sound_path, sizeof(s.sound_path), "%.47s", sd->valuestring);
                if (cJSON_IsString(sc)) std::snprintf(s.scenario_family, sizeof(s.scenario_family), "%.23s", sc->valuestring);
                rtc_scheduler_.SetAlarm(s);
            } else if (std::strcmp(act, "delete") == 0) rtc_scheduler_.DeleteAlarm(id);
            else if (std::strcmp(act, "snooze") == 0) { rtc_scheduler_.Snooze(5U); audio_mgr_.StopBgm(); }
            else if (std::strcmp(act, "dismiss") == 0) { rtc_scheduler_.Dismiss(); audio_mgr_.StopBgm(); }
            else if (std::strcmp(act, "timer") == 0) {
                const cJSON* tm = cJSON_GetObjectItemCaseSensitive(params, "timer_min");
                const cJSON* lb = cJSON_GetObjectItemCaseSensitive(params, "label");
                if (cJSON_IsNumber(tm) && tm->valueint > 0) {
                    rtc_scheduler_.SetCountdownTimer(static_cast<uint32_t>(tm->valueint),
                                                     cJSON_IsString(lb) ? lb->valuestring : "Timer");
                }
            } else if (std::strcmp(act, "set_time") == 0) {
                const cJSON* tz = cJSON_GetObjectItemCaseSensitive(params, "tz_offset_hr");
                const cJSON* ep = cJSON_GetObjectItemCaseSensitive(params, "epoch_utc");
                if (cJSON_IsNumber(tz)) rtc_scheduler_.SetTimezoneOffsetMin(static_cast<int16_t>(tz->valueint * 60));
                if (cJSON_IsNumber(ep)) rtc_scheduler_.SetUtcEpoch(static_cast<int64_t>(ep->valuedouble));
            }
            out_data = rtc_scheduler_.GetStatusJson();
            return true;
        }
        if (std::strcmp(cmd, "mic_debug") == 0) {
            const cJSON* ac = cJSON_GetObjectItemCaseSensitive(params, "action");
            const char* act = cJSON_IsString(ac) ? ac->valuestring : "status";

            auto build_mic_cfg_json = [this]() -> std::string {
                const auto mcfg = (audio_codec_ != nullptr)
                                      ? audio_codec_->GetMicConfig()
                                      : deskbot_fw::MakeDefaultMicConfig();
                const int spk_vol = (audio_codec_ != nullptr) ? audio_codec_->output_volume() : 70;
                const bool aec_on = (Application::GetInstance().GetAecMode() == kAecOnDeviceSide);
                char cfg_buf[352]{};
                std::snprintf(cfg_buf, sizeof(cfg_buf),
                              "{\"mic_mode\":\"%s\",\"mic1_gain_db\":%.1f,\"mic2_gain_db\":%.1f,"
                              "\"ref_gain_db\":%.1f,\"digital_gain_db\":%.1f,"
                              "\"hpf_enabled\":%s,\"limiter_enabled\":%s,"
                              "\"noise_gate_enabled\":%s,\"noise_gate_db\":%d,"
                              "\"aec_enabled\":%s,\"speaker_volume\":%d}",
                              deskbot_fw::MicModeToName(static_cast<deskbot_fw::MicInputMode>(mcfg.mic_mode)),
                              static_cast<double>(mcfg.mic1_gain_db),
                              static_cast<double>(mcfg.mic2_gain_db),
                              static_cast<double>(mcfg.ref_gain_db),
                              static_cast<double>(mcfg.digital_gain_db),
                              (mcfg.hpf_enabled != 0U) ? "true" : "false",
                              (mcfg.limiter_enabled != 0U) ? "true" : "false",
                              (mcfg.noise_gate_enabled != 0U) ? "true" : "false",
                              static_cast<int>(mcfg.noise_gate_db),
                              aec_on ? "true" : "false",
                              spk_vol);
                return std::string(cfg_buf);
            };

            if (std::strcmp(act, "status") == 0) {
                std::string st = mic_recorder_.GetStatusJson();
                const bool aec_on = (Application::GetInstance().GetAecMode() == kAecOnDeviceSide);
                const auto mf = music_mgr_.GetLatestFrame();
                const auto mdbg = music_mgr_.GetDebugMetrics();
                char extra[192]{};
                std::snprintf(extra, sizeof(extra),
                              ",\"aec_enabled\":%s,\"music_state\":\"%s\",\"music_bpm\":%.1f,"
                              "\"music_score\":%.2f,\"music_per\":%.2f,\"music_nf\":%.5f}",
                              aec_on ? "true" : "false",
                              deskbot::MusicDetectStateToName(mf.state),
                              static_cast<double>(mf.bpm),
                              static_cast<double>(mf.music_score),
                              static_cast<double>(mdbg.periodicity),
                              static_cast<double>(mdbg.noise_floor_rms));
                if (!st.empty() && st.back() == '}') {
                    st.pop_back();
                    st += extra;
                }
                out_data = std::move(st);
                return true;
            }
            if (std::strcmp(act, "get_config") == 0) {
                out_data = build_mic_cfg_json();
                return true;
            }
            if (std::strcmp(act, "set_config") == 0) {
                if (audio_codec_ == nullptr) {
                    out_err = "Audio codec unavailable";
                    return false;
                }
                auto mcfg = audio_codec_->GetMicConfig();
                const cJSON* mm = cJSON_GetObjectItemCaseSensitive(params, "mic_mode");
                const cJSON* g1 = cJSON_GetObjectItemCaseSensitive(params, "mic1_gain_db");
                const cJSON* g2 = cJSON_GetObjectItemCaseSensitive(params, "mic2_gain_db");
                const cJSON* gr = cJSON_GetObjectItemCaseSensitive(params, "ref_gain_db");
                const cJSON* gd = cJSON_GetObjectItemCaseSensitive(params, "digital_gain_db");
                const cJSON* hp = cJSON_GetObjectItemCaseSensitive(params, "hpf_enabled");
                const cJSON* lm = cJSON_GetObjectItemCaseSensitive(params, "limiter_enabled");
                const cJSON* ng = cJSON_GetObjectItemCaseSensitive(params, "noise_gate_enabled");
                const cJSON* ngdb = cJSON_GetObjectItemCaseSensitive(params, "noise_gate_db");
                const cJSON* ae = cJSON_GetObjectItemCaseSensitive(params, "aec_enabled");
                const cJSON* sv = cJSON_GetObjectItemCaseSensitive(params, "speaker_volume");

                if (cJSON_IsString(mm)) {
                    mcfg.mic_mode = static_cast<uint8_t>(deskbot_fw::MicModeFromName(mm->valuestring));
                }
                if (cJSON_IsNumber(g1)) mcfg.mic1_gain_db = static_cast<float>(g1->valuedouble);
                if (cJSON_IsNumber(g2)) mcfg.mic2_gain_db = static_cast<float>(g2->valuedouble);
                if (cJSON_IsNumber(gr)) mcfg.ref_gain_db = static_cast<float>(gr->valuedouble);
                if (cJSON_IsNumber(gd)) mcfg.digital_gain_db = static_cast<float>(gd->valuedouble);
                if (cJSON_IsBool(hp)) mcfg.hpf_enabled = cJSON_IsTrue(hp) ? 1U : 0U;
                if (cJSON_IsBool(lm)) mcfg.limiter_enabled = cJSON_IsTrue(lm) ? 1U : 0U;
                if (cJSON_IsBool(ng)) mcfg.noise_gate_enabled = cJSON_IsTrue(ng) ? 1U : 0U;
                if (cJSON_IsNumber(ngdb)) mcfg.noise_gate_db = static_cast<int8_t>(std::clamp(ngdb->valueint, -60, -20));
                audio_codec_->ApplyMicConfig(mcfg, true);
                music_mgr_.RequestRecalibrate();

                if (cJSON_IsNumber(sv)) {
                    audio_codec_->SetOutputVolume(std::clamp(sv->valueint, 0, 100));
                }
#if CONFIG_USE_DEVICE_AEC
                if (cJSON_IsBool(ae)) {
                    auto& app = Application::GetInstance();
                    const AecMode want = cJSON_IsTrue(ae) ? kAecOnDeviceSide : kAecOff;
                    if (app.GetAecMode() != want) {
                        app.SetAecMode(want);
                    }
                }
#else
                (void)ae;
#endif
                out_data = build_mic_cfg_json();
                return true;
            }
            if (std::strcmp(act, "reset_config") == 0) {
                if (audio_codec_ != nullptr) {
                    audio_codec_->ResetMicConfig(true);
                    music_mgr_.RequestRecalibrate();
                }
                out_data = build_mic_cfg_json();
                return true;
            }
            if (std::strcmp(act, "list") == 0) {
                out_data = std::string("{\"recordings\":") + mic_recorder_.ListRecordingsJson(40U) + "}";
                return true;
            }
            if (std::strcmp(act, "start") == 0) {
                if (power_save_timer_ != nullptr) {
                    power_save_timer_->WakeUp();
                }
                const cJSON* dur_o = cJSON_GetObjectItemCaseSensitive(params, "duration_sec");
                const cJSON* mode_o = cJSON_GetObjectItemCaseSensitive(params, "mode");
                const cJSON* fn_o = cJSON_GetObjectItemCaseSensitive(params, "filename");
                const uint32_t dur = static_cast<uint32_t>(
                    (cJSON_IsNumber(dur_o) && dur_o->valueint > 0) ? dur_o->valueint : 15);
                const char* mode_str = cJSON_IsString(mode_o) ? mode_o->valuestring : "mic_out";
                const char* fname = cJSON_IsString(fn_o) ? fn_o->valuestring : "";
                std::string out_path;
                if (!mic_recorder_.StartRecording(
                        dur,
                        deskbot_fw::DeskbotMicRecorder::ModeFromName(mode_str),
                        fname,
                        out_path,
                        out_err)) {
                    return false;
                }
                out_data = mic_recorder_.GetStatusJson();
                return true;
            }
            if (std::strcmp(act, "stop") == 0) {
                mic_recorder_.StopRecording(true);
                out_data = mic_recorder_.GetStatusJson();
                return true;
            }
            if (std::strcmp(act, "reset_stats") == 0) {
                mic_recorder_.ResetPeakAndClips();
                out_data = mic_recorder_.GetStatusJson();
                return true;
            }
            if (std::strcmp(act, "play") == 0) {
                const cJSON* p_o = cJSON_GetObjectItemCaseSensitive(params, "path");
                const cJSON* v_o = cJSON_GetObjectItemCaseSensitive(params, "volume_pct");
                const char* path = cJSON_IsString(p_o) ? p_o->valuestring : "";
                if (path[0] == '\0') {
                    out_err = "Missing recording path";
                    return false;
                }
                if (mic_recorder_.IsActivePath(path)) {
                    out_err = "Cannot play file while recording is still active";
                    return false;
                }
                const uint8_t vol = static_cast<uint8_t>(std::clamp(
                    cJSON_IsNumber(v_o) ? v_o->valueint : 90, 10, 100));
                bool deferred = false;
                if (!audio_mgr_.PlayExplicitSdFile(path, vol, deferred)) {
                    out_err = "Failed to play recording on Deskbot speaker";
                    return false;
                }
                out_data = std::string("{\"ok\":true,\"deferred\":") + (deferred ? "true" : "false") + "}";
                return true;
            }
            if (std::strcmp(act, "stop_play") == 0) {
                audio_mgr_.StopAll();
                out_data = "{\"ok\":true}";
                return true;
            }
            out_err = "Unknown mic_debug action";
            return false;
        }
        out_err = "Unknown RPC";
        return false;
    }

    __attribute__((noinline)) void InitializeCloudBridge() {
        cloud_bridge_.Init(
            &sd_storage_,
            [this]() { return BuildCloudStatusPayload(true); },
            [this](const char* cmd, const cJSON* params, std::string& out_data, std::string& out_err) {
                return HandleCloudRpc(cmd, params, out_data, out_err);
            },
            [this](const char* rel_path) {
                if (rel_path != nullptr && std::strncmp(rel_path, "music/", 6) == 0) {
                    audio_mgr_.StopBgm();
                } else if (rel_path != nullptr && std::strncmp(rel_path, "recordings/", 11) == 0) {
                    audio_mgr_.StopAll();
                    if (mic_recorder_.IsActivePath(rel_path)) {
                        mic_recorder_.StopRecording(true);
                    }
                } else if (rel_path != nullptr && std::strncmp(rel_path, "media/", 6) == 0 && display_ != nullptr) {
                    display_->HideAllSdMedia();
                }
            },
            [this](const char* rel_path) {
                if (rel_path == nullptr) return;
                if (std::strncmp(rel_path, "scenarios/", 10) == 0) {
                    sd_scenarios_.Scan();
                } else if (std::strncmp(rel_path, "music/", 6) == 0) {
                    jukebox_.Scan();
                } else if (std::strncmp(rel_path, "sounds/", 7) == 0) {
                    audio_mgr_.SetSoundPack(audio_mgr_.GetSoundPackName(), false);
                }
            });
    }

    void InitializeTools() {
        auto& mcp = McpServer::GetInstance();

        mcp.AddTool("self.system.reconfigure_wifi",
                    "End this conversation and enter WiFi configuration mode.\n"
                    "**CAUTION** You must ask the user to confirm this action.",
                    PropertyList(), [this](const PropertyList&) {
                        EnterWifiConfigMode();
                        return true;
                    });

        mcp.AddTool("self.deskbot.gesture",
                    "Perform a smooth 2-axis head gesture on Deskbot-2. "
                    "Supported names: home, nod, shake, look_around, wake_up.",
                    PropertyList({Property("name", kPropertyTypeString)}),
                    [this](const PropertyList& props) -> ReturnValue {
                        const std::string name = props["name"].value<std::string>();
                        deskbot::GestureId gid = deskbot::GestureId::kHome;
                        if (name == "nod") gid = deskbot::GestureId::kNodYes;
                        else if (name == "shake") gid = deskbot::GestureId::kShakeNo;
                        else if (name == "look_around") gid = deskbot::GestureId::kLookAround;
                        else if (name == "wake_up") gid = deskbot::GestureId::kWakeUp;
                        if (xSemaphoreTake(motion_mutex_, pdMS_TO_TICKS(20)) == pdTRUE) {
                            motion_.PlayGesture(gid);
                            xSemaphoreGive(motion_mutex_);
                        }
                        return std::string("Executed gesture: ") + name;
                    });

        mcp.AddTool("self.deskbot.look_at",
                    "Turn Deskbot-2 head smoothly to a Pan (-65..+65 deg) and Tilt (-20..+30 deg) angle.",
                    PropertyList({
                        Property("pan_deg", kPropertyTypeInteger, 0, -65, 65),
                        Property("tilt_deg", kPropertyTypeInteger, 0, -20, 30),
                        Property("duration_ms", kPropertyTypeInteger, 350, 80, 3000),
                    }),
                    [this](const PropertyList& props) -> ReturnValue {
                        const int pan = props["pan_deg"].value<int>();
                        const int tilt = props["tilt_deg"].value<int>();
                        const int dur = props["duration_ms"].value<int>();
                        if (xSemaphoreTake(motion_mutex_, pdMS_TO_TICKS(20)) == pdTRUE) {
                            motion_.SetTargetPose(static_cast<float>(pan), static_cast<float>(tilt),
                                                  static_cast<float>(dur));
                            xSemaphoreGive(motion_mutex_);
                        }
                        return true;
                    });

        mcp.AddTool("self.deskbot.diagnostics",
                    "Return Deskbot-2 hardware telemetry: heap, DMA SRAM, FPS/render ms, servo angles, battery.",
                    PropertyList(),
                    [this](const PropertyList&) -> ReturnValue {
                        int batt = 0;
                        bool chg = false, dis = false;
                        GetBatteryLevel(batt, chg, dis);
                        const auto& tel = motion_.GetTelemetry();
                        deskbot_fw::DisplayPerfStats pstats{};
                        if (display_ != nullptr) {
                            pstats = display_->GetPerfStats();
                        }
                        const auto acfg = audio_mgr_.GetConfig();
                        const auto mf_diag = music_mgr_.GetLatestFrame();
                        const auto sd_info = sd_storage_.GetInfo();
                        char buf[704];
                        std::snprintf(buf, sizeof(buf),
                                      "{\"free_heap\":%lu,\"min_heap\":%lu,\"free_dma_heap\":%lu,"
                                      "\"fps\":%.1f,\"tick_avg_ms\":%.1f,\"render_avg_ms\":%.1f,\"render_max_ms\":%.1f,"
                                      "\"flush_wait_ms\":%.1f,\"double_buf\":%s,\"buf_lines\":%u,"
                                      "\"pan_deg\":%.1f,\"tilt_deg\":%.1f,\"pwm_active\":%s,\"battery_pct\":%d,"
                                      "\"sfx_enabled\":%s,\"sfx_vol\":%u,\"sfx_playing\":%s,\"sfx_stack_free\":%lu,"
                                      "\"sd_mounted\":%s,\"sd_free_mb\":%llu,\"sd_scenarios\":%u,\"sd_pack\":\"%s\","
                                      "\"music_state\":\"%s\",\"music_bpm\":%.1f,\"music_stack_free\":%lu,"
                                      "\"music_drops\":%lu,\"dance_therm_scale\":%.2f}",
                                      static_cast<unsigned long>(esp_get_free_heap_size()),
                                      static_cast<unsigned long>(esp_get_minimum_free_heap_size()),
                                      static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_DMA)),
                                      static_cast<double>(pstats.fps),
                                      static_cast<double>(pstats.tick_avg_ms),
                                      static_cast<double>(pstats.render_avg_ms),
                                      static_cast<double>(pstats.render_max_ms),
                                      static_cast<double>(pstats.flush_wait_avg_ms),
                                      pstats.double_buffered ? "true" : "false",
                                      static_cast<unsigned>(pstats.buf_lines),
                                      static_cast<double>(tel.pan_deg),
                                      static_cast<double>(tel.tilt_deg),
                                      (tel.pan_attached || tel.tilt_attached) ? "true" : "false",
                                      batt,
                                      acfg.enabled ? "true" : "false",
                                      static_cast<unsigned>(acfg.volume_pct),
                                      audio_mgr_.IsPlaying() ? "true" : "false",
                                      static_cast<unsigned long>(audio_mgr_.GetStackHighWaterMark()),
                                      sd_info.mounted ? "true" : "false",
                                      static_cast<unsigned long long>(sd_info.free_bytes / (1024ULL * 1024ULL)),
                                      static_cast<unsigned>(sd_scenarios_.Count()),
                                      audio_mgr_.GetSoundPackName(),
                                      deskbot::MusicDetectStateToName(mf_diag.state),
                                      static_cast<double>(mf_diag.bpm),
                                      static_cast<unsigned long>(music_mgr_.GetStackHighWaterMark()),
                                      static_cast<unsigned long>(music_mgr_.GetRingDropCount()),
                                      static_cast<double>(dance_engine_.GetThermalScale()));
                        return std::string(buf);
                    });

        mcp.AddTool("self.deskbot.play_scenario",
                    "Play an animated visual scenario on Deskbot-2 (eyes + icons + particles + head motion). "
                    "Examples: christmas, tet_new_year, birthday, music_groove, music_lofi_chill, "
                    "music_disco_retro, music_rock_energy, music_acoustic_dream, music_waltz_grace, "
                    "music_swing_groove, coffee_break, yummy_food, "
                    "beach_chill, movie_night, spa_massage, web_search, coding_pc, deep_thinking, "
                    "weather_rain, weather_hot_sun, weather_snow_cold, weather_storm, weather_cloudy, "
                    "idle_butterfly, idle_cat_walk, idle_bouncing_ball, idle_peekaboo, idle_yawn_stretch, "
                    "idle_dog_play, idle_fish_swim, idle_gaming, "
                    "pomodoro_focus, battery_charging, imu_dizzy, or 'stop'.",
                    PropertyList({
                        Property("name", kPropertyTypeString),
                        Property("duration_sec", kPropertyTypeInteger, 0, 0, 120),
                    }),
                    [this](const PropertyList& props) -> ReturnValue {
                        const std::string name = props["name"].value<std::string>();
                        const int dur_sec = props["duration_sec"].value<int>();
                        if (display_ == nullptr) {
                            return false;
                        }
                        if (name == "stop" || name == "none") {
                            display_->StopScenario(true);
                            return std::string("Scenario stopped");
                        }
                        if (sd_storage_.IsMounted() && mcp_scenario_buf_) {
                            const bool is_speaking =
                                (Application::GetInstance().GetDeviceState() == kDeviceStateSpeaking);
                            if (sd_scenarios_.LoadByNameOrFamily(name.c_str(), *mcp_scenario_buf_, is_speaking)) {
                                const bool ok_sd = display_->PlayCustomScenario(
                                    *mcp_scenario_buf_, static_cast<uint32_t>(dur_sec) * 1000U, 25);
                                return ok_sd ? (std::string("Playing SD scenario: ") + mcp_scenario_buf_->name)
                                             : (std::string("Failed to play SD scenario: ") + name);
                            }
                        }
                        const bool ok = display_->PlayScenario(name.c_str(), static_cast<uint32_t>(dur_sec) * 1000U);
                        return ok ? (std::string("Playing scenario: ") + name)
                                  : (std::string("Unknown scenario: ") + name);
                    });

        mcp.AddTool("self.deskbot.sd_status",
                    "Inspect or manage Deskbot-2 microSD storage (action: 'status', 'rescan', 'backup_nvs').",
                    PropertyList({
                        Property("action", kPropertyTypeString, std::string("status")),
                    }),
                    [this](const PropertyList& props) -> ReturnValue {
                        const std::string action = props["action"].value<std::string>();
                        bool action_ok = true;
                        if (action == "rescan") {
                            if (!sd_storage_.IsMounted()) {
                                sd_storage_.Init();
                            }
                            sd_storage_.RefreshSpaceInfo();
                            const size_t sc_cnt = sd_scenarios_.Scan();
                            if (display_ != nullptr && sd_storage_.IsMounted() && sc_cnt > 0U) {
                                display_->SetExternalScenarioPicker(
                                    &WaveshareAmoled175Deskbot::SdExternalScenarioPicker, this, 50U);
                            }
                            audio_mgr_.SetSoundPack(audio_mgr_.GetSoundPackName(), false);
                            jukebox_.Scan();
                        } else if (action == "backup_nvs") {
                            action_ok = BackupConfigsToSd();
                        } else {
                            sd_storage_.RefreshSpaceInfo();
                        }
                        const auto info = sd_storage_.GetInfo();
                        char out[640]{};
                        std::snprintf(out, sizeof(out),
                                      "{\"mounted\":%s,\"action\":\"%s\",\"action_ok\":%s,\"card\":\"%s\","
                                      "\"clock_khz\":%lu,\"total_mb\":%llu,\"free_mb\":%llu,"
                                      "\"io_errors\":%lu,\"sd_scenarios\":%u,\"sound_pack\":\"%s\",\"pack_cues\":%u,"
                                      "\"sd_model\":\"%s\",\"sd_model_loaded\":%s,"
                                      "\"sd_font\":\"%s\",\"sd_font_loaded\":%s}",
                                      info.mounted ? "true" : "false",
                                      action.c_str(),
                                      action_ok ? "true" : "false",
                                      info.card_name,
                                      static_cast<unsigned long>(info.clock_khz),
                                      static_cast<unsigned long long>(info.total_bytes / (1024ULL * 1024ULL)),
                                      static_cast<unsigned long long>(info.free_bytes / (1024ULL * 1024ULL)),
                                      static_cast<unsigned long>(info.io_error_count),
                                      static_cast<unsigned>(sd_scenarios_.Count()),
                                      audio_mgr_.GetSoundPackName(),
                                      static_cast<unsigned>(audio_mgr_.GetSoundPackCueCount()),
                                      sd_assets_.GetActiveModelName(),
                                      sd_assets_.IsSdModelLoaded() ? "true" : "false",
                                      sd_assets_.GetActiveFontName(),
                                      sd_assets_.IsSdFontLoaded() ? "true" : "false");
                        return std::string(out);
                    });

        mcp.AddTool("self.deskbot.list_scenarios",
                    "List Deskbot-2 scenario families and variants from microSD (sd_families, each family has 4 non-repeating variants; "
                    "pass a family name to play_scenario to auto-pick a variant matching speech context) and built-in Flash.",
                    PropertyList({
                        Property("category", kPropertyTypeString, std::string("all")),
                        Property("tag", kPropertyTypeString, std::string("")),
                        Property("source", kPropertyTypeString, std::string("all")),
                    }),
                    [this](const PropertyList& props) -> ReturnValue {
                        const std::string cat = props["category"].value<std::string>();
                        const std::string tag = props["tag"].value<std::string>();
                        const std::string src = props["source"].value<std::string>();
                        std::string res = "{";
                        if (src == "all" || src == "sd") {
                            res += "\"sd_families\":";
                            res += sd_scenarios_.ListFamiliesJson(cat.c_str(), tag.c_str(), 64U);
                            res += ",\"sd\":";
                            res += sd_scenarios_.ListJson(cat.c_str(), tag.c_str(), 24U);
                        }
                        if (src == "all" || src == "builtin") {
                            if (res.size() > 1U) {
                                res += ",";
                            }
                            res += "\"builtin\":[";
                            bool first = true;
                            for (uint8_t i = 1; i < static_cast<uint8_t>(deskbot::ScenarioId::kCount); ++i) {
                                const char* nm = deskbot::ScenarioToName(static_cast<deskbot::ScenarioId>(i));
                                if (!first) {
                                    res += ",";
                                }
                                res += "\"";
                                res += nm;
                                res += "\"";
                                first = false;
                            }
                            res += "]";
                        }
                        res += "}";
                        return res;
                    });

        mcp.AddTool("self.deskbot.list_sd_audio",
                    "List playable .ogg (Opus) and .wav audio files stored on microSD "
                    "(folders: 'all', 'sfx', 'voice', 'music', 'alarms', 'relax', 'notify').",
                    PropertyList({
                        Property("folder", kPropertyTypeString, std::string("all")),
                    }),
                    [this](const PropertyList& props) -> ReturnValue {
                        const std::string folder = props["folder"].value<std::string>();
                        std::string out = "{\"mounted\":";
                        out += sd_storage_.IsMounted() ? "true" : "false";
                        out += ",\"folder\":\"";
                        out += folder;
                        out += "\",\"files\":";
                        out += audio_mgr_.ListSdAudioFilesJson(folder.c_str());
                        out += "}";
                        return out;
                    });

        mcp.AddTool("self.deskbot.play_sd_audio",
                    "Play an .ogg (Opus) or .wav audio file on microSD (call self.deskbot.list_sd_audio first if you don't know the filename; e.g. 'sfx/success.ogg', or 'stop').",
                    PropertyList({
                        Property("path", kPropertyTypeString),
                        Property("volume_pct", kPropertyTypeInteger, 90, 10, 100),
                    }),
                    [this](const PropertyList& props) -> ReturnValue {
                        const std::string path = props["path"].value<std::string>();
                        const int vol = props["volume_pct"].value<int>();
                        if (path == "stop") {
                            audio_mgr_.StopAll();
                            return std::string("Stopped SD audio");
                        }
                        if (!sd_storage_.IsMounted()) {
                            return std::string("microSD is not mounted");
                        }
                        bool deferred = false;
                        const bool ok = audio_mgr_.PlayExplicitSdFile(
                            path.c_str(), static_cast<uint8_t>(vol), deferred);
                        if (!ok) {
                            return std::string("File not found or audio disabled on SD: ") + path;
                        }
                        return deferred
                            ? (std::string("Queued SD audio (will play right after speech): ") + path)
                            : (std::string("Playing SD audio: ") + path);
                    });

        mcp.AddTool("self.deskbot.set_sound_pack",
                    "Switch Deskbot-2 EMO sound pack on microSD ('synth' for built-in DSP, or folder name under /sdcard/sounds/packs/).",
                    PropertyList({
                        Property("pack", kPropertyTypeString, std::string("synth")),
                    }),
                    [this](const PropertyList& props) -> ReturnValue {
                        const std::string pack = props["pack"].value<std::string>();
                        const bool ok = audio_mgr_.SetSoundPack(pack.c_str(), true);
                        std::string out = "{\"ok\":";
                        out += ok ? "true" : "false";
                        out += ",\"active_pack\":\"";
                        out += audio_mgr_.GetSoundPackName();
                        out += "\",\"cue_files\":";
                        out += std::to_string(audio_mgr_.GetSoundPackCueCount());
                        out += ",\"available\":";
                        out += audio_mgr_.ListSoundPacksJson();
                        out += "}";
                        return out;
                    });

        mcp.AddTool("self.deskbot.list_sd_media",
                    "List GIF, PNG, and RGB565 .bin media files on microSD (folders: 'all', 'gifs', 'sprites', 'wallpapers', 'eyes').",
                    PropertyList({
                        Property("folder", kPropertyTypeString, std::string("all")),
                    }),
                    [this](const PropertyList& props) -> ReturnValue {
                        const std::string folder = props["folder"].value<std::string>();
                        std::string out = "{\"mounted\":";
                        out += sd_storage_.IsMounted() ? "true" : "false";
                        out += ",\"folder\":\"";
                        out += folder;
                        out += "\",\"files\":";
                        out += (display_ != nullptr) ? display_->ListSdMediaJson(folder.c_str()) : "[]";
                        out += "}";
                        return out;
                    });

        mcp.AddTool("self.deskbot.search_sd_media",
                    "Search microSD GIF/PNG/.bin media files by keyword (folders: 'all', 'gifs', 'sprites', 'wallpapers', 'eyes').",
                    PropertyList({
                        Property("query", kPropertyTypeString),
                        Property("folder", kPropertyTypeString, std::string("all")),
                    }),
                    [this](const PropertyList& props) -> ReturnValue {
                        const std::string query = props["query"].value<std::string>();
                        const std::string folder = props["folder"].value<std::string>();
                        std::string out = "{\"mounted\":";
                        out += sd_storage_.IsMounted() ? "true" : "false";
                        out += ",\"query\":\"";
                        out += query;
                        out += "\",\"files\":";
                        out += (display_ != nullptr) ? display_->SearchSdMediaJson(query.c_str(), folder.c_str()) : "[]";
                        out += "}";
                        return out;
                    });

        mcp.AddTool("self.deskbot.show_sd_media",
                    "Display a GIF/PNG/.bin sticker or background from microSD on the AMOLED screen "
                    "(layer: 'foreground' or 'background'; pass 'hide' or 'hide_all' to clear).",
                    PropertyList({
                        Property("path", kPropertyTypeString),
                        Property("placement", kPropertyTypeString, std::string("center")),
                        Property("duration_sec", kPropertyTypeInteger, 10, 0, 120),
                        Property("layer", kPropertyTypeString, std::string("foreground")),
                    }),
                    [this](const PropertyList& props) -> ReturnValue {
                        if (display_ == nullptr) {
                            return false;
                        }
                        const std::string path = props["path"].value<std::string>();
                        const std::string layer_str = props["layer"].value<std::string>();
                        const auto layer = (layer_str == "background" || layer_str == "bg")
                                               ? deskbot_fw::MediaLayer::kBackground
                                               : deskbot_fw::MediaLayer::kForeground;
                        if (path == "hide_all") {
                            display_->HideAllSdMedia();
                            return std::string("All SD media hidden");
                        }
                        if (path == "hide" || path == "stop" || path == "none") {
                            display_->HideSdMedia(layer);
                            return std::string("SD media hidden");
                        }
                        if (!sd_storage_.IsMounted()) {
                            return std::string("microSD is not mounted");
                        }
                        const std::string place_str = props["placement"].value<std::string>();
                        uint8_t place = 1U;
                        if (place_str == "top") place = 0U;
                        else if (place_str == "bottom") place = 2U;
                        const int dur_sec = props["duration_sec"].value<int>();
                        const uint8_t opa = (layer == deskbot_fw::MediaLayer::kBackground) ? 185U : 255U;
                        const bool ok = display_->ShowSdMedia(
                            path.c_str(), layer, place, static_cast<uint32_t>(dur_sec) * 1000U, opa);
                        return ok ? (std::string("Showing SD media: ") + path)
                                  : (std::string("Failed to load SD media (missing or >360px): ") + path);
                    });

        mcp.AddTool("self.deskbot.set_eye_theme",
                    "Change Deskbot-2 eye visual theme and blink sound setting (persisted in NVS). "
                    "Themes: emo_classic, warm_amber, kawaii_sakura, cyber_mint, matrix_pixel, golden_sunset, ice_crystal, night_red.",
                    PropertyList({
                        Property("theme", kPropertyTypeString, std::string("emo_classic")),
                        Property("blink_sound", kPropertyTypeBoolean, true),
                    }),
                    [this](const PropertyList& props) -> ReturnValue {
                        const std::string theme_name = props["theme"].value<std::string>();
                        const bool blink_snd = props["blink_sound"].value<bool>();
                        auto theme = deskbot::GetBuiltinEyeTheme(theme_name.c_str());
                        theme.blink_sound = blink_snd;
                        if (display_ != nullptr) {
                            display_->ApplyEyeTheme(theme);
                        }
                        audio_mgr_.SetBlinkSoundConfig(theme.blink_sound, theme.blink_vol_pct);
                        auto ui_cfg = MakeDefaultUiConfig();
                        std::snprintf(ui_cfg.eye_theme, sizeof(ui_cfg.eye_theme), "%s", theme.name);
                        ui_cfg.blink_sound_enabled = theme.blink_sound ? 1U : 0U;
                        ui_cfg.blink_vol_pct = theme.blink_vol_pct;
                        FinalizeUiConfig(ui_cfg);
                        SaveUiConfigToNvs(ui_cfg);
                        char out[160]{};
                        std::snprintf(out, sizeof(out),
                                      "{\"theme\":\"%s\",\"blink_sound\":%s,\"blink_vol_pct\":%u}",
                                      theme.name,
                                      theme.blink_sound ? "true" : "false",
                                      static_cast<unsigned>(theme.blink_vol_pct));
                        return std::string(out);
                    });

        mcp.AddTool("self.deskbot.play_bgm",
                    "Control Deskbot-2 background music / relax ambient streamer on microSD "
                    "(action: 'play', 'stop', 'pause', 'resume', 'volume', 'status').",
                    PropertyList({
                        Property("action", kPropertyTypeString, std::string("status")),
                        Property("path", kPropertyTypeString, std::string("")),
                        Property("volume_pct", kPropertyTypeInteger, 75, 10, 100),
                        Property("loop", kPropertyTypeBoolean, true),
                        Property("sleep_min", kPropertyTypeInteger, 0, 0, 180),
                    }),
                    [this](const PropertyList& props) -> ReturnValue {
                        const std::string action = props["action"].value<std::string>();
                        const std::string path = props["path"].value<std::string>();
                        const int vol = props["volume_pct"].value<int>();
                        const bool loop = props["loop"].value<bool>();
                        const int sleep_min = props["sleep_min"].value<int>();
                        if (action == "stop") {
                            audio_mgr_.StopBgm();
                            return std::string("BGM stopped");
                        }
                        if (action == "pause") {
                            audio_mgr_.PauseBgm();
                            return std::string("BGM paused");
                        }
                        if (action == "resume") {
                            audio_mgr_.ResumeBgm();
                            return std::string("BGM resumed");
                        }
                        if (action == "volume") {
                            audio_mgr_.SetBgmVolume(static_cast<uint8_t>(vol));
                            return audio_mgr_.GetBgmStatusJson();
                        }
                        if (action == "play") {
                            if (!sd_storage_.IsMounted()) {
                                return std::string("microSD is not mounted");
                            }
                            const uint32_t sleep_ms = static_cast<uint32_t>(std::max(0, sleep_min)) * 60000U;
                            const bool ok = audio_mgr_.StartBgm(
                                path.c_str(), static_cast<uint8_t>(vol), loop, sleep_ms);
                            return ok ? audio_mgr_.GetBgmStatusJson()
                                      : (std::string("Failed to start BGM: ") + path);
                        }
                        return audio_mgr_.GetBgmStatusJson();
                    });

        InitializeJukeboxTool(mcp);
        InitializeAlarmTool(mcp);
        InitializeCloudTool(mcp);

        mcp.AddTool("self.deskbot.sd_models",
                    "List or select WakeNet/MultiNet .bin model on microSD ('list' or 'set' with name='flash' or file.bin; applies on reboot).",
                    PropertyList({
                        Property("action", kPropertyTypeString, std::string("list")),
                        Property("name", kPropertyTypeString, std::string("flash")),
                    }),
                    [this](const PropertyList& props) -> ReturnValue {
                        const std::string action = props["action"].value<std::string>();
                        const std::string name = props["name"].value<std::string>();
                        bool ok = true;
                        if (action == "set") {
                            ok = sd_assets_.SetActiveModel(name.c_str(), true);
                        }
                        std::string out = "{\"ok\":";
                        out += ok ? "true" : "false";
                        out += ",\"active_model\":\"";
                        out += sd_assets_.GetActiveModelName();
                        out += "\",\"loaded_from_sd\":";
                        out += sd_assets_.IsSdModelLoaded() ? "true" : "false";
                        out += ",\"reboot_required\":";
                        out += (action == "set" && ok) ? "true" : "false";
                        out += ",\"files\":";
                        out += sd_assets_.ListModelsJson();
                        out += "}";
                        return out;
                    });

        mcp.AddTool("self.deskbot.sd_fonts",
                    "List or select custom LVGL .bin font on microSD ('list' or 'set' with name='flash' or file.bin).",
                    PropertyList({
                        Property("action", kPropertyTypeString, std::string("list")),
                        Property("name", kPropertyTypeString, std::string("flash")),
                    }),
                    [this](const PropertyList& props) -> ReturnValue {
                        const std::string action = props["action"].value<std::string>();
                        const std::string name = props["name"].value<std::string>();
                        bool ok = true;
                        if (action == "set") {
                            ok = sd_assets_.SetActiveFont(name.c_str(), display_, true);
                        }
                        std::string out = "{\"ok\":";
                        out += ok ? "true" : "false";
                        out += ",\"active_font\":\"";
                        out += sd_assets_.GetActiveFontName();
                        out += "\",\"loaded_from_sd\":";
                        out += sd_assets_.IsSdFontLoaded() ? "true" : "false";
                        out += ",\"files\":";
                        out += sd_assets_.ListFontsJson();
                        out += "}";
                        return out;
                    });

        mcp.AddTool("self.deskbot.set_weather",
                    "Sync weather condition and ambient temperature (C) to Deskbot-2 (persisted in NVS).",
                    PropertyList({
                        Property("condition", kPropertyTypeString),
                        Property("temp_c", kPropertyTypeInteger, 26, -40, 60),
                        Property("show_now", kPropertyTypeBoolean, true),
                    }),
                    [this](const PropertyList& props) -> ReturnValue {
                        const std::string cond_str = props["condition"].value<std::string>();
                        const int temp_c = props["temp_c"].value<int>();
                        const bool show_now = props["show_now"].value<bool>();
                        const auto cond = deskbot::WeatherFromName(cond_str.c_str());
                        if (cond == deskbot::WeatherCondition::kUnknown) {
                            return std::string("Unknown weather condition (use: sunny, hot, cloudy, rain, storm, snow, cold)");
                        }
                        auto w = deskbot::MakeDefaultWeatherState();
                        w.condition = static_cast<uint8_t>(cond);
                        w.temp_c = static_cast<int8_t>(temp_c);
                        deskbot::FinalizeWeatherState(w);
                        SaveWeatherToNvs(w);
                        if (display_ != nullptr) {
                            display_->SetWeather(cond, static_cast<int8_t>(temp_c), show_now);
                        }
                        return std::string("Weather synced: ") + cond_str;
                    });

        mcp.AddTool("self.deskbot.play_sound",
                    "Play a synthesized EMO voice/SFX cue on Deskbot-2. "
                    "Examples: wake_ack, boot_greeting, emo_happy, emo_laughing, emo_loving, "
                    "emo_sad, emo_angry, emo_surprised, pet_purr, poke_react, ack_yes, ack_no, "
                    "curious, holiday_jingle, birthday_tune, groove_beat, cat_meow, dog_bark, zen_chime.",
                    PropertyList({
                        Property("name", kPropertyTypeString),
                        Property("volume_pct", kPropertyTypeInteger, 90, 10, 100),
                        Property("pitch_semitones", kPropertyTypeInteger, 0, -12, 12),
                    }),
                    [this](const PropertyList& props) -> ReturnValue {
                        const std::string name = props["name"].value<std::string>();
                        const int vol = props["volume_pct"].value<int>();
                        const int pitch = props["pitch_semitones"].value<int>();
                        bool deferred = false;
                        const bool ok = audio_mgr_.PlayExplicitCueByName(
                            name.c_str(),
                            static_cast<uint8_t>(vol),
                            static_cast<int8_t>(pitch),
                            deferred);
                        if (!ok) {
                            return std::string("Unknown sound cue or audio disabled: ") + name;
                        }
                        return deferred
                            ? (std::string("Queued EMO sound (will play right after speech): ") + name)
                            : (std::string("Playing EMO sound: ") + name);
                    });

        mcp.AddTool("self.deskbot.audio_config",
                    "Configure Deskbot-2 EMO voice SFX settings (persisted in NVS).",
                    PropertyList({
                        Property("enabled", kPropertyTypeBoolean, true),
                        Property("volume_pct", kPropertyTypeInteger, 78, 0, 100),
                        Property("idle_sfx_enabled", kPropertyTypeBoolean, true),
                        Property("idle_volume_pct", kPropertyTypeInteger, 55, 0, 100),
                        Property("quiet_in_sleep", kPropertyTypeBoolean, true),
                    }),
                    [this](const PropertyList& props) -> ReturnValue {
                        auto cfg = deskbot::MakeDefaultAudioConfig();
                        cfg.enabled = props["enabled"].value<bool>() ? 1U : 0U;
                        cfg.volume_pct = static_cast<uint8_t>(props["volume_pct"].value<int>());
                        cfg.idle_sfx_enabled = props["idle_sfx_enabled"].value<bool>() ? 1U : 0U;
                        cfg.idle_volume_pct = static_cast<uint8_t>(props["idle_volume_pct"].value<int>());
                        cfg.quiet_in_sleep = props["quiet_in_sleep"].value<bool>() ? 1U : 0U;
                        audio_mgr_.ApplyConfig(cfg, true);
                        const auto saved = audio_mgr_.GetConfig();
                        char out[192];
                        std::snprintf(out, sizeof(out),
                                      "{\"enabled\":%s,\"volume_pct\":%u,\"idle_sfx_enabled\":%s,"
                                      "\"idle_volume_pct\":%u,\"quiet_in_sleep\":%s}",
                                      saved.enabled ? "true" : "false",
                                      static_cast<unsigned>(saved.volume_pct),
                                      saved.idle_sfx_enabled ? "true" : "false",
                                      static_cast<unsigned>(saved.idle_volume_pct),
                                      saved.quiet_in_sleep ? "true" : "false");
                        return std::string(out);
                    });

        mcp.AddTool("self.deskbot.music_config",
                    "Configure Deskbot-2 ambient music detection & beat-locked dance settings (persisted in NVS).",
                    PropertyList({
                        Property("enabled", kPropertyTypeBoolean, true),
                        Property("auto_detect", kPropertyTypeBoolean, true),
                        Property("sensitivity_pct", kPropertyTypeInteger, 60, 0, 100),
                        Property("dance_intensity_pct", kPropertyTypeInteger, 80, 0, 100),
                        Property("preferred_style", kPropertyTypeString, std::string("auto")),
                        Property("show_bpm_badge", kPropertyTypeBoolean, true),
                        Property("max_continuous_min", kPropertyTypeInteger, 10, 1, 30),
                        Property("quiet_in_sleep", kPropertyTypeBoolean, true),
                    }),
                    [this](const PropertyList& props) -> ReturnValue {
                        deskbot::MusicConfigNvs cfg = music_mgr_.GetConfig();
                        cfg.enabled = props["enabled"].value<bool>() ? 1U : 0U;
                        cfg.auto_detect = props["auto_detect"].value<bool>() ? 1U : 0U;
                        cfg.sensitivity_pct = static_cast<uint8_t>(props["sensitivity_pct"].value<int>());
                        cfg.dance_intensity_pct = static_cast<uint8_t>(props["dance_intensity_pct"].value<int>());
                        const std::string style_str = props["preferred_style"].value<std::string>();
                        if (!style_str.empty()) {
                            cfg.preferred_style = static_cast<uint8_t>(deskbot::DanceStyleFromName(style_str.c_str()));
                        }
                        cfg.show_bpm_badge = props["show_bpm_badge"].value<bool>() ? 1U : 0U;
                        cfg.max_continuous_min = static_cast<uint8_t>(props["max_continuous_min"].value<int>());
                        cfg.quiet_in_sleep = props["quiet_in_sleep"].value<bool>() ? 1U : 0U;
                        music_mgr_.ApplyConfig(cfg, true);
                        const auto saved = music_mgr_.GetConfig();
                        if (motion_mutex_ && xSemaphoreTake(motion_mutex_, pdMS_TO_TICKS(15)) == pdTRUE) {
                            dance_engine_.SetConfig(saved);
                            xSemaphoreGive(motion_mutex_);
                        } else {
                            dance_engine_.SetConfig(saved);
                        }
                        char out[256];
                        std::snprintf(out, sizeof(out),
                                      "{\"enabled\":%s,\"auto_detect\":%s,\"sensitivity_pct\":%u,"
                                      "\"dance_intensity_pct\":%u,\"preferred_style\":\"%s\","
                                      "\"show_bpm_badge\":%s,\"max_continuous_min\":%u,\"quiet_in_sleep\":%s}",
                                      saved.enabled ? "true" : "false",
                                      saved.auto_detect ? "true" : "false",
                                      static_cast<unsigned>(saved.sensitivity_pct),
                                      static_cast<unsigned>(saved.dance_intensity_pct),
                                      deskbot::DanceStyleToName(static_cast<deskbot::DanceStyle>(saved.preferred_style)),
                                      saved.show_bpm_badge ? "true" : "false",
                                      static_cast<unsigned>(saved.max_continuous_min),
                                      saved.quiet_in_sleep ? "true" : "false");
                        return std::string(out);
                    });

        mcp.AddTool("self.deskbot.music_status",
                    "Return live ambient music detector, Beat PLL, meter/subdivision, dance style, SFX mute state, and thermal derate.",
                    PropertyList(),
                    [this](const PropertyList&) -> ReturnValue {
                        const auto mf = music_mgr_.GetLatestFrame();
                        const auto cfg = music_mgr_.GetConfig();
                        const auto active_style =
                            static_cast<deskbot::DanceStyle>(cfg.preferred_style);
                        char out[640];
                        std::snprintf(out, sizeof(out),
                                      "{\"state\":\"%s\",\"active\":%s,\"score\":%.2f,\"bpm\":%.1f,\"beat_conf\":%.2f,"
                                      "\"meter\":\"%s\",\"meter_conf\":%.2f,\"beats_per_bar\":%u,\"bar_beat\":%u,"
                                      "\"subdivision\":\"%s\",\"swing_ratio\":%.2f,\"four_on_floor\":%.2f,\"backbeat\":%.2f,"
                                      "\"vibe\":\"%s\",\"genre_conf\":%.2f,\"preferred_style\":\"%s\",\"energy\":%.2f,"
                                      "\"bass_pulse\":%.2f,\"mic_rms\":%.4f,\"noise_floor_rms\":%.5f,\"ref_rms\":%.3f,"
                                      "\"dsp_avg_us\":%lu,\"dsp_max_us\":%lu,\"psram_backed\":%s,"
                                      "\"sfx_muted\":%s,\"thermal_scale\":%.2f,"
                                      "\"stack_free\":%lu,\"ring_drops\":%lu}",
                                      deskbot::MusicDetectStateToName(mf.state),
                                      mf.external_music_active ? "true" : "false",
                                      static_cast<double>(mf.music_score),
                                      static_cast<double>(mf.bpm),
                                      static_cast<double>(mf.beat_conf),
                                      deskbot::TimeSignatureToName(mf.meter),
                                      static_cast<double>(mf.meter_conf),
                                      static_cast<unsigned>(mf.beats_per_bar),
                                      static_cast<unsigned>(mf.bar_beat),
                                      deskbot::BeatSubdivisionToName(mf.subdivision),
                                      static_cast<double>(mf.swing_ratio),
                                      static_cast<double>(mf.four_on_floor),
                                      static_cast<double>(mf.backbeat),
                                      deskbot::MusicVibeToName(mf.vibe),
                                      static_cast<double>(mf.genre_conf),
                                      deskbot::DanceStyleToName(active_style),
                                      static_cast<double>(mf.energy),
                                      static_cast<double>(mf.bass_pulse),
                                      static_cast<double>(music_mgr_.GetLatestMicRms()),
                                      static_cast<double>(music_mgr_.GetLatestNoiseFloorRms()),
                                      static_cast<double>(music_mgr_.GetLatestRefRms()),
                                      static_cast<unsigned long>(music_mgr_.GetDspAvgUs()),
                                      static_cast<unsigned long>(music_mgr_.TakeDspMaxUs()),
                                      music_mgr_.IsPsramBacked() ? "true" : "false",
                                      audio_mgr_.IsExternalMusicActive() ? "true" : "false",
                                      static_cast<double>(dance_engine_.GetThermalScale()),
                                      static_cast<unsigned long>(music_mgr_.GetStackHighWaterMark()),
                                      static_cast<unsigned long>(music_mgr_.GetRingDropCount()));
                        return std::string(out);
                    });

        mcp.AddTool("self.deskbot.set_dance_mode",
                    "Set Deskbot-2 beat-locked dance style ('auto', 'lofi_sway', 'pop_bounce', "
                    "'party_figure8', 'funk_double_tap', 'acoustic_drift', 'waltz_glide', 'swing_sway') and intensity percentage.",
                    PropertyList({
                        Property("style", kPropertyTypeString),
                        Property("dance_intensity_pct", kPropertyTypeInteger, 80, 0, 100),
                    }),
                    [this](const PropertyList& props) -> ReturnValue {
                        const std::string style_str = props["style"].value<std::string>();
                        const int intensity = props["dance_intensity_pct"].value<int>();
                        const deskbot::DanceStyle style = deskbot::DanceStyleFromName(style_str.c_str());
                        deskbot::MusicConfigNvs cfg = music_mgr_.GetConfig();
                        cfg.preferred_style = static_cast<uint8_t>(style);
                        cfg.dance_intensity_pct = static_cast<uint8_t>(intensity);
                        music_mgr_.ApplyConfig(cfg, true);
                        const auto saved = music_mgr_.GetConfig();
                        if (motion_mutex_ && xSemaphoreTake(motion_mutex_, pdMS_TO_TICKS(15)) == pdTRUE) {
                            dance_engine_.SetConfig(saved);
                            dance_engine_.SetStyleOverride(style);
                            xSemaphoreGive(motion_mutex_);
                        } else {
                            dance_engine_.SetConfig(saved);
                            dance_engine_.SetStyleOverride(style);
                        }
                        char out[128];
                        std::snprintf(out, sizeof(out),
                                      "{\"style\":\"%s\",\"dance_intensity_pct\":%u}",
                                      deskbot::DanceStyleToName(style),
                                      static_cast<unsigned>(saved.dance_intensity_pct));
                        return std::string(out);
                    });

        InitializeMicDebugTool(mcp);
    }

    struct UiConfigNvs {
        uint32_t magic;
        uint16_t version;
        uint8_t  blink_sound_enabled;
        uint8_t  blink_vol_pct;
        char     eye_theme[24];
        uint32_t crc32;
    };

    static constexpr uint32_t kUiNvsMagic   = 0x44425549U; // "DBUI"
    static constexpr uint16_t kUiNvsVersion = 1U;

    static UiConfigNvs MakeDefaultUiConfig() {
        UiConfigNvs cfg{};
        cfg.magic = kUiNvsMagic;
        cfg.version = kUiNvsVersion;
        cfg.blink_sound_enabled = 1U;
        cfg.blink_vol_pct = 32U;
        std::snprintf(cfg.eye_theme, sizeof(cfg.eye_theme), "%s", "emo_classic");
        cfg.crc32 = deskbot::ComputeScenarioCrc32(
            reinterpret_cast<const uint8_t*>(&cfg), offsetof(UiConfigNvs, crc32));
        return cfg;
    }

    static void FinalizeUiConfig(UiConfigNvs& cfg) {
        cfg.magic = kUiNvsMagic;
        cfg.version = kUiNvsVersion;
        cfg.crc32 = deskbot::ComputeScenarioCrc32(
            reinterpret_cast<const uint8_t*>(&cfg), offsetof(UiConfigNvs, crc32));
    }

    static bool ValidateUiConfig(const UiConfigNvs& cfg) {
        if (cfg.magic != kUiNvsMagic || cfg.version != kUiNvsVersion) {
            return false;
        }
        if (cfg.blink_sound_enabled > 1U || cfg.blink_vol_pct > 100U) {
            return false;
        }
        const uint32_t expected = deskbot::ComputeScenarioCrc32(
            reinterpret_cast<const uint8_t*>(&cfg), offsetof(UiConfigNvs, crc32));
        return expected == cfg.crc32;
    }

    static UiConfigNvs LoadUiConfigFromNvs() {
        nvs_handle_t handle = 0;
        if (nvs_open("deskbot_ui", NVS_READONLY, &handle) != ESP_OK) {
            return MakeDefaultUiConfig();
        }
        UiConfigNvs cfg{};
        size_t len = sizeof(cfg);
        const esp_err_t err = nvs_get_blob(handle, "ui_v1", &cfg, &len);
        nvs_close(handle);
        if (err != ESP_OK || len != sizeof(cfg) || !ValidateUiConfig(cfg)) {
            return MakeDefaultUiConfig();
        }
        return cfg;
    }

    static void SaveUiConfigToNvs(const UiConfigNvs& cfg) {
        if (!ValidateUiConfig(cfg)) {
            return;
        }
        nvs_handle_t handle = 0;
        if (nvs_open("deskbot_ui", NVS_READWRITE, &handle) != ESP_OK) {
            return;
        }
        if (nvs_set_blob(handle, "ui_v1", &cfg, sizeof(cfg)) == ESP_OK) {
            nvs_commit(handle);
        }
        nvs_close(handle);
    }

    static deskbot::WeatherStateNvs LoadWeatherFromNvs() {
        nvs_handle_t handle = 0;
        if (nvs_open("deskbot_scen", NVS_READONLY, &handle) != ESP_OK) {
            return deskbot::MakeDefaultWeatherState();
        }
        deskbot::WeatherStateNvs w{};
        size_t len = sizeof(w);
        const esp_err_t err = nvs_get_blob(handle, "weather_v1", &w, &len);
        nvs_close(handle);
        if (err != ESP_OK || len != sizeof(w) || !deskbot::ValidateWeatherState(w)) {
            return deskbot::MakeDefaultWeatherState();
        }
        return w;
    }

    static void SaveWeatherToNvs(const deskbot::WeatherStateNvs& w) {
        if (!deskbot::ValidateWeatherState(w)) {
            return;
        }
        nvs_handle_t handle = 0;
        if (nvs_open("deskbot_scen", NVS_READWRITE, &handle) != ESP_OK) {
            return;
        }
        if (nvs_set_blob(handle, "weather_v1", &w, sizeof(w)) == ESP_OK) {
            nvs_commit(handle);
        }
        nvs_close(handle);
    }

public:
    WaveshareAmoled175Deskbot() : boot_button_(BOOT_BUTTON_GPIO) {
        InitializePowerSaveTimer();
        InitializeI2c();
        InitializeTca9554();
        InitializeAxp2101();
        rtc_scheduler_.Init(i2c_bus_);
        InitializeSdStorage();
        InitializeSpi();
        InitializeDisplay();
        InitializeTouch();
        InitializeButtons();
        InitializeMotionSubsystem();
        InitializeAudioSubsystem();
        InitializeMusicSubsystem();
        InitializeTools();
        InitializeCloudBridge();
    }

    AudioCodec* GetAudioCodec() override {
        static deskbot_fw::DeskbotAudioCodec audio_codec(
            i2c_bus_,
            AUDIO_INPUT_SAMPLE_RATE,
            AUDIO_OUTPUT_SAMPLE_RATE,
            AUDIO_I2S_GPIO_MCLK,
            AUDIO_I2S_GPIO_BCLK,
            AUDIO_I2S_GPIO_WS,
            AUDIO_I2S_GPIO_DOUT,
            AUDIO_I2S_GPIO_DIN,
            AUDIO_CODEC_PA_PIN,
            AUDIO_CODEC_ES8311_ADDR,
            AUDIO_CODEC_ES7210_ADDR,
            AUDIO_INPUT_REFERENCE);
        return &audio_codec;
    }

    Display* GetDisplay() override { return display_; }
    Backlight* GetBacklight() override { return backlight_; }

    bool GetBatteryLevel(int& level, bool& charging, bool& discharging) override {
        static bool last_discharging = false;
        charging = pmic_->IsCharging();
        discharging = pmic_->IsDischarging();
        if (discharging != last_discharging) {
            power_save_timer_->SetEnabled(discharging);
            last_discharging = discharging;
        }
        level = pmic_->GetBatteryLevel();
        return true;
    }

    void SetPowerSaveLevel(PowerSaveLevel level) override {
        if (level != PowerSaveLevel::LOW_POWER) {
            power_save_timer_->WakeUp();
        }
        WifiBoard::SetPowerSaveLevel(level);
    }
};

DECLARE_BOARD(WaveshareAmoled175Deskbot);
