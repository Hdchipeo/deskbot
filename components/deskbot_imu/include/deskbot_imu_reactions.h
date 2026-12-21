#pragma once

#include "deskbot_imu_types.h"
#include <cmath>
#include <cstdint>
#include <cstdio>

namespace deskbot {

enum class ImuReactionGesture : uint8_t {
    kNone = 0,
    kHome,
    kNodYes,
    kShakeNo,
    kLookAround,
    kWakeUp,
};

enum class ImuReactionSound : uint8_t {
    kNone = 0,
    kShocked,
    kCrying,
    kError,
    kAckYes,
    kEmbarrassed,
    kCurious,
    kDizzySpin,
    kNauseaGag,
    kTaDa,
    kGaspWow,
    kSighRelief,
    kWakeAck,
    kEyeWink,
};

enum class ImuVisualVariant : uint8_t {
    kNone = 0,
    kDizzySpiral,
    kNauseousVomit,
};

struct ImuReactionContext {
    bool overlay_active = false;
    bool voice_busy = false;   // Listening or Speaking
    bool system_busy = false;  // Starting, Upgrading, FatalError, WifiConfiguring
    bool alarm_ringing = false;
    bool in_sleep = false;
    bool recently_dizzy = false; // Shaken again within ~8s after dizziness triggers nausea/vomit
    uint32_t entropy = 0U;     // Used for deterministic dice roll (1..6) on QuickShakeRoll
};

struct ImuReactionPlan {
    bool valid = false;
    bool emergency_detach_servos = false;
    uint16_t detach_hold_ms = 0U;
    bool dismiss_alarm = false;
    bool wake_screen = false;
    bool stop_active_scenario = false;
    const char* emotion_name = nullptr;
    ImuVisualVariant visual_variant = ImuVisualVariant::kNone;
    uint16_t visual_ms = 0U;
    ImuReactionGesture gesture = ImuReactionGesture::kNone;
    bool set_target_pose = false;
    float target_pan_deg = 0.0f;
    float target_tilt_deg = 0.0f;
    uint16_t pose_hold_ms = 0U;
    ImuReactionSound sound = ImuReactionSound::kNone;
    uint8_t sound_vol_pct = 85U;
    int8_t sound_pitch_semitones = 0;
    uint8_t sound_priority = 22U;
    char subtitle[48]{};
    uint16_t subtitle_ms = 2400U;
};

// Maps a classified 6-axis IMU event + system state into a deterministic multi-modal reaction plan
// (servo safety detach, alarm dismissal, emotion expression, head gesture, voice SFX, and subtitle).
inline ImuReactionPlan PlanImuReaction(const ImuEvent& ev, const ImuReactionContext& ctx) {
    ImuReactionPlan p{};
    if (ev.type == ImuEventType::kNone) {
        return p;
    }

    // Priority 1: Hardware & physical safety (always active, even during overlays or voice chat)
    switch (ev.type) {
        case ImuEventType::kFreeFall:
            p.valid = true;
            p.emergency_detach_servos = true;
            p.detach_hold_ms = 1500U;
            p.wake_screen = true;
            p.stop_active_scenario = true;
            p.emotion_name = "shocked";
            p.sound = ImuReactionSound::kShocked;
            p.sound_vol_pct = 95U;
            p.sound_priority = 30U;
            std::snprintf(p.subtitle, sizeof(p.subtitle), "Ối! Đỡ mình với!");
            p.subtitle_ms = 2400U;
            return p;

        case ImuEventType::kImpactShock:
            p.valid = true;
            p.emergency_detach_servos = true;
            p.detach_hold_ms = 1500U;
            p.wake_screen = true;
            p.stop_active_scenario = true;
            p.emotion_name = "crying";
            p.sound = ImuReactionSound::kCrying;
            p.sound_vol_pct = 92U;
            p.sound_priority = 30U;
            std::snprintf(p.subtitle, sizeof(p.subtitle), "Ui da! Đau quá!");
            p.subtitle_ms = 2400U;
            return p;

        case ImuEventType::kServoStall:
            p.valid = true;
            p.emergency_detach_servos = true;
            p.detach_hold_ms = 2000U;
            p.wake_screen = true;
            p.stop_active_scenario = true;
            p.emotion_name = "angry";
            p.sound = ImuReactionSound::kError;
            p.sound_vol_pct = 85U;
            p.sound_priority = 28U;
            std::snprintf(p.subtitle, sizeof(p.subtitle), "Kẹt đầu! Đã thả servo");
            p.subtitle_ms = 2500U;
            return p;

        default:
            break;
    }

    // Priority 2: Physical alarm shake-to-dismiss
    if (ev.type == ImuEventType::kAlarmShake) {
        if (!ctx.alarm_ringing) {
            return p;
        }
        p.valid = true;
        p.dismiss_alarm = true;
        p.wake_screen = true;
        p.stop_active_scenario = true;
        p.emotion_name = "happy";
        p.gesture = ImuReactionGesture::kWakeUp;
        p.sound = ImuReactionSound::kAckYes;
        p.sound_vol_pct = 90U;
        p.sound_priority = 28U;
        std::snprintf(p.subtitle, sizeof(p.subtitle), "Đã tắt báo thức!");
        p.subtitle_ms = 2400U;
        return p;
    }

    // Gate playful scenarios when UI overlays, voice conversation, or system updates are active
    if (ctx.overlay_active || ctx.voice_busy || ctx.system_busy) {
        return p;
    }

    // Priority 3: Interactive & expressive IMU scenarios
    switch (ev.type) {
        case ImuEventType::kUpsideDown:
            p.valid = true;
            p.emergency_detach_servos = true;
            p.detach_hold_ms = 1200U;
            p.wake_screen = true;
            p.stop_active_scenario = true;
            p.emotion_name = "embarrassed";
            p.sound = ImuReactionSound::kEmbarrassed;
            p.sound_vol_pct = 86U;
            p.sound_priority = 24U;
            std::snprintf(p.subtitle, sizeof(p.subtitle), "Ối! Lộn ngược rồi!");
            p.subtitle_ms = 2500U;
            return p;

        case ImuEventType::kTiltedSide:
            p.valid = true;
            if (std::fabs(ev.angle_deg) >= 65.0f) {
                // Fallen sideways on desk (>=65 deg): release servos immediately so MG90S doesn't jam into table.
                p.emergency_detach_servos = true;
                p.detach_hold_ms = 1200U;
                p.wake_screen = true;
                p.stop_active_scenario = true;
                p.emotion_name = "embarrassed";
                p.sound = ImuReactionSound::kCurious;
                p.sound_vol_pct = 82U;
                p.sound_priority = 22U;
                std::snprintf(p.subtitle, sizeof(p.subtitle), "Ối! Bị nghiêng rồi!");
                p.subtitle_ms = 2400U;
            } else {
                p.emotion_name = "confused";
                p.set_target_pose = true;
                p.target_pan_deg = (ev.angle_deg >= 0.0f) ? 12.0f : -12.0f;
                p.target_tilt_deg = 8.0f;
                p.pose_hold_ms = 1800U;
                p.sound = ImuReactionSound::kCurious;
                p.sound_vol_pct = 80U;
                p.sound_priority = 20U;
            }
            return p;

        case ImuEventType::kDizzyShake:
            p.valid = true;
            p.wake_screen = true;
            p.stop_active_scenario = true;
            if (ctx.recently_dizzy) {
                p.emotion_name = "crying";
                p.visual_variant = ImuVisualVariant::kNauseousVomit;
                p.visual_ms = 3200U;
                p.set_target_pose = true;
                p.target_pan_deg = 0.0f;
                p.target_tilt_deg = -16.0f;
                p.pose_hold_ms = 2600U;
                p.sound = ImuReactionSound::kNauseaGag;
                p.sound_vol_pct = 90U;
                p.sound_pitch_semitones = -4;
                p.sound_priority = 28U;
                std::snprintf(p.subtitle, sizeof(p.subtitle), "Ọe... buồn nôn quá!");
                p.subtitle_ms = 3000U;
            } else {
                p.emotion_name = "silly";
                p.visual_variant = ImuVisualVariant::kDizzySpiral;
                p.visual_ms = 2800U;
                p.gesture = ImuReactionGesture::kShakeNo;
                p.sound = ImuReactionSound::kDizzySpin;
                p.sound_vol_pct = 92U;
                p.sound_priority = 26U;
                std::snprintf(p.subtitle, sizeof(p.subtitle), "Chóng mặt quá... @_@");
                p.subtitle_ms = 2600U;
            }
            return p;

        case ImuEventType::kQuickShakeRoll: {
            p.valid = true;
            p.wake_screen = true;
            p.emotion_name = "funny";
            p.gesture = ImuReactionGesture::kNodYes;
            p.sound = ImuReactionSound::kTaDa;
            p.sound_vol_pct = 88U;
            p.sound_priority = 24U;
            const unsigned dice = static_cast<unsigned>((ctx.entropy % 6U) + 1U);
            std::snprintf(p.subtitle, sizeof(p.subtitle), "Xúc xắc: %u nút!", dice);
            p.subtitle_ms = 3000U;
            return p;
        }

        case ImuEventType::kPickedUp:
            p.valid = true;
            p.wake_screen = true;
            p.emotion_name = "surprised";
            p.gesture = ImuReactionGesture::kLookAround;
            p.sound = ImuReactionSound::kGaspWow;
            p.sound_vol_pct = 85U;
            p.sound_priority = 22U;
            return p;

        case ImuEventType::kPutDown:
            p.valid = true;
            p.emotion_name = "relaxed";
            p.gesture = ImuReactionGesture::kHome;
            p.sound = ImuReactionSound::kSighRelief;
            p.sound_vol_pct = 78U;
            p.sound_priority = 20U;
            return p;

        case ImuEventType::kDeskDoubleKnock:
            p.valid = true;
            p.wake_screen = true;
            p.emotion_name = "happy";
            p.gesture = ImuReactionGesture::kWakeUp;
            p.sound = ImuReactionSound::kWakeAck;
            p.sound_vol_pct = 88U;
            p.sound_priority = 24U;
            return p;

        case ImuEventType::kManualHeadNudge:
            // Servos intentionally stay detached/compliant; robot only reacts visually & vocally
            p.valid = true;
            p.wake_screen = true;
            p.emotion_name = "winking";
            p.sound = ImuReactionSound::kEyeWink;
            p.sound_vol_pct = 82U;
            p.sound_priority = 20U;
            return p;

        default:
            return p;
    }
}

} // namespace deskbot
