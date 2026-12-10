#pragma once

#include "deskbot_audio_types.h"
#include "deskbot_eyes.h"
#include "deskbot_idle_director.h"
#include "deskbot_music_types.h"
#include "deskbot_scenario_engine.h"
#include "deskbot_sd_media.h"
#include "deskbot_sd_storage.h"
#include "display/lcd_display.h"

#include <atomic>
#include <freertos/FreeRTOS.h>
#include <functional>
#include <lvgl.h>
#include <string>

namespace deskbot_fw {

struct DisplayPerfStats {
    float fps = 0.0f;
    float tick_avg_ms = 0.0f;
    float render_avg_ms = 0.0f;
    float render_max_ms = 0.0f;
    float flush_wait_avg_ms = 0.0f;
    uint32_t frames_in_window = 0;
    bool double_buffered = false;
    uint16_t buf_lines = 0;
};

// Custom CO5300 466x466 Round AMOLED display integrating the shared DeskbotEyes LVGL 9.5 engine.
// Inherits directly from LcdDisplay so Deskbot owns double-buffered DMA SRAM strips & Core 1 task priority
// without touching upstream xiaozhi-esp32 display core files.
class DeskbotLcdDisplay : public LcdDisplay {
public:
    using EmotionCallback = std::function<void(deskbot::EmotionId)>;
    using ScenarioAudioCallback = std::function<void(deskbot::SoundCueId, uint8_t, int8_t, bool)>;
    using ScenarioAudioAssetCallback =
        std::function<void(deskbot::SoundCueId, const char*, uint8_t, int8_t, bool)>;
    using TouchAudioCallback = std::function<void(int32_t, int32_t, bool, int32_t)>;
    using BlinkAudioCallback = std::function<void(deskbot::BlinkKind)>;

    DeskbotLcdDisplay(esp_lcd_panel_io_handle_t io_handle,
                      esp_lcd_panel_handle_t panel_handle,
                      int width,
                      int height,
                      int offset_x,
                      int offset_y,
                      bool mirror_x,
                      bool mirror_y,
                      bool swap_xy);
    ~DeskbotLcdDisplay() override;

    static void Co5300RounderEventCb(lv_event_t* e);

    void SetupUI() override;
    void SetTheme(Theme* theme) override;
    bool SetEmotion(const char* emotion) override;
    void SetChatMessage(const char* role, const char* content) override;
    void SetStatus(const char* status) override;
    void ShowNotification(const char* notification, int duration_ms = 3000) override;
    void ShowNotification(const std::string& notification, int duration_ms = 3000) override;
    void UpdateStatusBar(bool update_all = false) override;

    void SetEmotionCallback(EmotionCallback cb) { emotion_cb_ = std::move(cb); }
    void SetScenarioAudioCallback(ScenarioAudioCallback cb) { scenario_audio_cb_ = std::move(cb); }
    void SetScenarioAudioAssetCallback(ScenarioAudioAssetCallback cb) {
        scenario_audio_asset_cb_ = std::move(cb);
    }
    void SetTouchAudioCallback(TouchAudioCallback cb) { touch_audio_cb_ = std::move(cb); }
    void SetBlinkAudioCallback(BlinkAudioCallback cb) { blink_audio_cb_ = std::move(cb); }
    void SetSdStorage(DeskbotSdStorage* sd) { sd_storage_ = sd; }
    void SetAssetsAppliedCallback(std::function<void()> cb) { assets_applied_cb_ = std::move(cb); }
    void SetDeviceUiState(deskbot::DeviceUiState state);
    void SetGazeLead(float gaze_x, float gaze_y, bool active);
    void SetAudioRms(float rms);
    void SetMusicFrame(const deskbot::MusicFrame& frame, bool show_bpm_badge = true);
    void OnTouchInput(int32_t x, int32_t y, bool pressed);
    void TriggerBlink(deskbot::BlinkKind kind = deskbot::BlinkKind::kNormal);
    void ApplyEyeTheme(const deskbot::EyeThemeDef& theme);
    const char* GetEyeThemeName() const { return eyes_.GetEyeTheme().name; }

    bool PlayScenario(const char* name, uint32_t duration_ms = 0);
    bool PlayCustomScenario(const deskbot::ScenarioDef& def,
                            uint32_t duration_ms = 0,
                            uint8_t priority = 25);
    void SetExternalScenarioPicker(deskbot::IdleDirector::ExternalScenarioPickerFn picker,
                                   void* user_data = nullptr,
                                   uint8_t external_chance_pct = 50U);
    void StopScenario(bool smooth_return = true);
    bool ShowSdMedia(const char* rel_path, uint8_t placement = 1U, uint32_t duration_ms = 0U);
    bool ShowSdMedia(const char* rel_path,
                     MediaLayer layer,
                     uint8_t placement,
                     uint32_t duration_ms,
                     uint8_t opacity = LV_OPA_COVER);
    void HideSdMedia();
    void HideSdMedia(MediaLayer layer);
    void HideAllSdMedia();
    std::string ListSdMediaJson(const char* folder = "all") const {
        return sd_media_.ListMediaFilesJson(folder);
    }
    std::string SearchSdMediaJson(const char* query, const char* folder = "all") const {
        return sd_media_.SearchMediaJson(query, folder);
    }
    void SetWeather(deskbot::WeatherCondition cond, int8_t temp_c, bool show_now = false);
    void SetIdleAutoPlay(bool enabled);
    bool ConsumePendingMotion(float& pan_deg, float& tilt_deg, float& duration_ms, deskbot::EaseType& ease);

    DisplayPerfStats GetPerfStats() const;

    // Lock-free wake signal set by LVGL CST9217 touch events; consumed safely outside LVGL lock.
    bool ConsumeTouchWakeRequest() { return touch_wake_requested_.exchange(false, std::memory_order_acq_rel); }

    deskbot::EmotionId GetCurrentEmotion() const { return eyes_.GetEmotion(); }

private:
    static void EyesTimerCb(lv_timer_t* timer);
    static void TouchEventCb(lv_event_t* e);
    static void RenderPerfEventCb(lv_event_t* e);
    static void ScenarioMotionBridge(float pan_deg, float tilt_deg, float duration_ms,
                                     deskbot::EaseType ease, void* user_data);
    static void ScenarioAudioBridge(deskbot::SoundCueId cue,
                                    uint8_t volume_pct,
                                    int8_t pitch_semitones,
                                    bool is_idle_scenario,
                                    void* user_data);
    static void ScenarioAudioAssetBridge(deskbot::SoundCueId fallback_cue,
                                         const char* asset_path,
                                         uint8_t volume_pct,
                                         int8_t pitch_semitones,
                                         bool is_idle_scenario,
                                         void* user_data);
    static void ScenarioMediaBridge(const char* media_asset,
                                    uint8_t placement,
                                    bool active,
                                    void* user_data);
    static void ScenarioBgMediaBridge(const char* bg_media_asset,
                                      uint8_t opacity,
                                      bool active,
                                      void* user_data);
    static void BlinkBridge(deskbot::BlinkKind kind, void* user_data);

    deskbot::DeskbotEyes eyes_{};
    deskbot::ScenarioEngine scenarios_{};
    deskbot::IdleDirector idle_director_{};
    DeskbotSdStorage* sd_storage_ = nullptr;
    DeskbotSdMediaOverlay sd_media_{};
    std::function<void()> assets_applied_cb_{};
    lv_obj_t* eyes_layer_ = nullptr;
    lv_timer_t* eyes_timer_ = nullptr;
    EmotionCallback emotion_cb_{};
    ScenarioAudioCallback scenario_audio_cb_{};
    ScenarioAudioAssetCallback scenario_audio_asset_cb_{};
    TouchAudioCallback touch_audio_cb_{};
    BlinkAudioCallback blink_audio_cb_{};
    uint32_t last_eyes_tick_ms_ = 0;
    std::atomic<bool> touch_wake_requested_{false};
    std::atomic<float> pending_audio_rms_{0.0f};

    portMUX_TYPE motion_cmd_mux_ = portMUX_INITIALIZER_UNLOCKED;
    bool pending_motion_valid_ = false;
    float pending_pan_deg_ = 0.0f;
    float pending_tilt_deg_ = 0.0f;
    float pending_duration_ms_ = 400.0f;
    deskbot::EaseType pending_ease_ = deskbot::EaseType::kMinJerk;

    portMUX_TYPE music_mux_ = portMUX_INITIALIZER_UNLOCKED;
    deskbot::MusicFrame pending_music_frame_{};
    bool pending_music_show_badge_ = true;

    mutable portMUX_TYPE perf_mux_ = portMUX_INITIALIZER_UNLOCKED;
    DisplayPerfStats perf_stats_{};
    int64_t perf_win_start_us_ = 0;
    int64_t render_start_us_ = 0;
    int64_t flush_wait_start_us_ = 0;
    int64_t win_render_us_ = 0;
    int64_t win_render_max_us_ = 0;
    int64_t win_flush_wait_us_ = 0;
    int64_t win_tick_us_ = 0;
    uint32_t win_ticks_ = 0;
    uint32_t win_frames_ = 0;
    int64_t last_perf_log_us_ = 0;
};

} // namespace deskbot_fw
