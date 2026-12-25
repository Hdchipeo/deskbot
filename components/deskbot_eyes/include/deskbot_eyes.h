#pragma once

#include "deskbot_eye_pose_v2.h"
#include "deskbot_eye_sdf.h"
#include "deskbot_eyes_types.h"
#include <lvgl.h>
#include <cstdint>

namespace deskbot {

// Portable LVGL 9.5 Smooth-SDF Eye + Cubic Bezier Mouth renderer for 466x466 circular AMOLED.
// All LVGL widgets and RGB565 eye buffers are allocated once during Init(); Tick() does zero heap allocation.
class DeskbotEyes {
public:
    DeskbotEyes() = default;
    ~DeskbotEyes() = default;

    DeskbotEyes(const DeskbotEyes&) = delete;
    DeskbotEyes& operator=(const DeskbotEyes&) = delete;

    // Creates all LVGL objects inside `parent` (typically 466x466 screen).
    bool Init(lv_obj_t* parent, const EyesConfig& cfg = EyesConfig{});

    // High-level control inputs (safe to call while holding LVGL lock).
    void SetEmotion(EmotionId emotion);
    void SetEmotion(const char* emotion_name);
    static uint8_t GetEmotionVariantCount(EmotionId emotion);
    void SetEmotionVariant(EmotionId emotion, uint8_t variant);
    uint8_t GetEmotionVariant() const { return current_emotion_variant_; }
    EmotionId TriggerWakeExpression();
    void SetDeviceState(DeviceUiState state);

    // External gaze override (e.g., from touch drag, face tracking, or servo look-ahead).
    static size_t EyeMotionCount();
    static const char* EyeMotionName(size_t index);
    static uint32_t EyeMotionDurationMs(size_t index);
    bool PlayEyeMotion(const char* name);
    bool IsEyeMotionPlaying() const { return eye_motion_index_ >= 0; }
    void StopEyeMotion() { eye_motion_index_ = -1; }
    void SetGazeTarget(float gaze_x, float gaze_y, bool override_idle = true);
    void ClearGazeOverride();

    // P3 Graphics V2 bounded additive pose mixer (zero heap alloc, monotonic blend, live recovery).
    void SetPoseOverlayV2(const EyePoseOverlayV2& overlay, uint32_t blend_ms = 120U);
    void ClearPoseOverlayV2(uint32_t release_ms = 180U);
    float GetPoseOverlayV2Weight() const { return pose_v2_cur_w_; }
    const EyePoseOverlayV2& GetPoseOverlayV2() const { return pose_v2_target_; }
    // Smoothly shift eyes downward & glance upward toward Dynamic Island (0=idle, 1=compact/music, 2=notification).
    void SetDynamicIslandMode(uint8_t mode);
    void SetNotificationLookUp(bool active);

    // Audio RMS in [0.0, 1.0] for reactive listening / speaking bounce.
    void SetAudioRms(float rms);
    // Mouth-only audio activity in Idle; never changes user config or device/servo state.
    void SetSceneVoiceActive(bool active) { scene_voice_active_=active; }
    void SetSceneSparklesSuppressed(bool suppress) { scene_sparkles_suppressed_ = suppress; }
    // R12-B: suppresses sub-2px eye micro-jitter & quantizes eye coords to CO5300 2px grid while V2 prop plays.
    void SetV2SceneActive(bool active) { v2_scene_active_ = active; }

    // Music-reactive eye beat-thump & sing-along mouth bounce (active only in kIdle).
    void SetMusicReactive(bool active, float bass_pulse, float beat_phase,
                          float vocal_energy, float energy);

    // Touch point in display coordinates [0..465, 0..465] (CST9217).
    void OnTouch(int32_t x, int32_t y, bool pressed);

    // Force an immediate natural blink cycle (supports varied EMO blink styles).
    using BlinkCallback = void (*)(BlinkKind kind, void* user_data);
    void SetBlinkCallback(BlinkCallback cb, void* user_data = nullptr);
    void TriggerBlink(BlinkKind kind = BlinkKind::kNormal);

    // Hot-swappable Eye Theme / Skin (colors, corner rounding, scanline FX, blink audio).
    void ApplyEyeTheme(const EyeThemeDef& theme);
    const EyeThemeDef& GetEyeTheme() const { return eye_theme_; }

    // Kawaii vector mouth & anime cheek blush controls.
    void SetKawaiiFaceEnabled(bool enabled);
    bool IsKawaiiFaceEnabled() const { return cfg_.enable_kawaii_face; }
    void SetMouthOverride(KawaiiMouthType mouth, bool active);

    // IMU-driven visual variants (spiral dizzy, nauseous vomit) and real-time gravity drop/float.
    void TriggerImuEyeEffect(ImuEyeEffect fx, uint32_t duration_ms = 2800U);
    void ClearImuEyeEffect();
    ImuEyeEffect GetActiveImuEyeEffect() const { return imu_fx_; }
    void SetImuGravity(float ax_g, float ay_g, float az_g, bool falling);

    // Read-only anchors from the native face. Props adapt to the face, never vice versa.
    struct FaceLayout {
        float left_x = 155, right_x = 311, eye_y = 233;
        float left_width = 86, right_width = 86, left_height = 122, right_height = 122;
        float mouth_x = 233, mouth_y = 305;
    };
    const FaceLayout& GetFaceLayout() const { return face_layout_; }

    // Advance procedural animation state and apply updates to LVGL widgets.
    void Tick(uint32_t dt_ms);

    EmotionId GetEmotion() const { return current_emotion_; }
    DeviceUiState GetDeviceState() const { return device_state_; }
    const EyePose& GetCurrentPose() const { return current_pose_; }
    const EyesConfig& GetConfig() const { return cfg_; }
    void ConsumeSdfPerf(uint32_t& out_calls, uint64_t& out_total_us, uint32_t& out_max_us) {
        uint32_t hits = 0U, misses = 0U, inv_px = 0U, inv_cnt = 0U;
        ConsumeSdfPerf(out_calls, out_total_us, out_max_us, hits, misses, inv_px, inv_cnt);
    }
    void ConsumeSdfPerf(uint32_t& out_calls,
                        uint64_t& out_total_us,
                        uint32_t& out_max_us,
                        uint32_t& out_cache_hits,
                        uint32_t& out_cache_misses,
                        uint32_t& out_inv_px_sum,
                        uint32_t& out_inv_count) {
        out_calls = sdf_calls_;
        out_total_us = sdf_total_us_;
        out_max_us = sdf_max_us_;
        out_cache_hits = sdf_cache_hits_;
        out_cache_misses = sdf_cache_misses_;
        out_inv_px_sum = eye_inv_px_sum_;
        out_inv_count = eye_inv_count_;
        sdf_calls_ = 0U;
        sdf_total_us_ = 0U;
        sdf_max_us_ = 0U;
        sdf_cache_hits_ = 0U;
        sdf_cache_misses_ = 0U;
        eye_inv_px_sum_ = 0U;
        eye_inv_count_ = 0U;
    }
    uint32_t GetEyeInvPxAvg() const {
        return (eye_inv_count_ > 0U) ? (eye_inv_px_sum_ / eye_inv_count_) : 0U;
    }
    const EyeSdfCache& GetSdfCache() const { return sdf_cache_; }
    // Keep scene timing running underneath an opaque media panel without
    // invalidating the display on every eye animation frame.
    void SetCovered(bool covered) {
        if (root_ && lv_obj_has_flag(root_, LV_OBJ_FLAG_HIDDEN) != covered) {
            lv_obj_set_flag(root_, LV_OBJ_FLAG_HIDDEN, covered);
        }
    }
    lv_obj_t* GetBackgroundLayer() const { return bg_layer_; }
    lv_obj_t* GetForegroundLayer() const { return fg_layer_; }

private:
    struct SpringScalar {
        float value = 0.0f;
        float vel = 0.0f;
        void Reset(float v) { value = v; vel = 0.0f; }
        float Step(float target, float omega_n, float zeta, float dt_s);
    };

    struct AppliedEyeCache {
        bool valid = false;
        bool blush_visible = false;
        int32_t blush_x = 0;
        int32_t blush_y = 0;
        uint8_t blush_opa = 0;
    };

    static constexpr int32_t kEyeTileW = 32;
    static constexpr int32_t kEyeTileH = 16;
    static constexpr int32_t kEyeTileCols = (kEyeBufW + kEyeTileW - 1) / kEyeTileW; // 4
    static constexpr int32_t kEyeTileRows = (kEyeBufH + kEyeTileH - 1) / kEyeTileH; // 10
    static constexpr size_t kEyeTileCount = static_cast<size_t>(kEyeTileCols * kEyeTileRows); // 40

    struct SingleEyeWidgets {
        lv_image_dsc_t img_dsc{};
        alignas(4) uint16_t pixels[kEyeBufPixels]{};
        EyeSdfParams last_sdf{};
        int32_t vis_x0 = 0;
        int32_t vis_w = kEyeBufW;
        int32_t vis_y0 = 0;
        int32_t vis_h = kEyeBufH;
        int32_t draw_x = 0;
        int32_t draw_y = 0;
        int32_t prev_x1 = 466, prev_y1 = 466, prev_x2 = -1, prev_y2 = -1;
        uint32_t tile_hash[kEyeTileCount]{};
        bool tile_hash_valid = false;
        bool sdf_valid = false;
        bool pixels_dirty = false;

        lv_obj_t* blush = nullptr;      // Soft cheek blush ellipse
        lv_obj_t* tear = nullptr;       // Animated falling teardrop (crying)
        lv_obj_t* sparkle_h = nullptr;  // Horizontal bar of twinkle star / heart sparkle
        lv_obj_t* sparkle_v = nullptr;  // Vertical bar of twinkle star / heart sparkle
        AppliedEyeCache cache{};
    };

    static EyePose GetPresetPose(EmotionId emotion, uint8_t variant = 0U);
    void ApplyThemeToPose(EyePose& pose, EmotionId emotion) const;
    void ResetSprings(const EyePose& pose);
    void CreateEyeBlush(lv_obj_t* parent, SingleEyeWidgets& eye);
    void CreateEyeAccents(lv_obj_t* parent, SingleEyeWidgets& eye);
    static void DrawEyesCb(lv_event_t* event);
    void RenderEyesToLayer(lv_layer_t* layer) const;
    EyeSdfParams BuildEyeSdfParams(float width_px,
                                   float height_px,
                                   float top_radius_px,
                                   float bot_radius_px,
                                   float upper_lid_ratio,
                                   float lower_lid_ratio,
                                   float brow_angle_deg,
                                   uint32_t eye_color_hex,
                                   bool is_right_eye,
                                   float cool_sheen_phase,
                                   bool spiral_active,
                                   float spiral_phase) const;
    void ApplyEyePositionAndBlush(SingleEyeWidgets& eye,
                                  int32_t cx,
                                  int32_t cy,
                                  int32_t w,
                                  int32_t h,
                                  uint8_t blush_opa);
    void UpdateAccents(int32_t left_cx, int32_t right_cx, int32_t eye_cy, float dt_s);
    KawaiiMouthType DefaultMouthForEmotion(EmotionId emotion, uint8_t variant = 0U) const;
    void UpdateKawaiiFace(int32_t left_cx, int32_t right_cx, int32_t eye_cy,
                          uint32_t eye_color_hex, uint8_t blush_opa);
    uint32_t NextRand();

    EyesConfig cfg_{};
    FaceLayout face_layout_{};
    bool initialized_ = false;

    lv_obj_t* root_ = nullptr;
    lv_obj_t* bg_layer_ = nullptr;
    lv_obj_t* eyes_canvas_ = nullptr;
    lv_obj_t* fg_layer_ = nullptr;
    lv_obj_t* cool_bridge_ = nullptr;    // Sunglasses bridge for kCool
    lv_obj_t* sweat_drop_ = nullptr;     // Temple sweat drop for kEmbarrassed
    lv_obj_t* sleep_zzz_ = nullptr;      // Floating "z Z" for kSleepy
    lv_obj_t* mouth_line_ = nullptr;     // Cubic Bezier vector mouth line
    lv_obj_t* mouth_ring_ = nullptr;     // Kawaii 'o' / open laugh D-mouth shape
    lv_obj_t* mouth_tongue_ = nullptr;   // Warm pink tongue inside D-laugh mouth
    lv_obj_t* mouth_top_mask_ = nullptr; // Clean flat upper-lip clip mask for D-laugh
    lv_obj_t* vomit_drops_[3]{};         // Pre-allocated animated green droplets for kVomitStream
    lv_obj_t* left_blush_lines_[3]{};    // Anime '///' slanted cheek blush
    lv_obj_t* right_blush_lines_[3]{};
    lv_point_precise_t mouth_pts_[25]{};
    lv_point_precise_t blush_stroke_pts_[2] = {{2, 16}, {10, 2}}; // Local 10x16 stroke (zero full-screen bbox)
    KawaiiMouthType mouth_override_ = KawaiiMouthType::kNone;
    bool mouth_override_active_ = false;

    struct KawaiiFaceCache {
        bool valid = false;
        bool enabled = true;
        KawaiiMouthType mtype = KawaiiMouthType::kNone;
        KawaiiMouthType cached_visible_mode = KawaiiMouthType::kNone;
        KawaiiMouthType cached_mouth_shape = KawaiiMouthType::kNone;
        int32_t cached_mouth_speak_drop = -1;
        int32_t left_cx = 0;
        int32_t right_cx = 0;
        int32_t eye_cy = 0;
        int32_t speak_drop = 0;
        uint32_t eye_color_hex = 0xFFFFFFFFU;
        uint32_t cached_mouth_color_hex = 0xFFFFFFFFU;
        uint8_t blush_opa = 0;
        bool cached_blush_vis = false;
        uint8_t cached_blush_lines_opa = 255U;
    };
    KawaiiFaceCache kawaii_cache_{};
    bool right_uses_left_mirror_ = false;

    struct AccentCache {
        bool valid = false;
        bool tears_vis = false;
        bool sparkles_vis = false;
        uint32_t sparkle_color_hex = 0xFFFFFFFFU;
        int32_t sp_lx = 0;
        int32_t sp_ly = 0;
        int32_t sp_len1 = 0;
        int32_t sp_rx = 0;
        int32_t sp_ry = 0;
        int32_t sp_len2 = 0;
        bool bridge_vis = false;
        int32_t bridge_x = 0;
        int32_t bridge_y = 0;
        int32_t bridge_w = 0;
        bool sweat_vis = false;
        bool zzz_vis = false;
    };
    AccentCache accent_cache_{};

    SingleEyeWidgets left_eye_{};
    SingleEyeWidgets right_eye_{};

    EmotionId current_emotion_ = EmotionId::kNeutral;
    uint8_t current_emotion_variant_ = 0U;
    uint8_t last_variant_per_emotion_[static_cast<size_t>(EmotionId::kCount)]{};
    uint8_t wake_cycle_index_ = 0U;
    DeviceUiState device_state_ = DeviceUiState::kIdle;

    EyePose target_pose_{};
    EyePose current_pose_{};

    SpringScalar sp_left_w_{};
    SpringScalar sp_left_h_{};
    SpringScalar sp_right_w_{};
    SpringScalar sp_right_h_{};
    SpringScalar sp_radius_{};
    SpringScalar sp_bot_radius_{};
    SpringScalar sp_spacing_{};
    SpringScalar sp_left_upper_{};
    SpringScalar sp_right_upper_{};
    SpringScalar sp_left_lower_{};
    SpringScalar sp_right_lower_{};
    SpringScalar sp_left_brow_{};
    SpringScalar sp_right_brow_{};
    SpringScalar sp_gaze_x_{};
    SpringScalar sp_gaze_y_{};
    SpringScalar sp_blush_{};
    SpringScalar sp_grav_x_{};
    SpringScalar sp_grav_y_{};
    SpringScalar sp_grav_tilt_y_{};
    SpringScalar sp_notify_y_{};
    SpringScalar sp_notify_scale_{};
    uint8_t island_mode_ = 0U;

    ImuEyeEffect imu_fx_ = ImuEyeEffect::kNone;
    float imu_fx_timer_s_ = 0.0f;
    bool  imu_grav_active_ = false;
    float imu_grav_ax_ = 0.0f;
    float imu_grav_ay_ = 0.0f;
    float imu_grav_az_ = 1.0f;
    bool  imu_falling_ = false;

    float cur_color_r_ = 53.0f;
    float cur_color_g_ = 220.0f;
    float cur_color_b_ = 255.0f;

    int eye_motion_index_ = -1;
    uint32_t eye_motion_ms_ = 0;

    float anim_time_s_ = 0.0f;
    float audio_rms_ = 0.0f;
    bool scene_voice_active_ = false;
    bool scene_sparkles_suppressed_ = false;
    bool v2_scene_active_ = false;
    float smooth_audio_rms_ = 0.0f;
    bool  music_reactive_active_ = false;
    float music_bass_pulse_ = 0.0f;
    float music_beat_phase_ = 0.0f;
    float music_vocal_energy_ = 0.0f;
    float music_energy_ = 0.0f;

    // Blink state machine
    float blink_timer_s_ = 6.0f;
    float blink_phase_ = -1.0f;
    float blink_duration_s_ = 0.19f;
    float blink_max_close_ = 1.0f;
    BlinkKind active_blink_kind_ = BlinkKind::kNormal;
    bool double_blink_pending_ = false;
    BlinkCallback blink_cb_ = nullptr;
    void* blink_cb_user_data_ = nullptr;

    EyeThemeDef eye_theme_{};

    // Idle micro-saccade & gaze override
    float saccade_timer_s_ = 1.6f;
    float idle_gaze_x_ = 0.0f;
    float idle_gaze_y_ = 0.0f;
    bool gaze_override_ = false;
    float override_gaze_x_ = 0.0f;
    float override_gaze_y_ = 0.0f;

    // Touch reaction state (distinguishes head-pet vs eye-poke)
    bool touch_active_ = false;
    int32_t last_touch_x_ = 233;
    float touch_react_timer_s_ = 0.0f;
    float touch_happy_boost_ = 0.0f;
    float touch_wince_boost_ = 0.0f;

    uint32_t rng_state_ = 0x2468ACE1U;

    // P3 bounded additive pose overlay state (zero heap alloc, monotonic blend)
    EyePoseOverlayV2 pose_v2_target_{};
    EyePoseOverlayV2 pose_v2_cur_{};
    float pose_v2_cur_w_ = 0.0f;
    float pose_v2_tgt_w_ = 0.0f;
    float pose_v2_blend_s_ = 0.12f;

    EyeSdfCache sdf_cache_{};
    uint32_t sdf_calls_ = 0U;
    uint64_t sdf_total_us_ = 0U;
    uint32_t sdf_max_us_ = 0U;
    uint32_t sdf_cache_hits_ = 0U;
    uint32_t sdf_cache_misses_ = 0U;
    uint32_t eye_inv_px_sum_ = 0U;
    uint32_t eye_inv_count_ = 0U;
};

} // namespace deskbot
