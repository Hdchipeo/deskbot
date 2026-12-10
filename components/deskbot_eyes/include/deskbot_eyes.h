#pragma once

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
    void SetDeviceState(DeviceUiState state);

    // External gaze override (e.g., from touch drag, face tracking, or servo look-ahead).
    void SetGazeTarget(float gaze_x, float gaze_y, bool override_idle = true);
    void ClearGazeOverride();

    // Audio RMS in [0.0, 1.0] for reactive listening / speaking bounce.
    void SetAudioRms(float rms);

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

    // Advance procedural animation state and apply updates to LVGL widgets.
    void Tick(uint32_t dt_ms);

    EmotionId GetEmotion() const { return current_emotion_; }
    DeviceUiState GetDeviceState() const { return device_state_; }
    const EyePose& GetCurrentPose() const { return current_pose_; }
    const EyesConfig& GetConfig() const { return cfg_; }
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
        int32_t img_x = -9999;
        int32_t img_y = -9999;
        int32_t blush_x = 0;
        int32_t blush_y = 0;
        uint8_t blush_opa = 0;
    };

    struct SingleEyeWidgets {
        lv_obj_t* eye_img = nullptr;    // Single 1:1 RGB565 Smooth-SDF canvas (zero rotation layers)
        lv_image_dsc_t img_dsc{};
        alignas(4) uint16_t pixels[kEyeBufPixels]{};
        EyeSdfParams last_sdf{};
        int32_t vis_y0 = 0;
        int32_t vis_h = kEyeBufH;
        bool sdf_valid = false;

        lv_obj_t* blush = nullptr;      // Soft cheek blush ellipse
        lv_obj_t* tear = nullptr;       // Animated falling teardrop (crying)
        lv_obj_t* sparkle_h = nullptr;  // Horizontal bar of twinkle star / heart sparkle
        lv_obj_t* sparkle_v = nullptr;  // Vertical bar of twinkle star / heart sparkle
        AppliedEyeCache cache{};
    };

    static EyePose GetPresetPose(EmotionId emotion);
    void ApplyThemeToPose(EyePose& pose, EmotionId emotion) const;
    void ResetSprings(const EyePose& pose);
    void CreateEyeWidgets(lv_obj_t* parent, SingleEyeWidgets& eye);
    EyeSdfParams BuildEyeSdfParams(float width_px,
                                   float height_px,
                                   float top_radius_px,
                                   float bot_radius_px,
                                   float upper_lid_ratio,
                                   float lower_lid_ratio,
                                   float brow_angle_deg,
                                   uint32_t eye_color_hex,
                                   bool is_right_eye,
                                   float cool_sheen_phase) const;
    void ApplyEyePositionAndBlush(SingleEyeWidgets& eye,
                                  int32_t cx,
                                  int32_t cy,
                                  int32_t w,
                                  int32_t h,
                                  uint8_t blush_opa);
    void UpdateAccents(int32_t left_cx, int32_t right_cx, int32_t eye_cy, float dt_s);
    KawaiiMouthType DefaultMouthForEmotion(EmotionId emotion) const;
    void UpdateKawaiiFace(int32_t left_cx, int32_t right_cx, int32_t eye_cy,
                          uint32_t eye_color_hex, uint8_t blush_opa);
    uint32_t NextRand();

    EyesConfig cfg_{};
    bool initialized_ = false;

    lv_obj_t* root_ = nullptr;
    lv_obj_t* bg_layer_ = nullptr;
    lv_obj_t* fg_layer_ = nullptr;
    lv_obj_t* cool_bridge_ = nullptr;    // Sunglasses bridge for kCool
    lv_obj_t* sweat_drop_ = nullptr;     // Temple sweat drop for kEmbarrassed
    lv_obj_t* sleep_zzz_ = nullptr;      // Floating "z Z" for kSleepy
    lv_obj_t* mouth_line_ = nullptr;     // Cubic Bezier vector mouth line
    lv_obj_t* mouth_ring_ = nullptr;     // Kawaii 'o' / open laugh D-mouth shape
    lv_obj_t* mouth_tongue_ = nullptr;   // Warm pink tongue inside D-laugh mouth
    lv_obj_t* mouth_top_mask_ = nullptr; // Clean flat upper-lip clip mask for D-laugh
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
        KawaiiMouthType cached_mouth_shape = KawaiiMouthType::kNone;
        int32_t cached_mouth_speak_drop = -1;
        int32_t left_cx = 0;
        int32_t right_cx = 0;
        int32_t eye_cy = 0;
        int32_t speak_drop = 0;
        uint32_t eye_color_hex = 0xFFFFFFFFU;
        uint8_t blush_opa = 0;
    };
    KawaiiFaceCache kawaii_cache_{};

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

    float cur_color_r_ = 53.0f;
    float cur_color_g_ = 220.0f;
    float cur_color_b_ = 255.0f;

    float anim_time_s_ = 0.0f;
    float audio_rms_ = 0.0f;
    float smooth_audio_rms_ = 0.0f;
    bool  music_reactive_active_ = false;
    float music_bass_pulse_ = 0.0f;
    float music_beat_phase_ = 0.0f;
    float music_vocal_energy_ = 0.0f;
    float music_energy_ = 0.0f;
    uint32_t sdf_tick_accum_ms_ = 33U;

    // Blink state machine
    float blink_timer_s_ = 2.8f;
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
};

} // namespace deskbot
