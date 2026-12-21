#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>

namespace deskbot {

// Body frame convention for Deskbot-2 head-mounted QMI8658:
//   +X = right side of screen, +Y = forward (out of AMOLED glass), +Z = upward (+1g at rest).
struct ImuRawSample {
    float ax_g = 0.0f;
    float ay_g = 0.0f;
    float az_g = 1.0f;
    float gx_dps = 0.0f;
    float gy_dps = 0.0f;
    float gz_dps = 0.0f;
    float temp_c = 25.0f;
    uint32_t timestamp_ms = 0U;
};

struct ImuServoHint {
    float pan_deg = 0.0f;
    float tilt_deg = 0.0f;
    float pan_vel_dps = 0.0f;
    float tilt_vel_dps = 0.0f;
    bool pan_attached = false;
    bool tilt_attached = false;
    bool audio_playing = false;
    bool alarm_ringing = false;
    bool in_sleep = false;
};

struct ImuPose {
    float pitch_deg = 0.0f;
    float roll_deg = 0.0f;
    float lin_ax_g = 0.0f;
    float lin_ay_g = 0.0f;
    float lin_az_g = 0.0f;
    float total_acc_g = 1.0f;
    float gyro_res_dps = 0.0f;
    float temp_c = 25.0f;
    bool upside_down = false;
    bool picked_up = false;
    bool tilted_side = false;
    bool stall_detected = false;
};

enum class ImuEventType : uint8_t {
    kNone = 0,
    kDizzyShake,      // Scenario 1: strong sustained shake
    kQuickShakeRoll,  // Scenario 2: short 1-2 beat shake for dice/coin games
    kPickedUp,        // Scenario 3a: lifted off desk
    kPutDown,         // Scenario 3b: placed back stably
    kTiltedSide,      // Scenario 4a: head tilted sideways (Roll)
    kUpsideDown,      // Scenario 4b: inverted upside down
    kDeskDoubleKnock, // Scenario 5: double-knock on desk surface
    kAlarmShake,      // Scenario 6: shake while alarm is ringing
    kManualHeadNudge, // Scenario 7: compliant manual head turn while detached
    kFreeFall,        // Scenario 8a: free-fall shield (< 0.28g >= 120ms)
    kImpactShock,     // Scenario 8b: heavy shock (> 3.2g)
    kServoStall,      // Scenario 9: servo commanded but gyro sees no motion
};

struct ImuEvent {
    ImuEventType type = ImuEventType::kNone;
    float intensity = 0.0f;
    float angle_deg = 0.0f;
    uint32_t timestamp_ms = 0U;
};

struct ImuCalibrationNvs {
    uint32_t magic = 0x4442494DU; // "DBIM"
    uint16_t version = 2U;
    uint8_t enabled = 1U;
    uint8_t knock_wake_enabled = 1U;
    float gx_bias_dps = 0.0f;
    float gy_bias_dps = 0.0f;
    float gz_bias_dps = 0.0f;
    float rest_pitch_deg = 0.0f;
    float rest_roll_deg = 0.0f;
    uint32_t crc32 = 0U;
};

inline uint32_t ComputeImuCrc32(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFU;
    for (size_t i = 0U; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            const uint32_t mask = (crc & 1U) ? 0xEDB88320U : 0U;
            crc = (crc >> 1U) ^ mask;
        }
    }
    return ~crc;
}

inline void FinalizeImuCalibration(ImuCalibrationNvs& cal) {
    cal.magic = 0x4442494DU;
    cal.version = 2U;
    cal.enabled = cal.enabled ? 1U : 0U;
    cal.knock_wake_enabled = cal.knock_wake_enabled ? 1U : 0U;
    cal.crc32 = ComputeImuCrc32(reinterpret_cast<const uint8_t*>(&cal), offsetof(ImuCalibrationNvs, crc32));
}

inline ImuCalibrationNvs MakeDefaultImuCalibration() {
    ImuCalibrationNvs cal{};
    FinalizeImuCalibration(cal);
    return cal;
}

inline bool ValidateImuCalibration(const ImuCalibrationNvs& cal) {
    if (cal.magic != 0x4442494DU || cal.version != 2U) {
        return false;
    }
    if (cal.enabled > 1U || cal.knock_wake_enabled > 1U) {
        return false;
    }
    if (!std::isfinite(cal.gx_bias_dps) || !std::isfinite(cal.gy_bias_dps) ||
        !std::isfinite(cal.gz_bias_dps) || !std::isfinite(cal.rest_pitch_deg) ||
        !std::isfinite(cal.rest_roll_deg)) {
        return false;
    }
    if (std::fabs(cal.gx_bias_dps) > 50.0f || std::fabs(cal.gy_bias_dps) > 50.0f ||
        std::fabs(cal.gz_bias_dps) > 50.0f || std::fabs(cal.rest_pitch_deg) > 45.0f ||
        std::fabs(cal.rest_roll_deg) > 45.0f) {
        return false;
    }
    const uint32_t expected =
        ComputeImuCrc32(reinterpret_cast<const uint8_t*>(&cal), offsetof(ImuCalibrationNvs, crc32));
    return expected == cal.crc32;
}

inline const char* ImuEventToName(ImuEventType type) {
    switch (type) {
        case ImuEventType::kDizzyShake: return "dizzy_shake";
        case ImuEventType::kQuickShakeRoll: return "quick_shake_roll";
        case ImuEventType::kPickedUp: return "picked_up";
        case ImuEventType::kPutDown: return "put_down";
        case ImuEventType::kTiltedSide: return "tilted_side";
        case ImuEventType::kUpsideDown: return "upside_down";
        case ImuEventType::kDeskDoubleKnock: return "desk_double_knock";
        case ImuEventType::kAlarmShake: return "alarm_shake";
        case ImuEventType::kManualHeadNudge: return "manual_head_nudge";
        case ImuEventType::kFreeFall: return "free_fall";
        case ImuEventType::kImpactShock: return "impact_shock";
        case ImuEventType::kServoStall: return "servo_stall";
        case ImuEventType::kNone:
        default: return "none";
    }
}

} // namespace deskbot
