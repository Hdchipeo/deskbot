#pragma once

#include <cstdint>
#include <cstring>

namespace deskbot {

// Matches the 21 standard Xiaozhi-ESP32 protocol emotions 1-to-1.
enum class EmotionId : uint8_t {
    kNeutral = 0,
    kHappy,
    kLaughing,
    kFunny,
    kSad,
    kAngry,
    kCrying,
    kLoving,
    kEmbarrassed,
    kSurprised,
    kShocked,
    kThinking,
    kWinking,
    kCool,
    kRelaxed,
    kDelicious,
    kKissy,
    kConfident,
    kSleepy,
    kSilly,
    kConfused,
    kCount
};

// High-level device states mirroring xiaozhi-esp32 DeviceState for circular bezel feedback.
enum class DeviceUiState : uint8_t {
    kIdle = 0,
    kListening,
    kSpeaking,
    kThinking,
    kConnecting,
    kSleepy,
    kError
};

// Secondary procedural visual accent layered cleanly on top of the eyes.
enum class EyeAccent : uint8_t {
    kNone = 0,
    kHearts,       // loving, kissy
    kTears,        // crying
    kSparkles,     // laughing, delicious, confident
    kSleepZzz,     // sleepy
    kSweatDrop,    // embarrassed
    kCoolBridge,   // cool
    kShockPupil,   // shocked, surprised
    kSillyPupils   // silly, funny
};

// Kawaii vector mouth expressions rendered smoothly beneath the eyes.
enum class KawaiiMouthType : uint8_t {
    kNone = 0,
    kCatW,         // :3 / ω cute cat smile
    kSmileArc,     // Gentle curved smile
    kOpenLaugh,    // Happy open D-mouth
    kKissy,        // Puckered '3' kiss mouth
    kSurprisedO,   // Small 'o' mouth
    kWavySquiggle, // Embarrassed/confused wavy '~'
    kSadFrown,     // Sad inverted arc
    kVomitStream   // Nauseous green open mouth + cascading stream
};

// Expressive IMU-triggered eye variants overlaid cleanly on top of base emotion.
enum class ImuEyeEffect : uint8_t {
    kNone = 0,
    kDizzySpiral,    // Counter-rotating @_@ spiral eyes
    kNauseousVomit,  // Sickly green > < squint + animated vomit stream
};

// Varied natural blink styles inspired by Living.AI EMO.
enum class BlinkKind : uint8_t {
    kNormal = 0,
    kDoubleFirst,
    kDoubleSecond,
    kSlowSleepy,
    kCuriousHalf,
    kWinkLeft,
    kWinkRight
};

// Customizable Eye Theme / Skin (loadable from built-in presets or /sdcard/config/eye_themes.json).
struct EyeThemeDef {
    char     name[24] = "emo_classic";
    uint32_t primary_hex = 0x35DCFFU;
    uint32_t glow_hex = 0x00A8E8U;
    uint32_t blush_hex = 0xFF6B9DU;
    bool     override_emotion_color = false;
    float    corner_scale = 1.0f;
    bool     scanline_fx = false;
    bool     blink_sound = true;
    uint8_t  blink_vol_pct = 32U;
};

inline size_t GetBuiltinEyeThemeCount() {
    return 8U;
}

inline EyeThemeDef GetBuiltinEyeThemeByIndex(size_t idx) {
    switch (idx) {
        case 1: return EyeThemeDef{"warm_amber", 0xFFB347U, 0xCC7018U, 0xFF7B88U, true, 1.0f, false, true, 32U};
        case 2: return EyeThemeDef{"kawaii_sakura", 0xFF77B7U, 0xD9458CU, 0xFF5C93U, true, 1.12f, false, true, 30U};
        case 3: return EyeThemeDef{"cyber_mint", 0x00FFA3U, 0x009960U, 0xFF2E93U, true, 0.55f, false, true, 32U};
        case 4: return EyeThemeDef{"matrix_pixel", 0x39FF14U, 0x188A08U, 0x55FF77U, true, 0.42f, true, true, 28U};
        case 5: return EyeThemeDef{"golden_sunset", 0xFFD166U, 0xE07A22U, 0xFF6B8BU, true, 1.0f, false, true, 32U};
        case 6: return EyeThemeDef{"ice_crystal", 0xA8F9FFU, 0x4EC5E6U, 0xFF9EC4U, true, 0.85f, false, true, 30U};
        case 7: return EyeThemeDef{"night_red", 0xFF4D4DU, 0x8A1818U, 0xCC3355U, true, 0.90f, false, false, 20U};
        case 0:
        default:
            return EyeThemeDef{"emo_classic", 0x35DCFFU, 0x00A8E8U, 0xFF6B9DU, false, 1.0f, false, true, 32U};
    }
}

inline EyeThemeDef GetBuiltinEyeTheme(const char* name) {
    if (name == nullptr || name[0] == '\0') {
        return GetBuiltinEyeThemeByIndex(0U);
    }
    for (size_t i = 0; i < GetBuiltinEyeThemeCount(); ++i) {
        const EyeThemeDef t = GetBuiltinEyeThemeByIndex(i);
        if (std::strcmp(name, t.name) == 0) {
            return t;
        }
    }
    return GetBuiltinEyeThemeByIndex(0U);
}

// Continuous parameter vector for procedural eye rendering (supports smooth morphing at 60 FPS).
struct EyePose {
    float left_width_px;      // Nominal ~86 px on 466x466 round display
    float left_height_px;     // Nominal ~122 px
    float right_width_px;
    float right_height_px;
    float corner_radius_px;   // Top (and default) pill rounding
    float bottom_radius_px;   // Bottom corner rounding (<0 uses corner_radius_px)
    float eye_spacing_px;     // Distance from screen center to each eye center (~78 px)

    float left_upper_lid;     // 0.0 = open, 1.0 = fully closed
    float right_upper_lid;
    float left_lower_lid;     // 0.0 = open, 1.0 = pushed up (happy squint / crescent)
    float right_lower_lid;

    float left_brow_angle;    // Degrees: >0 inner down (angry), <0 inner up (sad)
    float right_brow_angle;

    float upper_fillet_px;    // Smooth-max corner rounding radius for upper lid / brow cut
    float lower_fillet_px;    // Smooth-max corner rounding radius for lower crescent cut

    float gaze_x;             // -1.0 (left) .. +1.0 (right)
    float gaze_y;             // -1.0 (up)   .. +1.0 (down)

    float cheek_blush_alpha;  // 0.0 .. 1.0
    uint32_t eye_color_hex;   // Primary eye RGB888 color
    uint32_t glow_color_hex;  // Outer bezel/glow accent RGB888
    EyeAccent accent;
};

struct EyesConfig {
    int32_t screen_size_px = 466; // Waveshare 1.75" Round AMOLED native resolution
    int32_t safe_radius_px = 222; // Outer status ring removed; full circular AMOLED usable up to R=222px inside R=233px
    bool    enable_auto_blink = true;
    bool    enable_idle_saccade = true;
    bool    enable_kawaii_face = true;
    bool    enable_neon_glow = false;
    bool    enable_inner_depth = true;
#ifdef ESP_PLATFORM
    bool    enable_soft_shadow = false; // Fast O(perimeter) neon outline on ESP32-S3 (no CPU box blur)
#else
    bool    enable_soft_shadow = true;  // Full soft neon blur on desktop simulator
#endif
};


inline const char* EmotionToName(EmotionId id) {
    static constexpr const char* kNames[static_cast<uint8_t>(EmotionId::kCount)] = {
        "neutral", "happy", "laughing", "funny", "sad", "angry", "crying",
        "loving", "embarrassed", "surprised", "shocked", "thinking", "winking",
        "cool", "relaxed", "delicious", "kissy", "confident", "sleepy", "silly",
        "confused"
    };
    const uint8_t idx = static_cast<uint8_t>(id);
    return (idx < static_cast<uint8_t>(EmotionId::kCount)) ? kNames[idx] : "neutral";
}

inline EmotionId EmotionFromName(const char* name) {
    if (name == nullptr) {
        return EmotionId::kNeutral;
    }
    for (uint8_t i = 0; i < static_cast<uint8_t>(EmotionId::kCount); ++i) {
        const auto id = static_cast<EmotionId>(i);
        if (std::strcmp(name, EmotionToName(id)) == 0) {
            return id;
        }
    }
    return EmotionId::kNeutral;
}

inline const char* DeviceUiStateToName(DeviceUiState state) {
    switch (state) {
        case DeviceUiState::kIdle:       return "Idle";
        case DeviceUiState::kListening:  return "Listening";
        case DeviceUiState::kSpeaking:   return "Speaking";
        case DeviceUiState::kThinking:   return "Thinking";
        case DeviceUiState::kConnecting: return "Connecting";
        case DeviceUiState::kSleepy:     return "Sleepy";
        case DeviceUiState::kError:      return "Error";
    }
    return "Idle";
}

} // namespace deskbot
