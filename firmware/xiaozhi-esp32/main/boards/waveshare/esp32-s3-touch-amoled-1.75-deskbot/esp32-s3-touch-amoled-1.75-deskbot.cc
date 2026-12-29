#include "deskbot_cover_cache.h"
#include <new>
#include <memory>
#include "deskbot_nvs.h"
#include <mbedtls/base64.h>
#include "config.h"
#include "deskbot_audio_codec.h"
#include "deskbot_audio_manager.h"
#include "deskbot_ble_apple.h"
#include "deskbot_cloud_bridge.h"
#include "deskbot_dance_engine.h"
#include "deskbot_display.h"
#include "deskbot_imu_engine.h"
#include "deskbot_imu_reactions.h"
#include "deskbot_mic_recorder.h"
#include "deskbot_motion.h"
#include "deskbot_power_policy.h"
#include "deskbot_music_jukebox.h"
#include "deskbot_music_manager.h"
#include "deskbot_music_types.h"
#include "deskbot_qmi8658.h"
#include "deskbot_rig_registry.h"
#include "deskbot_rtc_scheduler.h"
#include "deskbot_scenario_types.h"
#include "deskbot_sd_assets.h"
#include "deskbot_sd_ota.h"
#include "deskbot_nemo_ota.h"
#include <esp_ota_ops.h>
#include "deskbot_sd_scenarios.h"
#include "deskbot_sd_storage.h"
#include "deskbot_servo_hal.h"
#include "deskbot_v2_cue_arbiter.h"
#include "deskbot_v2_pilot_pull.h"
#include "deskbot_voice_gateway.h"
#include "deskbot_wifi_config_service.h"
#include "wifi_board.h"

#include "application.h"
#include "assets/lang_config.h"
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
#include <esp_private/esp_clk.h>
#include <esp_wifi.h>
#include <esp_lcd_panel_vendor.h>
#include <esp_lcd_touch_cst9217.h>
#include <esp_log.h>
#include <esp_lvgl_port.h>
#include <esp_mac.h>
#include <esp_timer.h>
#include <esp_random.h>
#include <ctime>
#include <material_symbols.h>
#include <nvs.h>
#include <ssid_manager.h>
#include <wifi_manager.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <lvgl.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <sys/stat.h>
#include "deskbot_orientation.h"
#include "deskbot_calibration_ui.h"
#include "deskbot_auto_calibration.h"
#include <mutex>
#include <vector>

#define TAG "Deskbot2Board"

namespace {

class DeskbotPmic : public Axp2101 {
public:
    bool ExternalPowerGood() {
        // AXP2101 STATUS1.VBUS_GOOD and STATUS2.VBUS_FAULT / BAT direction.
        // USB-only boards report 0% SOC and no charging current even with valid input.
        uint8_t status[2]{};
        ReadRegs(0x00, status, sizeof(status));
        return deskbot_fw::ParseAxp2101ExternalPowerGood(status[0], status[1]);
    }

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
    {0x2A, (uint8_t[]){static_cast<uint8_t>((DISPLAY_INIT_X_GAP >> 8) & 0xFF),
                       static_cast<uint8_t>(DISPLAY_INIT_X_GAP & 0xFF),
                       static_cast<uint8_t>(((DISPLAY_INIT_X_GAP + DISPLAY_WIDTH - 1) >> 8) & 0xFF),
                       static_cast<uint8_t>((DISPLAY_INIT_X_GAP + DISPLAY_WIDTH - 1) & 0xFF)}, 4, 0},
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
        auto* deskbot_disp = static_cast<deskbot_fw::DeskbotLcdDisplay*>(display);
        if (deskbot_disp != nullptr && deskbot_disp->IsR12PanelBlocked()) {
            return;
        }
        DisplayLockGuard lock(display);
        if (deskbot_disp != nullptr && deskbot_disp->IsR12PanelBlocked()) {
            return;
        }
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
    deskbot_fw::DeskbotV2PilotPuller v2_pilot_puller_{};
    std::atomic<uint32_t> v2_servo_owner_gen_{0U};

    bool IsServoAvailableForV2Locked() const {
        return servo_confirmed_ &&
               !manual_detached_ &&
               !manual_open_ &&
               !needs_rest_ &&
               !servo_test_hold_ &&
               !auto_panel_ &&
               !Auto::Running(auto_stage_) &&
               !overlay_servos_detached_.load(std::memory_order_acquire) &&
               !imu_was_detached_ &&
               imu_safety_detach_ticks_ == 0U &&
               esp_timer_get_time() >= resume_after_us_.load(std::memory_order_acquire) &&
               !motion_.IsSceneOwned();
    }

    class BoardV2CueBackend final : public deskbot::IV2CueBackend {
    public:
        explicit BoardV2CueBackend(WaveshareAmoled175Deskbot* b) : board_(b) {}

        bool IsVoiceOrTtsBusy() const override {
            if (!board_) return true;
            if (Application::GetInstance().GetDeviceState() != kDeviceStateIdle) return true;
            if (board_->audio_codec_ && board_->audio_codec_->HasRecentTts(250000LL)) return true;
            return board_->audio_mgr_.IsWakeAckInGrace();
        }

        bool IsAlarmRinging() const override {
            if (!board_) return false;
            return board_->rtc_scheduler_.IsRinging() ||
                   board_->active_alert_ringing_.load(std::memory_order_acquire);
        }

        bool IsNonV2BgmActive() const override {
            if (!board_) return false;
            return board_->jukebox_.IsPlaying() ||
                   board_->local_bgm_active_.load(std::memory_order_acquire) ||
                   board_->audio_mgr_.IsNonV2BgmActive();
        }

        bool StartV2Ambience(uint32_t generation,
                             const char* rel_path,
                             uint8_t volume_pct,
                             bool loop,
                             uint32_t stop_ms) override {
            if (!board_) return false;
            return board_->audio_mgr_.StartV2Ambience(generation, rel_path, volume_pct, loop, stop_ms);
        }

        bool SetV2AmbienceVolume(uint32_t generation, uint8_t volume_pct) override {
            if (!board_) return false;
            return board_->audio_mgr_.SetV2AmbienceVolume(generation, volume_pct);
        }

        bool StopV2Ambience(uint32_t generation) override {
            if (!board_) return false;
            return board_->audio_mgr_.StopV2Ambience(generation);
        }

        bool PlayV2Sfx(uint32_t generation,
                       deskbot::V2AudioBus /*bus*/,
                       const char* rel_path,
                       uint8_t volume_pct,
                       uint8_t priority) override {
            if (!board_) return false;
            return board_->audio_mgr_.PlayV2Sfx(generation, rel_path, volume_pct, priority);
        }

        bool StopV2Sfx(uint32_t generation) override {
            if (!board_) return false;
            return board_->audio_mgr_.StopV2Sfx(generation);
        }

        bool ApplyV2ServoCue(uint32_t generation, const deskbot::V2ServoCue& cue) override {
            if (!board_ || generation == 0U || !board_->motion_mutex_) return false;
            bool applied = false;
            if (xSemaphoreTake(board_->motion_mutex_, pdMS_TO_TICKS(10)) == pdTRUE) {
                if (board_->IsServoAvailableForV2Locked()) {
                    const auto& cal = board_->motion_.GetCalibration();
                    const auto& tel = board_->motion_.GetTelemetry();
                    const auto mapped = deskbot::MapNormalizedServoCue(
                        cue,
                        tel.pan_deg,
                        tel.tilt_deg,
                        static_cast<float>(cal.pan_min_decideg) * 0.1f,
                        static_cast<float>(cal.pan_max_decideg) * 0.1f,
                        static_cast<float>(cal.tilt_min_decideg) * 0.1f,
                        static_cast<float>(cal.tilt_max_decideg) * 0.1f,
                        90.0f,
                        240.0f);
                    board_->motion_.SetTargetPose(mapped.pan_deg, mapped.tilt_deg,
                                                  static_cast<float>(mapped.duration_ms),
                                                  deskbot::EaseType::kMinJerk);
                    board_->v2_servo_owner_gen_.store(generation, std::memory_order_release);
                    applied = true;
                }
                xSemaphoreGive(board_->motion_mutex_);
            }
            return applied;
        }

        bool ReleaseV2Servo(uint32_t generation, bool return_to_neutral) override {
            if (!board_ || generation == 0U || !board_->motion_mutex_) return false;
            if (board_->v2_servo_owner_gen_.load(std::memory_order_acquire) != generation) {
                return false;
            }
            bool released = false;
            if (xSemaphoreTake(board_->motion_mutex_, pdMS_TO_TICKS(10)) == pdTRUE) {
                if (board_->v2_servo_owner_gen_.load(std::memory_order_acquire) == generation) {
                    board_->v2_servo_owner_gen_.store(0U, std::memory_order_release);
                    if (return_to_neutral && board_->IsServoAvailableForV2Locked()) {
                        const auto& cal = board_->motion_.GetCalibration();
                        const auto& tel = board_->motion_.GetTelemetry();
                        const deskbot::V2ServoCue neutral_cue{0U, 0.0f, 0.0f, 320U};
                        const auto mapped = deskbot::MapNormalizedServoCue(
                            neutral_cue,
                            tel.pan_deg,
                            tel.tilt_deg,
                            static_cast<float>(cal.pan_min_decideg) * 0.1f,
                            static_cast<float>(cal.pan_max_decideg) * 0.1f,
                            static_cast<float>(cal.tilt_min_decideg) * 0.1f,
                            static_cast<float>(cal.tilt_max_decideg) * 0.1f,
                            90.0f,
                            240.0f);
                        board_->motion_.SetTargetPose(mapped.pan_deg, mapped.tilt_deg,
                                                      static_cast<float>(mapped.duration_ms),
                                                      deskbot::EaseType::kMinJerk);
                    }
                    released = true;
                }
                xSemaphoreGive(board_->motion_mutex_);
            }
            return released;
        }

    private:
        WaveshareAmoled175Deskbot* board_;
    };
    BoardV2CueBackend v2_cue_backend_{this};
    deskbot::V2CueArbiter v2_cue_arbiter_{&v2_cue_backend_};
    bool music_search_ = false;
    uint32_t lookup_generation_ = 0;
    unsigned requested_assets_ = 0;
    static auto AllocateCoverRecord() {
        using Record = deskbot_fw::CoverRecord;
        void* mem = heap_caps_malloc(sizeof(Record)+1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        return std::unique_ptr<Record,decltype(&std::free)>(mem ? new(mem) Record : nullptr,std::free);
    }

    unsigned lookup_attempts_ = 0;
    std::atomic<bool> app_presence_{false};
    std::atomic<bool> ota_hold_{false};
    int64_t lookup_due_ = 0;
    deskbot_fw::DeskbotBleApple ble_apple_{};
    deskbot_fw::DeskbotWifiConfigService wifi_cfg_service_{};
    deskbot_fw::DeskbotQmi8658 qmi8658_{};
    deskbot::DeskbotImuEngine imu_engine_{};
    portMUX_TYPE imu_mux_ = portMUX_INITIALIZER_UNLOCKED;
    deskbot::ImuPose imu_pose_snapshot_{};
    deskbot::ImuRawSample imu_raw_snapshot_{};
    deskbot::ImuEventType imu_last_ev_snapshot_ = deskbot::ImuEventType::kNone;
    bool imu_calibrating_snapshot_ = false;
    uint16_t imu_safety_detach_ticks_ = 0U;
    bool imu_was_detached_ = false;
    uint16_t imu_pose_return_ticks_ = 0U;
    int64_t last_dizzy_us_ = 0LL;
    std::atomic<bool> imu_calibrate_req_{false};
    esp_timer_handle_t deskbot_wifi_timeout_timer_ = nullptr;
    std::unique_ptr<deskbot::ScenarioDef> mcp_scenario_buf_{};
    std::atomic<bool> music_in_sleep_mode_{false};
    std::atomic<bool> ui_overlay_active_{false};
    std::atomic<uint8_t> overlay_detach_ticks_{0U};
    std::atomic<bool> overlay_servos_detached_{false};
    std::atomic<int8_t> cached_battery_pct_{-1};
    std::atomic<bool> cached_battery_charging_{false};
    std::atomic<bool> cached_battery_discharging_{false};
    std::atomic<bool> cached_ext_power_good_{false};
    std::atomic<bool> pmic_policy_synced_{false};
    std::atomic<bool> last_policy_discharging_{false};
    std::atomic<bool> last_policy_ext_good_{false};
    std::atomic<uint32_t> idle_shutdown_suppressed_count_{0U};
    std::mutex bench_mode_mutex_;
    deskbot_fw::BenchModeState bench_mode_{};
    std::atomic<int64_t> last_pmic_poll_us_{0};
    std::atomic<int> pending_brightness_commit_{-1};
    std::atomic<int> pending_volume_commit_{-1};
    std::atomic<int> pending_subtitle_commit_{-1};
    std::atomic<bool> active_alert_ringing_{false};
    std::atomic<bool> local_bgm_active_{false};
    std::atomic<bool> timer_island_shown_{false};
    std::atomic<uint32_t> transcript_seq_{0U};
    char local_bgm_path_[96]{};

    static std::string ExtractBaseName(const char* path) {
        if (path == nullptr || path[0] == '\0') return "Nhạc thẻ SD";
        const char* slash = std::strrchr(path, '/');
        const char* base = (slash != nullptr && slash[1] != '\0') ? (slash + 1) : path;
        std::string out(base);
        const auto dot = out.rfind('.');
        if (dot != std::string::npos && dot > 0) {
            out.resize(dot);
        }
        return out.empty() ? std::string("Nhạc thẻ SD") : out;
    }

    void PlayAlarmOrNotifyAudio(const char* sound_path, uint8_t vol_pct, bool loop, uint32_t sleep_ms) {
        const uint8_t vol = static_cast<uint8_t>(std::clamp<int>(vol_pct, 10, 100));
        if (sound_path != nullptr && std::strncmp(sound_path, "synth:", 6) == 0) {
            const char* name = sound_path + 6;
            deskbot::SoundCueId cue = deskbot::SoundCueId::kIdeaDing;
            if (std::strcmp(name, "wake_ack") == 0) cue = deskbot::SoundCueId::kWakeAck;
            else if (std::strcmp(name, "ta_da") == 0) cue = deskbot::SoundCueId::kTaDa;
            else if (std::strcmp(name, "boot_greeting") == 0) cue = deskbot::SoundCueId::kBootGreeting;
            else if (std::strcmp(name, "idea_ding") == 0) cue = deskbot::SoundCueId::kIdeaDing;
            audio_mgr_.PlayCue(cue, vol, 0, false, 30U);
            return;
        }
        if (loop) {
            const bool tried_req = sound_path && sound_path[0] != '\0' &&
                                   audio_mgr_.StartBgm(sound_path, vol, true, sleep_ms);
            if (!tried_req && !audio_mgr_.StartBgm("alarms/apple_reflection_glow.ogg", vol, true, sleep_ms)) {
                audio_mgr_.PlayCue(deskbot::SoundCueId::kTaDa, vol, 0, false, 30U);
            }
        } else {
            const bool tried_req = sound_path && sound_path[0] != '\0' &&
                                   audio_mgr_.PlaySdFile(sound_path, vol, false, 30U);
            if (!tried_req && !audio_mgr_.PlaySdFile("notify/ios_tri_glass.ogg", vol, false, 30U)) {
                audio_mgr_.PlayCue(deskbot::SoundCueId::kIdeaDing, vol, 0, false, 30U);
            }
        }
    }

    void StopActiveAlarmAndReminder(bool cancel_timer = false) {
        rtc_scheduler_.Dismiss();
        if (cancel_timer) {
            rtc_scheduler_.CancelCountdownTimer();
            timer_island_shown_.store(false, std::memory_order_release);
        }
        active_alert_ringing_.store(false, std::memory_order_release);
        audio_mgr_.StopAll();
        Application::GetInstance().Schedule([this]() {
            if (display_ != nullptr) {
                display_->StopActiveScenarioOrMedia();
                display_->ClearAlertIsland();
            }
        });
    }

    void StopSdMusic() {
        jukebox_.Stop();
        audio_mgr_.StopBgm();
        local_bgm_active_.store(false, std::memory_order_release);
        local_bgm_path_[0] = '\0';
        Application::GetInstance().Schedule([this]() {
            if (display_ != nullptr) {
                display_->HideLocalPhoneMedia();
                display_->StopActiveScenarioOrMedia();
            }
        });
    }

    void SyncLocalMediaIsland(const char* fallback_path = nullptr) {
        if (fallback_path != nullptr && fallback_path[0] != '\0') {
            std::snprintf(local_bgm_path_, sizeof(local_bgm_path_), "%.95s", fallback_path);
        }
        deskbot_fw::JukeboxTrack tr{};
        bool jb_playing = false;
        bool jb_paused = false;
        const bool jb_active = jukebox_.GetCurrentTrackInfo(tr, jb_playing, jb_paused);
        if (jb_active) {
            local_bgm_active_.store(true, std::memory_order_release);
            deskbot_fw::PhoneMediaState ms{};
            ms.active = true;
            ms.local_sd = true;
            ms.playing = jb_playing;
            std::snprintf(ms.source, sizeof(ms.source), "sd_music");
            const std::string title = tr.title[0] ? std::string(tr.title) : ExtractBaseName(tr.path);
            std::snprintf(ms.title, sizeof(ms.title), "%.79s", title.c_str());
            std::snprintf(ms.artist, sizeof(ms.artist), "%.63s", tr.genre[0] ? tr.genre : "Thẻ nhớ SD");
            if (tr.duration_s > 0.0f) {
                ms.duration_ms = static_cast<uint32_t>(tr.duration_s * 1000.0f);
            }
            Application::GetInstance().Schedule([this, ms]() {
                if (display_ != nullptr) display_->UpdatePhoneMedia(ms);
            });
            return;
        }
        if (local_bgm_active_.load(std::memory_order_acquire) && audio_mgr_.IsBgmPlaying()) {
            deskbot_fw::PhoneMediaState ms{};
            ms.active = true;
            ms.local_sd = true;
            ms.playing = true;
            std::snprintf(ms.source, sizeof(ms.source), "sd_music");
            const std::string title = ExtractBaseName(local_bgm_path_);
            std::snprintf(ms.title, sizeof(ms.title), "%.79s", title.c_str());
            std::snprintf(ms.artist, sizeof(ms.artist), "%s", "Thẻ nhớ SD");
            Application::GetInstance().Schedule([this, ms]() {
                if (display_ != nullptr) display_->UpdatePhoneMedia(ms);
            });
            return;
        }
        local_bgm_active_.store(false, std::memory_order_release);
        Application::GetInstance().Schedule([this]() {
            if (display_ != nullptr) display_->HideLocalPhoneMedia();
        });
    }

    std::string BuildAlarmSoundsJson() const {
        const auto scfg = rtc_scheduler_.GetSoundConfig();
        std::string out = "{\"alarms\":";
        out += audio_mgr_.ListSdAudioFilesJson("alarms");
        out += ",\"notify\":";
        out += audio_mgr_.ListSdAudioFilesJson("notify");
        out += ",\"builtin\":[\"synth:ta_da\",\"synth:idea_ding\",\"synth:wake_ack\",\"synth:boot_greeting\"],\"config\":{";
        char cfg_buf[192]{};
        std::snprintf(cfg_buf, sizeof(cfg_buf),
                      "\"alarm_sound\":\"%.47s\",\"notify_sound\":\"%.47s\","
                      "\"alarm_volume_pct\":%u,\"notify_volume_pct\":%u}}",
                      scfg.alarm_sound, scfg.notify_sound,
                      static_cast<unsigned>(scfg.alarm_volume_pct),
                      static_cast<unsigned>(scfg.notify_volume_pct));
        out += cfg_buf;
        return out;
    }
    std::atomic<bool> wifi_cfg_can_cancel_{false};
    std::atomic<int> last_wifi_ps_level_{-1};
    std::atomic<int> requested_wifi_ps_level_{static_cast<int>(PowerSaveLevel::PERFORMANCE)};
    std::atomic<bool> wifi_cfg_protocol_reset_{false};
    esp_lcd_touch_handle_t touch_handle_ = nullptr;
    using Auto = deskbot_fw::AutoCalibration;
    Auto auto_test_{};
    std::atomic<Auto::Stage> auto_stage_{Auto::Busy};
    std::atomic<bool> auto_panel_{false}, show_auto_{false}, auto_cancel_{false}, auto_pending_{false};
    std::atomic<bool> auto_remote_{false}, servo_test_hold_{false};
    std::atomic<uint32_t> auto_heartbeat_{0}, auto_id_{0}, drawer_until_{0};
    std::atomic<int> auto_progress_{0};
    std::atomic<uint32_t> auto_finished_ms_{0};
    bool servo_confirmed_ = false, last_sample_ok_ = false;
    bool auto_usb_power_ = false;
    uint32_t auto_power_ms_ = 0;
    using Manual = deskbot_fw::ManualCalibration;
    enum class ManualCmd { None, Open, Confirm, Servo, Close };
    std::atomic<ManualCmd> manual_cmd_{ManualCmd::None};
    std::atomic<bool> manual_open_{false}, needs_rest_{false}, show_rest_{false};
    Manual manual_{}, manual_snapshot_{};
    bool manual_detached_ = false;
    std::atomic<int64_t> resume_after_us_{0};
    std::mutex orientation_mutex_;
    deskbot_fw::OrientationConfig orient_cfg_{};

    portMUX_TYPE gesture_mux_ = portMUX_INITIALIZER_UNLOCKED;
    deskbot::TouchGestureEvent gesture_ring_[4]{};
    uint8_t gesture_head_ = 0U;
    uint8_t gesture_tail_ = 0U;
    bool pending_theme_save_ = false;
    char pending_theme_name_[24]{};

    void InitializePowerSaveTimer() {
        // Idle 5 minutes (300 s) -> Power Save Mode (50% brightness); 30 minutes (1800 s) -> battery shutdown
        power_save_timer_ = new PowerSaveTimer(-1, 15 * 60, 1800);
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
                v2_servo_owner_gen_.store(0U, std::memory_order_release);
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
                display_->TriggerWakeExpression();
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
            const bool ext_good = (pmic_ != nullptr) && pmic_->ExternalPowerGood();
            const bool discharging = (pmic_ != nullptr) && pmic_->IsDischarging();
            cached_ext_power_good_.store(ext_good, std::memory_order_release);
            cached_battery_discharging_.store(discharging, std::memory_order_relaxed);
            const auto decision = deskbot_fw::EvaluatePowerSavePolicy(
                {ext_good, cached_battery_charging_.load(std::memory_order_relaxed), discharging,
                 ui_overlay_active_.load(std::memory_order_acquire), false});
            if (!decision.allow_idle_shutdown) {
                const uint32_t count =
                    idle_shutdown_suppressed_count_.fetch_add(1U, std::memory_order_relaxed) + 1U;
                ESP_LOGW(TAG, "Idle shutdown suppressed (#%lu): ExternalPowerGood=1 discharging=0",
                         static_cast<unsigned long>(count));
                if (power_save_timer_ != nullptr) {
                    power_save_timer_->WakeUp();
                }
                Application::GetInstance().Schedule([this]() { SyncPowerSaveTimerPolicy(true); });
                return;
            }
            mic_recorder_.StopRecording(true);
            // Release SD clip handles and avoid persisting stale gfx_v2_en=true across power-save shutdown.
            if (display_ != nullptr && display_->IsGraphicsV2Enabled()) {
                display_->SetGraphicsV2Enabled(false, true);
            }
            sd_storage_.Deinit();
            if (pmic_ != nullptr) {
                pmic_->PowerOff();
            }
        });
        power_save_timer_->SetEnabled(true);
    }

    void SyncPowerSaveTimerPolicy(bool wake_if_disabled = false) {
        const bool ext_good = cached_ext_power_good_.load(std::memory_order_acquire);
        const bool charging = cached_battery_charging_.load(std::memory_order_relaxed);
        const bool discharging = cached_battery_discharging_.load(std::memory_order_relaxed);
        const bool overlay = ui_overlay_active_.load(std::memory_order_acquire);
        const int64_t now_us = esp_timer_get_time();
        bool expired = false;
        bool vbus_lost = false;
        bool bench_active = false;
        {
            std::lock_guard<std::mutex> lock(bench_mode_mutex_);
            bench_active = bench_mode_.RefreshAndIsActive(
                now_us, ext_good && !discharging, &expired, &vbus_lost);
        }
        if (expired) {
            ESP_LOGI(TAG, "Bench mode expired; normal power-save policy restored");
        } else if (vbus_lost) {
            ESP_LOGW(TAG, "Bench mode cleared due to VBUS loss/discharge; battery protection active");
        }
        const auto decision = deskbot_fw::EvaluatePowerSavePolicy(
            {ext_good, charging, discharging, overlay, bench_active});
        if (power_save_timer_ != nullptr) {
            power_save_timer_->SetEnabled(decision.timer_enabled);
            if (!decision.timer_enabled && wake_if_disabled) {
                power_save_timer_->WakeUp();
            }
        }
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

    void InitializeSdStorage() {
        mcp_scenario_buf_ = std::make_unique<deskbot::ScenarioDef>();
        if (sd_storage_.Init() && sd_storage_.IsMounted()) {
            deskbot_fw::CheckSdUpdate();
        }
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
        // Rev.11c safety fix: keep direct PSRAM DMA disabled by default after R12-A bench hung SPI DMA on DB-001.
        io_config.flags.psram_dma_direct = false;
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

        // Mount angle comes from NVS so one image serves boards mounted at any quarter turn.
        orient_cfg_ = deskbot_fw::LoadOrientationFromNvs();
        needs_rest_.store(orient_cfg_.pending_rest == 1);
        deskbot_fw::g_imu_rotation_deg.store(orient_cfg_.imu_deg, std::memory_order_relaxed);
        deskbot_fw::InitializeNativePanel(panel);
        display_ = new deskbot_fw::DeskbotLcdDisplay(
            panel_io, panel, DISPLAY_WIDTH, DISPLAY_HEIGHT,
            DISPLAY_OFFSET_X, DISPLAY_OFFSET_Y,
            orient_cfg_.display_deg);
        display_->SetSdStorage(&sd_storage_);
        display_->SetAssetsAppliedCallback([this]() {
            sd_assets_.ApplyBootOverrides(display_);
        });
        display_->SetTranslateRequestCallback([this](uint32_t req_id, const std::string& text) {
            cloud_bridge_.RequestTranslate(req_id, text, "vi");
        });

        display_->SetEmotionCallback([this](deskbot::EmotionId emo) {
            if (motion_mutex_ && xSemaphoreTake(motion_mutex_, pdMS_TO_TICKS(15)) == pdTRUE) {
                v2_servo_owner_gen_.store(0U, std::memory_order_release);
                motion_.PlayEmotion(emo);
                xSemaphoreGive(motion_mutex_);
            }
            audio_mgr_.PlayEmotion(emo);
        });

        display_->SetAutoplaySeed(esp_random());
        backlight_ = new Co5300Backlight(panel_io);
        backlight_->RestoreBrightness();

        const auto saved_weather = LoadWeatherFromNvs();
        if (saved_weather.condition != static_cast<uint8_t>(deskbot::WeatherCondition::kUnknown)) {
            display_->SetWeather(static_cast<deskbot::WeatherCondition>(saved_weather.condition),
                                 saved_weather.temp_c, false, false);
        }
        const auto saved_ui = LoadUiConfigFromNvs();
        auto theme = deskbot::GetBuiltinEyeTheme(saved_ui.eye_theme);
        theme.blink_sound = (saved_ui.blink_sound_enabled != 0U);
        theme.blink_vol_pct = saved_ui.blink_vol_pct;
        display_->ApplyEyeTheme(theme);

        display_->SetOverlayStateCallback([this](bool active) {
            ui_overlay_active_.store(active, std::memory_order_release);
            if (active) {
                overlay_detach_ticks_.store(20U, std::memory_order_release);
                overlay_servos_detached_.store(false, std::memory_order_release);
                if (power_save_timer_ != nullptr) {
                    power_save_timer_->WakeUp();
                    power_save_timer_->SetEnabled(false);
                }
            } else {
                overlay_servos_detached_.store(false, std::memory_order_release);
                SyncPowerSaveTimerPolicy(false);
            }
        });

        display_->SetTopSwipeCallback([this]() {
            OpenQuickDrawerFromLvgl();
        });

        display_->SetJukeboxActiveQuery([this]() {
            return jukebox_.IsPlaying();
        });

        display_->SetEyeThemeChangedCallback([this](const deskbot::EyeThemeDef& theme) {
            taskENTER_CRITICAL(&gesture_mux_);
            std::snprintf(pending_theme_name_, sizeof(pending_theme_name_), "%s", theme.name);
            pending_theme_save_ = true;
            taskEXIT_CRITICAL(&gesture_mux_);
        });

        display_->SetTouchGestureCallback([this](const deskbot::TouchGestureEvent& ev) {
            taskENTER_CRITICAL(&gesture_mux_);
            const uint8_t next_head = static_cast<uint8_t>((gesture_head_ + 1U) & 3U);
            if (next_head != gesture_tail_) {
                gesture_ring_[gesture_head_] = ev;
                gesture_head_ = next_head;
            }
            taskEXIT_CRITICAL(&gesture_mux_);
        });
    }

    // Persist first, then apply: a reboot mid-command lands in the new state, never a mix.
    std::string HandleDisplayRotation(const std::string& action, int display_deg, int imu_deg) {
        std::lock_guard<std::mutex> guard(orientation_mutex_);
        char out[160]{};
        if (action == "set") {
            deskbot_fw::OrientationConfig next = orient_cfg_;
            if (display_deg >= 0) {
                if (!deskbot_fw::IsValidQuarterTurn(display_deg)) {
                    return "{\"ok\":false,\"error\":\"display_degrees must be 0/90/180/270\"}";
                }
                next.display_deg = static_cast<uint16_t>(display_deg);
            }
            if (imu_deg >= 0) {
                if (!deskbot_fw::IsValidQuarterTurn(imu_deg)) {
                    return "{\"ok\":false,\"error\":\"imu_degrees must be 0/90/180/270\"}";
                }
                next.imu_deg = static_cast<uint16_t>(imu_deg);
            } else {
                next.imu_deg = next.display_deg;  // shared PCB: follow display by default
            }
            if (manual_open_.load() || Auto::Running(auto_stage_)) return R"({"ok":false,"error":"close IMU first"})";
            const bool changed = next.display_deg != orient_cfg_.display_deg || next.imu_deg != orient_cfg_.imu_deg;
            if (changed) next.pending_rest = 1; // Pending sleep reference survives power loss.
            if (!deskbot_fw::SaveOrientationToNvs(next)) {
                return "{\"ok\":false,\"error\":\"nvs save failed\"}";
            }
            if (changed) needs_rest_.store(true);
            // The driver keeps a fixed window. LVGL also maps input points
            // through the inverse transform, so the digitizer stays native.
            if (lvgl_port_lock(1000)) {
                display_->SetRotationLocked(next.display_deg);
                lv_obj_invalidate(lv_screen_active());
                lv_obj_invalidate(lv_layer_top());
                lv_obj_invalidate(lv_layer_sys());
                lvgl_port_unlock();
            } else {
                ESP_LOGW(TAG, "display_rotation: LVGL busy, saved; applies on next boot");
            }
            deskbot_fw::g_imu_rotation_deg.store(next.imu_deg, std::memory_order_relaxed);
            orient_cfg_ = next;
            if (changed) show_rest_.store(true);
            ESP_LOGI(TAG, "display_rotation set: display=%u imu=%u", next.display_deg, next.imu_deg);
        }
        std::snprintf(out, sizeof(out), "{\"ok\":true,\"display_degrees\":%u,\"imu_degrees\":%u}",
                      static_cast<unsigned>(orient_cfg_.display_deg),
                      static_cast<unsigned>(orient_cfg_.imu_deg));
        return out;
    }

    void InitializeTouch() {
        esp_lcd_touch_config_t tp_cfg = {};
        tp_cfg.x_max = DISPLAY_WIDTH - 1;
        tp_cfg.y_max = DISPLAY_HEIGHT - 1;
        tp_cfg.rst_gpio_num = PIN_NUM_TOUCH_RST;
        tp_cfg.int_gpio_num = PIN_NUM_TOUCH_INT;
        tp_cfg.levels.reset = 0;
        tp_cfg.levels.interrupt = 0;
        // CST9217 is mounted upside down relative to native GRAM.
        tp_cfg.flags.swap_xy = 0;
        tp_cfg.flags.mirror_x = 1;
        tp_cfg.flags.mirror_y = 1;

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
        ESP_LOGI(TAG, "CST9217 touch panel initialized (swap=%u, mirror_x=%u, mirror_y=%u, rot=%u)",
                 static_cast<unsigned>(tp_cfg.flags.swap_xy),
                 static_cast<unsigned>(tp_cfg.flags.mirror_x),
                 static_cast<unsigned>(tp_cfg.flags.mirror_y),
                 static_cast<unsigned>(orient_cfg_.display_deg));
    }

    void InitializeButtons() {
        boot_button_.OnClick([this]() {
            if (rtc_scheduler_.IsRinging() || active_alert_ringing_.load(std::memory_order_acquire)) {
                StopActiveAlarmAndReminder(false);
                return;
            }
            if (jukebox_.IsPlaying() || local_bgm_active_.load(std::memory_order_acquire) ||
                audio_mgr_.IsBgmPlaying()) {
                StopSdMusic();
                return;
            }
            auto& app = Application::GetInstance();
            if (app.GetDeviceState() == kDeviceStateStarting) {
                EnterTouchWifiConfigMode(true, false);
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
        servo_test_hold_ = ServoTestHeld();
        if (servo_hal_.Init()) {
            const auto cal = deskbot_fw::Esp32ServoHal::LoadCalibrationFromNvs(&servo_confirmed_);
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
            display_->SetScenarioVoiceCallback([this](const deskbot::VoiceCommand& command){ return !ota_hold_.load(std::memory_order_acquire) && audio_mgr_.SubmitSceneVoice(command); });
            display_->SetScenarioAudioCallback(
                [this](deskbot::SoundCueId cue, uint8_t vol_pct, int8_t pitch_semi, bool is_idle) {
                    if (!ota_hold_.load(std::memory_order_acquire)) audio_mgr_.PlayCue(cue, vol_pct, pitch_semi, is_idle, is_idle ? 14U : 20U);
                });
            display_->SetScenarioAudioAssetCallback(
                [this](deskbot::SoundCueId fallback_cue,
                       const char* asset_path,
                       uint8_t vol_pct,
                       int8_t pitch_semi,
                       bool is_idle) {
                    if (!ota_hold_.load(std::memory_order_acquire)) audio_mgr_.PlayScenarioAudio(fallback_cue, asset_path, vol_pct, pitch_semi, is_idle);
                });
            display_->SetTouchAudioCallback(
                [this](int32_t x, int32_t y, bool pressed, int32_t screen_sz) {
                    if (!ota_hold_.load(std::memory_order_acquire)) audio_mgr_.OnTouch(x, y, pressed, screen_sz);
                });
            display_->SetBlinkAudioCallback(
                [this](deskbot::BlinkKind kind) {
                    if (!ota_hold_.load(std::memory_order_acquire)) audio_mgr_.OnEyeBlink(kind);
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
        const uint32_t boot_greeting_start_ms = CalibrationMs();
        bool boot_greeting_done = false;
        uint32_t tick_counter = 0;
        bool last_gaze_lead = false;
        float last_gaze_x = 0.0f;
        float last_gaze_y = 0.0f;
        int8_t last_autoplay_hour = -2;
        bool last_autoplay_chg = false;
        bool last_ble_ready = false;
        bool last_cloud_connected = false;

        while (true) {
            vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(20)); // Deterministic 50 Hz servo period
            tick_counter++;
            if (display_) {
                auto& app = Application::GetInstance();
                const DeviceState state = app.GetDeviceState();
                const bool in_voice_chat = state == kDeviceStateConnecting || state == kDeviceStateListening ||
                                           state == kDeviceStateSpeaking;
                display_->SetVoiceMicActive(in_voice_chat && app.GetAudioService().IsAudioProcessorRunning());
            }
            if (ota_hold_.load(std::memory_order_acquire)) {
                continue; // defer scheduler, touch, and autonomous motion until OTA ends
            }
            if (tick_counter % 50 == 0 && display_) {
                const auto ble = ble_apple_.GetStatus();
                const bool ready = ble.connected && (ble.ancs_ready || ble.ams_ready);
                const bool cloud = cloud_bridge_.IsConnected();
                if (ready != last_ble_ready) {
                    Application::GetInstance().Schedule([this, ready]() {
                        if (display_) display_->ShowSystemNotice("Bluetooth", ready ? "Đã kết nối điện thoại" : "Mất kết nối điện thoại");
                    });
                    last_ble_ready = ready;
                }
                if (cloud != last_cloud_connected) {
                    Application::GetInstance().Schedule([this, cloud]() {
                        if (display_) display_->ShowSystemNotice("Nemo Cloud", cloud ? "Đã kết nối" : "Mất kết nối");
                    });
                    last_cloud_connected = cloud;
                    if (!cloud && app_presence_.exchange(false)) {
                        Application::GetInstance().Schedule([this]() {
                            if (display_) display_->ShowSystemNotice("App Nemo", "Mất kết nối");
                        });
                    }
                }
            }

            const DeviceState app_state = Application::GetInstance().GetDeviceState();
            sd_assets_.ApplyBootOverrides(display_);
            if (!boot_greeting_done && display_ != nullptr &&
                ((app_state != kDeviceStateUnknown && app_state != kDeviceStateStarting &&
                  app_state != kDeviceStateActivating) ||
                 (CalibrationMs() - boot_greeting_start_ms >= 2200U))) {
                display_->FinishBootGreeting();
                boot_greeting_done = true;
            }
            if (app_state != last_app_state) {
                const DeviceState prev_app_state = last_app_state;
                last_app_state = app_state;
                const auto ui_state = MapXiaozhiState(app_state);
                const bool waking_up =
                    (prev_app_state == kDeviceStateIdle &&
                     (app_state == kDeviceStateConnecting || app_state == kDeviceStateListening));
                if (display_ != nullptr) {
                    if (app_state != kDeviceStateUnknown && app_state != kDeviceStateStarting &&
                        app_state != kDeviceStateActivating) {
                        display_->FinishBootGreeting();
                        boot_greeting_done = true;
                    }
                    display_->SetDeviceUiState(ui_state);
                    if (waking_up) {
                        display_->TriggerWakeExpression();
                    }
                }
                if (xSemaphoreTake(motion_mutex_, pdMS_TO_TICKS(10)) == pdTRUE) {
                    if (ui_state != deskbot::DeviceUiState::kIdle || waking_up) {
                        v2_servo_owner_gen_.store(0U, std::memory_order_release);
                    }
                    motion_.SetDeviceState(ui_state);
                    if (waking_up) {
                        motion_.PlayGesture(deskbot::GestureId::kWakeUp);
                    }
                    xSemaphoreGive(motion_mutex_);
                }
                audio_mgr_.SetDeviceState(ui_state);
            }

            // Any touch on the AMOLED screen wakes PowerSaveTimer cleanly outside the LVGL lock.
            // Do NOT auto-dismiss alarms here so tapping the Dynamic Island pill opens its detail view.
            if (display_ != nullptr && display_->ConsumeTouchWakeRequest()) {
                if (power_save_timer_ != nullptr) {
                    power_save_timer_->WakeUp();
                }
            }

            // Apply Quick Settings Drawer NVS/I2C commits safely outside the LVGL lock
            if (show_auto_.exchange(false) && Auto::Running(auto_stage_)) OpenAutoPanel(false);
            if (auto_remote_ && auto_panel_ && !Auto::Running(auto_stage_) &&
                CalibrationMs() - auto_finished_ms_ > 5000 && display_) {
                display_->CloseImuMonitorUi(false);
            }
            if (show_rest_.exchange(false) && display_ && !manual_open_) OpenManualImu(false);
            const int lyrics_choice = display_ ? display_->TakeLyricsChoice() : -1;
            if (lyrics_choice >= 0) {
                nvs_handle_t handle;
                auto err = nvs_open("deskbot_cfg", NVS_READWRITE, &handle);
                if (err == ESP_OK) {
                    err = nvs_set_u8(handle, "lyrics", lyrics_choice != 0);
                    if (err == ESP_OK) err = nvs_commit(handle);
                    nvs_close(handle);
                }
                if (err != ESP_OK) ESP_LOGW(TAG, "Lyrics preference: %s", esp_err_to_name(err));
            }
            const int commit_bright = pending_brightness_commit_.exchange(-1, std::memory_order_acq_rel);
            if (commit_bright >= 10 && commit_bright <= 100) {
                if (backlight_ != nullptr) {
                    backlight_->SetBrightness(static_cast<uint8_t>(commit_bright), false);
                }
                Settings disp_settings("display", true);
                disp_settings.SetInt("brightness", commit_bright);
            }
            const int commit_vol = pending_volume_commit_.exchange(-1, std::memory_order_acq_rel);
            if (commit_vol >= 0 && commit_vol <= 100 && audio_codec_ != nullptr) {
                audio_codec_->SetOutputVolume(commit_vol);
            }
            const int commit_sub = pending_subtitle_commit_.exchange(-1, std::memory_order_acq_rel);
            if (commit_sub >= 0 && display_ != nullptr) {
                auto sub_cfg = display_->GetSubtitleConfig();
                sub_cfg.enabled = (commit_sub != 0) ? 1U : 0U;
                deskbot_fw::SaveSubtitleConfigToNvs(sub_cfg);
            }

            // Persist eye theme change from horizontal swipe outside LVGL lock
            bool save_theme = false;
            char theme_name_copy[24]{};
            taskENTER_CRITICAL(&gesture_mux_);
            if (pending_theme_save_) {
                save_theme = true;
                std::snprintf(theme_name_copy, sizeof(theme_name_copy), "%s", pending_theme_name_);
                pending_theme_save_ = false;
            }
            taskEXIT_CRITICAL(&gesture_mux_);
            if (save_theme) {
                auto ui_cfg = LoadUiConfigFromNvs();
                std::snprintf(ui_cfg.eye_theme, sizeof(ui_cfg.eye_theme), "%s", theme_name_copy);
                FinalizeUiConfig(ui_cfg);
                SaveUiConfigToNvs(ui_cfg);
            }

            // Process high-level touch gestures outside LVGL lock (servo + audio + AI + jukebox)
            for (int g = 0; g < 4; ++g) {
                deskbot::TouchGestureEvent gev{};
                bool has_gev = false;
                taskENTER_CRITICAL(&gesture_mux_);
                if (gesture_tail_ != gesture_head_) {
                    gev = gesture_ring_[gesture_tail_];
                    gesture_tail_ = static_cast<uint8_t>((gesture_tail_ + 1U) & 3U);
                    has_gev = true;
                }
                taskEXIT_CRITICAL(&gesture_mux_);
                if (!has_gev) {
                    break;
                }
                HandleTouchGestureOnMotionTask(gev, app_state);
            }

            // 1 Hz Jukebox auto-advance & PCF85063 RTC Alarm/Routine Scheduler
            if ((tick_counter % 50U) == 0U) {
                char next_fam[24]{};
                if (jukebox_.Tick(next_fam, sizeof(next_fam))) {
                    SyncLocalMediaIsland();
                    if (next_fam[0] != '\0' &&
                        MapXiaozhiState(app_state) == deskbot::DeviceUiState::kIdle &&
                        display_ != nullptr && sd_storage_.IsMounted() && mcp_scenario_buf_) {
                        if (sd_scenarios_.LoadByNameOrFamily(next_fam, *mcp_scenario_buf_, false)) {
                            display_->PlayCustomScenario(*mcp_scenario_buf_, 12000U, 20);
                        }
                    }
                }
                deskbot_fw::RtcTriggerEvent rtc_ev{};
                rtc_scheduler_.Tick1Hz(rtc_ev);
                if (display_) {
                    // Read existing RTC timezone; no new persistent settings.
                    const std::time_t now = std::time(nullptr) + rtc_scheduler_.GetTimezoneOffsetMin() * 60;
                    std::tm local{};
                    gmtime_r(&now, &local);
                    const int8_t cur_hour = local.tm_year >= 125 ? static_cast<int8_t>(local.tm_hour) : -1;
                    const bool cur_chg = cached_battery_charging_.load(std::memory_order_relaxed);
                    if (cur_hour != last_autoplay_hour || cur_chg != last_autoplay_chg) {
                        last_autoplay_hour = cur_hour;
                        last_autoplay_chg = cur_chg;
                        display_->UpdateAutoplayEnvironment(cur_hour, cur_chg);
                    }
                }
                if (rtc_ev.triggered) {
                    if (power_save_timer_ != nullptr) {
                        power_save_timer_->WakeUp();
                    }
                    timer_island_shown_.store(false, std::memory_order_release);
                    const std::time_t now_local = std::time(nullptr) + rtc_scheduler_.GetTimezoneOffsetMin() * 60;
                    std::tm ltm{};
                    gmtime_r(&now_local, &ltm);
                    deskbot_fw::IslandAlertState al{};
                    al.active = true;
                    std::snprintf(al.title, sizeof(al.title), "%.47s", rtc_ev.label[0] ? rtc_ev.label : "Thông báo");
                    std::snprintf(al.time_text, sizeof(al.time_text), "%02d:%02d",
                                  std::clamp(ltm.tm_hour, 0, 23), std::clamp(ltm.tm_min, 0, 59));
                    if (rtc_ev.dated) {
                        al.kind = deskbot_fw::IslandAlertKind::kSchedule;
                        al.persistent = false;
                        al.ringing = false;
                        al.duration_ms = 20000U;
                        std::snprintf(al.detail, sizeof(al.detail), "%s", "Sự kiện trong lịch trình");
                        PlayAlarmOrNotifyAudio(rtc_ev.sound_path, rtc_ev.volume_pct, false, 0U);
                    } else if (rtc_ev.kind == 1U) {
                        al.kind = (rtc_ev.id == 0U)
                                      ? deskbot_fw::IslandAlertKind::kTimer
                                      : deskbot_fw::IslandAlertKind::kReminder;
                        al.persistent = false;
                        al.ringing = true;
                        al.duration_ms = 20000U;
                        active_alert_ringing_.store(true, std::memory_order_release);
                        std::snprintf(al.detail, sizeof(al.detail), "%s",
                                      (rtc_ev.id == 0U) ? "Đã hết giờ đếm ngược" : "Chạm để xem hoặc tắt");
                        PlayAlarmOrNotifyAudio(rtc_ev.sound_path, rtc_ev.volume_pct, false, 0U);
                    } else if (rtc_ev.kind == 2U) {
                        al.kind = deskbot_fw::IslandAlertKind::kRelax;
                        al.persistent = true;
                        al.ringing = true;
                        active_alert_ringing_.store(true, std::memory_order_release);
                        local_bgm_active_.store(false, std::memory_order_release);
                        std::snprintf(al.detail, sizeof(al.detail), "%s", "Chế độ thư giãn đang phát");
                        PlayAlarmOrNotifyAudio(rtc_ev.sound_path, rtc_ev.volume_pct, true, 1800000U);
                    } else {
                        al.kind = deskbot_fw::IslandAlertKind::kAlarm;
                        al.persistent = true;
                        al.ringing = true;
                        active_alert_ringing_.store(true, std::memory_order_release);
                        local_bgm_active_.store(false, std::memory_order_release);
                        std::snprintf(al.detail, sizeof(al.detail), "%s", "Chạm Tắt chuông hoặc Báo lại 5p");
                        PlayAlarmOrNotifyAudio(rtc_ev.sound_path, rtc_ev.volume_pct, true, 180000U);
                    }
                    if (display_ != nullptr) {
                        Application::GetInstance().Schedule([this, al]() {
                            if (display_ != nullptr) display_->ShowAlertIsland(al);
                        });
                    }
                    if (rtc_ev.scenario_family[0] != '\0' && display_ != nullptr &&
                        sd_storage_.IsMounted() && mcp_scenario_buf_) {
                        if (sd_scenarios_.LoadByNameOrFamily(rtc_ev.scenario_family, *mcp_scenario_buf_, false)) {
                            display_->PlayCustomScenario(*mcp_scenario_buf_, 0U, 28);
                        }
                    }
                } else {
                    if (active_alert_ringing_.load(std::memory_order_acquire) &&
                        !audio_mgr_.IsPlaying() && !rtc_scheduler_.IsRinging()) {
                        active_alert_ringing_.store(false, std::memory_order_release);
                    }
                    if (!rtc_scheduler_.IsRinging() && !active_alert_ringing_.load(std::memory_order_acquire)) {
                        uint32_t rem_sec = 0U;
                        char tlabel[24]{};
                        if (rtc_scheduler_.GetActiveTimerInfo(rem_sec, tlabel, sizeof(tlabel))) {
                            char tbuf[16]{};
                            char pbuf[64]{};
                            std::snprintf(tbuf, sizeof(tbuf), "%02lu:%02lu",
                                          static_cast<unsigned long>(rem_sec / 60U),
                                          static_cast<unsigned long>(rem_sec % 60U));
                            std::snprintf(pbuf, sizeof(pbuf), "%s · %s", tbuf, tlabel);
                            if (!timer_island_shown_.exchange(true, std::memory_order_acq_rel)) {
                                deskbot_fw::IslandAlertState tal{};
                                tal.active = true;
                                tal.persistent = true;
                                tal.ringing = false;
                                tal.kind = deskbot_fw::IslandAlertKind::kTimer;
                                std::snprintf(tal.time_text, sizeof(tal.time_text), "%s", tbuf);
                                std::snprintf(tal.title, sizeof(tal.title), "%.23s", tlabel);
                                std::snprintf(tal.detail, sizeof(tal.detail), "%s", "Đang đếm ngược");
                                Application::GetInstance().Schedule([this, tal]() {
                                    if (display_ != nullptr) display_->ShowAlertIsland(tal);
                                });
                            } else {
                                std::string ts(tbuf), ps(pbuf);
                                Application::GetInstance().Schedule([this, ts, ps]() {
                                    if (display_ != nullptr) display_->UpdateAlertIslandTime(ts.c_str(), ps.c_str());
                                });
                            }
                        } else if (timer_island_shown_.exchange(false, std::memory_order_acq_rel)) {
                            Application::GetInstance().Schedule([this]() {
                                if (display_ != nullptr) display_->ClearAlertIsland();
                            });
                        }
                    }
                }
            }

            // Music detection & Beat-locked dance state bridge (auto-dances only in Idle, mutes EMO SFX)
            const auto ui_now = MapXiaozhiState(app_state);
            const bool overlay_active = ui_overlay_active_.load(std::memory_order_acquire);
            const deskbot::MusicConfigNvs mcfg = music_mgr_.GetConfig();
            const bool in_sleep = music_in_sleep_mode_.load(std::memory_order_acquire);
            const bool idle_ready =
                (ui_now == deskbot::DeviceUiState::kIdle) && !in_sleep && !overlay_active && (mcfg.enabled != 0U);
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
            deskbot::SceneServoReference scene_ref{};
            const bool has_scene_ref =
                (display_ != nullptr && display_->ConsumeSceneReference(scene_ref));
            const bool has_sc_motion =
                (display_ != nullptr && display_->ConsumePendingMotion(sc_pan, sc_tilt, sc_dur, sc_ease));

            float gaze_x = 0.0f, gaze_y = 0.0f;
            bool gaze_lead = false;
            if (xSemaphoreTake(motion_mutex_, pdMS_TO_TICKS(10)) == pdTRUE) {
                const auto& imu_pose = imu_engine_.GetPose();
                const bool imu_unsafe_orientation =
                    imu_pose.upside_down ||
                    (imu_pose.tilted_side && std::fabs(imu_pose.roll_deg) >= 65.0f);
                const bool hold = manual_open_ || needs_rest_ || servo_test_hold_ || auto_panel_ || esp_timer_get_time() < resume_after_us_.load();
                if (Auto::Running(auto_stage_)) {
                    TickAuto(app_state != kDeviceStateIdle || in_sleep || self_audio || rtc_scheduler_.IsRinging() ||
                             jukebox_.IsPlaying() || mic_recorder_.IsRecording(),
                             imu_unsafe_orientation || imu_safety_detach_ticks_ > 0);
                    manual_detached_ = false;
                } else if (hold) {
                    v2_servo_owner_gen_.store(0U, std::memory_order_release);
                    if (!manual_detached_) motion_.EmergencyDetach();
                    manual_detached_ = true;
                    imu_was_detached_ = true;
                    imu_pose_return_ticks_ = 0;
                } else if (imu_safety_detach_ticks_ > 0U || imu_unsafe_orientation) {
                    if (imu_safety_detach_ticks_ > 0U) {
                        imu_safety_detach_ticks_--;
                    }
                    v2_servo_owner_gen_.store(0U, std::memory_order_release);
                    motion_.EmergencyDetach();
                    imu_was_detached_ = true;
                    imu_pose_return_ticks_ = 0U;
                } else if (overlay_active) {
                    imu_was_detached_ = false;
                    imu_pose_return_ticks_ = 0U;
                    if (!overlay_servos_detached_.load(std::memory_order_acquire)) {
                        uint8_t ticks_left = overlay_detach_ticks_.load(std::memory_order_acquire);
                        if (ticks_left == 20U) {
                            v2_servo_owner_gen_.store(0U, std::memory_order_release);
                            motion_.ClearMusicDanceOverride();
                            motion_.SetTargetPose(0.0f, servo_confirmed_ ? 0.0f : 5.0f, 320.0f, deskbot::EaseType::kMinJerk);
                        }
                        motion_.Tick(20);
                        if (ticks_left > 0U) {
                            overlay_detach_ticks_.store(ticks_left - 1U, std::memory_order_release);
                        } else if (!servo_confirmed_ || !drawer_until_ ||
                                   int32_t(drawer_until_.load() - CalibrationMs()) <= 0) {
                            v2_servo_owner_gen_.store(0U, std::memory_order_release);
                            motion_.EmergencyDetach();
                            overlay_servos_detached_.store(true, std::memory_order_release);
                        }
                    }
                } else {
                    if (imu_was_detached_) {
                        imu_was_detached_ = false;
                        motion_.SetDeviceState(in_sleep ? deskbot::DeviceUiState::kSleepy
                                                        : MapXiaozhiState(app_state));
                    }
                    if (has_scene_ref || has_sc_motion) {
                        imu_pose_return_ticks_ = 0U;
                    }
                    if (imu_pose_return_ticks_ > 0U) {
                        imu_pose_return_ticks_--;
                        if (imu_pose_return_ticks_ == 0U && app_state == kDeviceStateIdle && !in_sleep) {
                            motion_.SetDeviceState(deskbot::DeviceUiState::kIdle);
                        }
                    }
                    if (has_scene_ref) {
                        v2_servo_owner_gen_.store(0U, std::memory_order_release);
                        motion_.SetSceneReference(scene_ref);
                    }
                    if (has_sc_motion && !has_scene_ref) {
                        v2_servo_owner_gen_.store(0U, std::memory_order_release);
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
                }
                if (!hold) manual_detached_ = false;
                if(display_) {const auto& pose=motion_.GetTelemetry();display_->UpdateServoPose(pose.pan_deg,pose.tilt_deg,pose.pan_vel_dps,pose.tilt_vel_dps);}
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

            // 50 Hz QMI8658 6-axis IMU sampling & DeskbotImuEngine classification (Phase 1+2)
            if (qmi8658_.IsReady()) {
                if (imu_calibrate_req_.exchange(false, std::memory_order_acq_rel) && !manual_open_ && !needs_rest_ && !Auto::Running(auto_stage_)) {
                    imu_engine_.BeginCalibration(50U);
                    ESP_LOGI(TAG, "Starting QMI8658 1-second stationary calibration...");
                }
                deskbot::ImuRawSample imu_raw{};
                last_sample_ok_ = qmi8658_.ReadSample(imu_raw);
                if (last_sample_ok_) {
                    if (manual_open_ && manual_detached_) UpdateManualCalibration(imu_raw);
                    const auto& mot_tel = motion_.GetTelemetry();
                    deskbot::ImuServoHint hint{};
                    hint.pan_deg = mot_tel.pan_deg;
                    hint.tilt_deg = mot_tel.tilt_deg;
                    hint.pan_vel_dps = mot_tel.pan_vel_dps;
                    hint.tilt_vel_dps = mot_tel.tilt_vel_dps;
                    hint.pan_attached = mot_tel.pan_attached;
                    hint.tilt_attached = mot_tel.tilt_attached;
                    hint.audio_playing = self_audio;
                    hint.alarm_ringing = rtc_scheduler_.IsRinging();
                    hint.in_sleep = in_sleep;

                    const deskbot::ImuEvent imu_ev = imu_engine_.Update(imu_raw, hint, 20U);
                    if (imu_engine_.ConsumeCalibrationFinished() && !manual_open_ && !needs_rest_ && !Auto::Running(auto_stage_)) {
                        const auto cal_done = imu_engine_.GetCalibration();
                        SaveImuCalibrationToNvs(cal_done);
                        ESP_LOGI(TAG, "QMI8658 calibrated: bias=(%.2f,%.2f,%.2f) rest=(%.1f,%.1f)",
                                 static_cast<double>(cal_done.gx_bias_dps),
                                 static_cast<double>(cal_done.gy_bias_dps),
                                 static_cast<double>(cal_done.gz_bias_dps),
                                 static_cast<double>(cal_done.rest_pitch_deg),
                                 static_cast<double>(cal_done.rest_roll_deg));
                    }
                    if (imu_ev.type != deskbot::ImuEventType::kNone) {
                        ESP_LOGI(TAG, "IMU event: %s (intensity=%.2f, angle=%.1f)",
                                 deskbot::ImuEventToName(imu_ev.type),
                                 static_cast<double>(imu_ev.intensity),
                                 static_cast<double>(imu_ev.angle_deg));
                    }
                    const auto& live_pose = imu_engine_.GetPose();
                    if (display_ != nullptr) {
                        display_->SetImuGravity(imu_raw.ax_g, imu_raw.ay_g, imu_raw.az_g,
                                                live_pose.total_acc_g < 0.35f);
                    }
                    taskENTER_CRITICAL(&imu_mux_);
                    if (manual_open_ && manual_detached_) manual_snapshot_ = manual_;
                    imu_raw_snapshot_ = imu_raw;
                    imu_pose_snapshot_ = live_pose;
                    imu_calibrating_snapshot_ = imu_engine_.IsCalibrating();
                    if (imu_ev.type != deskbot::ImuEventType::kNone) {
                        imu_last_ev_snapshot_ = imu_ev.type;
                    }
                    taskEXIT_CRITICAL(&imu_mux_);

                    if (imu_ev.type != deskbot::ImuEventType::kNone) {
                        const bool emergency = imu_ev.type == deskbot::ImuEventType::kFreeFall ||
                            imu_ev.type == deskbot::ImuEventType::kImpactShock ||
                            imu_ev.type == deskbot::ImuEventType::kServoStall;
                        if (emergency || (!manual_open_ && !needs_rest_ && !Auto::Running(auto_stage_) && !servo_test_hold_))
                            HandleImuEventOnMotionTask(imu_ev, app_state, overlay_active, in_sleep);
                    }
                } else if (manual_open_) {
                    manual_.Miss();
                    taskENTER_CRITICAL(&imu_mux_);
                    manual_snapshot_ = manual_;
                    taskEXIT_CRITICAL(&imu_mux_);
                }
            }

            // Option 2: 2 Hz IMU Serial Monitor telemetry (first 30s after boot, or while IMU Live Monitor is open)
            if ((tick_counter % 25U) == 0U &&
                (tick_counter <= 1500U || (display_ != nullptr && display_->IsImuMonitorOpen()))) {
                if (qmi8658_.IsReady()) {
                    deskbot::ImuRawSample raw_log{};
                    deskbot::ImuPose pose_log{};
                    deskbot::ImuEventType ev_log = deskbot::ImuEventType::kNone;
                    taskENTER_CRITICAL(&imu_mux_);
                    raw_log = imu_raw_snapshot_;
                    pose_log = imu_pose_snapshot_;
                    ev_log = imu_last_ev_snapshot_;
                    taskEXIT_CRITICAL(&imu_mux_);
                    ESP_LOGI(TAG,
                             "IMU | ready=1 addr=0x%02X | A=(%+.2f,%+.2f,%+.2f)g | G=(%+.1f,%+.1f,%+.1f)dps | P=%+.1f R=%+.1f T=%.1fC | ev=%s",
                             static_cast<unsigned>(qmi8658_.GetAddress()),
                             static_cast<double>(raw_log.ax_g),
                             static_cast<double>(raw_log.ay_g),
                             static_cast<double>(raw_log.az_g),
                             static_cast<double>(raw_log.gx_dps),
                             static_cast<double>(raw_log.gy_dps),
                             static_cast<double>(raw_log.gz_dps),
                             static_cast<double>(pose_log.pitch_deg),
                             static_cast<double>(pose_log.roll_deg),
                             static_cast<double>(pose_log.temp_c),
                             deskbot::ImuEventToName(ev_log));
                } else {
                    ESP_LOGW(TAG,
                             "IMU | ready=0 addr=0x%02X err=%lu (QMI8658 not detected on I2C)",
                             static_cast<unsigned>(qmi8658_.GetAddress()),
                             static_cast<unsigned long>(qmi8658_.GetErrorCount()));
                }
            }

            if (tick_counter == 1500U && display_ && audio_codec_) {
                Application::GetInstance().Schedule([this]() {
                    esp_ota_img_states_t before{}, after{};
                    const auto* running=esp_ota_get_running_partition();
                    const bool checking=esp_ota_get_state_partition(running,&before)==ESP_OK &&
                                        before==ESP_OTA_IMG_PENDING_VERIFY;
                    deskbot_fw::ConfirmSdUpdate();
                    if (checking && display_ && esp_ota_get_state_partition(running,&after)==ESP_OK &&
                        after==ESP_OTA_IMG_VALID) {
                        display_->SetOtaProgress(deskbot_fw::OtaUiPhase::kSuccess,100);
                    }
                });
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
                         "Health | FreeHeap=%lu MinHeap=%lu DMAFree=%lu PSRAM=%lu PSRAMLargest=%lu MotionStackFree=%u SfxStackFree=%u MusicStackFree=%u | "
                         "FPS=%.1f TAvg=%.1fms RAvg=%.1fms RP95=%.1fms RMax=%.1fms FWait=%.1fms InvPx=%lu (dbl=%d,lines=%u) | "
                         "Pan=%.1f(%u,%s) Tilt=%.1f(%u,%s) | SD=%s(%lluMB,sc=%u,pack=%s,mdl=%s,fnt=%s) | Music=%s(%.1fbpm,meter=%s,bar=%u/%u,sub=%s,vibe=%s,sc=%.2f,mic=%.3f,nf=%.5f,ref=%.3f,agc=%.0fx,per=%.2f,ton=%.2f,bas=%.2f,dsp=%lu/%luus,drops=%lu,psram=%d,therm=%.2f)",
                         static_cast<unsigned long>(esp_get_free_heap_size()),
                         static_cast<unsigned long>(esp_get_minimum_free_heap_size()),
                         static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_DMA)),
                         static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),
                         static_cast<unsigned long>(heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM)),
                         static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)),
                         static_cast<unsigned>(audio_mgr_.GetStackHighWaterMark()),
                         static_cast<unsigned>(music_mgr_.GetStackHighWaterMark()),
                         static_cast<double>(pstats.fps),
                         static_cast<double>(pstats.tick_avg_ms),
                         static_cast<double>(pstats.render_avg_ms),
                         static_cast<double>(pstats.render_p95_ms),
                         static_cast<double>(pstats.render_max_ms),
                         static_cast<double>(pstats.flush_wait_avg_ms),
                         static_cast<unsigned long>(pstats.inv_px_per_frame),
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
                            StopSdMusic();
                            return jukebox_.GetStatusJson();
                        }
                        if (action == "pause") {
                            jukebox_.Pause();
                            SyncLocalMediaIsland();
                            return jukebox_.GetStatusJson();
                        }
                        if (action == "resume") {
                            jukebox_.Resume();
                            SyncLocalMediaIsland();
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
                        if (ok) {
                            SyncLocalMediaIsland();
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
                            active_alert_ringing_.store(false, std::memory_order_release);
                            audio_mgr_.StopAll();
                            Application::GetInstance().Schedule([this]() {
                                if (display_ != nullptr) display_->ClearAlertIsland();
                            });
                        } else if (action == "dismiss") {
                            StopActiveAlarmAndReminder(false);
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
        mcp.AddTool("self.deskbot.cloud_bridge",
                    "Manage Deskbot-2 Cloudflare remote Web Dashboard connection (deskbot.chotdiy.store). "
                    "Actions: status, enable, disable, reconnect.",
                    std::move(p),
                    [this](const PropertyList& props) -> ReturnValue {
                        const std::string action = props["action"].value<std::string>();
                        if (action == "enable") {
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
        mcp.AddUserOnlyTool("self.deskbot.mic_recorder",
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

        mcp.AddTool("self.deskbot.show_pairing_code",
                    "Request a fresh 6-character App Nemo pairing code from Deskbot Cloud and display "
                    "the scannable QR code + 6-character code directly on the AMOLED screen. "
                    "Call when user asks to pair phone app, show pairing QR, or hiện mã ghép nối.",
                    PropertyList(),
                    [this](const PropertyList&) -> ReturnValue {
                        const auto cfg = cloud_bridge_.GetConfig();
                        if (display_ != nullptr) {
                            display_->ShowPairingLoading(
                                cfg.device_id,
                                [this]() { StartAppPairingFlowAsync(true); },
                                nullptr,
                                false);
                        }
                        std::string code;
                        std::string dev_id;
                        std::string err;
                        if (cloud_bridge_.RequestPairingCode(code, dev_id, err)) {
                            if (display_ != nullptr) {
                                display_->ShowPairingCode(
                                    code.c_str(),
                                    dev_id.c_str(),
                                    [this]() { StartAppPairingFlowAsync(true); },
                                    nullptr,
                                    false);
                            }
                            audio_mgr_.PlayCue(deskbot::SoundCueId::kIdeaDing, 80U, 0, false, 20U);
                            char out[128]{};
                            std::snprintf(out, sizeof(out),
                                          "{\"ok\":true,\"code\":\"%.11s\",\"device_id\":\"%.23s\"}",
                                          code.c_str(), dev_id.c_str());
                            return std::string(out);
                        }
                        if (display_ != nullptr) {
                            display_->ShowPairingError(err.c_str(), false);
                        }
                        return std::string("{\"ok\":false,\"error\":\"") + err + "\"}";
                    });
    }

    std::string ListCanonicalScenarios(const std::string& cat, const std::string& tag,
                                       const std::string& src) {
        // Preserve the existing dashboard/MCP envelope; each row now has exactly
        // one canonical performance and one selectable name.
        std::string result = "{\"library\":\"library50\",\"sd_families\":[";
        static constexpr const char* categories[] = {
            "holiday", "music", "food", "relax", "work_search", "weather", "idle_play", "utility"};
        static constexpr const char* contexts[] = {"full", "talk_overlay", "listen_quiet"};
        const bool sd_available = (sd_scenarios_.Count() == deskbot::kLibrarySceneCount ||
                                   sd_scenarios_.Count() == deskbot::kPreviewSceneCount);
        bool first = true;
        for (size_t i = 0; i < deskbot::kPreviewSceneCount; ++i) {
            const auto& r = deskbot::RigRecipeAt(i);
            if (src == "sd" && !sd_available)
                continue;
            const auto* category = categories[static_cast<unsigned>(r.category)];
            if (cat != "all" && cat != category)
                continue;
            if (!tag.empty() && std::strstr(r.tags, tag.c_str()) == nullptr)
                continue;
            if (!first)
                result += ",";
            char row[320]{};
            std::snprintf(row, sizeof(row),
                          "{\"family\":\"%s\",\"variants\":1,\"category\":\"%s\",\"ctx\":\"%s\","
                          "\"tags\":\"%s\",\"duration_ms\":%lu,\"loop\":%s}",
                          r.name, category, contexts[static_cast<unsigned>(r.context)], r.tags,
                          static_cast<unsigned long>(r.servo->duration_ms),
                          (r.servo->hold_loop || r.servo->music)?"true":"false");
            result += row;
            first = false;
        }
        result += "]}";
        return result;
    }

    std::string BuildCloudStatusPayload(bool with_type_telemetry) {
        int batt = cached_battery_pct_.load(std::memory_order_relaxed);
        bool chg = cached_battery_charging_.load(std::memory_order_relaxed);
        if (batt < 0) {
            bool dis = false;
            GetBatteryLevel(batt, chg, dis);
        }
        sd_storage_.RefreshSpaceInfo();
        const auto sd_info = sd_storage_.GetInfo();
        const std::string theme = (display_ != nullptr) ? display_->GetEyeThemeName() : "emo_classic";
        const auto ble_st = ble_apple_.GetStatus();
        const auto perf = display_ ? display_->GetPerfStats() : deskbot_fw::DisplayPerfStats{};
        auto scenario = display_ ? display_->ActiveScenarioName() : std::string("none");
        for (char& ch : scenario) {
            if (!(ch >= 'a' && ch <= 'z') && !(ch >= 'A' && ch <= 'Z') &&
                !(ch >= '0' && ch <= '9') && ch != '_' && ch != '-') ch = '_';
        }
        const bool ext_pwr = cached_ext_power_good_.load(std::memory_order_acquire);
        int64_t bench_rem_s = 0;
        {
            std::lock_guard<std::mutex> lock(bench_mode_mutex_);
            bench_rem_s = bench_mode_.RemainingSeconds(esp_timer_get_time());
        }
        const bool ps_en = (power_save_timer_ != nullptr) && power_save_timer_->IsEnabled();
        char buf[960]{};
        std::snprintf(buf, sizeof(buf),
                      "{%s\"voice_state\":\"%s\",\"batt\":%d,\"chg\":%s,\"heap\":%lu,\"psram\":%lu,"
                      "\"internal_free\":%lu,\"dma_free\":%lu,\"display_buf_lines\":%u,"
                      "\"sd_mounted\":%s,\"sd_free_mb\":%llu,\"scenarios\":%u,"
                      "\"pack\":\"%.31s\",\"theme\":\"%.23s\",\"mic_rec\":%s,"
                      "\"ble_ios_enabled\":%s,\"ble_ios_connected\":%s,"
                      "\"ble_ancs_ready\":%s,\"ble_ams_ready\":%s,"
                      "\"ble_hide_otp\":%s,\"ble_adv_name\":\"%.23s\","
                      "\"rig_registry_version\":%u,\"rig_registry_sha256\":\"%s\",\"sd_transfer_protocol\":2,\"app_presence\":%s,\"scenario\":\"%.31s\",\"calendar_protocol\":1,\"reset_reason\":\"%s\",\"uptime_s\":%lu,\"ext_pwr\":%s,\"bench_s\":%lld,\"ps_en\":%s}",
                      with_type_telemetry ? "\"type\":\"telemetry\"," : "",
                      DeviceStateMachine::GetStateName(Application::GetInstance().GetDeviceState()),
                      batt,
                      chg ? "true" : "false",
                      static_cast<unsigned long>(esp_get_free_heap_size()),
                      static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),
                      static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
                      static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_DMA)),
                      static_cast<unsigned>(perf.buf_lines),
                      sd_info.mounted ? "true" : "false",
                      static_cast<unsigned long long>(sd_info.free_bytes / (1024ULL * 1024ULL)),
                      static_cast<unsigned>(sd_scenarios_.Count()),
                      audio_mgr_.GetSoundPackName(),
                      theme.c_str(),
                      mic_recorder_.IsRecording() ? "true" : "false",
                      ble_st.enabled ? "true" : "false",
                      ble_st.connected ? "true" : "false",
                      ble_st.ancs_ready ? "true" : "false",
                      ble_st.ams_ready ? "true" : "false",
                      ble_st.hide_otp ? "true" : "false",
                      ble_st.adv_name,
                      deskbot::kRigRegistryVersion, deskbot::kRigRegistrySha256,
                      app_presence_.load() ? "true" : "false", scenario.c_str(),
                      Board::ResetReasonName(esp_reset_reason()),
                      static_cast<unsigned long>(esp_timer_get_time() / 1000000),
                      ext_pwr ? "true" : "false",
                      static_cast<long long>(bench_rem_s),
                      ps_en ? "true" : "false");
        return std::string(buf);
    }

    bool HandleCloudRpc(const char* cmd, const cJSON* params, std::string& out_data, std::string& out_err) {
        if (ota_hold_.load(std::memory_order_acquire) && std::strcmp(cmd,"get_status") &&
            std::strcmp(cmd,"app_presence")) {
            out_err = "Firmware update in progress";
            return false;
        }
        if (std::strcmp(cmd, "app_presence") == 0) {
            const auto* online = cJSON_GetObjectItemCaseSensitive(params,"online");
            if (!cJSON_IsBool(online)) { out_err = "Invalid presence"; return false; }
            const bool connected = cJSON_IsTrue(online);
            if (app_presence_.exchange(connected) != connected && display_)
                display_->ShowSystemNotice("App Nemo",connected ? "Đã kết nối" : "Mất kết nối");
            out_data = "{}";
            return true;
        }
        if (std::strcmp(cmd, "get_status") == 0) {
            out_data = BuildCloudStatusPayload(false);
            return true;
        }
        if (std::strcmp(cmd, "play_eye_motion") == 0 && display_) {
            const auto* name = cJSON_GetObjectItemCaseSensitive(params, "name");
            if (cJSON_IsString(name) && display_->PlayEyeMotion(name->valuestring)) {
                out_data = "{\"playing\":true}";
                return true;
            }
            out_err = "Unknown eye animation or display is busy";
            return false;
        }
        if (std::strcmp(cmd, "get_autoplay_status") == 0 && display_) {
            out_data = display_->AutoplayStatusJson();
            return true;
        }
        if (std::strcmp(cmd, "graphics_v2") == 0) {
            const cJSON* act = cJSON_GetObjectItemCaseSensitive(params, "action");
            const cJSON* sc = cJSON_GetObjectItemCaseSensitive(params, "scene");
            const cJSON* fps_j = cJSON_GetObjectItemCaseSensitive(params, "fps");
            const cJSON* url_j = cJSON_GetObjectItemCaseSensitive(params, "url");
            const std::string action = cJSON_IsString(act) ? act->valuestring : "status";
            const std::string scene = cJSON_IsString(sc) ? sc->valuestring : "coffee";
            const int fps = cJSON_IsNumber(fps_j) ? fps_j->valueint : 0;
            const std::string url = cJSON_IsString(url_j) ? url_j->valuestring : "";
            return HandleGraphicsV2Command(action, scene, fps, url, out_data, out_err);
        }
        if (std::strcmp(cmd, "bench_mode") == 0) {
            const cJSON* act = cJSON_GetObjectItemCaseSensitive(params, "action");
            const cJSON* dur = cJSON_GetObjectItemCaseSensitive(params, "duration_min");
            const std::string action = cJSON_IsString(act) ? act->valuestring : "status";
            const int duration_min = cJSON_IsNumber(dur) ? dur->valueint
                                                         : deskbot_fw::BenchModeState::kDefaultDurationMin;
            return HandleBenchModeCommand(action, duration_min, out_data, out_err);
        }
        if (std::strcmp(cmd, "sd_rescan") == 0) {
            sd_storage_.RefreshSpaceInfo();
            sd_scenarios_.Scan();
            audio_mgr_.SetSoundPack(audio_mgr_.GetSoundPackName(), false);
            jukebox_.Scan();
            out_data = BuildCloudStatusPayload(false);
            return true;
        }
        if (std::strcmp(cmd, "list_scenarios") == 0) {
            const cJSON* cat = cJSON_GetObjectItemCaseSensitive(params, "category");
            const cJSON* tag = cJSON_GetObjectItemCaseSensitive(params, "tag");
            out_data = ListCanonicalScenarios(cJSON_IsString(cat) ? cat->valuestring : "all",
                                              cJSON_IsString(tag) ? tag->valuestring : "", "all");
            return true;
        }
        if (std::strcmp(cmd, "play_scenario") == 0 && display_ != nullptr) {
            const cJSON* nm = cJSON_GetObjectItemCaseSensitive(params, "name");
            const cJSON* dur = cJSON_GetObjectItemCaseSensitive(params, "duration_sec");
            const char* name = cJSON_IsString(nm) ? nm->valuestring : "";
            const uint32_t dms =
                static_cast<uint32_t>(std::max(0, cJSON_IsNumber(dur) ? dur->valueint : 0)) * 1000U;
            if (sd_storage_.IsMounted() && mcp_scenario_buf_ &&
                sd_scenarios_.LoadByNameOrFamily(name, *mcp_scenario_buf_, false)) {
                const bool ok=display_->PlayCustomScenario(*mcp_scenario_buf_, dms, 25);
                if(ok)out_data=display_->ScenarioPlaybackJson();
                else out_err="Scenario could not start";
                return ok;
            }
            if (display_->PlayScenario(name, dms)) {
                out_data = display_->ScenarioPlaybackJson();
                return true;
            }
            out_err = "Scenario not_available";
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
            if (!cJSON_IsString(th) || display_ == nullptr) {
                out_err = "Missing theme or display unavailable"; return false;
            }
            auto theme = deskbot::GetBuiltinEyeTheme(th->valuestring);
            if (std::strcmp(theme.name, th->valuestring) != 0) {
                out_err = "Unknown eye theme"; return false;
            }
            const auto active_theme = display_->GetEyeTheme();
            auto ui_cfg = MakeDefaultUiConfig();
            theme.blink_sound = cJSON_IsBool(bs) ? cJSON_IsTrue(bs) : active_theme.blink_sound;
            theme.blink_vol_pct = active_theme.blink_vol_pct;
            std::snprintf(ui_cfg.eye_theme, sizeof(ui_cfg.eye_theme), "%s", theme.name);
            ui_cfg.blink_sound_enabled = theme.blink_sound ? 1U : 0U;
            ui_cfg.blink_vol_pct = theme.blink_vol_pct;
            FinalizeUiConfig(ui_cfg);
            if (!SaveUiConfigToNvs(ui_cfg)) { out_err = "NVS write/verification failed; eye theme unchanged"; return false; }
            display_->ApplyEyeTheme(theme);
            audio_mgr_.SetBlinkSoundConfig(theme.blink_sound, theme.blink_vol_pct);
            out_data = std::string("{\"theme\":\"") + theme.name + "\",\"persisted\":true}";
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
            const uint32_t dms =
                static_cast<uint32_t>(std::max(0, cJSON_IsNumber(dur) ? dur->valueint : 0)) * 1000U;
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
            if (std::strcmp(act, "stop") == 0) StopSdMusic();
            else if (std::strcmp(act, "pause") == 0) { jukebox_.Pause(); SyncLocalMediaIsland(); }
            else if (std::strcmp(act, "resume") == 0) { jukebox_.Resume(); SyncLocalMediaIsland(); }
            else if (std::strcmp(act, "next") == 0) { if (jukebox_.Next()) SyncLocalMediaIsland(); }
            else if (std::strcmp(act, "prev") == 0) { if (jukebox_.Prev()) SyncLocalMediaIsland(); }
            else if (std::strcmp(act, "volume") == 0) {
                const cJSON* v = cJSON_GetObjectItemCaseSensitive(params, "volume_pct");
                jukebox_.SetVolume(static_cast<uint8_t>(cJSON_IsNumber(v) ? v->valueint : 72));
            } else if (std::strcmp(act, "play") == 0) {
                const cJSON* q = cJSON_GetObjectItemCaseSensitive(params, "query");
                const cJSON* v = cJSON_GetObjectItemCaseSensitive(params, "volume_pct");
                const cJSON* sh = cJSON_GetObjectItemCaseSensitive(params, "shuffle");
                const cJSON* rp = cJSON_GetObjectItemCaseSensitive(params, "repeat_one");
                if (jukebox_.Play(cJSON_IsString(q) ? q->valuestring : "",
                                  genre,
                                  static_cast<uint8_t>(cJSON_IsNumber(v) ? v->valueint : 72),
                                  cJSON_IsBool(sh) && cJSON_IsTrue(sh),
                                  cJSON_IsBool(rp) && cJSON_IsTrue(rp),
                                  0U)) {
                    SyncLocalMediaIsland();
                }
            }
            out_data = jukebox_.GetStatusJson();
            return true;
        }
        if (std::strcmp(cmd, "alarm") == 0) {
            const cJSON* ac = cJSON_GetObjectItemCaseSensitive(params, "action");
            const char* act = cJSON_IsString(ac) ? ac->valuestring : "list";
            if (std::strcmp(act, "get_sounds") == 0) {
                out_data = BuildAlarmSoundsJson();
                return true;
            }
            if (std::strcmp(act, "set_sound_config") == 0) {
                auto scfg = rtc_scheduler_.GetSoundConfig();
                const cJSON* as = cJSON_GetObjectItemCaseSensitive(params, "alarm_sound");
                const cJSON* ns = cJSON_GetObjectItemCaseSensitive(params, "notify_sound");
                const cJSON* av = cJSON_GetObjectItemCaseSensitive(params, "alarm_volume_pct");
                const cJSON* nv = cJSON_GetObjectItemCaseSensitive(params, "notify_volume_pct");
                if (cJSON_IsString(as) && as->valuestring[0] != '\0') {
                    std::snprintf(scfg.alarm_sound, sizeof(scfg.alarm_sound), "%.47s", as->valuestring);
                }
                if (cJSON_IsString(ns) && ns->valuestring[0] != '\0') {
                    std::snprintf(scfg.notify_sound, sizeof(scfg.notify_sound), "%.47s", ns->valuestring);
                }
                if (cJSON_IsNumber(av)) {
                    scfg.alarm_volume_pct = static_cast<uint8_t>(std::clamp(av->valueint, 10, 100));
                }
                if (cJSON_IsNumber(nv)) {
                    scfg.notify_volume_pct = static_cast<uint8_t>(std::clamp(nv->valueint, 10, 100));
                }
                if (!rtc_scheduler_.SetSoundConfig(scfg)) {
                    out_err = "Failed to persist alarm sound config";
                    return false;
                }
                out_data = BuildAlarmSoundsJson();
                out_data.insert(1, "\"persisted\":true,\"ok\":true,");
                return true;
            }
            if (std::strcmp(act, "preview_sound") == 0) {
                const cJSON* sd = cJSON_GetObjectItemCaseSensitive(params, "sound");
                const cJSON* vp = cJSON_GetObjectItemCaseSensitive(params, "volume_pct");
                const auto scfg = rtc_scheduler_.GetSoundConfig();
                const char* sound = (cJSON_IsString(sd) && sd->valuestring[0] != '\0')
                                        ? sd->valuestring
                                        : scfg.notify_sound;
                const uint8_t vol = static_cast<uint8_t>(
                    std::clamp(cJSON_IsNumber(vp) ? vp->valueint : static_cast<int>(scfg.notify_volume_pct), 10, 100));
                PlayAlarmOrNotifyAudio(sound, vol, false, 0U);
                out_data = "{\"ok\":true}";
                return true;
            }
            if (std::strcmp(act, "stop_preview") == 0) {
                audio_mgr_.StopAll();
                out_data = "{\"ok\":true}";
                return true;
            }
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
                const cJSON* vp = cJSON_GetObjectItemCaseSensitive(params, "volume_pct");
                s.hour = static_cast<uint8_t>(cJSON_IsNumber(hr) ? hr->valueint : 7);
                s.minute = static_cast<uint8_t>(cJSON_IsNumber(mn) ? mn->valueint : 0);
                s.days_mask = static_cast<uint8_t>(cJSON_IsNumber(dy) ? dy->valueint : 127);
                if (cJSON_IsString(kd)) {
                    s.kind = (std::strcmp(kd->valuestring, "reminder") == 0) ? 1U
                             : ((std::strcmp(kd->valuestring, "relax") == 0) ? 2U : 0U);
                }
                if (cJSON_IsNumber(vp)) {
                    s.volume_pct = static_cast<uint8_t>(std::clamp(vp->valueint, 10, 100));
                } else {
                    s.volume_pct = 0U;
                }
                if (cJSON_IsString(lb)) std::snprintf(s.label, sizeof(s.label), "%.23s", lb->valuestring);
                if (cJSON_IsString(sd)) std::snprintf(s.sound_path, sizeof(s.sound_path), "%.47s", sd->valuestring);
                if (cJSON_IsString(sc)) std::snprintf(s.scenario_family, sizeof(s.scenario_family), "%.23s", sc->valuestring);
                rtc_scheduler_.SetAlarm(s);
            } else if (std::strcmp(act, "delete") == 0) rtc_scheduler_.DeleteAlarm(id);
            else if (std::strcmp(act, "snooze") == 0) {
                rtc_scheduler_.Snooze(5U);
                active_alert_ringing_.store(false, std::memory_order_release);
                audio_mgr_.StopAll();
                Application::GetInstance().Schedule([this]() {
                    if (display_ != nullptr) display_->ClearAlertIsland();
                });
            } else if (std::strcmp(act, "dismiss") == 0) {
                StopActiveAlarmAndReminder(false);
            } else if (std::strcmp(act, "timer") == 0) {
                const cJSON* tm = cJSON_GetObjectItemCaseSensitive(params, "timer_min");
                const cJSON* lb = cJSON_GetObjectItemCaseSensitive(params, "label");
                const cJSON* sd = cJSON_GetObjectItemCaseSensitive(params, "sound");
                if (cJSON_IsNumber(tm) && tm->valueint > 0) {
                    rtc_scheduler_.SetCountdownTimer(static_cast<uint32_t>(tm->valueint),
                                                     cJSON_IsString(lb) ? lb->valuestring : "Timer",
                                                     cJSON_IsString(sd) ? sd->valuestring : nullptr);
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
                if (!audio_codec_->ApplyMicConfig(mcfg, true)) {
                    out_err = "NVS write/verification failed; mic configuration unchanged"; return false;
                }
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
                out_data.insert(1, "\"persisted\":true,\"persisted_scope\":\"mic_dsp\",");
                return true;
            }
            if (std::strcmp(act, "reset_config") == 0) {
                if (audio_codec_ != nullptr) {
                    if (!audio_codec_->ResetMicConfig(true)) { out_err = "NVS write/verification failed"; return false; }
                    music_mgr_.RequestRecalibrate();
                }
                if (audio_codec_ == nullptr) { out_err = "Audio codec unavailable"; return false; }
                out_data = build_mic_cfg_json();
                out_data.insert(1, "\"persisted\":true,\"persisted_scope\":\"mic_dsp\",");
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
        if (std::strcmp(cmd, "island_config") == 0) {
            if (display_ == nullptr) {
                out_err = "Display unavailable";
                return false;
            }
            const cJSON* ac = cJSON_GetObjectItemCaseSensitive(params, "action");
            const char* act = cJSON_IsString(ac) ? ac->valuestring : "get";
            if (std::strcmp(act, "get") == 0) {
                out_data = display_->BuildIslandConfigJson();
                return true;
            }
            if (std::strcmp(act, "preview") == 0) {
                auto cfg = display_->GetIslandConfig();
                if (!cfg.enabled) {
                    cfg.enabled = 1U;
                    display_->ApplyIslandConfig(cfg, false);
                }
                const cJSON* app_it = cJSON_GetObjectItemCaseSensitive(params, "app");
                const cJSON* tx_it = cJSON_GetObjectItemCaseSensitive(params, "text");
                deskbot_fw::PhoneNotificationMsg msg{};
                msg.app_icon = cJSON_IsString(app_it)
                                   ? deskbot_fw::NotifySvgIdFromAppId(app_it->valuestring)
                                   : deskbot_fw::NotifySvgId::kMessenger;
                const char* sample = cJSON_IsString(tx_it) && tx_it->valuestring[0] != '\0'
                                         ? tx_it->valuestring
                                         : "Tin nhắn thử trên Dynamic Island!";
                std::snprintf(msg.body, sizeof(msg.body), "%.159s", sample);
                msg.duration_ms = cfg.duration_ms;
                msg.chime = true;
                display_->PushPhoneNotification(msg);
                out_data = display_->BuildIslandConfigJson();
                return true;
            }
            if (std::strcmp(act, "set") == 0) {
                auto cfg = display_->GetIslandConfig();
                const cJSON* en = cJSON_GetObjectItemCaseSensitive(params, "enabled");
                const cJSON* st = cJSON_GetObjectItemCaseSensitive(params, "style");
                const cJSON* sz = cJSON_GetObjectItemCaseSensitive(params, "size");
                const cJSON* mu = cJSON_GetObjectItemCaseSensitive(params, "music_island");
                const cJSON* du = cJSON_GetObjectItemCaseSensitive(params, "duration_ms");
                if (cJSON_IsBool(en)) cfg.enabled = cJSON_IsTrue(en) ? 1U : 0U;
                if (cJSON_IsString(st)) {
                    if (std::strcmp(st->valuestring, "gray") == 0) cfg.style = 1U;
                    else if (std::strcmp(st->valuestring, "dark") == 0) cfg.style = 2U;
                    else cfg.style = 0U;
                } else if (cJSON_IsNumber(st)) {
                    cfg.style = static_cast<uint8_t>(std::clamp(st->valueint, 0, 2));
                }
                if (cJSON_IsString(sz)) {
                    if (std::strcmp(sz->valuestring, "compact") == 0) cfg.size = 0U;
                    else if (std::strcmp(sz->valuestring, "large") == 0) cfg.size = 2U;
                    else cfg.size = 1U;
                } else if (cJSON_IsNumber(sz)) {
                    cfg.size = static_cast<uint8_t>(std::clamp(sz->valueint, 0, 2));
                }
                if (cJSON_IsBool(mu)) cfg.music_island = cJSON_IsTrue(mu) ? 1U : 0U;
                if (cJSON_IsNumber(du)) {
                    cfg.duration_ms = static_cast<uint16_t>(std::clamp(du->valueint, 2000, 12000));
                }
                if (!display_->ApplyIslandConfig(cfg, true)) {
                    out_err = "NVS write/verification failed";
                    return false;
                }
                out_data = display_->BuildIslandConfigJson();
                out_data.insert(1, "\"persisted\":true,");
                return true;
            }
            out_err = "Unknown island_config action";
            return false;
        }
        if (std::strcmp(cmd, "auto_calibration") == 0) return CalibrationRpc(params, out_data, out_err);
        if (std::strcmp(cmd, "subtitle_config") == 0) {
            if (display_ == nullptr) {
                out_err = "Display unavailable";
                return false;
            }
            const cJSON* ac = cJSON_GetObjectItemCaseSensitive(params, "action");
            const char* act = cJSON_IsString(ac) ? ac->valuestring : "get";
            if (std::strcmp(act, "get") == 0) {
                out_data = display_->BuildSubtitleConfigJson(sd_assets_.ListFontsJson());
                return true;
            }
            if (std::strcmp(act, "reset") == 0) {
                if (!display_->ResetSubtitleConfig(true)) { out_err = "NVS write/verification failed"; return false; }
                out_data = display_->BuildSubtitleConfigJson(sd_assets_.ListFontsJson());
                out_data.insert(1, "\"persisted\":true,");
                return true;
            }
            if (std::strcmp(act, "preview") == 0) {
                const cJSON* tx = cJSON_GetObjectItemCaseSensitive(params, "text");
                const cJSON* dur = cJSON_GetObjectItemCaseSensitive(params, "duration_ms");
                const char* sample = cJSON_IsString(tx) ? tx->valuestring : "";
                const uint32_t dms = static_cast<uint32_t>(
                    std::clamp(cJSON_IsNumber(dur) ? dur->valueint : 5000, 1000, 15000));
                display_->PreviewSubtitle(sample, dms);
                out_data = display_->BuildSubtitleConfigJson(sd_assets_.ListFontsJson());
                return true;
            }
            if (std::strcmp(act, "set") == 0) {
                auto cfg = display_->GetSubtitleConfig();
                const cJSON* en = cJSON_GetObjectItemCaseSensitive(params, "enabled");
                const cJSON* tr = cJSON_GetObjectItemCaseSensitive(params, "translate_to_vi");
                const cJSON* fm = cJSON_GetObjectItemCaseSensitive(params, "font_family");
                const cJSON* sz = cJSON_GetObjectItemCaseSensitive(params, "font_size");
                const cJSON* cl = cJSON_GetObjectItemCaseSensitive(params, "text_color");
                const cJSON* op = cJSON_GetObjectItemCaseSensitive(params, "bg_opacity");
                const cJSON* ah = cJSON_GetObjectItemCaseSensitive(params, "auto_hide_ms");
                const cJSON* dm = cJSON_GetObjectItemCaseSensitive(params, "display_mode");
                const cJSON* sp = cJSON_GetObjectItemCaseSensitive(params, "scroll_speed");
                if (cJSON_IsBool(en)) cfg.enabled = cJSON_IsTrue(en) ? 1U : 0U;
                if (cJSON_IsBool(tr)) cfg.translate_to_vi = cJSON_IsTrue(tr) ? 1U : 0U;
                if (cJSON_IsString(fm)) {
                    deskbot_fw::DeskbotSubtitleOverlay::SanitizeFontFamily(
                        fm->valuestring, cfg.font_family, sizeof(cfg.font_family));
                }
                if (cJSON_IsNumber(sz)) {
                    cfg.font_size = deskbot_fw::DeskbotSubtitleOverlay::SanitizeFontSize(
                        static_cast<uint8_t>(std::clamp(sz->valueint, 12, 48)));
                }
                if (cJSON_IsString(cl)) {
                    const char* hex = cl->valuestring;
                    if (hex[0] == '#') {
                        ++hex;
                    }
                    char* endp = nullptr;
                    const unsigned long rgb = std::strtoul(hex, &endp, 16);
                    if (endp != hex && *endp == '\0') {
                        cfg.text_color_rgb = static_cast<uint32_t>(rgb & 0xFFFFFFUL);
                    }
                }
                if (cJSON_IsNumber(op)) {
                    cfg.bg_opacity = static_cast<uint8_t>(std::clamp(op->valueint, 0, 255));
                }
                if (cJSON_IsNumber(ah)) {
                    cfg.auto_hide_ms = static_cast<uint16_t>(std::clamp(ah->valueint, 500, 15000));
                }
                if (cJSON_IsString(dm)) {
                    cfg.display_mode = deskbot_fw::DeskbotSubtitleOverlay::ParseDisplayMode(dm->valuestring);
                } else if (cJSON_IsNumber(dm)) {
                    cfg.display_mode = deskbot_fw::DeskbotSubtitleOverlay::SanitizeDisplayMode(
                        static_cast<uint8_t>(std::clamp(dm->valueint, 0, 4)));
                }
                if (cJSON_IsNumber(sp)) {
                    cfg.scroll_speed = deskbot_fw::DeskbotSubtitleOverlay::SanitizeScrollSpeed(
                        static_cast<uint8_t>(std::clamp(sp->valueint, 15, 120)));
                }
                if (!display_->ApplySubtitleConfig(cfg, true)) { out_err = "NVS write/verification failed; subtitle configuration unchanged"; return false; }
                out_data = display_->BuildSubtitleConfigJson(sd_assets_.ListFontsJson());
                out_data.insert(1, "\"persisted\":true,");
                return true;
            }
            out_err = "Unknown subtitle_config action";
            return false;
        }
        if (std::strcmp(cmd, "set_audio_config") == 0) {
            if (audio_codec_ == nullptr) {
                out_err = "Audio codec unavailable";
                return false;
            }
            const cJSON* v = cJSON_GetObjectItemCaseSensitive(params, "volume_pct");
            if (cJSON_IsNumber(v)) {
                const int vol = std::clamp(v->valueint, 0, 100);
                audio_codec_->SetOutputVolume(vol);
            }
            char buf[64]{};
            std::snprintf(buf, sizeof(buf), "{\"volume_pct\":%d}", audio_codec_->output_volume());
            out_data = std::string(buf);
            return true;
        }
        if (std::strcmp(cmd, "set_dance_mode") == 0) {
            deskbot::MusicConfigNvs cfg = music_mgr_.GetConfig();
            const cJSON* en = cJSON_GetObjectItemCaseSensitive(params, "enabled");
            const cJSON* st = cJSON_GetObjectItemCaseSensitive(params, "style");
            const cJSON* in = cJSON_GetObjectItemCaseSensitive(params, "dance_intensity_pct");
            if (cJSON_IsBool(en)) {
                cfg.enabled = cJSON_IsTrue(en) ? 1U : 0U;
            }
            deskbot::DanceStyle style = static_cast<deskbot::DanceStyle>(cfg.preferred_style);
            if (cJSON_IsString(st)) {
                style = deskbot::DanceStyleFromName(st->valuestring);
                cfg.preferred_style = static_cast<uint8_t>(style);
            }
            if (cJSON_IsNumber(in)) {
                cfg.dance_intensity_pct = static_cast<uint8_t>(std::clamp(in->valueint, 0, 100));
            }
            music_mgr_.ApplyConfig(cfg, true);
            const auto saved = music_mgr_.GetConfig();
            if (motion_mutex_ && xSemaphoreTake(motion_mutex_, pdMS_TO_TICKS(15)) == pdTRUE) {
                dance_engine_.SetConfig(saved);
                dance_engine_.SetStyleOverride(static_cast<deskbot::DanceStyle>(saved.preferred_style));
                xSemaphoreGive(motion_mutex_);
            } else {
                dance_engine_.SetConfig(saved);
                dance_engine_.SetStyleOverride(static_cast<deskbot::DanceStyle>(saved.preferred_style));
            }
            char buf[128]{};
            std::snprintf(buf, sizeof(buf),
                          "{\"enabled\":%s,\"style\":\"%s\",\"dance_intensity_pct\":%u,\"persisted\":true}",
                          saved.enabled ? "true" : "false",
                          deskbot::DanceStyleToName(static_cast<deskbot::DanceStyle>(saved.preferred_style)),
                          static_cast<unsigned>(saved.dance_intensity_pct));
            out_data = std::string(buf);
            return true;
        }
        if (std::strcmp(cmd, "set_timezone") == 0) {
            const cJSON* tz = cJSON_GetObjectItemCaseSensitive(params, "tz_offset_min");
            const cJSON* ep = cJSON_GetObjectItemCaseSensitive(params, "epoch_utc");
            if (cJSON_IsNumber(tz)) {
                const int16_t clamped = static_cast<int16_t>(std::clamp(tz->valueint, -720, 840));
                if (!rtc_scheduler_.SetTimezoneOffsetMin(clamped)) {
                    out_err = "Failed to persist timezone";
                    return false;
                }
            }
            if (cJSON_IsNumber(ep)) {
                rtc_scheduler_.SetUtcEpoch(static_cast<int64_t>(ep->valuedouble));
            }
            out_data = rtc_scheduler_.GetStatusJson();
            return true;
        }
        if (std::strcmp(cmd, "calendar_sync") == 0) {
            const auto* items = cJSON_GetObjectItemCaseSensitive(params,"items");
            if (!cJSON_IsArray(items)) { out_err = "Invalid calendar"; return false; }
            constexpr size_t capacity = deskbot_fw::DeskbotRtcScheduler::kMaxDatedEvents;
            auto events = std::unique_ptr<deskbot_fw::DatedEvent[],decltype(&std::free)>(
                static_cast<deskbot_fw::DatedEvent*>(heap_caps_calloc(capacity,sizeof(deskbot_fw::DatedEvent),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)),std::free);
            if (!events) { out_err = "Calendar memory unavailable"; return false; }
            const auto now = static_cast<int64_t>(std::time(nullptr));
            if (now < 1704067200LL) { out_err = "Clock unavailable"; return false; }
            size_t count = 0;
            const cJSON* item = nullptr;
            cJSON_ArrayForEach(item,items) {
                const auto* payload = cJSON_GetObjectItemCaseSensitive(item,"payload");
                const auto* title = cJSON_GetObjectItemCaseSensitive(item,"title");
                const auto* start = cJSON_GetObjectItemCaseSensitive(payload,"start_ms");
                const auto* all_day = cJSON_GetObjectItemCaseSensitive(payload,"all_day");
                if (!cJSON_IsNumber(start) || !cJSON_IsString(title) || cJSON_IsTrue(all_day)) continue;
                if (start->valuedouble <= double(now)*1000.0 ||
                    start->valuedouble > double(now+366LL*86400)*1000.0) continue;
                if (count == capacity) { out_err = "Calendar exceeds 32 upcoming items"; return false; }
                auto& event = events[count++];
                event.epoch_utc = static_cast<int64_t>(start->valuedouble/1000.0);
                const char* text = title->valuestring;
                size_t len = std::min(std::strlen(text),sizeof(event.label)-1);
                while (len && (static_cast<unsigned char>(text[len]) & 0xc0U) == 0x80U) --len;
                std::memcpy(event.label,text,len);
            }
            if (!rtc_scheduler_.ReplaceDatedEvents(events.get(),count)) {
                out_err = "Cannot persist calendar"; return false;
            }
            out_data = std::string("{\"count\":") + std::to_string(count) + ",\"persisted\":true}";
            return true;
        }
        if (std::strcmp(cmd, "schedule_sync") == 0) {
            const cJSON* ac = cJSON_GetObjectItemCaseSensitive(params, "action");
            const char* act = cJSON_IsString(ac) ? ac->valuestring : "sync";
            if (std::strcmp(act, "get") == 0) {
                const bool sd_has = sd_storage_.IsMounted() && sd_storage_.FileExists("schedule/schedule.json");
                out_data = std::string("{\"rtc\":") + rtc_scheduler_.GetStatusJson() +
                           ",\"sd_schedule_exists\":" + (sd_has ? "true" : "false") + "}";
                return true;
            }
            uint8_t next_slot = 1U;
            const cJSON* items = cJSON_GetObjectItemCaseSensitive(params, "items");
            if (cJSON_IsArray(items)) {
                cJSON* item = nullptr;
                cJSON_ArrayForEach(item, items) {
                    if (!cJSON_IsObject(item)) continue;
                    const cJSON* en_o = cJSON_GetObjectItemCaseSensitive(item, "enabled");
                    if (cJSON_IsBool(en_o) && !cJSON_IsTrue(en_o)) continue;
                    const cJSON* kd_o = cJSON_GetObjectItemCaseSensitive(item, "kind");
                    const cJSON* ti_o = cJSON_GetObjectItemCaseSensitive(item, "title");
                    const cJSON* pl_o = cJSON_GetObjectItemCaseSensitive(item, "payload");
                    const char* kind = cJSON_IsString(kd_o) ? kd_o->valuestring : "";
                    const char* title = cJSON_IsString(ti_o) ? ti_o->valuestring : "Nemo";
                    if (!cJSON_IsObject(pl_o)) continue;

                    if (std::strcmp(kind, "timer") == 0) {
                        const cJSON* tm_o = cJSON_GetObjectItemCaseSensitive(pl_o, "timer_min");
                        const cJSON* sd_o = cJSON_GetObjectItemCaseSensitive(pl_o, "sound");
                        if (cJSON_IsNumber(tm_o) && tm_o->valueint > 0) {
                            rtc_scheduler_.SetCountdownTimer(static_cast<uint32_t>(tm_o->valueint),
                                                             title,
                                                             cJSON_IsString(sd_o) ? sd_o->valuestring : nullptr);
                        }
                    } else if ((std::strcmp(kind, "alarm") == 0 || std::strcmp(kind, "reminder") == 0) &&
                               next_slot <= deskbot_fw::DeskbotRtcScheduler::kMaxAlarms) {
                        deskbot_fw::AlarmSlot s{};
                        s.id = next_slot++;
                        s.enabled = 1U;
                        s.kind = (std::strcmp(kind, "reminder") == 0) ? 1U : 0U;
                        const cJSON* hr_o = cJSON_GetObjectItemCaseSensitive(pl_o, "hour");
                        const cJSON* mn_o = cJSON_GetObjectItemCaseSensitive(pl_o, "minute");
                        const cJSON* dy_o = cJSON_GetObjectItemCaseSensitive(pl_o, "days_mask");
                        const cJSON* sd_o = cJSON_GetObjectItemCaseSensitive(pl_o, "sound");
                        const cJSON* vp_o = cJSON_GetObjectItemCaseSensitive(pl_o, "volume_pct");
                        s.hour = static_cast<uint8_t>(std::clamp(cJSON_IsNumber(hr_o) ? hr_o->valueint : 7, 0, 23));
                        s.minute = static_cast<uint8_t>(std::clamp(cJSON_IsNumber(mn_o) ? mn_o->valueint : 0, 0, 59));
                        s.days_mask = static_cast<uint8_t>(std::clamp(cJSON_IsNumber(dy_o) ? dy_o->valueint : 127, 0, 127));
                        s.volume_pct = cJSON_IsNumber(vp_o)
                                           ? static_cast<uint8_t>(std::clamp(vp_o->valueint, 10, 100))
                                           : 0U;
                        if (cJSON_IsString(sd_o) && sd_o->valuestring[0] != '\0') {
                            std::snprintf(s.sound_path, sizeof(s.sound_path), "%.47s", sd_o->valuestring);
                        }
                        std::snprintf(s.label, sizeof(s.label), "%.23s", title);
                        rtc_scheduler_.SetAlarm(s);
                    }
                }
            }
            rtc_scheduler_.ClearAlarmsFrom(next_slot);
            bool sd_persisted = false;
            if (sd_storage_.IsMounted() && params != nullptr) {
                char sched_dir[96]{};
                if (deskbot_fw::DeskbotSdStorage::BuildSafePath("schedule", sched_dir, sizeof(sched_dir))) {
                    mkdir(sched_dir, 0775);
                }
                char* serialized = cJSON_PrintUnformatted(params);
                if (serialized != nullptr) {
                    sd_persisted = sd_storage_.WriteFileAtomic("schedule/schedule.json", serialized, std::strlen(serialized));
                    cJSON_free(serialized);
                }
            }
            char out[128]{};
            std::snprintf(out, sizeof(out),
                          "{\"ok\":true,\"nvs_alarms_synced\":%u,\"sd_persisted\":%s}",
                          static_cast<unsigned>(next_slot - 1U),
                          sd_persisted ? "true" : "false");
            out_data = std::string(out);
            return true;
        }
        if (std::strcmp(cmd, "push_notification") == 0 && display_ != nullptr) {
            deskbot_fw::PhoneNotificationMsg msg{};
            const cJSON* app = cJSON_GetObjectItemCaseSensitive(params, "app_id");
            const cJSON* snd = cJSON_GetObjectItemCaseSensitive(params, "sender");
            const cJSON* bdy = cJSON_GetObjectItemCaseSensitive(params, "body");
            const cJSON* dur = cJSON_GetObjectItemCaseSensitive(params, "duration_ms");
            const cJSON* chm = cJSON_GetObjectItemCaseSensitive(params, "chime");
            msg.app_icon = deskbot_fw::NotifySvgIdFromAppId(cJSON_IsString(app) ? app->valuestring : "generic");
            if (cJSON_IsString(snd)) std::snprintf(msg.sender, sizeof(msg.sender), "%.47s", snd->valuestring);
            if (cJSON_IsString(bdy)) std::snprintf(msg.body, sizeof(msg.body), "%.159s", bdy->valuestring);
            msg.duration_ms = static_cast<uint32_t>(std::clamp(cJSON_IsNumber(dur) ? dur->valueint : 6000, 2000, 15000));
            msg.chime = !cJSON_IsBool(chm) || cJSON_IsTrue(chm);
            display_->PushPhoneNotification(msg);
            if (msg.chime) {
                const auto scfg = rtc_scheduler_.GetSoundConfig();
                PlayAlarmOrNotifyAudio(scfg.notify_sound, scfg.notify_volume_pct, false, 0U);
            }
            out_data = "{\"ok\":true}";
            return true;
        }
        auto decode_cover = [](const cJSON* item) -> uint16_t* {
            if (!cJSON_IsString(item) || std::strlen(item->valuestring) != 7212) return nullptr;
            auto* pixels = static_cast<uint16_t*>(heap_caps_malloc(5408, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
            size_t len = 0;
            if (pixels && mbedtls_base64_decode(reinterpret_cast<unsigned char*>(pixels), 5408, &len,
                    reinterpret_cast<const unsigned char*>(item->valuestring), 7212)==0 && len==5408) return pixels;
            std::free(pixels);
            return nullptr;
        };
        if (std::strcmp(cmd, "lyrics_config")==0 && display_) {
            bool enabled = false;
            uint32_t id = 0;
            unsigned missing = 0;
            const auto track = display_->ReadMusic(enabled,id,&missing);
            const auto* action = cJSON_GetObjectItemCaseSensitive(params,"action");
            const auto* flag = cJSON_GetObjectItemCaseSensitive(params,"enabled");
            if (!cJSON_IsString(action)) { out_err="Missing action"; return false; }
            if (!std::strcmp(action->valuestring,"set") && cJSON_IsBool(flag)) {
                enabled = cJSON_IsTrue(flag);
                display_->SetLyricsEnabled(enabled);
            } else if (!std::strcmp(action->valuestring, "search") && cJSON_IsBool(flag)) {
                nvs_handle_t handle;
                auto err = nvs_open("deskbot_cfg", NVS_READWRITE, &handle);
                if (err == ESP_OK) {
                    err = nvs_set_u8(handle, "music_search", cJSON_IsTrue(flag) ? 1 : 0);
                    if (err == ESP_OK) err = nvs_commit(handle);
                    nvs_close(handle);
                }
                if (err != ESP_OK) { out_err = "Cannot save music preference"; return false; }
                music_search_ = cJSON_IsTrue(flag);
                requested_assets_ = 0;
            } else if (!std::strcmp(action->valuestring,"load") ||
                       !std::strcmp(action->valuestring,"auto_load")) {
                const bool automatic = !std::strcmp(action->valuestring, "auto_load");
                if (automatic) ESP_LOGI(TAG, "Music lookup response");
                if (automatic && !music_search_) { out_err = "Search disabled"; return false; }
                const auto* generation = cJSON_GetObjectItemCaseSensitive(params,"generation");
                const auto* title = cJSON_GetObjectItemCaseSensitive(params,"title");
                const auto* artist = cJSON_GetObjectItemCaseSensitive(params,"artist");
                const auto* lrc = cJSON_GetObjectItemCaseSensitive(params,"lrc");
                const auto* image = cJSON_GetObjectItemCaseSensitive(params,"cover565");
                if (!track.active || !track.title[0] || !cJSON_IsNumber(generation) || generation->valuedouble!=id ||
                    !cJSON_IsString(title) || std::strcmp(title->valuestring,track.title) ||
                    !cJSON_IsString(artist) || std::strcmp(artist->valuestring,track.artist) || (!lrc && !image)) {
                    out_err="Track changed or unavailable"; return false;
                }
                auto* data = cJSON_IsString(lrc) ? deskbot_fw::AllocateLyrics(std::strlen(lrc->valuestring)) : nullptr;
                if (lrc) ESP_LOGI(TAG, "LRC allocated=%d duration=%lu largestPSRAM=%u", data != nullptr,
                    static_cast<unsigned long>(track.duration_ms), unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM)));
                auto* pixels = decode_cover(image);
                const deskbot_fw::CoverKey key(track);
                auto copy = automatic && pixels && sd_storage_.IsMounted() ? AllocateCoverRecord() :
                    decltype(AllocateCoverRecord())(nullptr,std::free);
                // Display takes ownership and rounds corners in place.
                if (copy) copy->Set(key,pixels);
                if ((image && !pixels) || (lrc && (!data || !cJSON_IsString(lrc) ||
                     !data->Parse(lrc->valuestring,track.duration_ms))) || !display_->UpdateLyrics(id,data,pixels,automatic)) {
                    ESP_LOGW(TAG, "Media rejected, parsed cues=%d", data ? data->count : 0);
                    std::free(data);
                    std::free(pixels);
                    out_err="Invalid LRC/artwork or stale track"; return false;
                }
                if (copy) {
                    const bool saved = sd_storage_.WriteFileAtomic(key.path,copy.get(),sizeof(*copy));
                    ESP_LOGI(TAG,"Cover cache write=%d",saved);
                }
            } else if (std::strcmp(action->valuestring,"get")) {
                out_err="Invalid lyrics action"; return false;
            }
            auto* reply = cJSON_CreateObject();
            if (!reply) return false;
            cJSON_AddBoolToObject(reply,"enabled",enabled);
            cJSON_AddBoolToObject(reply, "search", music_search_);
            cJSON_AddBoolToObject(reply, "has_cover", track.active && !(missing & 2U));
            cJSON_AddBoolToObject(reply, "has_lyrics", track.active && enabled && !(missing & 1U));
            cJSON_AddNumberToObject(reply,"generation",id);
            cJSON_AddStringToObject(reply,"title",track.active ? track.title : "");
            cJSON_AddStringToObject(reply,"artist",track.active ? track.artist : "");
            char* body = cJSON_PrintUnformatted(reply);
            cJSON_Delete(reply);
            if (!body) return false;
            out_data = body;
            cJSON_free(body);
            return true;
        }
        if (std::strcmp(cmd, "phone_media_sync") == 0 && display_ != nullptr) {
            deskbot_fw::PhoneMediaState ms{};
            const cJSON* st = cJSON_GetObjectItemCaseSensitive(params, "state");
            const cJSON* src = cJSON_GetObjectItemCaseSensitive(params, "source");
            const cJSON* ti = cJSON_GetObjectItemCaseSensitive(params, "title");
            const cJSON* ar = cJSON_GetObjectItemCaseSensitive(params, "artist");
            const cJSON* dur = cJSON_GetObjectItemCaseSensitive(params, "duration_ms");
            const cJSON* pos = cJSON_GetObjectItemCaseSensitive(params, "position_ms");
            const cJSON* acc = cJSON_GetObjectItemCaseSensitive(params, "accent_rgb");
            const char* state_str = cJSON_IsString(st) ? st->valuestring : "stopped";
            ms.active = (std::strcmp(state_str, "stopped") != 0 && std::strcmp(state_str, "none") != 0);
            ms.playing = (std::strcmp(state_str, "playing") == 0);
            auto copy_field = [](auto& target, const cJSON* field) {
                if (!cJSON_IsString(field)) return;
                const char* value = field->valuestring;
                size_t n = std::min(std::strlen(value), sizeof(target) - 1);
                while (n && (value[n] & 0xc0) == 0x80) --n;
                std::memcpy(target, value, n);
                target[n] = 0;
            };
            copy_field(ms.source, src);
            copy_field(ms.title, ti);
            copy_field(ms.artist, ar);
            copy_field(ms.album, cJSON_GetObjectItemCaseSensitive(params, "album"));
            if (cJSON_IsNumber(dur) && dur->valuedouble > 0.0 && dur->valuedouble <= UINT32_MAX) {
                ms.duration_ms = static_cast<uint32_t>(dur->valuedouble);
            }
            if (cJSON_IsNumber(pos) && pos->valuedouble >= 0.0 && pos->valuedouble <= UINT32_MAX) {
                ms.position_ms = static_cast<uint32_t>(pos->valuedouble);
            }
            if (cJSON_IsString(acc)) {
                const char* hex = acc->valuestring;
                if (hex[0] == '0' && (hex[1] == 'x' || hex[1] == 'X')) hex += 2;
                else if (hex[0] == '#') hex += 1;
                char* endp = nullptr;
                const unsigned long rgb = std::strtoul(hex, &endp, 16);
                if (endp != hex && *endp == '\0') {
                    ms.accent_rgb = static_cast<uint32_t>(rgb & 0xFFFFFFUL);
                }
            }
            const auto* rate = cJSON_GetObjectItemCaseSensitive(params,"rate");
            ms.timed_stream = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(params,"heartbeat"));
            if (cJSON_IsNumber(rate) && rate->valuedouble >= 0 && rate->valuedouble <= 8)
                ms.rate = static_cast<float>(rate->valuedouble);
            auto* pixels = ms.active ? decode_cover(cJSON_GetObjectItemCaseSensitive(params,"cover565")) : nullptr;
            display_->UpdatePhoneMedia(ms,pixels);
            out_data = "{\"ok\":true}";
            return true;
        }
        if (std::strcmp(cmd, "set_ble_ios") == 0) {
            const cJSON* en = cJSON_GetObjectItemCaseSensitive(params, "enabled");
            const cJSON* otp = cJSON_GetObjectItemCaseSensitive(params, "hide_otp");
            const cJSON* clr = cJSON_GetObjectItemCaseSensitive(params, "clear_bonds");
            if (cJSON_IsBool(en)) {
                ble_apple_.SetEnabled(cJSON_IsTrue(en));
            }
            if (cJSON_IsBool(otp)) {
                ble_apple_.SetHideOtp(cJSON_IsTrue(otp));
            }
            if (cJSON_IsBool(clr) && cJSON_IsTrue(clr)) {
                ble_apple_.ClearBonds();
            }
            const auto st = ble_apple_.GetStatus();
            char out[224]{};
            std::snprintf(out, sizeof(out),
                          "{\"ok\":true,\"ble_ios_enabled\":%s,\"ble_ios_connected\":%s,"
                          "\"ble_ancs_ready\":%s,\"ble_ams_ready\":%s,\"ble_hide_otp\":%s,"
                          "\"ble_adv_name\":\"%.23s\"}",
                          st.enabled ? "true" : "false",
                          st.connected ? "true" : "false",
                          st.ancs_ready ? "true" : "false",
                          st.ams_ready ? "true" : "false",
                          st.hide_otp ? "true" : "false",
                          st.adv_name);
            out_data = std::string(out);
            return true;
        }
        if (std::strcmp(cmd, "voice_gateway_config") == 0) {
            return HandleVoiceGatewayRpc(params, out_data, out_err);
        }
        out_err = "Unknown RPC";
        return false;
    }

    __attribute__((noinline)) bool HandleVoiceGatewayRpc(const cJSON* params,
                                                         std::string& out_data,
                                                         std::string& out_err) {
        const cJSON* act = cJSON_GetObjectItemCaseSensitive(params, "action");
        const char* action = cJSON_IsString(act) ? act->valuestring : "get";

        auto append_status = [&out_data](const deskbot_fw::VoiceGatewayConfigNvs& cfg) {
            const auto stats = deskbot_fw::GetVoiceGatewayRuntimeStats();
            const char* mode_name =
                cfg.mode == static_cast<uint8_t>(deskbot_fw::VoiceTransportMode::kNemoPilot)
                    ? "nemo_pilot"
                    : "xiaozhi";
            cJSON* obj = cJSON_CreateObject();
            if (obj == nullptr) {
                return false;
            }
            cJSON_AddBoolToObject(obj, "ok", true);
            cJSON_AddStringToObject(obj, "mode", mode_name);
            const auto route_cfg = deskbot_fw::LoadVoiceRouteSecondary();
            cJSON_AddStringToObject(obj, "url", cfg.ws_url);
            cJSON_AddStringToObject(obj, "secondary_url", route_cfg.secondary_ws_url);
            cJSON_AddNumberToObject(obj, "protocol_version", cfg.protocol_version);
            cJSON_AddBoolToObject(obj, "fallback_to_xiaozhi", cfg.fallback_to_xiaozhi != 0U);
            cJSON_AddNumberToObject(obj, "hello_timeout_ms", cfg.hello_timeout_ms);
            cJSON_AddNumberToObject(obj, "cooldown_sec", cfg.cooldown_sec);
            cJSON_AddBoolToObject(obj, "wake_greeting_enabled",
                                  cfg.wake_greeting_enabled != 0U);
            // Never expose token contents via RPC or telemetry.
            cJSON_AddBoolToObject(obj, "has_token", cfg.token[0] != '\0');
            cJSON_AddStringToObject(obj, "active_transport", stats.active_transport);
            cJSON_AddStringToObject(obj, "active_route", stats.active_route);
            cJSON_AddNumberToObject(obj, "fallback_count", stats.fallback_count);
            cJSON_AddNumberToObject(obj, "secondary_failover_count", stats.secondary_failover_count);
            cJSON_AddNumberToObject(obj, "primary_fail_streak", stats.primary_fail_streak);
            cJSON_AddBoolToObject(obj, "in_cooldown", stats.in_cooldown);
            char* body = cJSON_PrintUnformatted(obj);
            cJSON_Delete(obj);
            if (body == nullptr) {
                return false;
            }
            out_data = body;
            cJSON_free(body);
            return true;
        };

        if (std::strcmp(action, "get") == 0) {
            const auto cfg = deskbot_fw::LoadVoiceGatewayConfig();
            if (!append_status(cfg)) {
                out_err = "OOM";
                return false;
            }
            return true;
        }
        if (std::strcmp(action, "reset") == 0) {
            if (!deskbot_fw::ResetVoiceGatewayConfig()) {
                out_err = "Failed to erase nemo_voice NVS";
                return false;
            }
            Application::GetInstance().ReloadProtocol();
            const auto cfg = deskbot_fw::MakeDefaultVoiceGatewayConfig();
            if (!append_status(cfg)) {
                out_err = "OOM";
                return false;
            }
            return true;
        }
        if (std::strcmp(action, "set") == 0) {
            deskbot_fw::VoiceGatewayConfigNvs cfg = deskbot_fw::LoadVoiceGatewayConfig();
            const cJSON* mode_j = cJSON_GetObjectItemCaseSensitive(params, "mode");
            if (cJSON_IsString(mode_j)) {
                if (std::strcmp(mode_j->valuestring, "xiaozhi") == 0) {
                    cfg.mode = static_cast<uint8_t>(deskbot_fw::VoiceTransportMode::kXiaozhi);
                } else if (std::strcmp(mode_j->valuestring, "nemo_pilot") == 0) {
                    cfg.mode = static_cast<uint8_t>(deskbot_fw::VoiceTransportMode::kNemoPilot);
                } else {
                    out_err = "mode must be xiaozhi or nemo_pilot";
                    return false;
                }
            }
            const cJSON* url_j = cJSON_GetObjectItemCaseSensitive(params, "url");
            if (cJSON_IsString(url_j)) {
                if (std::strlen(url_j->valuestring) >= sizeof(cfg.ws_url)) {
                    out_err = "url too long";
                    return false;
                }
                std::snprintf(cfg.ws_url, sizeof(cfg.ws_url), "%s", url_j->valuestring);
            }
            const cJSON* tok_j = cJSON_GetObjectItemCaseSensitive(params, "token");
            if (cJSON_IsString(tok_j)) {
                if (std::strlen(tok_j->valuestring) >= sizeof(cfg.token)) {
                    out_err = "token too long";
                    return false;
                }
                std::snprintf(cfg.token, sizeof(cfg.token), "%s", tok_j->valuestring);
            }
            const cJSON* ver_j = cJSON_GetObjectItemCaseSensitive(params, "protocol_version");
            if (cJSON_IsNumber(ver_j)) {
                cfg.protocol_version = static_cast<uint8_t>(ver_j->valueint);
            }
            const cJSON* fb_j = cJSON_GetObjectItemCaseSensitive(params, "fallback_to_xiaozhi");
            if (cJSON_IsBool(fb_j)) {
                cfg.fallback_to_xiaozhi = cJSON_IsTrue(fb_j) ? 1U : 0U;
            }
            const cJSON* to_j = cJSON_GetObjectItemCaseSensitive(params, "hello_timeout_ms");
            if (cJSON_IsNumber(to_j)) {
                if (to_j->valueint < static_cast<int>(deskbot_fw::kVoiceGatewayMinTimeoutMs) ||
                    to_j->valueint > static_cast<int>(deskbot_fw::kVoiceGatewayMaxTimeoutMs)) {
                    out_err = "hello_timeout_ms must be 1000..10000";
                    return false;
                }
                cfg.hello_timeout_ms = static_cast<uint16_t>(to_j->valueint);
            }
            const cJSON* cd_j = cJSON_GetObjectItemCaseSensitive(params, "cooldown_sec");
            if (cJSON_IsNumber(cd_j)) {
                if (cd_j->valueint < static_cast<int>(deskbot_fw::kVoiceGatewayMinCooldownSec) ||
                    cd_j->valueint > static_cast<int>(deskbot_fw::kVoiceGatewayMaxCooldownSec)) {
                    out_err = "cooldown_sec must be 5..300";
                    return false;
                }
                cfg.cooldown_sec = static_cast<uint16_t>(cd_j->valueint);
            }
            const cJSON* wg_j = cJSON_GetObjectItemCaseSensitive(params, "wake_greeting_enabled");
            if (cJSON_IsBool(wg_j)) {
                cfg.wake_greeting_enabled = cJSON_IsTrue(wg_j) ? 1U : 0U;
            }
            const char* val_err = nullptr;
            if (!deskbot_fw::SaveVoiceGatewayConfig(cfg, &val_err)) {
                out_err = val_err ? val_err : "Invalid voice gateway config";
                return false;
            }
            const cJSON* sec_j = cJSON_GetObjectItemCaseSensitive(params, "secondary_url");
            const cJSON* thr_j = cJSON_GetObjectItemCaseSensitive(params, "failover_threshold");
            const cJSON* prb_j = cJSON_GetObjectItemCaseSensitive(params, "recovery_probe_sec");
            const cJSON* hld_j = cJSON_GetObjectItemCaseSensitive(params, "stable_hold_sec");
            if (cJSON_IsString(sec_j) || cJSON_IsNumber(thr_j) || cJSON_IsNumber(prb_j) || cJSON_IsNumber(hld_j)) {
                auto route_cfg = deskbot_fw::LoadVoiceRouteSecondary();
                if (cJSON_IsString(sec_j)) {
                    if (std::strlen(sec_j->valuestring) >= sizeof(route_cfg.secondary_ws_url)) {
                        out_err = "secondary_url too long";
                        return false;
                    }
                    std::snprintf(route_cfg.secondary_ws_url, sizeof(route_cfg.secondary_ws_url), "%s", sec_j->valuestring);
                }
                if (cJSON_IsNumber(thr_j) && thr_j->valueint >= 1 && thr_j->valueint <= 5) {
                    route_cfg.failover_threshold = static_cast<uint8_t>(thr_j->valueint);
                }
                if (cJSON_IsNumber(prb_j) && prb_j->valueint >= 30 && prb_j->valueint <= 1800) {
                    route_cfg.recovery_probe_sec = static_cast<uint16_t>(prb_j->valueint);
                }
                if (cJSON_IsNumber(hld_j) && hld_j->valueint >= 10 && hld_j->valueint <= 600) {
                    route_cfg.stable_hold_sec = static_cast<uint16_t>(hld_j->valueint);
                }
                if (route_cfg.secondary_ws_url[0] == '\0') {
                    deskbot_fw::ResetVoiceRouteSecondary();
                } else if (!deskbot_fw::SaveVoiceRouteSecondary(route_cfg, cfg.ws_url, &val_err)) {
                    out_err = val_err ? val_err : "Invalid secondary route config";
                    return false;
                }
            }
            Application::GetInstance().ReloadProtocol();
            if (!append_status(cfg)) {
                out_err = "OOM";
                return false;
            }
            return true;
        }
        out_err = "Invalid action (expected get, set, or reset)";
        return false;
    }

    // Debounce AMS fields, which arrive as separate BLE notifications. This
    // state and the lyrics_config handler run on the same Cloud task.
    bool RestoreCover(const deskbot_fw::CoverKey& key, uint32_t generation) {
        auto record = AllocateCoverRecord();
        size_t bytes = 0;
        if (!record || !sd_storage_.ReadFile(key.path,reinterpret_cast<uint8_t*>(record.get()),
                sizeof(*record)+1,bytes) || !record->Valid(key,bytes)) return false;
        auto* pixels = static_cast<uint16_t*>(heap_caps_malloc(sizeof(record->pixels),
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (!pixels) return false;
        std::memcpy(pixels,record->pixels,sizeof(record->pixels));
        if (!display_->UpdateLyrics(generation,nullptr,pixels,true)) {
            std::free(pixels);
            return false;
        }
        ESP_LOGI(TAG,"Cover cache hit");
        return true;
    }

    std::string BuildMusicLookup() {
        if (!music_search_ || !display_) return {};
        uint32_t generation;
        unsigned missing;
        bool enabled;
        const auto track = display_->ReadMusic(enabled, generation, &missing);
        if (!music_search_ || !track.active || !track.playing || !missing || !track.title[0] ||
            !track.artist[0] || !track.duration_ms) return {};
        const int64_t now = esp_timer_get_time();
        if (lookup_generation_ != generation || (missing & ~requested_assets_)) {
            lookup_generation_ = generation;
            requested_assets_ = missing;
            lookup_attempts_ = 0;
            lookup_due_ = now + 750000;
            return {};
        }
        if (lookup_attempts_ >= 2 || now < lookup_due_) return {};
        if (!lookup_attempts_ && (missing & 2U) && sd_storage_.IsMounted() &&
            RestoreCover(deskbot_fw::CoverKey(track),generation)) {
            missing &= ~2U;
            if (!missing) return {};
        }
        ++lookup_attempts_;
        ESP_LOGI(TAG, "Music lookup attempt %u mask %u",lookup_attempts_,missing);
        lookup_due_ = now + 10000000;
        cJSON* req = cJSON_CreateObject();
        if (!req) return {};
        cJSON_AddStringToObject(req, "type", "music_lookup");
        cJSON_AddNumberToObject(req, "generation", generation);
        cJSON_AddStringToObject(req, "title", track.title);
        cJSON_AddStringToObject(req, "artist", track.artist);
        cJSON_AddStringToObject(req, "album", track.album);
        cJSON_AddNumberToObject(req, "duration_ms", track.duration_ms);
        cJSON_AddBoolToObject(req, "lyrics", missing & 1U);
        cJSON_AddBoolToObject(req, "cover", missing & 2U);
        char* json = cJSON_PrintUnformatted(req);
        cJSON_Delete(req);
        std::string result(json ? json : "");
        cJSON_free(json);
        return result;
    }

    __attribute__((noinline)) std::string BuildGraphicsV2DiagJson(bool reset) {
        static constexpr size_t kMaxTasks = 48U;
        struct PrevTask {
            UBaseType_t num;
            uint32_t run_us;
        };
        static PrevTask* s_prev = nullptr;
        static size_t s_prev_cnt = 0U;
        static uint32_t s_prev_total = 0U;
        static uint32_t s_prev_drops = 0U;
        static TaskStatus_t* s_tasks = nullptr;
        if (!s_prev) {
            s_prev = static_cast<PrevTask*>(heap_caps_calloc(kMaxTasks, sizeof(PrevTask), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        }
        if (!s_tasks) {
            s_tasks = static_cast<TaskStatus_t*>(heap_caps_calloc(kMaxTasks, sizeof(TaskStatus_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        }
        if (reset) {
            display_->ResetGraphicsV2Diag();
            music_mgr_.ResetRingHighWater();
        }
        uint32_t total_run = 0U;
        UBaseType_t n_tasks = 0U;
        if (s_tasks) {
            n_tasks = uxTaskGetSystemState(s_tasks, kMaxTasks, &total_run);
        }
        const uint32_t delta_total = total_run - s_prev_total;

        wifi_ps_type_t wps = WIFI_PS_NONE;
        esp_wifi_get_ps(&wps);
        const auto d = display_->GetGraphicsV2DiagInfo();
        const auto ss = display_->GetGraphicsV2SteadySummary();
        const auto s2 = display_->GetGraphicsV2L2Stats();
        const auto ps = display_->GetPerfStats();
        const uint32_t drops_now = music_mgr_.GetRingDropCount();
        const uint32_t drops_delta = drops_now - s_prev_drops;
        deskbot_fw::JukeboxTrack jb_tr{};
        bool jb_play = false, jb_pause = false;
        jukebox_.GetCurrentTrackInfo(jb_tr, jb_play, jb_pause);
        const auto jb_cfg = jukebox_.GetStatusJson();
        (void)jb_cfg;

        std::string out;
        out.reserve(2400);
        char buf[320]{};
        std::snprintf(
            buf, sizeof(buf),
            "{\"ok\":true,\"build\":\"U34_cand\",\"cpu_hz\":%d,\"pm\":%d,\"wifi_ps\":%d,"
            "\"psram_free\":%lu,\"psram_lg\":%lu,\"dma_free\":%lu,\"dma_min\":%lu,\"dma_lg\":%lu,"
            "\"sram_free\":%lu,\"sram_min\":%lu,\"total_d_us\":%lu,",
            esp_clk_cpu_freq(),
#ifdef CONFIG_PM_ENABLE
            1,
#else
            0,
#endif
            static_cast<int>(wps),
            static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),
            static_cast<unsigned long>(heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM)),
            static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL)),
            static_cast<unsigned long>(heap_caps_get_minimum_free_size(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL)),
            static_cast<unsigned long>(heap_caps_get_largest_free_block(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL)),
            static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
            static_cast<unsigned long>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)),
            static_cast<unsigned long>(delta_total));
        out += buf;

        std::snprintf(
            buf, sizeof(buf),
            "\"music\":{\"drops\":%lu,\"drops_d\":%lu,\"ring_hwm\":%lu,\"dsp_avg_us\":%lu,\"stack_hwm\":%lu},"
            "\"jb\":{\"playing\":%s,\"paused\":%s,\"path\":\"%.63s\"},",
            static_cast<unsigned long>(drops_now),
            static_cast<unsigned long>(drops_delta),
            static_cast<unsigned long>(music_mgr_.GetRingHighWater()),
            static_cast<unsigned long>(music_mgr_.GetDspAvgUs()),
            static_cast<unsigned long>(music_mgr_.GetStackHighWaterMark()),
            jb_play ? "true" : "false",
            jb_pause ? "true" : "false",
            jb_tr.path);
        out += buf;

        std::snprintf(
            buf, sizeof(buf),
            "\"disp\":{\"fps\":%.1f,\"eye_fps\":%.1f,\"r_avg\":%.2f,\"r_p95\":%.2f,\"sdf_avg\":%.2f,"
            "\"sdf_def\":%lu,\"fw_p95\":%.2f,\"wlate_p95\":%lu,\"tslip_p95\":%lu,"
            "\"l2_p95\":%lu,\"l2_fr\":%lu,\"steady_ms\":%lu,\"und\":%lu,"
            "\"read_us\":%lu,\"dec_us\":%lu,\"crc_us\":%lu},",
            static_cast<double>(ps.fps),
            static_cast<double>(ps.eye_fps),
            static_cast<double>(ps.render_avg_ms),
            static_cast<double>(ps.render_p95_ms),
            static_cast<double>(ps.sdf_avg_ms),
            static_cast<unsigned long>(ps.eye_sdf_deferred),
            static_cast<double>(ps.flush_wait_p95_ms),
            static_cast<unsigned long>(ss.trace_worker_late_p95_us),
            static_cast<unsigned long>(ss.trace_tick_slip_p95_us),
            static_cast<unsigned long>(ss.l2_int_p95_us),
            static_cast<unsigned long>(ss.l2_frames),
            static_cast<unsigned long>(ss.elapsed_ms),
            static_cast<unsigned long>(s2.underruns),
            static_cast<unsigned long>(s2.read_avg_us),
            static_cast<unsigned long>(s2.dec_avg_us),
            static_cast<unsigned long>(s2.crc_avg_us));
        out += buf;

        std::snprintf(
            buf, sizeof(buf),
            "\"wrk\":{\"n\":%lu,\"psram\":%d,\"prio\":%u,\"starts\":%lu,"
            "\"wall_avg\":%lu,\"wall_max\":%lu,\"cpu_avg\":%lu,\"cpu_max\":%lu,"
            "\"r_cpu\":%lu,\"d_cpu\":%lu,\"c_cpu\":%lu,\"b_wall\":%lu,\"b_max\":%lu,\"b_cpu\":%lu,"
            "\"stk\":\"0x%08lx\",\"slb\":\"0x%08lx\",\"cmp\":\"0x%08lx\",\"l20\":\"0x%08lx\",\"l21\":\"0x%08lx\"},",
            static_cast<unsigned long>(d.samples),
            d.stack_in_psram ? 1 : 0,
            static_cast<unsigned>(d.worker_prio),
            static_cast<unsigned long>(d.worker_starts),
            static_cast<unsigned long>(d.pair_wall_avg_us),
            static_cast<unsigned long>(d.pair_wall_max_us),
            static_cast<unsigned long>(d.pair_cpu_avg_us),
            static_cast<unsigned long>(d.pair_cpu_max_us),
            static_cast<unsigned long>(d.read_cpu_avg_us),
            static_cast<unsigned long>(d.dec_cpu_avg_us),
            static_cast<unsigned long>(d.crc_cpu_avg_us),
            static_cast<unsigned long>(d.bbox_avg_us),
            static_cast<unsigned long>(d.bbox_max_us),
            static_cast<unsigned long>(d.bbox_cpu_avg_us),
            static_cast<unsigned long>(d.stack_addr),
            static_cast<unsigned long>(d.slab_addr),
            static_cast<unsigned long>(d.comp_addr),
            static_cast<unsigned long>(d.l2_0_addr),
            static_cast<unsigned long>(d.l2_1_addr));
        out += buf;

        out += "\"tasks\":[";
        bool first = true;
        if (s_tasks && s_prev && delta_total > 0U) {
            for (UBaseType_t i = 0U; i < n_tasks; ++i) {
                uint32_t prev_r = 0U;
                for (size_t j = 0U; j < s_prev_cnt; ++j) {
                    if (s_prev[j].num == s_tasks[i].xTaskNumber) {
                        prev_r = s_prev[j].run_us;
                        break;
                    }
                }
                const uint32_t du = static_cast<uint32_t>(s_tasks[i].ulRunTimeCounter) - prev_r;
                const float pct = (static_cast<float>(du) * 100.0f) / static_cast<float>(delta_total);
                if (pct < 0.2f &&
                    std::strcmp(s_tasks[i].pcTaskName, "ngp1_stream") != 0 &&
                    std::strcmp(s_tasks[i].pcTaskName, "deskbot_music") != 0 &&
                    std::strcmp(s_tasks[i].pcTaskName, "deskbot_sfx") != 0 &&
                    std::strcmp(s_tasks[i].pcTaskName, "audio_afe") != 0 &&
                    std::strcmp(s_tasks[i].pcTaskName, "LVGL") != 0 &&
                    std::strcmp(s_tasks[i].pcTaskName, "IDLE0") != 0 &&
                    std::strcmp(s_tasks[i].pcTaskName, "IDLE1") != 0) {
                    continue;
                }
                const BaseType_t core_id = xTaskGetCoreID(s_tasks[i].xHandle);
                std::snprintf(
                    buf, sizeof(buf),
                    "%s{\"n\":\"%.15s\",\"c\":%d,\"p\":%u,\"pct\":%.1f,\"hwm\":%lu}",
                    first ? "" : ",",
                    s_tasks[i].pcTaskName,
                    static_cast<int>(core_id == tskNO_AFFINITY ? -1 : core_id),
                    static_cast<unsigned>(s_tasks[i].uxCurrentPriority),
                    static_cast<double>(pct),
                    static_cast<unsigned long>(s_tasks[i].usStackHighWaterMark));
                out += buf;
                first = false;
            }
        }
        out += "]}";
        if (s_tasks && s_prev) {
            s_prev_cnt = std::min<size_t>(n_tasks, kMaxTasks);
            for (size_t i = 0U; i < s_prev_cnt; ++i) {
                s_prev[i].num = s_tasks[i].xTaskNumber;
                s_prev[i].run_us = static_cast<uint32_t>(s_tasks[i].ulRunTimeCounter);
            }
        }
        s_prev_total = total_run;
        s_prev_drops = drops_now;
        return out;
    }

    __attribute__((noinline)) bool HandleGraphicsV2Command(const std::string& action,
                                                           const std::string& scene,
                                                           int fps,
                                                           const std::string& url,
                                                           std::string& out_data,
                                                           std::string& out_err) {
        if (display_ == nullptr) {
            out_err = "no_display";
            out_data = "{\"error\":\"no_display\"}";
            return false;
        }
        if (action == "pull_pilot") {
            if (!v2_pilot_puller_.StartPull(url.c_str(), out_err, false)) {
                out_data = v2_pilot_puller_.StatusJson();
                return false;
            }
            out_data = v2_pilot_puller_.StatusJson();
            return true;
        }
        if (action == "pull_pilot_lz4") {
            if (!v2_pilot_puller_.StartPull(url.c_str(), out_err, true, false)) {
                out_data = v2_pilot_puller_.StatusJson();
                return false;
            }
            out_data = v2_pilot_puller_.StatusJson();
            return true;
        }
        if (action == "pull_pilot_pair") {
            if (!v2_pilot_puller_.StartPull(url.c_str(), out_err, false, true, false)) {
                out_data = v2_pilot_puller_.StatusJson();
                return false;
            }
            out_data = v2_pilot_puller_.StatusJson();
            return true;
        }
        if (action == "pull_approved6") {
            if (!v2_pilot_puller_.StartPull(url.c_str(), out_err, false, false, true)) {
                out_data = v2_pilot_puller_.StatusJson();
                return false;
            }
            out_data = v2_pilot_puller_.StatusJson();
            return true;
        }
        if (action == "pack_raw" || action == "pack_lz4" || action == "pack_pair" || action == "pack_approved6") {
            if (v2_pilot_puller_.IsRunning()) {
                out_err = "pull_in_progress";
                out_data = v2_pilot_puller_.StatusJson();
                return false;
            }
            const char* root = (action == "pack_approved6")
                                   ? "/sdcard/media/v2_approved6"
                                   : (action == "pack_pair"
                                          ? "/sdcard/media/v2_pilot_pair"
                                          : (action == "pack_lz4" ? "/sdcard/media/v2_pilot_lz4" : "/sdcard/media/v2_pilot"));
            display_->SetGraphicsV2PackRoot(root);
            out_data = display_->GraphicsV2StatusJson(music_mgr_.GetRingDropCount(), deskbot_fw::GetNemoOtaDeferCount());
            return true;
        }
        if (action == "pull_status") {
            out_data = v2_pilot_puller_.StatusJson();
            return true;
        }
        if (action == "pull_cancel") {
            v2_pilot_puller_.RequestCancel();
            out_data = v2_pilot_puller_.StatusJson();
            return true;
        }
        if (fps >= 6 && fps <= 20) {
            display_->SetGraphicsV2FpsCap(static_cast<uint8_t>(fps));
        }
        if (action == "enable") {
            if (v2_pilot_puller_.IsRunning()) {
                out_err = "pull_in_progress";
                out_data = v2_pilot_puller_.StatusJson();
                return false;
            }
            if (power_save_timer_ != nullptr) {
                power_save_timer_->WakeUp();
            }
            display_->SetGraphicsV2Enabled(true, true);
        } else if (action == "disable") {
            display_->SetGraphicsV2Enabled(false, true);
        } else if (action == "play") {
            if (v2_pilot_puller_.IsRunning()) {
                out_err = "pull_in_progress";
                out_data = v2_pilot_puller_.StatusJson();
                return false;
            }
            if (power_save_timer_ != nullptr) {
                power_save_timer_->WakeUp();
            }
            if (!display_->PlayGraphicsV2Scene(scene.c_str(), false)) {
                const std::string detail = display_->GetGraphicsV2LastError();
                out_err = detail.empty() ? "play_rejected" : detail;
                out_data = display_->GraphicsV2StatusJson(music_mgr_.GetRingDropCount(), deskbot_fw::GetNemoOtaDeferCount());
                return false;
            }
        } else if (action == "play_steady") {
            if (v2_pilot_puller_.IsRunning()) {
                out_err = "pull_in_progress";
                out_data = v2_pilot_puller_.StatusJson();
                return false;
            }
            if (power_save_timer_ != nullptr) {
                power_save_timer_->WakeUp();
            }
            if (!display_->PlayGraphicsV2SceneSteady(scene.c_str())) {
                const std::string detail = display_->GetGraphicsV2LastError();
                out_err = detail.empty() ? "play_rejected" : detail;
                out_data = display_->GraphicsV2StatusJson(music_mgr_.GetRingDropCount(), deskbot_fw::GetNemoOtaDeferCount());
                return false;
            }
        } else if (action == "prio_1") {
            display_->SetGraphicsV2WorkerPriority(1U);
        } else if (action == "prio_2") {
            display_->SetGraphicsV2WorkerPriority(2U);
        } else if (action == "prio_3") {
            display_->SetGraphicsV2WorkerPriority(3U);
        } else if (action == "diag") {
            out_data = BuildGraphicsV2DiagJson(false);
            return true;
        } else if (action == "diag_reset") {
            out_data = BuildGraphicsV2DiagJson(true);
            return true;
        } else if (action == "ring_2") {
            display_->SetGraphicsV2RingSlots(2U);
        } else if (action == "ring_3") {
            display_->SetGraphicsV2RingSlots(3U);
        } else if (action == "dirty_on") {
            display_->SetGraphicsV2DirtyRect(true);
        } else if (action == "dirty_off") {
            display_->SetGraphicsV2DirtyRect(false);
        } else if (action == "eye_fps_12") {
            display_->SetGraphicsV2EyeFpsCap(12U);
        } else if (action == "eye_fps_16") {
            display_->SetGraphicsV2EyeFpsCap(16U);
        } else if (action == "eye_fps_25") {
            display_->SetGraphicsV2EyeFpsCap(25U);
        } else if (action == "eye_fps_30") {
            display_->SetGraphicsV2EyeFpsCap(30U);
        } else if (action == "eye_fps_60") {
            display_->SetGraphicsV2EyeFpsCap(60U);
        } else if (action == "r12_microbench") {
            if (v2_pilot_puller_.IsRunning()) {
                out_err = "pull_in_progress";
                out_data = v2_pilot_puller_.StatusJson();
                return false;
            }
            out_data = display_->StartR12TileDmaMicrobench();
            return out_data.find("\"ok\":true") != std::string::npos;
        } else if (action == "r12_status") {
            out_data = display_->GetR12TileDmaMicrobenchStatus();
            return true;
        } else if (action == "r12_cancel") {
            out_data = display_->CancelR12TileDmaMicrobench();
            return true;
        } else if (action == "stop") {
            display_->StopGraphicsV2Scene("mcp_stop");
        } else if (action == "io_buf_on") {
            display_->SetGraphicsV2IoUnbuffered(false);
        } else if (action == "io_buf_off") {
            display_->SetGraphicsV2IoUnbuffered(true);
        }
        out_data = display_->GraphicsV2StatusJson(music_mgr_.GetRingDropCount(), deskbot_fw::GetNemoOtaDeferCount());
        return true;
    }

    std::string BuildBenchModeStatusJson(const std::string& action,
                                         bool ok,
                                         const char* err_code,
                                         bool ext_good,
                                         bool charging,
                                         bool discharging,
                                         int batt_pct) {
        const int64_t now_us = esp_timer_get_time();
        bool bench_active = false;
        int bench_dur_min = 0;
        int64_t bench_rem_s = 0;
        {
            std::lock_guard<std::mutex> lock(bench_mode_mutex_);
            bench_active = bench_mode_.IsActive();
            bench_dur_min = bench_mode_.DurationMinutes();
            bench_rem_s = bench_mode_.RemainingSeconds(now_us);
        }
        // Read-only NVS inspection for wifi.sleep_* (never writes or erases NVS).
        Settings wifi_settings("wifi", false);
        const bool nvs_sleep_mode = wifi_settings.GetBool("sleep_mode", true);
        const int nvs_sleep_dim_min = wifi_settings.GetInt("sleep_dim_min", -1);
        const int nvs_sleep_off_min = wifi_settings.GetInt("sleep_off_min", -1);

        const bool ps_enabled = (power_save_timer_ != nullptr) && power_save_timer_->IsEnabled();
        const bool in_sleep = (power_save_timer_ != nullptr) && power_save_timer_->IsInSleepMode();
        const int idle_ticks = (power_save_timer_ != nullptr) ? power_save_timer_->GetIdleTicks() : 0;
        const int eff_sleep_s =
            (power_save_timer_ != nullptr) ? power_save_timer_->GetEffectiveSleepSeconds() : -1;
        const int eff_shutdown_s =
            (power_save_timer_ != nullptr) ? power_save_timer_->GetEffectiveShutdownSeconds() : -1;
        const uint32_t suppressed =
            idle_shutdown_suppressed_count_.load(std::memory_order_relaxed);
        const unsigned long uptime_s = static_cast<unsigned long>(now_us / 1000000LL);

        char buf[640]{};
        if (err_code != nullptr && err_code[0] != '\0') {
            std::snprintf(
                buf, sizeof(buf),
                "{\"ok\":%s,\"action\":\"%.15s\",\"error\":\"%.31s\","
                "\"bench_mode_active\":%s,\"bench_duration_min\":%d,\"bench_remaining_s\":%lld,"
                "\"external_power_good\":%s,\"charging\":%s,\"discharging\":%s,\"battery_pct\":%d,"
                "\"power_save_timer_enabled\":%s,\"in_sleep_mode\":%s,\"idle_ticks_s\":%d,"
                "\"effective_sleep_s\":%d,\"effective_shutdown_s\":%d,"
                "\"nvs_sleep_mode\":%s,\"nvs_sleep_dim_min\":%d,\"nvs_sleep_off_min\":%d,"
                "\"idle_shutdown_suppressed\":%lu,\"uptime_s\":%lu}",
                ok ? "true" : "false", action.c_str(), err_code,
                bench_active ? "true" : "false", bench_dur_min, static_cast<long long>(bench_rem_s),
                ext_good ? "true" : "false", charging ? "true" : "false",
                discharging ? "true" : "false", batt_pct,
                ps_enabled ? "true" : "false", in_sleep ? "true" : "false", idle_ticks,
                eff_sleep_s, eff_shutdown_s,
                nvs_sleep_mode ? "true" : "false", nvs_sleep_dim_min, nvs_sleep_off_min,
                static_cast<unsigned long>(suppressed), uptime_s);
        } else {
            std::snprintf(
                buf, sizeof(buf),
                "{\"ok\":%s,\"action\":\"%.15s\","
                "\"bench_mode_active\":%s,\"bench_duration_min\":%d,\"bench_remaining_s\":%lld,"
                "\"external_power_good\":%s,\"charging\":%s,\"discharging\":%s,\"battery_pct\":%d,"
                "\"power_save_timer_enabled\":%s,\"in_sleep_mode\":%s,\"idle_ticks_s\":%d,"
                "\"effective_sleep_s\":%d,\"effective_shutdown_s\":%d,"
                "\"nvs_sleep_mode\":%s,\"nvs_sleep_dim_min\":%d,\"nvs_sleep_off_min\":%d,"
                "\"idle_shutdown_suppressed\":%lu,\"uptime_s\":%lu}",
                ok ? "true" : "false", action.c_str(),
                bench_active ? "true" : "false", bench_dur_min, static_cast<long long>(bench_rem_s),
                ext_good ? "true" : "false", charging ? "true" : "false",
                discharging ? "true" : "false", batt_pct,
                ps_enabled ? "true" : "false", in_sleep ? "true" : "false", idle_ticks,
                eff_sleep_s, eff_shutdown_s,
                nvs_sleep_mode ? "true" : "false", nvs_sleep_dim_min, nvs_sleep_off_min,
                static_cast<unsigned long>(suppressed), uptime_s);
        }
        return std::string(buf);
    }

    __attribute__((noinline)) bool HandleBenchModeCommand(const std::string& action,
                                                          int duration_min,
                                                          std::string& out_data,
                                                          std::string& out_err) {
        bool ext_good = false;
        bool charging = false;
        bool discharging = false;
        int batt_pct = -1;
        if (pmic_ != nullptr) {
            const int64_t now_us = esp_timer_get_time();
            ext_good = pmic_->ExternalPowerGood();
            charging = pmic_->IsCharging();
            discharging = pmic_->IsDischarging();
            batt_pct = pmic_->GetBatteryLevel();
            cached_ext_power_good_.store(ext_good, std::memory_order_release);
            cached_battery_charging_.store(charging, std::memory_order_relaxed);
            cached_battery_discharging_.store(discharging, std::memory_order_relaxed);
            cached_battery_pct_.store(static_cast<int8_t>(std::clamp(batt_pct, -1, 100)),
                                      std::memory_order_relaxed);
            last_pmic_poll_us_.store(now_us, std::memory_order_release);
            pmic_policy_synced_.store(true, std::memory_order_release);
            last_policy_discharging_.store(discharging, std::memory_order_release);
            last_policy_ext_good_.store(ext_good, std::memory_order_release);
        }

        if (action == "status") {
            SyncPowerSaveTimerPolicy(false);
            out_data = BuildBenchModeStatusJson(action, true, "", ext_good, charging, discharging,
                                                batt_pct);
            return true;
        }
        if (action == "enable") {
            const bool on_stable_vbus = ext_good && !discharging;
            bool enabled_ok = false;
            if (on_stable_vbus) {
                std::lock_guard<std::mutex> lock(bench_mode_mutex_);
                enabled_ok = bench_mode_.Enable(esp_timer_get_time(), duration_min, true);
            }
            if (!enabled_ok) {
                out_err = "vbus_not_good";
                out_data = BuildBenchModeStatusJson(action, false, "vbus_not_good", ext_good,
                                                    charging, discharging, batt_pct);
                return false;
            }
            SyncPowerSaveTimerPolicy(true);
            ESP_LOGI(TAG, "Bench mode enabled (duration_min=%d, ext_pwr=1, discharging=0)",
                     duration_min);
            out_data = BuildBenchModeStatusJson(action, true, "", ext_good, charging, discharging,
                                                batt_pct);
            return true;
        }
        if (action == "disable") {
            {
                std::lock_guard<std::mutex> lock(bench_mode_mutex_);
                bench_mode_.Disable();
            }
            SyncPowerSaveTimerPolicy(false);
            ESP_LOGI(TAG, "Bench mode disabled; normal power-save policy restored");
            out_data = BuildBenchModeStatusJson(action, true, "", ext_good, charging, discharging,
                                                batt_pct);
            return true;
        }
        out_err = "unknown_action";
        out_data = BuildBenchModeStatusJson(action, false, "unknown_action", ext_good, charging,
                                            discharging, batt_pct);
        return false;
    }

    __attribute__((noinline)) void InitializeCloudBridge() {
        if (display_ != nullptr) {
            display_->SetGraphicsV2CueSink(&v2_cue_arbiter_);
        }
        v2_pilot_puller_.Init(
            &sd_storage_,
            [this](std::string& reason) -> bool {
                if (display_ != nullptr && display_->IsGraphicsV2Enabled()) {
                    reason = "v2_must_be_off";
                    return false;
                }
                if (audio_mgr_.IsBgmPlaying() || jukebox_.IsPlaying() || mic_recorder_.IsRecording() ||
                    rtc_scheduler_.IsRinging() ||
                    (audio_codec_ != nullptr && audio_codec_->HasRecentTts(250000LL))) {
                    reason = "audio_busy";
                    return false;
                }
                if (display_ != nullptr) {
                    const std::string sc = display_->ActiveScenarioName();
                    if (!sc.empty() && sc != "none") {
                        reason = "scenario_busy";
                        return false;
                    }
                }
                if (Application::GetInstance().GetDeviceState() != kDeviceStateIdle) {
                    reason = "device_not_idle";
                    return false;
                }
                return true;
            },
            [this]() {
                if (display_ != nullptr) {
                    display_->ReloadGraphicsV2Pack();
                }
            },
            [this](bool pull_running) {
                if (display_ != nullptr) {
                    display_->SetIdleAutoPlay(!pull_running);
                }
            });
        music_search_ = Settings("deskbot_cfg").GetBool("music_search", false);
        cloud_bridge_.SetMusicLookup([this]() { return BuildMusicLookup(); });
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
        deskbot_fw::SetDeskbotLogicalDeviceId(cloud_bridge_.GetConfig().device_id);
        // Keep the normal startup UI during PENDING_VERIFY. OTA progress belongs to
        // the running firmware; the new image displays success only after health checks.
        esp_ota_img_states_t boot_state{};
        if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &boot_state) == ESP_OK &&
            boot_state == ESP_OTA_IMG_PENDING_VERIFY) {
            ESP_LOGI(TAG, "Trial OTA boot: reset=%s; waiting for local health confirmation",
                     Board::ResetReasonName(esp_reset_reason()));
        }
        deskbot_fw::StartNemoOta(cloud_bridge_, [this]() {
            auto& app = Application::GetInstance();
            int battery = -1;
            bool charging = false, discharging = true;
            if (app.GetDeviceState() != kDeviceStateIdle || jukebox_.IsPlaying() ||
                mic_recorder_.IsRecording() || audio_mgr_.IsPlaying() || !display_ || !audio_codec_ ||
                manual_open_ || Auto::Running(auto_stage_) || ui_overlay_active_ ||
                !GetBatteryLevel(battery, charging, discharging) || discharging) return false;
            if (xSemaphoreTake(motion_mutex_,pdMS_TO_TICKS(50)) != pdTRUE) return false;
            const auto& telemetry = motion_.GetTelemetry();
            bool stationary = std::fabs(telemetry.pan_vel_dps)<2.0f && std::fabs(telemetry.tilt_vel_dps)<2.0f;
            if (!stationary || !app.SetDeviceState(kDeviceStateUpgrading)) {
                xSemaphoreGive(motion_mutex_);
                return false;
            }
            ota_hold_.store(true,std::memory_order_release);
            v2_servo_owner_gen_.store(0U, std::memory_order_release);
            motion_.EmergencyDetach();
            imu_was_detached_ = true;
            imu_pose_return_ticks_ = 0;
            xSemaphoreGive(motion_mutex_);
            display_->StopScenario(false);
            audio_mgr_.StopAll();
            app.GetAudioService().Stop();
            app.SuspendVoiceChannelForOta();
            SetPowerSaveLevel(PowerSaveLevel::PERFORMANCE);

            return true;
        }, [this]() {
            auto& app = Application::GetInstance();
            app.GetAudioService().Start();
            SetPowerSaveLevel(PowerSaveLevel::LOW_POWER);
            display_->SetChatMessage("system","");
            app.SetDeviceState(kDeviceStateIdle);
            ota_hold_.store(false,std::memory_order_release);
        }, [this](deskbot_fw::OtaUiPhase phase, uint8_t progress) {
            if (display_) display_->SetOtaProgress(phase,progress);
        }, [this]() {
            return display_ != nullptr && display_->IsGraphicsV2Active();
        });
        cloud_bridge_.SetTranslateCallback([this](uint32_t req_id, const std::string& translated) {
            if (display_ != nullptr) {
                display_->ApplyTranslatedSubtitle(req_id, translated);
            }
        });
        if (display_ != nullptr) {
            display_->SetPhoneMediaControlCallback([this](const char* action) {
                if (action == nullptr || action[0] == '\0') return;
                if (display_->IsLocalMediaLocked()) {
                    if (std::strcmp(action, "stop") == 0 || std::strcmp(action, "close") == 0) {
                        StopSdMusic();
                    } else if (std::strcmp(action, "toggle") == 0) {
                        deskbot_fw::JukeboxTrack tr{};
                        bool playing = false;
                        bool paused = false;
                        if (jukebox_.GetCurrentTrackInfo(tr, playing, paused)) {
                            if (paused) jukebox_.Resume();
                            else jukebox_.Pause();
                        } else if (audio_mgr_.IsBgmPlaying()) {
                            StopSdMusic();
                            return;
                        }
                        SyncLocalMediaIsland();
                    } else if (std::strcmp(action, "next") == 0) {
                        jukebox_.Next();
                        SyncLocalMediaIsland();
                    } else if (std::strcmp(action, "prev") == 0) {
                        jukebox_.Prev();
                        SyncLocalMediaIsland();
                    }
                    return;
                }
                if (display_->UsesAmsLocked()) {
                    if (ble_apple_.GetStatus().ams_ready) ble_apple_.SendMediaCommand(action);
                    return;
                }
                char pbuf[64]{};
                std::snprintf(pbuf, sizeof(pbuf), "{\"action\":\"%.16s\"}", action);
                cloud_bridge_.SendDeviceEvent("phone_media_control", pbuf);
            });
            display_->SetAlertActionCallback([this](const char* action) {
                if (action == nullptr || action[0] == '\0') return;
                if (std::strcmp(action, "dismiss") == 0) {
                    StopActiveAlarmAndReminder(true);
                } else if (std::strcmp(action, "snooze") == 0) {
                    rtc_scheduler_.Snooze(5U);
                    active_alert_ringing_.store(false, std::memory_order_release);
                    audio_mgr_.StopAll();
                    Application::GetInstance().Schedule([this]() {
                        if (display_ != nullptr) {
                            display_->StopActiveScenarioOrMedia();
                            display_->ClearAlertIsland();
                        }
                    });
                }
            });
            display_->SetTranscriptCallback([this](const char* role, const char* text) {
                if (deskbot_fw::IsNemoPilotTransportActive() || !cloud_bridge_.IsConnected()) {
                    return;
                }
                if (role == nullptr || text == nullptr || text[0] == '\0') {
                    return;
                }
                const uint32_t seq = transcript_seq_.fetch_add(1U, std::memory_order_relaxed) + 1U;
                const int64_t now_s = static_cast<int64_t>(std::time(nullptr));
                const int64_t created_ms = (now_s >= 1704067200LL) ? (now_s * 1000LL) : 0LL;
                char id_buf[48]{};
                std::snprintf(id_buf, sizeof(id_buf), "xz_%lu_%c",
                              static_cast<unsigned long>(seq),
                              (role[0] == 'u') ? 'u' : 'a');
                cJSON* obj = cJSON_CreateObject();
                if (obj == nullptr) return;
                cJSON_AddStringToObject(obj, "id", id_buf);
                cJSON_AddStringToObject(obj, "role", role);
                cJSON_AddStringToObject(obj, "text", text);
                cJSON_AddBoolToObject(obj, "final", true);
                if (created_ms > 0) {
                    cJSON_AddNumberToObject(obj, "created_at", static_cast<double>(created_ms));
                }
                char* printed = cJSON_PrintUnformatted(obj);
                if (printed != nullptr) {
                    cloud_bridge_.SendDeviceEvent("voice_transcript", printed);
                    cJSON_free(printed);
                }
                cJSON_Delete(obj);
            });
        }
    }

    __attribute__((noinline)) void InitializeBleApple() {
        // Keep the original BLE name for DB-001 and its existing bonds.
        const auto cfg = cloud_bridge_.GetConfig();
        const char* name = cfg.device_id;
        char short_name[24]{};
        if (!name[0] || std::strcmp(name, "deskbot-01") == 0) {
            name = "Deskbot-Nemo";
        } else if (std::strncmp(name, "deskbot-", 8) == 0 && name[8]) {
            std::snprintf(short_name, sizeof(short_name), "Nemo-%.15s", name + 8);
            name = short_name;
        }
        ble_apple_.Init(
            [this](const deskbot_fw::PhoneNotificationMsg& msg) {
                Application::GetInstance().Schedule([this, msg]() {
                    if (display_ != nullptr) {
                        display_->PushPhoneNotification(msg);
                    }
                    if (msg.chime) {
                        audio_mgr_.PlayCue(deskbot::SoundCueId::kIdeaDing, 80U, 0, false, 20U);
                    }
                });
            },
            [this](const deskbot_fw::PhoneMediaState& ms) {
                Application::GetInstance().Schedule([this, ms]() {
                    if (display_ != nullptr) {
                        display_->UpdatePhoneMedia(ms);
                    }
                });
            },
            name);
    }

    void InitializeTools() {
        auto& mcp = McpServer::GetInstance();

        mcp.AddTool("self.system.reconfigure_wifi",
                    "End this conversation and enter WiFi configuration mode.\n"
                    "**CAUTION** You must ask the user to confirm this action.",
                    PropertyList(), [this](const PropertyList&) {
                        EnterTouchWifiConfigMode(true, false);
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
                        if(display_)display_->StopScenario(false);
                        if (xSemaphoreTake(motion_mutex_, pdMS_TO_TICKS(20)) == pdTRUE) {
                            v2_servo_owner_gen_.store(0U, std::memory_order_release);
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
                        if(display_)display_->StopScenario(false);
                        if (xSemaphoreTake(motion_mutex_, pdMS_TO_TICKS(20)) == pdTRUE) {
                            v2_servo_owner_gen_.store(0U, std::memory_order_release);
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
                        char buf[768];
                        std::snprintf(buf, sizeof(buf),
                                      "{\"free_heap\":%lu,\"min_heap\":%lu,\"free_dma_heap\":%lu,"
                                      "\"psram_free\":%lu,\"psram_largest\":%lu,"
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
                                      static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),
                                      static_cast<unsigned long>(heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM)),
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

        mcp.AddTool(
            "self.deskbot.play_scenario",
            "Play one of the 50 portable Deskbot rig performances, preserving native eye settings. "
            "Use list_scenarios for canonical names. Legacy aliases resolve to the same library; "
            "retired names return not_available. duration_sec=0 keeps the authored duration; "
            "'stop' cancels.",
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
                    if (sd_scenarios_.LoadByNameOrFamily(name.c_str(), *mcp_scenario_buf_,
                                                         is_speaking)) {
                        const bool ok_sd = display_->PlayCustomScenario(
                            *mcp_scenario_buf_, static_cast<uint32_t>(dur_sec) * 1000U, 25);
                        return ok_sd ? (std::string("Playing SD scenario: ") +
                                        mcp_scenario_buf_->name)
                                     : (std::string("Failed to play SD scenario: ") + name);
                    }
                }
                const bool ok =
                    display_->PlayScenario(name.c_str(), static_cast<uint32_t>(dur_sec) * 1000U);
                return ok ? (std::string("Playing scenario: ") + name)
                          : (std::string("Unknown scenario: ") + name);
            });

        mcp.AddTool("self.deskbot.graphics_v2",
                    "Controlled dev trigger for Graphics V2 pilot (action: status|enable|disable|play|play_steady|stop|prio_1|prio_3|ring_2|ring_3|dirty_on|dirty_off|eye_fps_25|eye_fps_30|eye_fps_60|r12_microbench|r12_status|r12_cancel|io_buf_on|io_buf_off|pack_raw|pack_lz4|pack_pair|pull_pilot|pull_pilot_lz4|pull_pilot_pair|pull_status|pull_cancel, scene: coffee|workout|art_studio, fps: 0=keep or 6..20, url: LAN RFC1918 http or https base URL).",
                    PropertyList({
                        Property("action", kPropertyTypeString, std::string("status")),
                        Property("scene", kPropertyTypeString, std::string("coffee")),
                        Property("fps", kPropertyTypeInteger, 0, 0, 20),
                        Property("url", kPropertyTypeString, std::string("")),
                    }),
                    [this](const PropertyList& props) -> ReturnValue {
                        const std::string action = props["action"].value<std::string>();
                        const std::string scene = props["scene"].value<std::string>();
                        const int fps = props["fps"].value<int>();
                        const std::string url = props["url"].value<std::string>();
                        std::string data, err;
                        HandleGraphicsV2Command(action, scene, fps, url, data, err);
                        return data;
                    });

        mcp.AddTool("self.deskbot.bench_mode",
                    "Timed USB-only Bench Mode and power-save settings read-back (action: status|enable|disable, duration_min: 1..240 default 60). Rejected unless ExternalPowerGood() is true and battery is not discharging.",
                    PropertyList({
                        Property("action", kPropertyTypeString, std::string("status")),
                        Property("duration_min", kPropertyTypeInteger,
                                 deskbot_fw::BenchModeState::kDefaultDurationMin, 0,
                                 deskbot_fw::BenchModeState::kMaxDurationMin),
                    }),
                    [this](const PropertyList& props) -> ReturnValue {
                        const std::string action = props["action"].value<std::string>();
                        const int duration_min = props["duration_min"].value<int>();
                        std::string data, err;
                        HandleBenchModeCommand(action, duration_min, data, err);
                        return data;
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
                            sd_scenarios_.Scan();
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

        mcp.AddTool(
            "self.deskbot.list_scenarios",
            "List the 50 canonical Deskbot rig scenes. Legacy aliases resolve to these scenes; "
            "native eye settings are preserved. SD and Flash share one registry.",
            PropertyList({
                Property("category", kPropertyTypeString, std::string("all")),
                Property("tag", kPropertyTypeString, std::string("")),
                Property("source", kPropertyTypeString, std::string("all")),
            }),
            [this](const PropertyList& props) -> ReturnValue {
                const std::string cat = props["category"].value<std::string>();
                const std::string tag = props["tag"].value<std::string>();
                const std::string src = props["source"].value<std::string>();
                return ListCanonicalScenarios(cat, tag, src);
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
                    "List or search GIF, PNG, and RGB565 .bin media files on microSD "
                    "(folders: 'all', 'gifs', 'sprites', 'wallpapers', 'eyes'; pass non-empty query to search by keyword).",
                    PropertyList({
                        Property("folder", kPropertyTypeString, std::string("all")),
                        Property("query", kPropertyTypeString, std::string("")),
                    }),
                    [this](const PropertyList& props) -> ReturnValue {
                        const std::string folder = props["folder"].value<std::string>();
                        const std::string query = props["query"].value<std::string>();
                        std::string out = "{\"mounted\":";
                        out += sd_storage_.IsMounted() ? "true" : "false";
                        out += ",\"folder\":\"";
                        out += folder;
                        if (!query.empty()) {
                            out += "\",\"query\":\"";
                            out += query;
                        }
                        out += "\",\"files\":";
                        if (display_ == nullptr) {
                            out += "[]";
                        } else if (!query.empty()) {
                            out += display_->SearchSdMediaJson(query.c_str(), folder.c_str());
                        } else {
                            out += display_->ListSdMediaJson(folder.c_str());
                        }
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
                        cJSON* params = cJSON_CreateObject();
                        cJSON_AddStringToObject(params, "theme", props["theme"].value<std::string>().c_str());
                        cJSON_AddBoolToObject(params, "blink_sound", props["blink_sound"].value<bool>());
                        std::string data, error;
                        const bool ok = HandleCloudRpc("set_eye_theme", params, data, error);
                        cJSON_Delete(params);
                        if (!ok) {
                            cJSON* failure = cJSON_CreateObject();
                            cJSON_AddBoolToObject(failure, "ok", false);
                            cJSON_AddStringToObject(failure, "error", error.c_str());
                            return failure;
                        }
                        return data;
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
                            StopSdMusic();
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
                            if (ok) {
                                local_bgm_active_.store(true, std::memory_order_release);
                                SyncLocalMediaIsland(path.c_str());
                            }
                            return ok ? audio_mgr_.GetBgmStatusJson()
                                      : (std::string("Failed to start BGM: ") + path);
                        }
                        return audio_mgr_.GetBgmStatusJson();
                    });

        InitializeJukeboxTool(mcp);
        InitializeAlarmTool(mcp);
        InitializeCloudTool(mcp);

        mcp.AddUserOnlyTool("self.deskbot.sd_assets",
                    "List or select microSD WakeNet/MultiNet model or LVGL font "
                    "(type: 'models' or 'fonts'; action: 'list' or 'set' with name='flash' or filename).",
                    PropertyList({
                        Property("type", kPropertyTypeString, std::string("models")),
                        Property("action", kPropertyTypeString, std::string("list")),
                        Property("name", kPropertyTypeString, std::string("flash")),
                    }),
                    [this](const PropertyList& props) -> ReturnValue {
                        const std::string type = props["type"].value<std::string>();
                        const std::string action = props["action"].value<std::string>();
                        const std::string name = props["name"].value<std::string>();
                        const bool is_font = (type == "fonts" || type == "font");
                        bool ok = true;
                        if (action == "set") {
                            ok = is_font ? sd_assets_.SetActiveFont(name.c_str(), display_, true)
                                         : sd_assets_.SetActiveModel(name.c_str(), true);
                        }
                        std::string out = "{\"ok\":";
                        out += ok ? "true" : "false";
                        out += ",\"type\":\"";
                        out += is_font ? "fonts" : "models";
                        out += is_font ? "\",\"active_font\":\"" : "\",\"active_model\":\"";
                        out += is_font ? sd_assets_.GetActiveFontName() : sd_assets_.GetActiveModelName();
                        out += "\",\"loaded_from_sd\":";
                        out += (is_font ? sd_assets_.IsSdFontLoaded() : sd_assets_.IsSdModelLoaded()) ? "true" : "false";
                        out += ",\"reboot_required\":";
                        out += (!is_font && action == "set" && ok) ? "true" : "false";
                        out += ",\"files\":";
                        out += is_font ? sd_assets_.ListFontsJson() : sd_assets_.ListModelsJson();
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
                    "Manage Deskbot-2 EMO voice SFX settings (persisted in NVS).",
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

        mcp.AddTool("self.deskbot.display_rotation",
                    "Get or set the screen mount rotation saved in NVS and applied live (no reflash). "
                    "display_degrees: clockwise image rotation 0/90/180/270, -1 keeps current. "
                    "imu_degrees: IMU in-plane compensation 0/90/180/270, -1 follows display. "
                    "action: 'get' or 'set'. Only change when the owner explicitly asks.",
                    PropertyList({
                        Property("action", kPropertyTypeString, std::string("get")),
                        Property("display_degrees", kPropertyTypeInteger, -1, -1, 270),
                        Property("imu_degrees", kPropertyTypeInteger, -1, -1, 270),
                    }),
                    [this](const PropertyList& props) -> ReturnValue {
                        return HandleDisplayRotation(props["action"].value<std::string>(),
                                                     props["display_degrees"].value<int>(),
                                                     props["imu_degrees"].value<int>());
                    });

        mcp.AddTool("self.deskbot.imu",
                    "Inspect QMI8658 6-axis IMU telemetry or trigger stationary calibration saved to NVS "
                    "(action: 'status' or 'calibrate').",
                    PropertyList({
                        Property("action", kPropertyTypeString, std::string("status")),
                    }),
                    [this](const PropertyList& props) -> ReturnValue {
                        const std::string action = props["action"].value<std::string>();
                        if (action == "calibrate") {
                            if (!qmi8658_.IsReady()) {
                                return std::string("{\"started\":false,\"error\":\"QMI8658 not ready\"}");
                            }
                            if (manual_open_ || needs_rest_ || Auto::Running(auto_stage_)) return std::string(R"({"started":false,"error":"use IMU panel"})");
                            imu_calibrate_req_.store(true, std::memory_order_release);
                            return std::string("{\"started\":true,\"samples\":50}");
                        }
                        deskbot::ImuPose pose{};
                        deskbot::ImuRawSample raw{};
                        deskbot::ImuEventType last_ev = deskbot::ImuEventType::kNone;
                        taskENTER_CRITICAL(&imu_mux_);
                        pose = imu_pose_snapshot_;
                        raw = imu_raw_snapshot_;
                        last_ev = imu_last_ev_snapshot_;
                        taskEXIT_CRITICAL(&imu_mux_);
                        char out[384]{};
                        std::snprintf(out, sizeof(out),
                                      "{\"ready\":%s,\"addr\":\"0x%02X\",\"errors\":%lu,"
                                      "\"pitch_deg\":%.1f,\"roll_deg\":%.1f,\"total_acc_g\":%.2f,"
                                      "\"ax_g\":%.2f,\"ay_g\":%.2f,\"az_g\":%.2f,"
                                      "\"gyro_res_dps\":%.1f,\"temp_c\":%.1f,"
                                      "\"upside_down\":%s,\"picked_up\":%s,\"tilted_side\":%s,"
                                      "\"last_event\":\"%s\"}",
                                      qmi8658_.IsReady() ? "true" : "false",
                                      static_cast<unsigned>(qmi8658_.GetAddress()),
                                      static_cast<unsigned long>(qmi8658_.GetErrorCount()),
                                      static_cast<double>(pose.pitch_deg),
                                      static_cast<double>(pose.roll_deg),
                                      static_cast<double>(pose.total_acc_g),
                                      static_cast<double>(raw.ax_g),
                                      static_cast<double>(raw.ay_g),
                                      static_cast<double>(raw.az_g),
                                      static_cast<double>(pose.gyro_res_dps),
                                      static_cast<double>(pose.temp_c),
                                      pose.upside_down ? "true" : "false",
                                      pose.picked_up ? "true" : "false",
                                      pose.tilted_side ? "true" : "false",
                                      deskbot::ImuEventToName(last_ev));
                        return std::string(out);
                    });

        mcp.AddTool("self.deskbot.music_config",
                    "Manage Deskbot-2 ambient music detection & beat-locked dance settings (persisted in NVS).",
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

        mcp.AddTool("self.deskbot.subtitle_config",
                    "Configure bottom-screen Deskbot assistant-only subtitles (persisted in NVS).",
                    PropertyList({
                        Property("enabled", kPropertyTypeBoolean, true),
                        Property("translate_to_vi", kPropertyTypeBoolean, false),
                        Property("font_family", kPropertyTypeString, std::string("flash")),
                        Property("font_size", kPropertyTypeInteger, 20, 16, 30),
                        Property("text_color", kPropertyTypeString, std::string("#FFFFFF")),
                        Property("display_mode", kPropertyTypeString, std::string("wrap")),
                        Property("scroll_speed", kPropertyTypeInteger, 40, 15, 120),
                    }),
                    [this](const PropertyList& props) -> ReturnValue {
                        if (display_ == nullptr) {
                            return std::string("{\"error\":\"Display unavailable\"}");
                        }
                        auto cfg = display_->GetSubtitleConfig();
                        cfg.enabled = props["enabled"].value<bool>() ? 1U : 0U;
                        cfg.translate_to_vi = props["translate_to_vi"].value<bool>() ? 1U : 0U;
                        const std::string fam = props["font_family"].value<std::string>();
                        deskbot_fw::DeskbotSubtitleOverlay::SanitizeFontFamily(
                            fam.c_str(), cfg.font_family, sizeof(cfg.font_family));
                        cfg.font_size = deskbot_fw::DeskbotSubtitleOverlay::SanitizeFontSize(
                            static_cast<uint8_t>(props["font_size"].value<int>()));
                        const std::string color_str = props["text_color"].value<std::string>();
                        const char* hex = (!color_str.empty() && color_str[0] == '#')
                                              ? (color_str.c_str() + 1)
                                              : color_str.c_str();
                        char* endp = nullptr;
                        const unsigned long rgb = std::strtoul(hex, &endp, 16);
                        if (endp != hex && *endp == '\0') {
                            cfg.text_color_rgb = static_cast<uint32_t>(rgb & 0xFFFFFFUL);
                        }
                        const std::string mode_str = props["display_mode"].value<std::string>();
                        cfg.display_mode = deskbot_fw::DeskbotSubtitleOverlay::ParseDisplayMode(mode_str.c_str());
                        cfg.scroll_speed = deskbot_fw::DeskbotSubtitleOverlay::SanitizeScrollSpeed(
                            static_cast<uint8_t>(props["scroll_speed"].value<int>()));
                        display_->ApplySubtitleConfig(cfg, true);
                        return display_->BuildSubtitleConfigJson(sd_assets_.ListFontsJson());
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
        if (std::memchr(cfg.eye_theme, '\0', sizeof(cfg.eye_theme)) == nullptr) return false;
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

    static bool SaveUiConfigToNvs(const UiConfigNvs& cfg) {
        return ValidateUiConfig(cfg) && deskbot_fw::SaveVerifiedNvsBlob("deskbot_ui", "ui_v1", cfg);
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

    void OpenQuickDrawerFromLvgl() {
        if (display_ == nullptr || display_->IsQuickDrawerOpen() || display_->IsWifiConfigUiOpen() ||
            display_->IsImuMonitorOpen()) {
            return;
        }
        auto& app = Application::GetInstance();
        const auto st = app.GetDeviceState();
        if (st == kDeviceStateUpgrading || st == kDeviceStateFatalError) {
            return;
        }

        deskbot::QuickDrawerState qs{};
        qs.brightness_pct = backlight_ ? static_cast<uint8_t>(std::clamp<int>(backlight_->brightness(), 10, 100)) : 75;
        qs.volume_pct = audio_codec_ ? static_cast<uint8_t>(std::clamp<int>(audio_codec_->output_volume(), 0, 100)) : 70;
        qs.subtitle_enabled = display_->IsSubtitleEnabledLocked();
        auto& wifi_mgr = WifiManager::GetInstance();
        qs.wifi_connected = wifi_mgr.IsConnected();
        if (qs.wifi_connected) {
            if (!app.IsNetworkActivated()) {
                if (app.IsCaptivePortalDetected()) {
                    std::snprintf(qs.wifi_ssid, sizeof(qs.wifi_ssid), "%.18s (Xác thực)", wifi_mgr.GetSsid().c_str());
                } else if (st == kDeviceStateIdle) {
                    std::snprintf(qs.wifi_ssid, sizeof(qs.wifi_ssid), "%.18s (No Net)", wifi_mgr.GetSsid().c_str());
                } else {
                    std::snprintf(qs.wifi_ssid, sizeof(qs.wifi_ssid), "%s", wifi_mgr.GetSsid().c_str());
                }
            } else {
                std::snprintf(qs.wifi_ssid, sizeof(qs.wifi_ssid), "%s", wifi_mgr.GetSsid().c_str());
            }
        }
        qs.battery_pct = cached_battery_pct_.load(std::memory_order_relaxed);
        qs.battery_charging = cached_battery_charging_.load(std::memory_order_relaxed);

        deskbot::IQuickDrawerCallbacks qcbs{};
        drawer_until_ = CalibrationMs() + 12000;
        qcbs.on_closed = [this]() { drawer_until_ = 0; };
        qcbs.on_auto_calibrate = [this]() {
            if (BeginAuto(false) || Auto::Running(auto_stage_)) OpenAutoPanel(true);
        };
        qcbs.on_brightness_preview = [this](uint8_t pct) {
            if (backlight_ != nullptr) {
                backlight_->SetBrightness(pct, false);
            }
        };
        qcbs.on_brightness_commit = [this](uint8_t pct) {
            pending_brightness_commit_.store(static_cast<int>(pct), std::memory_order_release);
        };
        qcbs.on_volume_commit = [this](uint8_t pct) {
            pending_volume_commit_.store(static_cast<int>(pct), std::memory_order_release);
        };
        qcbs.on_subtitle_toggle = [this](bool enabled) {
            if (display_ != nullptr) {
                display_->SetSubtitleEnabledLocked(enabled);
            }
            pending_subtitle_commit_.store(enabled ? 1 : 0, std::memory_order_release);
        };
        qcbs.on_open_wifi_config = [this]() {
            EnterTouchWifiConfigMode(true, true);
        };
        qcbs.on_open_app_pairing = [this]() {
            StartAppPairingFlowAsync(true);
        };
        qcbs.on_open_imu_monitor = [this]() { OpenManualImu(true); };
        display_->OpenQuickDrawer(qs, qcbs, true);
    }

    static uint32_t CalibrationMs() { return uint32_t(esp_timer_get_time() / 1000); }

    static bool ServoTestHeld() {
        nvs_handle_t h{};
        const auto open = nvs_open("deskbot_cfg", NVS_READONLY, &h);
        if (open != ESP_OK) return open != ESP_ERR_NVS_NOT_FOUND;
        uint8_t value = 0;
        size_t size = sizeof(value);
        const auto err = nvs_get_blob(h, "test_hold", &value, &size);
        nvs_close(h);
        return err != ESP_ERR_NVS_NOT_FOUND && (err != ESP_OK || size != sizeof(value) || value);
    }

    bool SetServoTestHold(bool hold) {
        if (!deskbot_fw::SaveVerifiedNvsBlob("deskbot_cfg", "test_hold", uint8_t(hold))) return false;
        servo_test_hold_ = hold;
        return true;
    }

    // Admission is serialized across the LVGL and cloud callbacks. Only the motion
    // task touches the estimator. Publishing Countdown transfers ownership to it.
    bool BeginAuto(bool remote) {
        // The rotation handler can own orientation_mutex_ while waiting for LVGL.
        std::unique_lock<std::mutex> guard(orientation_mutex_, std::try_to_lock);
        if (!guard || Auto::Running(auto_stage_) || manual_open_ || (remote && ui_overlay_active_))
            return false;
        auto_id_ = (esp_random() & 0x3fffffffU) + 1;
        auto_remote_ = remote;
        auto_cancel_ = false;
        auto_heartbeat_ = CalibrationMs();
        auto_progress_ = 3;
        if (needs_rest_ || servo_test_hold_) auto_stage_ = Auto::Locked;
        else if (Application::GetInstance().GetDeviceState() != kDeviceStateIdle ||
                 ota_hold_ || music_in_sleep_mode_ || imu_calibrate_req_ ||
                 jukebox_.IsPlaying() || mic_recorder_.IsRecording() || rtc_scheduler_.IsRinging())
            auto_stage_ = Auto::Busy;
        else if (!qmi8658_.IsReady()) auto_stage_ = Auto::Sensor;
        else {
            auto_pending_ = true;
            auto_stage_ = Auto::Countdown;
            if (remote) show_auto_ = true;
        }
        if (!Auto::Running(auto_stage_)) ESP_LOGW(TAG, "AutoCal rejected=%s", Auto::Message(auto_stage_));
        return true;
    }

    bool CalibrationRpc(const cJSON* params, std::string& data, std::string& error) {
        auto* action = cJSON_GetObjectItemCaseSensitive(params, "action");
        if (!cJSON_IsString(action)) { error = "Thiếu thao tác"; return false; }
        const std::string op(action->valuestring);
        if (op == "start") {
            if (!BeginAuto(true)) { error = "Nemo đang bận. Đóng bảng cài đặt rồi thử lại."; return false; }
        } else {
            auto* id = cJSON_GetObjectItemCaseSensitive(params, "session");
            if (!cJSON_IsNumber(id) || !auto_remote_ || id->valuedouble != auto_id_.load()) {
                error = "Phiên hiệu chuẩn đã thay đổi";
                return false;
            }
            if (op == "cancel") auto_cancel_ = true;
            else if (op == "status") auto_heartbeat_ = CalibrationMs();
            else { error = "Thao tác không hợp lệ"; return false; }
        }
        const auto stage = auto_stage_.load();
        auto* reply = cJSON_CreateObject();
        if (!reply) return false;
        cJSON_AddNumberToObject(reply, "session", auto_id_);
        cJSON_AddBoolToObject(reply, "running", Auto::Running(stage));
        cJSON_AddBoolToObject(reply, "saved", stage == Auto::Done || stage == Auto::NoLimits || stage == Auto::NoPose);
        cJSON_AddBoolToObject(reply, "servo_ok", stage == Auto::Done);
        cJSON_AddBoolToObject(reply, "locked", servo_test_hold_ && !Auto::Running(stage));
        cJSON_AddStringToObject(reply, "message", Auto::Message(stage));
        cJSON_AddNumberToObject(reply, "seconds", stage == Auto::Countdown ? auto_progress_.load() : 0);
        char* json = cJSON_PrintUnformatted(reply);
        cJSON_Delete(reply);
        if (!json) return false;
        data = json;
        cJSON_free(json);
        return true;
    }

    void OpenAutoPanel(bool locked) {
        if (!display_ || auto_panel_ || manual_open_) return;
        auto_panel_ = true;
        deskbot::IImuMonitorCallbacks cb{};
        cb.automatic = true;
        cb.poll_snapshot = [this](deskbot::ImuLiveSnapshot& out) {
            const auto stage = auto_stage_.load();
            out.automatic = out.ready = true;
            out.calibrating = Auto::Running(stage);
            out.instruction = Auto::Message(stage);
            out.hint = out.calibrating ? "Đang hiệu chuẩn" :
                (stage == Auto::Done ? "Hoàn tất" : stage == Auto::NoLimits || stage == Auto::NoPose ?
                 "Đã lưu IMU" : "Đã dừng");
            if (stage == Auto::Countdown || stage == Auto::Still)
                std::snprintf(out.measurement, sizeof(out.measurement),
                              stage == Auto::Countdown ? "Bắt đầu sau %d giây" : "%d / 50 mẫu", auto_progress_.load());
            else if (servo_test_hold_ && !out.calibrating)
                std::snprintf(out.measurement, sizeof(out.measurement), "Đã khóa. Mở IMU → Servo");
            else if (stage == Auto::Pan || stage == Auto::Tilt)
                std::snprintf(out.measurement, sizeof(out.measurement), "%s", stage == Auto::Pan ? "Servo 1 / 2" : "Servo 2 / 2");
            return true;
        };
        cb.on_closed = [this]() {
            if (Auto::Running(auto_stage_)) auto_cancel_ = true;
            auto_panel_ = false;
        };
        display_->OpenImuMonitorUi(cb, locked);
        if (!display_->IsImuMonitorOpen()) {
            auto_panel_ = false;
            auto_cancel_ = true;
        }
    }

    // Runs with motion_mutex_ held, using the previous 50 Hz sample. No other
    // motion source advances its timeline while the test owns the axes.
    void TickAuto(bool busy, bool unsafe) {
        const uint32_t now = CalibrationMs();
        auto& test = auto_test_;
        const auto previous = auto_stage_.load();
        const int old_leg = test.leg;
        const bool starting = auto_pending_.exchange(false);
        if (starting || now - auto_power_ms_ >= 250) {
            auto_usb_power_ = pmic_ && pmic_->ExternalPowerGood();
            auto_power_ms_ = now;
        }
        if (starting) {
            busy = busy || motion_.IsMusicDanceActive() || motion_.IsSceneOwned();
            test.Begin(now, imu_engine_.GetCalibration(), motion_.GetCalibration(),
                       motion_.GetTelemetry(), servo_confirmed_);
            ESP_LOGI(TAG, "AutoCal start source=%s limits=%d pose=(%.1f,%.1f) battery=%d usb=%d eligible=%d",
                     auto_remote_ ? "app" : "drawer", int(servo_confirmed_), test.pan, test.tilt,
                     int(cached_battery_pct_.load()), int(auto_usb_power_), int(test.result == Auto::Done));
        }
        if (auto_cancel_) test.stage = Auto::Stopped;
        else if (auto_remote_ && int32_t(now - auto_heartbeat_.load()) > 3500) test.stage = Auto::Lost;
        else if (busy || unsafe || manual_open_ || needs_rest_ || imu_engine_.IsCalibrating())
            test.stage = Auto::Busy;
        else if (cached_battery_pct_ < 15 && !cached_battery_charging_ && !auto_usb_power_) test.stage = Auto::Power;
        else if (test.stage == Auto::Countdown && now - test.start < 3000) {
            // Loading the LVGL overlay may delay the previous sample. Start
            // sampling only after the release countdown, with fresh data.
        }
        else if (!qmi8658_.IsReady() || !last_sample_ok_ || now - imu_raw_snapshot_.timestamp_ms > 80)
            test.stage = Auto::Sensor;
        else {
            const auto before = test.stage;
            test.Feed(imu_raw_snapshot_);
            if (before == Auto::Still && test.count == 50)
                ESP_LOGI(TAG, "AutoCal stationary pitch=%.2f bias=(%.2f,%.2f,%.2f)", test.pitch0,
                         test.candidate.gx_bias_dps, test.candidate.gy_bias_dps, test.candidate.gz_bias_dps);
            if (before == Auto::Still && test.stage == Auto::Pan) {
                if (!auto_panel_) test.stage = Auto::Busy;
                else if (!SetServoTestHold(true)) test.stage = Auto::WriteError;
            }
        }
        if (test.stage == Auto::Countdown) auto_progress_ = std::max(1, 3 - int((now-test.start)/1000));
        if (test.stage == Auto::Still) auto_progress_ = test.count;
        if (test.stage == Auto::Pan || test.stage == Auto::Tilt) {
            v2_servo_owner_gen_.store(0U, std::memory_order_release);
            motion_.ClearMusicDanceOverride();
            motion_.SetTargetPose(test.pan + (test.stage == Auto::Pan ? test.offset : 0),
                                  test.tilt + (test.stage == Auto::Tilt ? test.offset : 0),
                                  40, deskbot::EaseType::kLinearClamped);
            motion_.Tick(20);
        }
        if (test.stage == Auto::Save) {
            if (auto_cancel_) test.stage = Auto::Stopped;
            else if ((servo_test_hold_ && !SetServoTestHold(false)) || !SaveImuCalibrationToNvs(test.candidate))
                test.stage = Auto::WriteError;
            else {
                imu_engine_.SetCalibration(test.candidate);
                test.stage = test.result;
            }
        }
        if (!Auto::Running(test.stage)) {
            v2_servo_owner_gen_.store(0U, std::memory_order_release);
            motion_.EmergencyDetach();
            auto_finished_ms_ = CalibrationMs();
            imu_was_detached_ = true;
            resume_after_us_ = esp_timer_get_time() + 2000000;
        }
        if (previous != test.stage || old_leg != test.leg) {
            ESP_LOGI(TAG, "AutoCal t=%lums stage=%d leg=%d samples=%d yaw=%.2f offset=%.2f hold=%d",
                     (unsigned long)(now-test.start), int(test.stage), test.leg, test.count,
                     test.yaw, test.offset, int(servo_test_hold_.load()));
            if (!Auto::Running(test.stage))
                ESP_LOGI(TAG, "AutoCal result=%s", Auto::Message(test.stage));
        }
        auto_stage_ = test.stage;
    }

    void UpdateManualCalibration(const deskbot::ImuRawSample& raw) {
        auto cmd = manual_cmd_.exchange(ManualCmd::None);
        if (cmd == ManualCmd::Open) {
            manual_.Start(needs_rest_ ? Manual::Sleep : Manual::Idle);
            auto cal = imu_engine_.GetCalibration();
            imu_engine_ = deskbot::DeskbotImuEngine{};
            imu_engine_.Init(cal);
        }
        manual_.Feed(raw);
        if (cmd == ManualCmd::Servo && !needs_rest_) manual_.Start(Manual::Center);
        if ((cmd == ManualCmd::Confirm || manual_.AutoCenter()) && manual_.Ready()) {
            if (manual_.stage == Manual::Idle || manual_.stage == Manual::Saved || manual_.stage == Manual::Done) {
                manual_.Start(Manual::Sleep);
            } else if (manual_.stage == Manual::Retry) {
                manual_.RetryAxis();
            } else if (manual_.stage == Manual::Review) {
                auto cfg = motion_.GetCalibration();
                if (manual_.Limits(cfg) && deskbot_fw::Esp32ServoHal::SaveCalibrationToNvs(cfg) &&
                    (!servo_test_hold_ || SetServoTestHold(false))) {
                    servo_confirmed_ = true;
                    motion_.SetCalibration(cfg);
                    manual_.stage = Manual::Done;
                } else manual_.Start(Manual::Failed);
            } else {
                manual_.Next(motion_.GetCalibration());
            }
        }
        auto cal = imu_engine_.GetCalibration();
        if (manual_.SleepResult(cal)) {
            std::lock_guard<std::mutex> guard(orientation_mutex_);
            auto next = orient_cfg_;
            next.imu_deg = (next.imu_deg + manual_.correction) % 360;
            next.pending_rest = 0;
            // Mark pending before either NVS write, including standalone calibration.
            if (!orient_cfg_.pending_rest) {
                auto pending = orient_cfg_;
                pending.pending_rest = 1;
                if (!deskbot_fw::SaveOrientationToNvs(pending)) {
                    manual_.Start(Manual::Failed);
                    return;
                }
                orient_cfg_ = pending;
                needs_rest_.store(true);
            }
            if (!SaveImuCalibrationToNvs(cal) || !deskbot_fw::SaveOrientationToNvs(next)) {
                manual_.Start(Manual::Failed);
                return;
            }
            orient_cfg_ = next;
            deskbot_fw::g_imu_rotation_deg.store(next.imu_deg);
            imu_engine_.Init(cal);
            needs_rest_.store(false);
            manual_.Start(Manual::Saved);
        }
    }

    void OpenManualImu(bool locked) {
        if (display_ == nullptr || Auto::Running(auto_stage_) || auto_panel_) return;
        deskbot::IImuMonitorCallbacks icbs{};
        icbs.poll_snapshot = [this](deskbot::ImuLiveSnapshot& out) -> bool {
            deskbot::ImuRawSample raw{};
            deskbot::ImuPose pose{};
            deskbot::ImuEventType last_ev = deskbot::ImuEventType::kNone;
            bool cal = false;
            Manual snapshot;
            taskENTER_CRITICAL(&imu_mux_);
            snapshot = manual_snapshot_;
            raw = imu_raw_snapshot_;
            pose = imu_pose_snapshot_;
            last_ev = imu_last_ev_snapshot_;
            cal = imu_calibrating_snapshot_;
            taskEXIT_CRITICAL(&imu_mux_);

            out.ready = qmi8658_.IsReady();
            out.i2c_addr = qmi8658_.GetAddress();
            out.error_count = qmi8658_.GetErrorCount();
            out.ax_g = raw.ax_g;
            out.ay_g = raw.ay_g;
            out.az_g = raw.az_g;
            out.gx_dps = raw.gx_dps;
            out.gy_dps = raw.gy_dps;
            out.gz_dps = raw.gz_dps;
            out.pitch_deg = pose.pitch_deg;
            out.roll_deg = pose.roll_deg;
            out.temp_c = pose.temp_c;
            out.calibrating = cal || imu_calibrate_req_.load(std::memory_order_acquire);
            std::snprintf(out.last_event, sizeof(out.last_event), "%s", deskbot::ImuEventToName(last_ev));
            deskbot_fw::CalibrationGuide(snapshot, out);
            if (servo_test_hold_ && snapshot.stage == Manual::Idle) {
                out.instruction = "Đã tắt servo để bảo vệ Nemo.\nKiểm tra vật cản, chọn Servo\nvà đặt lại giới hạn để mở khóa.";
            }
            if (static_cast<uint32_t>(esp_timer_get_time() / 1000) - raw.timestamp_ms > 250) {
                out.ready = false;
                out.can_confirm = false;
            }
            return true;
        };
        icbs.on_calibrate = [this]() { manual_cmd_.store(ManualCmd::Confirm); };
        icbs.on_servo_limits = [this]() { manual_cmd_.store(ManualCmd::Servo); };
        icbs.on_closed = [this]() {
            // Give the operator time to release the head after dismissing the panel.
            resume_after_us_.store(esp_timer_get_time() + 2000000);
            manual_cmd_.store(ManualCmd::Close);
            manual_open_.store(false);
        };
        taskENTER_CRITICAL(&imu_mux_);
        manual_snapshot_.Start(Manual::Idle);
        taskEXIT_CRITICAL(&imu_mux_);
        manual_cmd_.store(ManualCmd::Open);
        manual_open_.store(true);
        display_->OpenImuMonitorUi(icbs, locked);
        if (!display_->IsImuMonitorOpen()) manual_open_.store(false);
    }

    __attribute__((noinline)) void StartAppPairingFlowAsync(bool already_locked) {
        if (display_ == nullptr) return;
        const auto cfg = cloud_bridge_.GetConfig();
        display_->ShowPairingLoading(
            cfg.device_id,
            [this]() { StartAppPairingFlowAsync(true); },
            nullptr,
            already_locked);
        cloud_bridge_.RequestPairingCodeAsync(
            [this](bool ok, const std::string& code, const std::string& dev_id, const std::string& err) {
                Application::GetInstance().Schedule([this, ok, code, dev_id, err]() {
                    if (display_ == nullptr || !display_->IsPairingVisible()) {
                        return;
                    }
                    if (ok) {
                        display_->ShowPairingCode(
                            code.c_str(),
                            dev_id.c_str(),
                            [this]() { StartAppPairingFlowAsync(true); },
                            nullptr,
                            false);
                        audio_mgr_.PlayCue(deskbot::SoundCueId::kIdeaDing, 80U, 0, false, 20U);
                    } else {
                        display_->ShowPairingError(err.c_str(), false);
                    }
                });
            });
    }

    void HandleTouchGestureOnMotionTask(const deskbot::TouchGestureEvent& ev, DeviceState app_state) {
        const bool overlay = ui_overlay_active_.load(std::memory_order_acquire);
        if (overlay) {
            return;
        }

        switch (ev.type) {
            case deskbot::TouchGestureType::kSingleTap: {
                if (app_state == kDeviceStateSpeaking) {
                    Application::GetInstance().Schedule([]() {
                        Application::GetInstance().AbortSpeaking(kAbortReasonNone);
                    });
                    return;
                }
                if (app_state == kDeviceStateListening || app_state == kDeviceStateWifiConfiguring) {
                    return;
                }
                if (music_in_sleep_mode_.load(std::memory_order_acquire)) {
                    if (power_save_timer_ != nullptr) {
                        power_save_timer_->WakeUp();
                    }
                    if (xSemaphoreTake(motion_mutex_, pdMS_TO_TICKS(10)) == pdTRUE) {
                        v2_servo_owner_gen_.store(0U, std::memory_order_release);
                        motion_.PlayGesture(deskbot::GestureId::kWakeUp);
                        xSemaphoreGive(motion_mutex_);
                    }
                    audio_mgr_.PlayCue(deskbot::SoundCueId::kBootGreeting, 65U, 0, false, 20U);
                    return;
                }
                if (app_state == kDeviceStateIdle) {
                    if (ev.tap_combo >= 4U) {
                        if (xSemaphoreTake(motion_mutex_, pdMS_TO_TICKS(10)) == pdTRUE) {
                            v2_servo_owner_gen_.store(0U, std::memory_order_release);
                            motion_.PlayGesture(deskbot::GestureId::kShakeNo);
                            xSemaphoreGive(motion_mutex_);
                        }
                        audio_mgr_.PlayCue(deskbot::SoundCueId::kEmoAngry, 88U, 0, false, 22U);
                    } else if (ev.zone == deskbot::TouchZone::kEyeLeft || ev.zone == deskbot::TouchZone::kEyeRight) {
                        if (xSemaphoreTake(motion_mutex_, pdMS_TO_TICKS(10)) == pdTRUE) {
                            v2_servo_owner_gen_.store(0U, std::memory_order_release);
                            const float pan = (ev.zone == deskbot::TouchZone::kEyeLeft) ? 10.0f : -10.0f;
                            motion_.SetTargetPose(pan, 6.0f, 220.0f, deskbot::EaseType::kMinJerk);
                            xSemaphoreGive(motion_mutex_);
                        }
                        audio_mgr_.PlayCue(deskbot::SoundCueId::kPokeReact, 88U, 0, false, 22U);
                    } else {
                        if (xSemaphoreTake(motion_mutex_, pdMS_TO_TICKS(10)) == pdTRUE) {
                            v2_servo_owner_gen_.store(0U, std::memory_order_release);
                            motion_.PlayGesture(deskbot::GestureId::kNodYes);
                            xSemaphoreGive(motion_mutex_);
                        }
                        audio_mgr_.PlayCue(deskbot::SoundCueId::kPetStart, 86U, 0, false, 22U);
                    }
                }
                break;
            }

            case deskbot::TouchGestureType::kDoubleTap: {
                if (rtc_scheduler_.IsRinging() || active_alert_ringing_.load(std::memory_order_acquire)) {
                    StopActiveAlarmAndReminder(false);
                    audio_mgr_.PlayCue(deskbot::SoundCueId::kAckYes, 78U, 0, false, 22U);
                    return;
                }
                if (jukebox_.IsPlaying() || local_bgm_active_.load(std::memory_order_acquire) ||
                    audio_mgr_.IsBgmPlaying()) {
                    StopSdMusic();
                    audio_mgr_.PlayCue(deskbot::SoundCueId::kAckYes, 78U, 0, false, 22U);
                    return;
                }
                if (app_state == kDeviceStateIdle && display_ != nullptr && display_->StopActiveScenarioOrMedia()) {
                    if (xSemaphoreTake(motion_mutex_, pdMS_TO_TICKS(10)) == pdTRUE) {
                        v2_servo_owner_gen_.store(0U, std::memory_order_release);
                        motion_.PlayGesture(deskbot::GestureId::kHome);
                        xSemaphoreGive(motion_mutex_);
                    }
                    audio_mgr_.PlayCue(deskbot::SoundCueId::kAckYes, 78U, 0, false, 22U);
                    return;
                }
                if (app_state == kDeviceStateIdle || app_state == kDeviceStateListening ||
                    app_state == kDeviceStateSpeaking) {
                    if (music_in_sleep_mode_.load(std::memory_order_acquire) && power_save_timer_ != nullptr) {
                        power_save_timer_->WakeUp();
                    }
                    Application::GetInstance().ToggleChatState();
                }
                break;
            }

            case deskbot::TouchGestureType::kSwipeLeft:
            case deskbot::TouchGestureType::kSwipeRight: {
                if (app_state != kDeviceStateIdle) {
                    return;
                }
                const bool left = (ev.type == deskbot::TouchGestureType::kSwipeLeft);
                if (jukebox_.IsPlaying()) {
                    char fam[24]{};
                    if (left) {
                        jukebox_.Next(fam, sizeof(fam));
                    } else {
                        jukebox_.Prev(fam, sizeof(fam));
                    }
                    SyncLocalMediaIsland();
                    if (xSemaphoreTake(motion_mutex_, pdMS_TO_TICKS(10)) == pdTRUE) {
                        v2_servo_owner_gen_.store(0U, std::memory_order_release);
                        motion_.SetTargetPose(left ? -12.0f : 12.0f, 4.0f, 200.0f, deskbot::EaseType::kMinJerk);
                        xSemaphoreGive(motion_mutex_);
                    }
                    audio_mgr_.PlayCue(deskbot::SoundCueId::kEyeLook, 75U, 0, false, 20U);
                } else {
                    if (xSemaphoreTake(motion_mutex_, pdMS_TO_TICKS(10)) == pdTRUE) {
                        v2_servo_owner_gen_.store(0U, std::memory_order_release);
                        motion_.SetTargetPose(left ? -18.0f : 18.0f, 0.0f, 220.0f, deskbot::EaseType::kMinJerk);
                        xSemaphoreGive(motion_mutex_);
                    }
                    audio_mgr_.PlayCue(deskbot::SoundCueId::kEyeLook, 80U, 0, false, 20U);
                }
                break;
            }

            case deskbot::TouchGestureType::kPettingStart:
            case deskbot::TouchGestureType::kPettingMove:
                if (app_state == kDeviceStateIdle) {
                    audio_mgr_.PlayCue(deskbot::SoundCueId::kPetPurr, 86U, 0, false, 20U);
                }
                break;

            default:
                break;
        }
    }

    static deskbot::SoundCueId MapImuReactionSound(deskbot::ImuReactionSound sound) {
        switch (sound) {
            case deskbot::ImuReactionSound::kShocked:     return deskbot::SoundCueId::kEmoShocked;
            case deskbot::ImuReactionSound::kCrying:      return deskbot::SoundCueId::kEmoCrying;
            case deskbot::ImuReactionSound::kError:       return deskbot::SoundCueId::kError;
            case deskbot::ImuReactionSound::kAckYes:      return deskbot::SoundCueId::kAckYes;
            case deskbot::ImuReactionSound::kEmbarrassed: return deskbot::SoundCueId::kEmoEmbarrassed;
            case deskbot::ImuReactionSound::kCurious:     return deskbot::SoundCueId::kCurious;
            case deskbot::ImuReactionSound::kDizzySpin:   return deskbot::SoundCueId::kDizzySpin;
            case deskbot::ImuReactionSound::kNauseaGag:   return deskbot::SoundCueId::kSneeze;
            case deskbot::ImuReactionSound::kTaDa:        return deskbot::SoundCueId::kTaDa;
            case deskbot::ImuReactionSound::kGaspWow:     return deskbot::SoundCueId::kGaspWow;
            case deskbot::ImuReactionSound::kSighRelief:  return deskbot::SoundCueId::kSighRelief;
            case deskbot::ImuReactionSound::kWakeAck:     return deskbot::SoundCueId::kWakeAck;
            case deskbot::ImuReactionSound::kEyeWink:     return deskbot::SoundCueId::kEyeWink;
            default:                                      return deskbot::SoundCueId::kNone;
        }
    }

    static deskbot::GestureId MapImuReactionGesture(deskbot::ImuReactionGesture gesture) {
        switch (gesture) {
            case deskbot::ImuReactionGesture::kHome:       return deskbot::GestureId::kHome;
            case deskbot::ImuReactionGesture::kNodYes:     return deskbot::GestureId::kNodYes;
            case deskbot::ImuReactionGesture::kShakeNo:    return deskbot::GestureId::kShakeNo;
            case deskbot::ImuReactionGesture::kLookAround: return deskbot::GestureId::kLookAround;
            case deskbot::ImuReactionGesture::kWakeUp:     return deskbot::GestureId::kWakeUp;
            default:                                       return deskbot::GestureId::kHome;
        }
    }

    void HandleImuEventOnMotionTask(const deskbot::ImuEvent& ev,
                                    DeviceState app_state,
                                    bool overlay_active,
                                    bool in_sleep) {
        const int64_t now_us = esp_timer_get_time();
        deskbot::ImuReactionContext ctx{};
        ctx.overlay_active = overlay_active;
        ctx.voice_busy = (app_state == kDeviceStateListening || app_state == kDeviceStateSpeaking);
        ctx.system_busy = (app_state == kDeviceStateStarting || app_state == kDeviceStateUpgrading ||
                           app_state == kDeviceStateFatalError || app_state == kDeviceStateWifiConfiguring);
        ctx.alarm_ringing = rtc_scheduler_.IsRinging();
        ctx.in_sleep = in_sleep;
        ctx.recently_dizzy = (last_dizzy_us_ > 0LL && (now_us - last_dizzy_us_) < 8000000LL);
        ctx.entropy = static_cast<uint32_t>(now_us & 0xFFFFFFFFULL);

        const deskbot::ImuReactionPlan plan = deskbot::PlanImuReaction(ev, ctx);
        if (!plan.valid) {
            return;
        }
        if (ev.type == deskbot::ImuEventType::kDizzyShake) {
            last_dizzy_us_ = (plan.visual_variant == deskbot::ImuVisualVariant::kNauseousVomit) ? 0LL : now_us;
        }

        if (plan.emergency_detach_servos) {
            const uint16_t ticks = static_cast<uint16_t>((plan.detach_hold_ms + 19U) / 20U);
            if (xSemaphoreTake(motion_mutex_, pdMS_TO_TICKS(10)) == pdTRUE) {
                v2_servo_owner_gen_.store(0U, std::memory_order_release);
                motion_.EmergencyDetach();
                imu_safety_detach_ticks_ = std::max(imu_safety_detach_ticks_, ticks);
                imu_was_detached_ = true;
                imu_pose_return_ticks_ = 0U;
                xSemaphoreGive(motion_mutex_);
            } else {
                servo_hal_.Detach(deskbot::ServoAxis::kPan);
                servo_hal_.Detach(deskbot::ServoAxis::kTilt);
                imu_safety_detach_ticks_ = std::max(imu_safety_detach_ticks_, ticks);
                imu_was_detached_ = true;
                imu_pose_return_ticks_ = 0U;
            }
        }

        if (plan.dismiss_alarm &&
            (rtc_scheduler_.IsRinging() || active_alert_ringing_.load(std::memory_order_acquire))) {
            StopActiveAlarmAndReminder(false);
        }

        if (plan.wake_screen && power_save_timer_ != nullptr) {
            power_save_timer_->WakeUp();
        }

        // Non-blocking UI dispatch so MotionTask (50 Hz) never stalls on the LVGL display mutex.
        if (!overlay_active && display_ != nullptr) {
            deskbot_fw::DeskbotLcdDisplay::ImuDisplayReaction ui_req{};
            ui_req.stop_scenario = plan.stop_active_scenario;
            ui_req.emotion_name = plan.emotion_name;
            if (plan.visual_variant == deskbot::ImuVisualVariant::kDizzySpiral) {
                ui_req.eye_effect = deskbot::ImuEyeEffect::kDizzySpiral;
                ui_req.eye_effect_ms = plan.visual_ms;
            } else if (plan.visual_variant == deskbot::ImuVisualVariant::kNauseousVomit) {
                ui_req.eye_effect = deskbot::ImuEyeEffect::kNauseousVomit;
                ui_req.eye_effect_ms = plan.visual_ms;
            }
            if (plan.subtitle[0] != '\0') {
                std::snprintf(ui_req.subtitle, sizeof(ui_req.subtitle), "%s", plan.subtitle);
                ui_req.subtitle_ms = plan.subtitle_ms;
            }
            if (ui_req.stop_scenario || ui_req.emotion_name != nullptr ||
                ui_req.eye_effect != deskbot::ImuEyeEffect::kNone || ui_req.subtitle[0] != '\0') {
                display_->PostImuReactionDisplay(ui_req);
            }
        }

        if (!plan.emergency_detach_servos && imu_safety_detach_ticks_ == 0U) {
            if (plan.gesture != deskbot::ImuReactionGesture::kNone) {
                if (xSemaphoreTake(motion_mutex_, pdMS_TO_TICKS(10)) == pdTRUE) {
                    v2_servo_owner_gen_.store(0U, std::memory_order_release);
                    motion_.PlayGesture(MapImuReactionGesture(plan.gesture));
                    imu_pose_return_ticks_ = 0U;
                    xSemaphoreGive(motion_mutex_);
                }
            } else if (plan.set_target_pose) {
                if (xSemaphoreTake(motion_mutex_, pdMS_TO_TICKS(10)) == pdTRUE) {
                    v2_servo_owner_gen_.store(0U, std::memory_order_release);
                    motion_.SetTargetPose(plan.target_pan_deg,
                                          plan.target_tilt_deg,
                                          260.0f,
                                          deskbot::EaseType::kMinJerk);
                    imu_pose_return_ticks_ =
                        (plan.pose_hold_ms > 0U)
                            ? static_cast<uint16_t>((plan.pose_hold_ms + 19U) / 20U)
                            : 100U;
                    xSemaphoreGive(motion_mutex_);
                }
            }
        }

        const deskbot::SoundCueId cue = MapImuReactionSound(plan.sound);
        if (cue != deskbot::SoundCueId::kNone) {
            audio_mgr_.PlayCue(cue, plan.sound_vol_pct, plan.sound_pitch_semitones, false, plan.sound_priority);
        }
    }

    void TryDeskbotWifiConnect() {
        last_wifi_ps_level_.store(-1, std::memory_order_release);
        auto& ssid_mgr = SsidManager::GetInstance();
        if (!ssid_mgr.GetSsidList().empty()) {
            ESP_LOGI(TAG, "Starting Deskbot WiFi STA connection (10s timeout to offline eyes)");
            if (deskbot_wifi_timeout_timer_ != nullptr) {
                esp_timer_stop(deskbot_wifi_timeout_timer_);
                esp_timer_start_once(deskbot_wifi_timeout_timer_, 10ULL * 1000000ULL);
            }
            WifiManager::GetInstance().StartStation();
        } else {
            ESP_LOGI(TAG, "No saved WiFi SSIDs; entering offline eyes UI after greeting");
            if (deskbot_wifi_timeout_timer_ != nullptr) {
                esp_timer_stop(deskbot_wifi_timeout_timer_);
                esp_timer_start_once(deskbot_wifi_timeout_timer_, 2500000ULL);
            } else {
                Application::GetInstance().EnterOfflineIdle("Chưa có Wi-Fi. Vuốt xuống để kết nối");
            }
        }
    }

    void EnterTouchWifiConfigMode(bool /*can_cancel_to_idle*/, bool already_locked) {
        if (wifi_cfg_service_.IsActive() && display_ != nullptr && display_->IsWifiConfigUiOpen()) {
            return;
        }
        last_wifi_ps_level_.store(-1, std::memory_order_release);
        if (deskbot_wifi_timeout_timer_ != nullptr) {
            esp_timer_stop(deskbot_wifi_timeout_timer_);
        }
        esp_timer_stop(connect_timer_);

        auto& app = Application::GetInstance();
        app.CancelPendingActivation();
        const auto st = app.GetDeviceState();
        const bool did_reset = (st == kDeviceStateSpeaking || st == kDeviceStateNotifying || st == kDeviceStateListening);
        if (did_reset) {
            app.ResetProtocol();
        }

        // Always allow returning to Nemo's eyes screen even when no Wi-Fi is connected.
        const bool allow_cancel = true;
        wifi_cfg_can_cancel_.store(allow_cancel, std::memory_order_release);
        wifi_cfg_protocol_reset_.store(did_reset, std::memory_order_release);
        in_config_mode_ = true;
        app.SetDeviceState(kDeviceStateWifiConfiguring);

        wifi_cfg_service_.SetSessionEndedCallback([this](bool connected, bool restart_station) {
            in_config_mode_ = false;
            if (!restart_station) {
                return;
            }
            if (!connected && Application::GetInstance().GetDeviceState() == kDeviceStateWifiConfiguring) {
                Application::GetInstance().SetDeviceState(kDeviceStateIdle);
            }
            if (connected || !SsidManager::GetInstance().GetSsidList().empty()) {
                TryDeskbotWifiConnect();
            }
        });

        if (wifi_cfg_service_.BeginSession(allow_cancel) && display_ != nullptr) {
            display_->OpenWifiConfigUi(&wifi_cfg_service_, nullptr, already_locked);
        }
    }

    static deskbot::ImuCalibrationNvs LoadImuCalibrationFromNvs() {
        nvs_handle_t handle = 0;
        if (nvs_open("deskbot_imu", NVS_READONLY, &handle) != ESP_OK) {
            return deskbot::MakeDefaultImuCalibration();
        }
        deskbot::ImuCalibrationNvs cal{};
        size_t len = sizeof(cal);
        uint8_t slot = 0;
        const bool has_slot = nvs_get_u8(handle, "active_cal", &slot) == ESP_OK;
        esp_err_t err = nvs_get_blob(handle, slot == 1 ? "cal_alt" : "cal_v1", &cal, &len);
        if (has_slot && (err != ESP_OK || len != sizeof(cal) || !deskbot::ValidateImuCalibration(cal))) {
            len = sizeof(cal);
            err = nvs_get_blob(handle, slot == 1 ? "cal_v1" : "cal_alt", &cal, &len);
        }
        nvs_close(handle);
        if (err != ESP_OK || len != sizeof(cal) || !deskbot::ValidateImuCalibration(cal)) {
            return deskbot::MakeDefaultImuCalibration();
        }
        return cal;
    }

    static bool SaveImuCalibrationToNvs(const deskbot::ImuCalibrationNvs& cal) {
        if (!deskbot::ValidateImuCalibration(cal)) return false;
        nvs_handle_t h{};
        if (nvs_open("deskbot_imu", NVS_READWRITE, &h) != ESP_OK) return false;
        uint8_t active = 0;
        const auto err = nvs_get_u8(h, "active_cal", &active);
        const uint8_t next = active == 1 ? 0 : 1;
        const bool ok = (err == ESP_OK || err == ESP_ERR_NVS_NOT_FOUND) &&
            deskbot_fw::SaveVerifiedNvsBlob("deskbot_imu", next ? "cal_alt" : "cal_v1", cal) &&
            nvs_set_u8(h, "active_cal", next) == ESP_OK && nvs_commit(h) == ESP_OK;
        nvs_close(h);
        return ok;
    }

    void InitializeImu() {
        const auto cal = LoadImuCalibrationFromNvs();
        imu_engine_.Init(cal);
        qmi8658_.Init(i2c_bus_);
    }

public:
    WaveshareAmoled175Deskbot() : boot_button_(BOOT_BUTTON_GPIO) {
        InitializePowerSaveTimer();
        InitializeI2c();
        InitializeTca9554();
        InitializeAxp2101();
        {
            int init_batt = 0;
            bool init_chg = false;
            bool init_dis = false;
            GetBatteryLevel(init_batt, init_chg, init_dis);
        }
        rtc_scheduler_.Init(i2c_bus_);
        InitializeImu();
        deskbot_fw::DeskbotCloudBridge::ProvisionUsb();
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
        InitializeBleApple();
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

    void StartNetwork() override {
        auto& wifi_manager = WifiManager::GetInstance();

        WifiManagerConfig config;
        config.ssid_prefix = "Xiaozhi";
        config.language = Lang::CODE;
        config.show_ota_config = true;
        config.show_sleep_config = true;

        uint8_t mac[6]{};
        if (esp_read_mac(mac, ESP_MAC_WIFI_STA) == ESP_OK) {
            char hostname[32]{};
            snprintf(hostname, sizeof(hostname), "%s-%02X%02X", config.ssid_prefix.c_str(), mac[4], mac[5]);
            config.station_hostname = hostname;
        }
        wifi_manager.Initialize(config);

        if (deskbot_wifi_timeout_timer_ == nullptr) {
            esp_timer_create_args_t targs{};
            targs.callback = [](void* arg) {
                auto* self = static_cast<WaveshareAmoled175Deskbot*>(arg);
                if (!WifiManager::GetInstance().IsConnected() && !self->wifi_cfg_service_.IsActive()) {
                    ESP_LOGW(TAG, "Deskbot WiFi connect timeout -> entering offline eyes UI");
                    const char* msg = SsidManager::GetInstance().GetSsidList().empty()
                                          ? "Chưa có Wi-Fi. Vuốt xuống để kết nối"
                                          : "Chưa kết nối Wi-Fi. Vuốt xuống để đổi mạng";
                    Application::GetInstance().EnterOfflineIdle(msg);
                }
            };
            targs.arg = this;
            targs.dispatch_method = ESP_TIMER_TASK;
            targs.name = "deskbot_wifi_to";
            targs.skip_unhandled_events = true;
            ESP_ERROR_CHECK(esp_timer_create(&targs, &deskbot_wifi_timeout_timer_));
        }

        wifi_manager.SetEventCallback([this](WifiEvent event, const std::string& data) {
            switch (event) {
                case WifiEvent::Scanning:
                    OnNetworkEvent(NetworkEvent::Scanning);
                    break;
                case WifiEvent::Connecting:
                    OnNetworkEvent(NetworkEvent::Connecting, data);
                    break;
                case WifiEvent::Connected:
                    if (deskbot_wifi_timeout_timer_ != nullptr) {
                        esp_timer_stop(deskbot_wifi_timeout_timer_);
                    }
                    OnNetworkEvent(NetworkEvent::Connected, data);
                    break;
                case WifiEvent::Disconnected:
                    OnNetworkEvent(NetworkEvent::Disconnected);
                    break;
                case WifiEvent::ConfigModeEnter:
                    OnNetworkEvent(NetworkEvent::WifiConfigModeEnter);
                    break;
                case WifiEvent::ConfigModeExit:
                    in_config_mode_ = false;
                    if (wifi_cfg_service_.IsActive()) {
                        wifi_cfg_service_.AbortSession(false);
                        Application::GetInstance().Schedule([this]() {
                            if (display_ != nullptr) {
                                display_->CloseWifiConfigUi();
                            }
                            TryDeskbotWifiConnect();
                        });
                    } else {
                        TryDeskbotWifiConnect();
                    }
                    if (network_event_callback_) {
                        network_event_callback_(NetworkEvent::WifiConfigModeExit, "");
                    }
                    break;
            }
        });

        TryDeskbotWifiConnect();
    }

    const char* GetNetworkStateIcon() override {
        if (wifi_cfg_service_.IsActive() || WifiManager::GetInstance().IsConfigMode()) {
            return MATERIAL_SYMBOLS_WIFI;
        }
        return WifiBoard::GetNetworkStateIcon();
    }

    Display* GetDisplay() override { return display_; }
    Backlight* GetBacklight() override { return backlight_; }

    bool GetBatteryLevel(int& level, bool& charging, bool& discharging) override {
        if (pmic_ == nullptr) {
            return false;
        }
        const int64_t now_us = esp_timer_get_time();
        const int8_t cached_pct = cached_battery_pct_.load(std::memory_order_relaxed);
        int64_t prev_us = last_pmic_poll_us_.load(std::memory_order_relaxed);
        // Rate-limit PMIC I2C reads (min 2s interval) so concurrent tasks share cached readings
        if (cached_pct >= 0 &&
            ((now_us - prev_us) < 2000000LL ||
             !last_pmic_poll_us_.compare_exchange_strong(prev_us, now_us, std::memory_order_acq_rel))) {
            level = cached_pct;
            charging = cached_battery_charging_.load(std::memory_order_relaxed);
            discharging = cached_battery_discharging_.load(std::memory_order_relaxed);
            return true;
        }
        if (cached_pct < 0) {
            last_pmic_poll_us_.store(now_us, std::memory_order_release);
        }
        const bool ext_good = pmic_->ExternalPowerGood();
        charging = pmic_->IsCharging();
        discharging = pmic_->IsDischarging();
        level = pmic_->GetBatteryLevel();
        cached_ext_power_good_.store(ext_good, std::memory_order_release);
        cached_battery_pct_.store(static_cast<int8_t>(std::clamp(level, -1, 100)), std::memory_order_relaxed);
        cached_battery_charging_.store(charging, std::memory_order_relaxed);
        cached_battery_discharging_.store(discharging, std::memory_order_relaxed);

        const bool first_sync = !pmic_policy_synced_.exchange(true, std::memory_order_acq_rel);
        const bool prev_dis = last_policy_discharging_.exchange(discharging, std::memory_order_acq_rel);
        const bool prev_ext = last_policy_ext_good_.exchange(ext_good, std::memory_order_acq_rel);
        bool bench_expired = false;
        bool bench_vbus_lost = false;
        {
            std::lock_guard<std::mutex> lock(bench_mode_mutex_);
            (void)bench_mode_.RefreshAndIsActive(now_us, ext_good && !discharging,
                                                 &bench_expired, &bench_vbus_lost);
        }
        const bool bench_changed = bench_expired || bench_vbus_lost;
        if (first_sync || (discharging != prev_dis) || (ext_good != prev_ext) || bench_changed) {
            SyncPowerSaveTimerPolicy(false);
            const auto req = static_cast<PowerSaveLevel>(requested_wifi_ps_level_.load(std::memory_order_acquire));
            ApplyEffectiveWifiPowerSave(req, discharging);
        }
        return true;
    }

    void ApplyEffectiveWifiPowerSave(PowerSaveLevel requested, bool discharging) {
        PowerSaveLevel effective = requested;
        if (requested == PowerSaveLevel::LOW_POWER) {
            // Avoid 1024ms MAX_MODEM sleep latency: stay responsive on USB, use MIN_MODEM (~102ms) on battery.
            effective = discharging ? PowerSaveLevel::BALANCED : PowerSaveLevel::PERFORMANCE;
        }
        const int lv = static_cast<int>(effective);
        if (last_wifi_ps_level_.exchange(lv, std::memory_order_acq_rel) == lv) {
            return;
        }
        WifiBoard::SetPowerSaveLevel(effective);
    }

    void SetPowerSaveLevel(PowerSaveLevel level) override {
        if (level != PowerSaveLevel::LOW_POWER && power_save_timer_ != nullptr) {
            power_save_timer_->WakeUp();
        }
        requested_wifi_ps_level_.store(static_cast<int>(level), std::memory_order_release);
        const bool discharging = cached_battery_discharging_.load(std::memory_order_relaxed);
        ApplyEffectiveWifiPowerSave(level, discharging);
    }

    void NotifyWakeDetectedFeedback() override {
        if (display_ != nullptr) {
            display_->TriggerWakeExpression();
        }
        audio_mgr_.PlayWakeAck();
    }
};

DECLARE_BOARD(WaveshareAmoled175Deskbot);
