#pragma once

#include "deskbot_audio_types.h"
#include "deskbot_eyes.h"
#include "deskbot_graphics_v2_compositor.h"
#include "deskbot_idle_director.h"
#include "deskbot_imu_monitor_ui.h"
#include "deskbot_music_types.h"
#include "deskbot_phone_ui.h"
#include "deskbot_quick_drawer.h"
#include "deskbot_r12_bench.h"
#include "deskbot_scenario_engine.h"
#include "deskbot_sd_media.h"
#include "deskbot_sd_storage.h"
#include "deskbot_subtitle.h"
#include "deskbot_touch_gesture.h"
#include "deskbot_wifi_ui.h"
#include "display/lcd_display.h"

#include <atomic>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <functional>
#include <lvgl.h>
#include <string>

namespace deskbot_fw {

struct DisplayPerfStats {
    float fps = 0.0f;
    float eye_fps = 0.0f;
    float tick_avg_ms = 0.0f;
    float v2_tick_avg_ms = 0.0f;
    float eyes_tick_avg_ms = 0.0f;
    float render_avg_ms = 0.0f;
    float render_p95_ms = 0.0f;
    float render_p99_ms = 0.0f;
    float render_max_ms = 0.0f;
    float flush_wait_avg_ms = 0.0f;
    float flush_wait_p95_ms = 0.0f;
    float flushes_per_frame = 0.0f;
    float sdf_avg_ms = 0.0f;
    float sdf_max_ms = 0.0f;
    uint32_t sdf_calls_per_s = 0U;
    uint32_t sdf_hits = 0U;
    uint32_t sdf_misses = 0U;
    uint32_t eye_inv_px_avg = 0U;
    uint32_t inv_px_per_frame = 0;
    uint32_t dma_bytes_per_frame = 0;
    uint32_t frames_in_window = 0;
    bool double_buffered = false;
    uint16_t buf_lines = 0;
    uint32_t trace_comp_flush_avg_us = 0U;
    uint32_t trace_comp_flush_p95_us = 0U;
    uint32_t trace_dma_done_avg_us = 0U;
    uint32_t trace_dma_done_p95_us = 0U;
    uint32_t eye_sdf_deferred = 0U;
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
    using ScenarioVoiceCallback = std::function<bool(const deskbot::VoiceCommand&)>;
    void SetScenarioVoiceCallback(ScenarioVoiceCallback cb) { scenario_voice_cb_=std::move(cb); }
    using TouchAudioCallback = std::function<void(int32_t, int32_t, bool, int32_t)>;
    using BlinkAudioCallback = std::function<void(deskbot::BlinkKind)>;
    using TranslateRequestCallback = std::function<void(uint32_t, const std::string&)>;
    using TopSwipeCallback = std::function<void()>;
    using OverlayStateCallback = std::function<void(bool)>;
    using TouchGestureCallback = std::function<void(const deskbot::TouchGestureEvent&)>;
    using BoolQueryCallback = std::function<bool()>;
    using EyeThemeChangedCallback = std::function<void(const deskbot::EyeThemeDef&)>;
    using TranscriptCallback = std::function<void(const char* role, const char* text)>;

    DeskbotLcdDisplay(esp_lcd_panel_io_handle_t io_handle,
                      esp_lcd_panel_handle_t panel_handle,
                      int width,
                      int height,
                      int offset_x,
                      int offset_y,
                      uint16_t display_deg);
    void SetRotationLocked(uint16_t display_deg);
    ~DeskbotLcdDisplay() override;

    static void Co5300RounderEventCb(lv_event_t* e);

    void SetupUI() override;
    void FinishBootGreeting();
    void ShowSystemNotice(const char* title, const char* body, int duration_ms = 3000);
    void SetTheme(Theme* theme) override;
    bool SetEmotion(const char* emotion) override;
    void SetEmotionVisualOnly(const char* emotion);
    deskbot::EmotionId TriggerWakeExpression();
    void SetChatMessage(const char* role, const char* content) override;
    void SetActivationCode(const char* code) override;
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
    void SetTranslateRequestCallback(TranslateRequestCallback cb) { translate_req_cb_ = std::move(cb); }
    void SetTopSwipeCallback(TopSwipeCallback cb) { top_swipe_cb_ = std::move(cb); }
    void SetOverlayStateCallback(OverlayStateCallback cb) { overlay_state_cb_ = std::move(cb); }
    void SetTouchGestureCallback(TouchGestureCallback cb) { touch_gesture_cb_ = std::move(cb); }
    void SetJukeboxActiveQuery(BoolQueryCallback cb) { jukebox_active_query_ = std::move(cb); }
    void SetEyeThemeChangedCallback(EyeThemeChangedCallback cb) { eye_theme_changed_cb_ = std::move(cb); }
    void SetTranscriptCallback(TranscriptCallback cb) { transcript_cb_ = std::move(cb); }
    bool StopActiveScenarioOrMedia();
    void SetSdStorage(DeskbotSdStorage* sd) { sd_storage_ = sd; }
    void SetAssetsAppliedCallback(std::function<void()> cb) { assets_applied_cb_ = std::move(cb); }
    void SetDeviceUiState(deskbot::DeviceUiState state);
    void SetVoiceMicActive(bool active) {
        pending_voice_mic_active_.store(active, std::memory_order_release);
    }
    void SetOtaProgress(OtaUiPhase phase, uint8_t progress) {
        pending_ota_ui_.store(PackOtaUi(phase,progress),std::memory_order_release);
    }
    void SetGazeLead(float gaze_x, float gaze_y, bool active);
    void SetAudioRms(float rms);
    void SetSceneVoiceActive(bool active) { pending_scene_voice_active_.store(active); }
    void SetImuGravity(float ax_g, float ay_g, float az_g, bool falling);
    void TriggerImuEyeEffect(deskbot::ImuEyeEffect fx, uint32_t duration_ms = 2800U);

    struct ImuDisplayReaction {
        bool stop_scenario = false;
        const char* emotion_name = nullptr;
        deskbot::ImuEyeEffect eye_effect = deskbot::ImuEyeEffect::kNone;
        uint32_t eye_effect_ms = 0U;
        char subtitle[48]{};
        uint32_t subtitle_ms = 0U;
    };
    void PostImuReactionDisplay(const ImuDisplayReaction& req);
    void SetMusicFrame(const deskbot::MusicFrame& frame, bool show_bpm_badge = true);
    void OnTouchInput(int32_t x, int32_t y, bool pressed);
    void TriggerBlink(deskbot::BlinkKind kind = deskbot::BlinkKind::kNormal);
    void ApplyEyeTheme(const deskbot::EyeThemeDef& theme);
    deskbot::EyeThemeDef GetEyeTheme();
    std::string GetEyeThemeName() const;

    bool PlayEyeMotion(const char* name);
    bool PlayScenario(const char* name, uint32_t duration_ms = 0);
    bool PlayCustomScenario(const deskbot::ScenarioDef& def,
                            uint32_t duration_ms = 0,
                            uint8_t priority = 25);

    // P3/P4 Graphics V2 runtime controls (default OFF; zero PSRAM stream pools when OFF).
    void SetGraphicsV2Enabled(bool enabled, bool persist = true);
    bool IsGraphicsV2Enabled();
    bool IsGraphicsV2Active() const { return v2_scene_active_.load(std::memory_order_acquire); }
    void SetGraphicsV2FpsCap(uint8_t fps_cap);
    uint8_t GetGraphicsV2FpsCap();
    void SetGraphicsV2WorkerPriority(uint8_t prio);
    void SetGraphicsV2RingSlots(uint8_t slots);
    void SetGraphicsV2DirtyRect(bool enabled);
    void SetGraphicsV2EyeFpsCap(uint8_t fps_cap);
    void SetGraphicsV2IoUnbuffered(bool unbuffered);
    bool PlayGraphicsV2Scene(const char* scene_name, bool loop = false);
    bool PlayGraphicsV2SceneSteady(const char* scene_name);
    void StopGraphicsV2Scene(const char* reason = "stop");
    void ReloadGraphicsV2Pack();
    void SetGraphicsV2PackRoot(const char* abs_root);
    void SetGraphicsV2CueSink(deskbot::IV2CueSink* sink);
    std::string GraphicsV2StatusJson(uint32_t music_drops = 0U, uint32_t ota_defers = 0U);
    deskbot::NgaPairedStreamer::DiagInfo GetGraphicsV2DiagInfo();
    deskbot::GraphicsV2Compositor::SteadySummary GetGraphicsV2SteadySummary();
    deskbot::StreamerPerfStats GetGraphicsV2L2Stats();
    void ResetGraphicsV2Diag();
    // Async R12-A microbenchmark (dedicated Core-0 worker + 100ms supervisor; only while V2 is OFF).
    std::string StartR12TileDmaMicrobench();
    std::string GetR12TileDmaMicrobenchStatus();
    std::string CancelR12TileDmaMicrobench();
    bool IsR12PanelBlocked() const {
        return r12_bench_active_.load(std::memory_order_acquire) || r12_ctrl_.IsPanelBlocked();
    }
    void SetAutoplaySeed(uint32_t seed);
    void UpdateAutoplayEnvironment(int8_t local_hour, bool charging);
    std::string AutoplayStatusJson();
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
    void SetWeather(deskbot::WeatherCondition cond, int8_t temp_c, bool show_now = false, bool fresh = true);
    void SetIdleAutoPlay(bool enabled);
    bool ApplySubtitleConfig(const SubtitleConfigNvs& cfg, bool persist_nvs = true);
    bool ResetSubtitleConfig(bool persist_nvs = true);
    SubtitleConfigNvs GetSubtitleConfig();
    bool IsSubtitleEnabledLocked() const { return subtitle_.GetConfig().enabled != 0U; }
    void SetSubtitleEnabledLocked(bool enabled);
    std::string BuildSubtitleConfigJson(const std::string& sd_fonts_json);
    void PreviewSubtitle(const char* text, uint32_t duration_ms = 5000U);
    void ApplyTranslatedSubtitle(uint32_t req_id, const std::string& translated);
    std::string ScenarioPlaybackJson();
    std::string ActiveScenarioName();
    bool ConsumeSceneReference(deskbot::SceneServoReference& ref);
    void UpdateServoPose(float pan,float tilt,float pan_velocity,float tilt_velocity);
    bool ConsumePendingMotion(float& pan_deg, float& tilt_deg, float& duration_ms, deskbot::EaseType& ease);

    DisplayPerfStats GetPerfStats() const;
    void ResetPerfWindowLocked();
    std::string GetGraphicsV2LastError();

    // Lock-free wake signal set by LVGL CST9217 touch events; consumed safely outside LVGL lock.
    bool ConsumeTouchWakeRequest() { return touch_wake_requested_.exchange(false, std::memory_order_acq_rel); }

    deskbot::EmotionId GetCurrentEmotion() const { return eyes_.GetEmotion(); }

    void OpenQuickDrawer(const deskbot::QuickDrawerState& state,
                         const deskbot::IQuickDrawerCallbacks& callbacks,
                         bool already_locked = false);
    void CloseQuickDrawer(bool already_locked = false);
    bool IsQuickDrawerOpen() const;

    void OpenWifiConfigUi(deskbot::IWifiConfigBackend* backend,
                          deskbot::DeskbotWifiUi::ClosedCallback on_closed = nullptr,
                          bool already_locked = false);
    void CloseWifiConfigUi(bool already_locked = false);
    bool IsWifiConfigUiOpen() const;

    void OpenImuMonitorUi(const deskbot::IImuMonitorCallbacks& callbacks, bool already_locked = false);
    void CloseImuMonitorUi(bool already_locked = false);
    bool IsImuMonitorOpen() const { return imu_monitor_open_.load(std::memory_order_acquire); }

    void PushPhoneNotification(const PhoneNotificationMsg& msg);
    void UpdatePhoneMedia(const PhoneMediaState& state, uint16_t* cover = nullptr);
    void HideLocalPhoneMedia();
    bool IsLocalMediaLocked() const { return phone_ui_.IsLocalMedia(); }
    void ShowAlertIsland(const IslandAlertState& state);
    void UpdateAlertIslandTime(const char* time_text, const char* pill_text = nullptr);
    void ClearAlertIsland();
    void SetAlertActionCallback(DeskbotPhoneUi::AlertActionCallback cb);
    bool UpdateLyrics(uint32_t generation, Lyrics* lyrics, uint16_t* pixels, bool automatic = false);
    void SetLyricsEnabled(bool enabled);
    int TakeLyricsChoice() { return pending_lyrics_.exchange(-1); }
    PhoneMediaState ReadMusic(bool& enabled, uint32_t& generation, unsigned* missing = nullptr);
    bool UsesAmsLocked() const { return phone_ui_.CurrentTrack().ams; }
    void SetPhoneMediaControlCallback(DeskbotPhoneUi::MediaControlCallback cb);
    DynamicIslandConfig GetIslandConfig();
    bool ApplyIslandConfig(const DynamicIslandConfig& cfg, bool save_nvs = true);
    std::string BuildIslandConfigJson();

    void ShowPairingLoading(const char* device_id,
                            DeskbotPhoneUi::PairingActionCallback refresh_cb = nullptr,
                            DeskbotPhoneUi::PairingActionCallback close_cb = nullptr,
                            bool already_locked = false);
    void ShowPairingCode(const char* code,
                         const char* device_id,
                         DeskbotPhoneUi::PairingActionCallback refresh_cb = nullptr,
                         DeskbotPhoneUi::PairingActionCallback close_cb = nullptr,
                         bool already_locked = false);
    void ShowPairingError(const char* err_msg, bool already_locked = false);
    void HidePairing(bool already_locked = false);
    bool IsPairingVisible() const;

    bool IsOverlayActive() const { return overlay_active_.load(std::memory_order_acquire); }

private:
    void EnsureUiFontsLoaded();
    void FreeUiFonts();
    bool LoadUiCbinFont(const char* asset_name, lv_font_t*& out_font, uint8_t*& out_buf) const;
    void SyncOverlayActiveLocked();
    void HandleTouchGestureLocked(const deskbot::TouchGestureEvent& ev);
    void CycleEyeThemeLocked();
    static void EyesTimerCb(lv_timer_t* timer);
    static void V2TimerCb(lv_timer_t* timer);
    static void TouchEventCb(lv_event_t* e);
    static void RenderPerfEventCb(lv_event_t* e);
    static bool PanelIoColorTransDoneCb(esp_lcd_panel_io_handle_t io,
                                        esp_lcd_panel_io_event_data_t* edata,
                                        void* user_ctx);
    static void SceneReferenceBridge(const deskbot::SceneServoReference&,void*);
    static void ScenePoseBridge(float&,float&,float&,float&,void*);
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
    static bool ScenarioVoiceBridge(const deskbot::VoiceCommand&, void*);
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
    deskbot::GraphicsV2Runtime graphics_v2_{};
    deskbot::ScenarioDef library_load_tmp_{};
    deskbot::ScenarioEngine scenarios_{};
    deskbot::IdleDirector idle_director_{};
    DeskbotSdStorage* sd_storage_ = nullptr;
    DeskbotSdMediaOverlay sd_media_{};
    DeskbotSubtitleOverlay subtitle_{};
    DeskbotPhoneUi phone_ui_{};
    std::atomic<bool> pending_voice_mic_active_{false};
    std::atomic<uint32_t> pending_ota_ui_{0};
    std::atomic<uint32_t> pending_activation_code_{0};
    std::atomic<int> pending_lyrics_{-1};
    lv_font_t* lyrics_font_ = nullptr;
    uint8_t* lyrics_font_buf_ = nullptr;
    DeskbotPhoneUi::MediaControlCallback phone_media_cb_{};
    DeskbotPhoneUi::AlertActionCallback alert_action_cb_{};
    TranscriptCallback transcript_cb_{};
    std::function<void()> assets_applied_cb_{};
    TranslateRequestCallback translate_req_cb_{};
    std::atomic<uint32_t> subtitle_req_id_{0U};
    lv_obj_t* eyes_layer_ = nullptr;
    lv_obj_t* boot_greeting_ = nullptr;
    lv_timer_t* eyes_timer_ = nullptr;
    lv_timer_t* v2_timer_ = nullptr;
    EmotionCallback emotion_cb_{};
    ScenarioAudioCallback scenario_audio_cb_{};
    ScenarioAudioAssetCallback scenario_audio_asset_cb_{};
    ScenarioVoiceCallback scenario_voice_cb_{};
    TouchAudioCallback touch_audio_cb_{};
    BlinkAudioCallback blink_audio_cb_{};
    uint32_t last_eyes_tick_ms_ = 0;
    std::atomic<bool> touch_wake_requested_{false};
    std::atomic<float> pending_audio_rms_{0.0f};
    std::atomic<bool> pending_scene_voice_active_{false};
    std::atomic<bool> imu_grav_valid_{false};
    std::atomic<float> imu_grav_ax_{0.0f};
    std::atomic<float> imu_grav_ay_{0.0f};
    std::atomic<float> imu_grav_az_{1.0f};
    std::atomic<bool> imu_grav_falling_{false};
    std::atomic<bool> overlay_active_{false};

    deskbot::DeskbotQuickDrawer quick_drawer_{};
    deskbot::DeskbotWifiUi wifi_ui_{};
    deskbot::DeskbotImuMonitorUi imu_monitor_{};
    deskbot::DeskbotTouchGesture touch_gesture_{};
    TopSwipeCallback top_swipe_cb_{};
    OverlayStateCallback overlay_state_cb_{};
    TouchGestureCallback touch_gesture_cb_{};
    BoolQueryCallback jukebox_active_query_{};
    EyeThemeChangedCallback eye_theme_changed_cb_{};
    bool top_swipe_armed_ = false;
    int32_t top_swipe_start_x_ = 0;
    int32_t top_swipe_start_y_ = 0;
    bool transitioning_overlay_ = false;
    std::atomic<bool> imu_monitor_open_{false};
    std::atomic<bool> v2_scene_active_{false};

    lv_font_t* ui_font_16_ = nullptr;
    uint8_t* ui_font_16_buf_ = nullptr;
    lv_font_t* ui_font_20_ = nullptr;
    uint8_t* ui_font_20_buf_ = nullptr;
    const lv_font_t* ui_fallback_font_ = nullptr;

    portMUX_TYPE motion_cmd_mux_ = portMUX_INITIALIZER_UNLOCKED;
    deskbot::SceneServoReference pending_scene_ref_{};
    bool pending_scene_valid_ = false;
    float servo_pose_pan_=0,servo_pose_tilt_=0,servo_pose_pan_vel_=0,servo_pose_tilt_vel_=0;
    bool pending_motion_valid_ = false;
    float pending_pan_deg_ = 0.0f;
    float pending_tilt_deg_ = 0.0f;
    float pending_duration_ms_ = 400.0f;
    deskbot::EaseType pending_ease_ = deskbot::EaseType::kMinJerk;
    bool pending_gaze_dirty_ = false;
    bool pending_gaze_active_ = false;
    float pending_gaze_x_ = 0.0f;
    float pending_gaze_y_ = 0.0f;

    portMUX_TYPE imu_display_mux_ = portMUX_INITIALIZER_UNLOCKED;
    ImuDisplayReaction pending_imu_display_{};
    bool pending_imu_display_valid_ = false;

    portMUX_TYPE music_mux_ = portMUX_INITIALIZER_UNLOCKED;
    deskbot::MusicFrame pending_music_frame_{};
    bool pending_music_show_badge_ = true;

    mutable portMUX_TYPE perf_mux_ = portMUX_INITIALIZER_UNLOCKED;
    char cached_eye_theme_name_[24] = "emo_classic";
    void CacheEyeThemeName(const char* name);
    DisplayPerfStats perf_stats_{};
    int64_t perf_win_start_us_ = 0;
    int64_t render_start_us_ = 0;
    int64_t flush_wait_start_us_ = 0;
    int64_t win_render_us_ = 0;
    int64_t win_render_max_us_ = 0;
    int64_t win_flush_wait_us_ = 0;
    int64_t win_tick_us_ = 0;
    int64_t win_v2_tick_us_ = 0;
    int64_t win_eyes_tick_us_ = 0;
    uint64_t win_inv_px_ = 0;
    uint32_t render_samples_us_[64]{};
    uint32_t flush_samples_us_[64]{};
    uint8_t render_sample_head_ = 0;
    uint8_t render_sample_count_ = 0;
    uint8_t flush_sample_head_ = 0;
    uint8_t flush_sample_count_ = 0;
    uint32_t win_ticks_ = 0;
    uint32_t win_frames_ = 0;
    uint32_t win_flushes_ = 0;
    uint32_t win_sdf_calls_ = 0;
    uint64_t win_sdf_us_ = 0;
    uint32_t win_sdf_max_us_ = 0;
    uint32_t win_sdf_hits_ = 0;
    uint32_t win_sdf_misses_ = 0;
    uint32_t win_eye_inv_px_ = 0;
    uint32_t win_eye_inv_cnt_ = 0;
    uint32_t win_eye_ticks_ = 0;
    uint32_t eyes_accum_dt_ms_ = 0;
    uint8_t  v2_eye_fps_cap_ = 12U; // U3.4 v6: default 12 Hz during active V2 (60 Hz when V2 OFF; tunable 12|16|20|25|30|60)
    uint32_t v2_refr_period_ms_ = 16U; // U3.4 v6: coalesce LVGL refr to 66 ms (~15 Hz) during active V2 (16 ms when inactive)
    int64_t  v2_pending_acq_us_ = 0;
    int64_t  v2_pending_flush_start_us_ = 0;
    uint32_t v2_last_present_ms_ = 0;
    uint64_t win_v2_cf_us_ = 0;
    uint32_t win_v2_cf_cnt_ = 0;
    uint64_t win_v2_dma_us_ = 0;
    uint32_t win_v2_dma_cnt_ = 0;
    uint32_t v2_cf_samples_us_[64]{};
    uint32_t v2_dma_samples_us_[64]{};
    uint8_t  v2_cf_head_ = 0;
    uint8_t  v2_cf_cnt_ = 0;
    uint8_t  v2_dma_head_ = 0;
    uint8_t  v2_dma_cnt_ = 0;
    uint32_t win_eye_sdf_deferred_ = 0;
    int64_t last_perf_log_us_ = 0;

    StaticSemaphore_t r12_done_sem_buf_{};
    SemaphoreHandle_t r12_done_sem_ = nullptr;
    std::atomic<bool> r12_bench_active_{false};
    std::atomic<uint32_t> r12_trans_done_seq_{0U};
    deskbot_fw::R12BenchController r12_ctrl_{};
    TaskHandle_t r12_worker_task_ = nullptr;
    bool r12_worker_stack_psram_ = false;
    esp_timer_handle_t r12_sup_timer_ = nullptr;
    lv_timer_t* r12_paused_refr_timer_ = nullptr;
    void ReapFinishedR12WorkerIfSafe();
    static void R12SupervisorTimerCb(void* arg);
    static void R12WorkerTaskEntry(void* arg);
};

} // namespace deskbot_fw
