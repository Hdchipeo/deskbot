#pragma once

#include "deskbot_eye_pose_v2.h"
#include "deskbot_eyes_types.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace deskbot {

enum class V2SceneId : uint8_t {
    kNone = 0,
    kArtStudio,
    kCoffee,
    kWorkout,
    kWater,
    kCoding,
    kBedtime,
};

inline const char* V2SceneToName(V2SceneId id) {
    switch (id) {
        case V2SceneId::kArtStudio: return "art_studio";
        case V2SceneId::kCoffee:    return "coffee";
        case V2SceneId::kWorkout:   return "workout";
        case V2SceneId::kWater:     return "water";
        case V2SceneId::kCoding:    return "coding";
        case V2SceneId::kBedtime:   return "bedtime";
        case V2SceneId::kNone:
        default:                    return "none";
    }
}

// Strictly maps ONLY the 6 approved signature scenes (and legacy pilot aliases).
// Any review_required scene ID MUST return kNone so unapproved assets cannot run.
inline V2SceneId V2SceneFromName(const char* name) {
    if (!name || name[0] == '\0') return V2SceneId::kNone;
    if (std::strcmp(name, "art_studio") == 0 ||
        std::strcmp(name, "stage_s03_art_studio") == 0 ||
        std::strcmp(name, "s06_sketch") == 0 ||
        std::strcmp(name, "sketch") == 0) return V2SceneId::kArtStudio;
    if (std::strcmp(name, "coffee") == 0 ||
        std::strcmp(name, "p001") == 0 ||
        std::strcmp(name, "s01_morning_coffee") == 0) return V2SceneId::kCoffee;
    if (std::strcmp(name, "workout") == 0 ||
        std::strcmp(name, "p089") == 0 ||
        std::strcmp(name, "s17_workout") == 0) return V2SceneId::kWorkout;
    if (std::strcmp(name, "water") == 0 ||
        std::strcmp(name, "s02_drink_water") == 0 ||
        std::strcmp(name, "drink_water") == 0) return V2SceneId::kWater;
    if (std::strcmp(name, "coding") == 0 ||
        std::strcmp(name, "s03_coding") == 0) return V2SceneId::kCoding;
    if (std::strcmp(name, "bedtime") == 0 ||
        std::strcmp(name, "s08_bedtime") == 0) return V2SceneId::kBedtime;
    return V2SceneId::kNone;
}

enum class V2DirectorState : uint8_t {
    kIdle = 0,
    kEntering,
    kPlaying,
    kExiting,
    kInterrupted,
    kFallback,
};

inline const char* V2DirectorStateToName(V2DirectorState s) {
    switch (s) {
        case V2DirectorState::kIdle:        return "idle";
        case V2DirectorState::kEntering:    return "entering";
        case V2DirectorState::kPlaying:     return "playing";
        case V2DirectorState::kExiting:     return "exiting";
        case V2DirectorState::kInterrupted: return "interrupted";
        case V2DirectorState::kFallback:    return "fallback";
    }
    return "idle";
}

enum class V2EventType : uint8_t {
    kNone = 0,
    kIdleDecorTrigger,
    kPlayExplicit,
    kStop,
    kTouch,
    kImu,
    kLegacyScenario,
    kWake,
    kListening,
    kThinking,
    kSpeaking,
    kBargeIn,
    kSleep,
    kError,
};

enum class V2SourceMode : uint8_t {
    kLegacy = 0,
    kMockAdapter,
    kSdNga1Stream,
    kSdStaticFallback,
};

inline const char* V2SourceModeToName(V2SourceMode m) {
    switch (m) {
        case V2SourceMode::kLegacy:           return "legacy";
        case V2SourceMode::kMockAdapter:      return "mock";
        case V2SourceMode::kSdNga1Stream:     return "sd_nga1";
        case V2SourceMode::kSdStaticFallback: return "sd_static_fallback";
    }
    return "legacy";
}

struct V2EyeCue {
    uint32_t  t_ms = 0;
    EmotionId emotion = EmotionId::kNeutral;
    uint8_t   variant = 0;
    float     gaze_x = 0.0f;
    float     gaze_y = 0.0f;
    uint8_t   blink = 0; // 0=none, 1=normal, 2=slow_sleepy
    float     lower_lid_bias = 0.0f;
    float     upper_lid_bias = 0.0f;
};

struct V2LayerTiming {
    char     asset_nga[40]{};
    char     fallback_bin[40]{};
    int16_t  anchor_x = 233;
    int16_t  anchor_y = 320;
    uint32_t enter_ms = 0;
    uint32_t enter_end_ms = 0;
    uint32_t exit_ms = 0;
    uint32_t exit_end_ms = 0;
    uint32_t clip_start_ms = 0;
    int16_t  slide_dx = 0;
    int16_t  slide_dy = 0;
    uint16_t expected_w = 0;
    uint16_t expected_h = 0;
    bool     present = false;
};

enum class V2AudioBus : uint8_t {
    kFoley = 0,
    kCharacterSfx = 1,
    kAmbience = 2,
};

struct V2ServoCue {
    uint32_t t_ms = 0;
    float    pan_norm = 0.0f;      // [-1.0 .. +1.0] mapped to calibrated soft limits
    float    tilt_norm = 0.0f;     // [-1.0 .. +1.0] mapped to calibrated soft limits
    uint16_t duration_ms = 420U;   // Minimum duration enforced by max speed/accel
};

struct V2AudioCue {
    uint32_t   t_ms = 0;
    uint32_t   stop_ms = 0;        // 0 = one-shot
    V2AudioBus bus = V2AudioBus::kFoley;
    uint8_t    volume_pct = 75U;
    bool       loop = false;
    char       asset_path[48]{};
};

// Pure mapping from normalized [-1, +1] cue to calibrated degree target with velocity/accel bounds.
// MG90S open-loop PWM has NO position/current feedback, so `hardware_feedback_available` is always false.
struct V2ServoMappedTarget {
    float    pan_deg = 0.0f;
    float    tilt_deg = 0.0f;
    uint16_t duration_ms = 420U;
    bool     clamped = false;
    bool     hardware_feedback_available = false;
};

inline V2ServoMappedTarget MapNormalizedServoCue(const V2ServoCue& cue,
                                                 float cur_pan_deg,
                                                 float cur_tilt_deg,
                                                 float pan_min_deg,
                                                 float pan_max_deg,
                                                 float tilt_min_deg,
                                                 float tilt_max_deg,
                                                 float max_speed_dps = 90.0f,
                                                 float max_accel_dps2 = 240.0f) {
    V2ServoMappedTarget out{};
    const float pn_raw = cue.pan_norm;
    const float tn_raw = cue.tilt_norm;
    const float pn = std::clamp(pn_raw, -1.0f, 1.0f);
    const float tn = std::clamp(tn_raw, -1.0f, 1.0f);
    out.clamped = (pn != pn_raw) || (tn != tn_raw);

    const float pmin = std::min(pan_min_deg, pan_max_deg);
    const float pmax = std::max(pan_min_deg, pan_max_deg);
    const float tmin = std::min(tilt_min_deg, tilt_max_deg);
    const float tmax = std::max(tilt_min_deg, tilt_max_deg);

    const float target_pan = (pn >= 0.0f) ? (pn * pmax) : (-pn * pmin);
    const float target_tilt = (tn >= 0.0f) ? (tn * tmax) : (-tn * tmin);
    out.pan_deg = std::clamp(target_pan, pmin, pmax);
    out.tilt_deg = std::clamp(target_tilt, tmin, tmax);

    // Compute safe minimum duration under max velocity & triangular accel floor (zero snap).
    const float delta = std::max(std::fabs(out.pan_deg - cur_pan_deg), std::fabs(out.tilt_deg - cur_tilt_deg));
    const float v_max = std::max(10.0f, max_speed_dps);
    const float a_max = std::max(20.0f, max_accel_dps2);
    const float min_vel_ms = (delta / v_max) * 1000.0f;
    const float min_acc_ms = std::sqrt((4.0f * delta) / a_max) * 1000.0f;
    const float req_ms = std::max({static_cast<float>(cue.duration_ms), min_vel_ms, min_acc_ms, 120.0f});
    out.duration_ms = static_cast<uint16_t>(std::min(req_ms, 4000.0f));
    out.hardware_feedback_available = false;
    return out;
}

class IV2CueSink {
public:
    virtual ~IV2CueSink() = default;
    virtual void OnServoCue(uint32_t generation, const V2ServoCue& cue) = 0;
    virtual void OnServoCancel(uint32_t generation, bool voice_preempt) = 0;
    virtual void OnAudioCue(uint32_t generation, const V2AudioCue& cue) = 0;
    virtual void OnAudioDuck(uint32_t generation, float scale) = 0;
    virtual void OnAudioCancel(uint32_t generation, bool voice_preempt) = 0;
};

struct V2SceneTimeline {
    static constexpr size_t kMaxEyeCues = 16;
    static constexpr size_t kMaxServoCues = 8;
    static constexpr size_t kMaxAudioCues = 8;
    V2SceneId     id = V2SceneId::kNone;
    uint32_t      duration_ms = 0;
    char          pair_nga[48]{}; // Optional Rev.12-C sequential paired NGP1 clip (empty for legacy NGA1)
    V2LayerTiming l2{};
    V2LayerTiming l3{};
    V2EyeCue      eye_cues[kMaxEyeCues]{};
    uint8_t       eye_cue_count = 0;
    V2ServoCue    servo_cues[kMaxServoCues]{};
    uint8_t       servo_cue_count = 0;
    V2AudioCue    audio_cues[kMaxAudioCues]{};
    uint8_t       audio_cue_count = 0;
};

struct GraphicsV2Status {
    bool            enabled = false;
    V2DirectorState state = V2DirectorState::kIdle;
    V2SceneId       active_scene = V2SceneId::kNone;
    V2SourceMode    source_mode = V2SourceMode::kLegacy;
    char            pack_revision[32] = "none";
    uint32_t        scene_generation = 0;
    uint32_t        dropped_frames = 0;
    uint32_t        transitions_completed = 0;
    uint32_t        preemptions = 0;
    uint32_t        stale_callbacks_ignored = 0;
    char            last_error[64]{};
};

// Abstract prop layer adapter so P3 director runs cleanly with deterministic mocks
// before binding to the real P4 NGA1 microSD streamer & LVGL compositor.
class IPropLayerAdapter {
public:
    virtual ~IPropLayerAdapter() = default;
    virtual bool BeginScene(const V2SceneTimeline& scene, uint32_t generation, V2SourceMode& out_mode) = 0;
    virtual void UpdateScene(uint32_t elapsed_ms, uint32_t generation, uint32_t& out_dropped_frames) = 0;
    virtual void CancelScene(uint32_t generation, bool hard_hide) = 0;
    virtual void RewindScene(uint32_t /*generation*/) {}
    virtual const char* PackRevision() const = 0;
    virtual const char* LastError() const = 0;
};

} // namespace deskbot
