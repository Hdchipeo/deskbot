#pragma once

#include <cstddef>
#include <cstdint>

namespace deskbot {

enum class ServoAxis : uint8_t {
    kPan  = 0, // Horizontal rotation (Yaw) — GPIO16 on Waveshare 1.75 standard
    kTilt = 1, // Vertical nod (Pitch)    — GPIO17 on Waveshare 1.75 standard
    kCount = 2
};

// Versioned + CRC32-protected NVS payload for deterministic state persistence across reboots/OTA.
struct __attribute__((packed)) ServoCalibrationNvs {
    static constexpr uint32_t kMagic   = 0x44424B32U; // "DBK2"
    static constexpr uint16_t kVersion = 1U;

    uint32_t magic;
    uint16_t version;
    uint16_t pan_center_us;     // Default 1500 us
    uint16_t tilt_center_us;    // Default 1500 us
    uint16_t us_per_90deg;      // Default 1000 us (500..2500 us = 180 deg)
    int16_t  pan_min_decideg;   // Default -650 (-65.0 deg)
    int16_t  pan_max_decideg;   // Default +650 (+65.0 deg)
    int16_t  tilt_min_decideg;  // Default -200 (-20.0 deg)
    int16_t  tilt_max_decideg;  // Default +300 (+30.0 deg)
    uint8_t  pan_invert;        // 0 = normal, 1 = inverted
    uint8_t  tilt_invert;       // 0 = normal, 1 = inverted
    uint8_t  quiet_listen;      // 1 = auto-detach PWM after settling in Listening state
    uint8_t  reserved;
    uint32_t crc32;
};

// Deterministic IEEE 802.3 CRC32 (table-free to minimize flash/RAM footprint).
inline uint32_t ComputeCrc32(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFU;
    for (size_t i = 0; i < len; ++i) {
        crc ^= static_cast<uint32_t>(data[i]);
        for (int bit = 0; bit < 8; ++bit) {
            const uint32_t mask = -(crc & 1U);
            crc = (crc >> 1U) ^ (0xEDB88320U & mask);
        }
    }
    return ~crc;
}

inline ServoCalibrationNvs MakeDefaultServoCalibration() {
    ServoCalibrationNvs cfg{};
    cfg.magic            = ServoCalibrationNvs::kMagic;
    cfg.version          = ServoCalibrationNvs::kVersion;
    cfg.pan_center_us    = 1500U;
    cfg.tilt_center_us   = 1500U;
    cfg.us_per_90deg     = 1000U;
    cfg.pan_min_decideg  = -650;
    cfg.pan_max_decideg  = 650;
    cfg.tilt_min_decideg = -200;
    cfg.tilt_max_decideg = 300;
    cfg.pan_invert       = 0U;
    cfg.tilt_invert      = 0U;
    cfg.quiet_listen     = 1U;
    cfg.reserved         = 0U;
    cfg.crc32 = ComputeCrc32(reinterpret_cast<const uint8_t*>(&cfg),
                             sizeof(ServoCalibrationNvs) - sizeof(cfg.crc32));
    return cfg;
}

inline bool ValidateServoCalibration(const ServoCalibrationNvs& cfg) {
    if (cfg.magic != ServoCalibrationNvs::kMagic || cfg.version != ServoCalibrationNvs::kVersion) {
        return false;
    }
    const uint32_t expected = ComputeCrc32(reinterpret_cast<const uint8_t*>(&cfg),
                                           sizeof(ServoCalibrationNvs) - sizeof(cfg.crc32));
    if (cfg.crc32 != expected) {
        return false;
    }
    if (cfg.pan_min_decideg >= cfg.pan_max_decideg || cfg.tilt_min_decideg >= cfg.tilt_max_decideg) {
        return false;
    }
    if (cfg.pan_center_us < 1000U || cfg.pan_center_us > 2000U ||
        cfg.tilt_center_us < 1000U || cfg.tilt_center_us > 2000U) {
        return false;
    }
    return true;
}

enum class EaseType : uint8_t {
    kMinJerk = 0,   // s(t) = 10t^3 - 15t^4 + 6t^5 (zero vel/acc at endpoints)
    kEaseOutBack,   // Subtle expressive overshoot
    kSpringDamped,  // Smooth reactive tracking / interruption blend
    kLinearClamped  // Constant speed with accel limit
};

struct MotionKeyframe {
    uint16_t duration_ms;
    uint16_t hold_ms;
    float    pan_deg;
    float    tilt_deg;
    float    gaze_x; // -1.0 .. +1.0
    float    gaze_y; // -1.0 .. +1.0
    EaseType ease;
};

enum class SceneServoMode : uint8_t { kRelease, kTrack, kHold, kQuiet };
struct SceneServoReference {
    SceneServoMode mode = SceneServoMode::kRelease;
    uint32_t generation = 0;
    float pan_deg = 0, tilt_deg = 0;
    float max_vel_dps = 50, max_acc_dps2 = 180;
    bool return_to_neutral = false;
};

struct MotionTelemetry {
    float    pan_deg;
    float    tilt_deg;
    float    pan_target_deg;
    float    tilt_target_deg;
    float    pan_vel_dps;
    float    tilt_vel_dps;
    uint16_t pan_pulse_us;
    uint16_t tilt_pulse_us;
    bool     pan_attached;
    bool     tilt_attached;
    bool     soft_limit_clamped;
};

// Hardware Abstraction Layer: LEDC 50Hz 14-bit on ESP32-S3, 3D kinematic visualizer on macOS.
class IServoHal {
public:
    virtual ~IServoHal() = default;
    virtual void SetPulseUs(ServoAxis axis, uint16_t pulse_us) = 0;
    virtual void Detach(ServoAxis axis) = 0;
};

} // namespace deskbot
