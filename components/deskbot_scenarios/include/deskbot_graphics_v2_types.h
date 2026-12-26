#pragma once

#include "deskbot_eye_pose_v2.h"
#include "deskbot_eyes_types.h"
#include <cstdint>
#include <cstring>

namespace deskbot {

enum class V2SceneId : uint8_t {
    kNone = 0,
    kArtStudio,
    kCoffee,
    kWorkout,
};

inline const char* V2SceneToName(V2SceneId id) {
    switch (id) {
        case V2SceneId::kArtStudio: return "art_studio";
        case V2SceneId::kCoffee:    return "coffee";
        case V2SceneId::kWorkout:   return "workout";
        case V2SceneId::kNone:
        default:                    return "none";
    }
}

inline V2SceneId V2SceneFromName(const char* name) {
    if (!name || name[0] == '\0') return V2SceneId::kNone;
    if (std::strcmp(name, "art_studio") == 0 || std::strcmp(name, "stage_s03_art_studio") == 0) return V2SceneId::kArtStudio;
    if (std::strcmp(name, "coffee") == 0 || std::strcmp(name, "p001") == 0) return V2SceneId::kCoffee;
    if (std::strcmp(name, "workout") == 0 || std::strcmp(name, "p089") == 0) return V2SceneId::kWorkout;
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

struct V2SceneTimeline {
    static constexpr size_t kMaxEyeCues = 16;
    V2SceneId     id = V2SceneId::kNone;
    uint32_t      duration_ms = 0;
    char          pair_nga[48]{}; // Optional Rev.12-C sequential paired NGP1 clip (empty for legacy NGA1)
    V2LayerTiming l2{};
    V2LayerTiming l3{};
    V2EyeCue      eye_cues[kMaxEyeCues]{};
    uint8_t       eye_cue_count = 0;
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
