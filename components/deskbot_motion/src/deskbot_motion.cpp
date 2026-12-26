#include "deskbot_motion.h"

#include <algorithm>
#include <cmath>

namespace deskbot {

namespace {

inline float ClampF(float v, float lo, float hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

// ---------- Choreography Keyframe Library for all 21 Xiaozhi Emotions ----------
// Each keyframe: { duration_ms, hold_ms, pan_deg, tilt_deg, gaze_x, gaze_y, ease }

constexpr MotionKeyframe kClipNeutral[] = {
    {600, 1200,  0.0f,  2.0f,  0.00f,  0.00f, EaseType::kMinJerk},
    {1400, 600,  4.0f,  0.0f,  0.10f,  0.00f, EaseType::kMinJerk},
    {1400, 600, -4.0f,  3.0f, -0.10f, -0.05f, EaseType::kMinJerk},
    {1200, 800,  0.0f,  1.0f,  0.00f,  0.00f, EaseType::kMinJerk},
};

constexpr MotionKeyframe kClipHappy[] = {
    {260,  40,   8.0f,  12.0f,  0.15f, -0.15f, EaseType::kEaseOutBack},
    {220,  30,  -8.0f,  -2.0f, -0.15f,  0.05f, EaseType::kMinJerk},
    {240,  40,   6.0f,  10.0f,  0.10f, -0.10f, EaseType::kEaseOutBack},
    {360, 200,   0.0f,   4.0f,  0.00f,  0.00f, EaseType::kMinJerk},
};

constexpr MotionKeyframe kClipLaughing[] = {
    {180,  20,   6.0f,  14.0f,  0.10f, -0.20f, EaseType::kEaseOutBack},
    {170,  20,  -6.0f,  -4.0f, -0.10f,  0.10f, EaseType::kMinJerk},
    {180,  20,   8.0f,  14.0f,  0.12f, -0.20f, EaseType::kEaseOutBack},
    {170,  20,  -8.0f,  -2.0f, -0.12f,  0.08f, EaseType::kMinJerk},
    {340, 150,   0.0f,   5.0f,  0.00f,  0.00f, EaseType::kMinJerk},
};

constexpr MotionKeyframe kClipFunny[] = {
    {260,  80,  18.0f,   8.0f,  0.35f, -0.10f, EaseType::kEaseOutBack},
    {260,  80, -18.0f,  -4.0f, -0.35f,  0.10f, EaseType::kEaseOutBack},
    {320, 150,   0.0f,   4.0f,  0.00f,  0.00f, EaseType::kMinJerk},
};

constexpr MotionKeyframe kClipSad[] = {
    {850, 400,  -8.0f, -15.0f, -0.15f,  0.40f, EaseType::kMinJerk},
    {750, 300,   5.0f, -17.0f,  0.10f,  0.45f, EaseType::kMinJerk},
    {900, 500,   0.0f, -14.0f,  0.00f,  0.35f, EaseType::kMinJerk},
};

constexpr MotionKeyframe kClipAngry[] = {
    {180,  40,   0.0f,  -7.0f,  0.00f, -0.10f, EaseType::kMinJerk},
    {150,  20,  12.0f,  -8.0f,  0.25f, -0.10f, EaseType::kLinearClamped},
    {150,  20, -12.0f,  -8.0f, -0.25f, -0.10f, EaseType::kLinearClamped},
    {150,  20,   8.0f,  -7.0f,  0.15f, -0.10f, EaseType::kLinearClamped},
    {240, 300,   0.0f,  -6.0f,  0.00f, -0.05f, EaseType::kMinJerk},
};

constexpr MotionKeyframe kClipCrying[] = {
    {700, 180,  -6.0f, -16.0f, -0.10f,  0.35f, EaseType::kMinJerk},
    {350, 100,   4.0f, -18.0f,  0.08f,  0.40f, EaseType::kMinJerk},
    {350, 100,  -4.0f, -16.0f, -0.08f,  0.35f, EaseType::kMinJerk},
    {650, 400,   0.0f, -15.0f,  0.00f,  0.35f, EaseType::kMinJerk},
};

constexpr MotionKeyframe kClipLoving[] = {
    {520, 160,  12.0f,   8.0f,  0.20f, -0.10f, EaseType::kMinJerk},
    {580, 160, -12.0f,  10.0f, -0.20f, -0.12f, EaseType::kMinJerk},
    {520, 200,   0.0f,   7.0f,  0.00f, -0.05f, EaseType::kMinJerk},
};

constexpr MotionKeyframe kClipEmbarrassed[] = {
    {360, 240, -22.0f, -10.0f, -0.50f,  0.25f, EaseType::kMinJerk},
    {420, 180, -16.0f,  -6.0f, -0.35f,  0.20f, EaseType::kMinJerk},
    {500, 300, -10.0f,  -8.0f, -0.25f,  0.20f, EaseType::kMinJerk},
};

constexpr MotionKeyframe kClipSurprised[] = {
    {170, 260,   0.0f,  18.0f,  0.00f, -0.25f, EaseType::kEaseOutBack},
    {420, 200,   0.0f,   6.0f,  0.00f, -0.05f, EaseType::kMinJerk},
};

constexpr MotionKeyframe kClipShocked[] = {
    {150,  80,   4.0f,  22.0f,  0.10f, -0.30f, EaseType::kEaseOutBack},
    {130,  60,  -4.0f,  20.0f, -0.10f, -0.25f, EaseType::kMinJerk},
    {450, 250,   0.0f,   8.0f,  0.00f, -0.10f, EaseType::kMinJerk},
};

constexpr MotionKeyframe kClipThinking[] = {
    {520, 700,  22.0f,  14.0f,  0.60f, -0.50f, EaseType::kMinJerk},
    {680, 600, -14.0f,  10.0f, -0.40f, -0.35f, EaseType::kMinJerk},
    {540, 400,  16.0f,  12.0f,  0.45f, -0.45f, EaseType::kMinJerk},
};

constexpr MotionKeyframe kClipWinking[] = {
    {260, 220,  14.0f,   6.0f,  0.25f, -0.08f, EaseType::kEaseOutBack},
    {380, 200,   0.0f,   2.0f,  0.00f,  0.00f, EaseType::kMinJerk},
};

constexpr MotionKeyframe kClipCool[] = {
    {380, 350, -14.0f,  10.0f, -0.25f, -0.15f, EaseType::kMinJerk},
    {480, 300,  10.0f,   8.0f,  0.20f, -0.10f, EaseType::kMinJerk},
    {420, 300,   0.0f,   6.0f,  0.00f, -0.05f, EaseType::kMinJerk},
};

constexpr MotionKeyframe kClipRelaxed[] = {
    {1100, 500,  6.0f,   4.0f,  0.10f,  0.00f, EaseType::kMinJerk},
    {1100, 500, -6.0f,   0.0f, -0.10f,  0.05f, EaseType::kMinJerk},
};

constexpr MotionKeyframe kClipDelicious[] = {
    {280,  80,  10.0f,  10.0f,  0.30f, -0.20f, EaseType::kEaseOutBack},
    {280,  80, -10.0f,   6.0f, -0.25f, -0.10f, EaseType::kEaseOutBack},
    {320, 200,   0.0f,   8.0f,  0.15f, -0.15f, EaseType::kMinJerk},
};

constexpr MotionKeyframe kClipKissy[] = {
    {320, 120,  10.0f,   9.0f,  0.20f, -0.10f, EaseType::kMinJerk},
    {240, 220,   0.0f,  12.0f,  0.00f, -0.12f, EaseType::kEaseOutBack},
    {400, 200,   0.0f,   4.0f,  0.00f,  0.00f, EaseType::kMinJerk},
};

constexpr MotionKeyframe kClipConfident[] = {
    {320, 180,   0.0f,  12.0f,  0.00f, -0.15f, EaseType::kEaseOutBack},
    {240, 120,   0.0f,   3.0f,  0.00f,  0.00f, EaseType::kMinJerk},
    {280, 300,   8.0f,   9.0f,  0.15f, -0.10f, EaseType::kMinJerk},
};

constexpr MotionKeyframe kClipSleepy[] = {
    {1400, 600,  0.0f, -14.0f,  0.00f,  0.30f, EaseType::kMinJerk},
    {1500, 900,  2.0f, -19.0f,  0.00f,  0.40f, EaseType::kMinJerk},
};

constexpr MotionKeyframe kClipSilly[] = {
    {240,  80,  24.0f,  12.0f,  0.50f, -0.25f, EaseType::kEaseOutBack},
    {240,  80, -24.0f,  -8.0f, -0.50f,  0.25f, EaseType::kEaseOutBack},
    {260, 100,  12.0f,   6.0f,  0.25f, -0.10f, EaseType::kEaseOutBack},
    {340, 200,   0.0f,   2.0f,  0.00f,  0.00f, EaseType::kMinJerk},
};

constexpr MotionKeyframe kClipConfused[] = {
    {420, 400,  20.0f,   8.0f,  0.40f, -0.15f, EaseType::kMinJerk},
    {480, 450, -14.0f,   4.0f, -0.30f, -0.05f, EaseType::kMinJerk},
    {420, 300,  10.0f,   6.0f,  0.20f, -0.10f, EaseType::kMinJerk},
};

// Explicit Gestures (for MCP tools & UI buttons)
constexpr MotionKeyframe kGestHome[] = {
    {450, 100, 0.0f, 0.0f, 0.0f, 0.0f, EaseType::kMinJerk},
};

constexpr MotionKeyframe kGestNodYes[] = {
    {220,  30,  0.0f,  12.0f,  0.0f, -0.15f, EaseType::kMinJerk},
    {220,  30,  0.0f,  -8.0f,  0.0f,  0.15f, EaseType::kMinJerk},
    {220,  30,  0.0f,  10.0f,  0.0f, -0.12f, EaseType::kMinJerk},
    {280, 120,  0.0f,   2.0f,  0.0f,  0.00f, EaseType::kMinJerk},
};

constexpr MotionKeyframe kGestShakeNo[] = {
    {200,  20,  26.0f,  0.0f,  0.45f, 0.0f, EaseType::kMinJerk},
    {260,  20, -26.0f,  0.0f, -0.45f, 0.0f, EaseType::kMinJerk},
    {240,  20,  18.0f,  0.0f,  0.30f, 0.0f, EaseType::kMinJerk},
    {280, 120,   0.0f,  0.0f,  0.00f, 0.0f, EaseType::kMinJerk},
};

constexpr MotionKeyframe kGestLookAround[] = {
    {520, 320,  42.0f,   8.0f,  0.75f, -0.15f, EaseType::kMinJerk},
    {760, 360, -42.0f,  10.0f, -0.75f, -0.20f, EaseType::kMinJerk},
    {500, 240,   0.0f,  16.0f,  0.00f, -0.35f, EaseType::kMinJerk},
    {420, 150,   0.0f,   2.0f,  0.00f,  0.00f, EaseType::kMinJerk},
};

constexpr MotionKeyframe kGestWakeUp[] = {
    {350,  80,   0.0f, -12.0f,  0.00f,  0.25f, EaseType::kMinJerk},
    {420, 120,   0.0f,  14.0f,  0.00f, -0.20f, EaseType::kEaseOutBack},
    {300,  60,  12.0f,   6.0f,  0.25f, -0.05f, EaseType::kMinJerk},
    {340, 120,   0.0f,   2.0f,  0.00f,  0.00f, EaseType::kMinJerk},
};

#define MAKE_CLIP(arr, loop_flag, detach_flag) \
    MotionClip{arr, static_cast<uint8_t>(sizeof(arr) / sizeof(arr[0])), loop_flag, detach_flag}

constexpr MotionClip kEmotionClips[static_cast<uint8_t>(EmotionId::kCount)] = {
    MAKE_CLIP(kClipNeutral,     true,  false),
    MAKE_CLIP(kClipHappy,       false, false),
    MAKE_CLIP(kClipLaughing,    false, false),
    MAKE_CLIP(kClipFunny,       false, false),
    MAKE_CLIP(kClipSad,         false, true),
    MAKE_CLIP(kClipAngry,       false, false),
    MAKE_CLIP(kClipCrying,      false, true),
    MAKE_CLIP(kClipLoving,      false, false),
    MAKE_CLIP(kClipEmbarrassed, false, false),
    MAKE_CLIP(kClipSurprised,   false, false),
    MAKE_CLIP(kClipShocked,     false, false),
    MAKE_CLIP(kClipThinking,    true,  false),
    MAKE_CLIP(kClipWinking,     false, false),
    MAKE_CLIP(kClipCool,        false, false),
    MAKE_CLIP(kClipRelaxed,     true,  false),
    MAKE_CLIP(kClipDelicious,   false, false),
    MAKE_CLIP(kClipKissy,       false, false),
    MAKE_CLIP(kClipConfident,   false, false),
    MAKE_CLIP(kClipSleepy,      false, true),
    MAKE_CLIP(kClipSilly,       false, false),
    MAKE_CLIP(kClipConfused,    false, false),
};

constexpr MotionClip kGestureClips[static_cast<uint8_t>(GestureId::kCount)] = {
    MAKE_CLIP(kGestHome,       false, false),
    MAKE_CLIP(kGestNodYes,     false, false),
    MAKE_CLIP(kGestShakeNo,    false, false),
    MAKE_CLIP(kGestLookAround, false, false),
    MAKE_CLIP(kGestWakeUp,     false, false),
};

#undef MAKE_CLIP

} // namespace

const MotionClip& MotionEngine::GetEmotionClip(EmotionId emotion) {
    const uint8_t idx = static_cast<uint8_t>(emotion);
    if (idx < static_cast<uint8_t>(EmotionId::kCount)) {
        return kEmotionClips[idx];
    }
    return kEmotionClips[0];
}

const MotionClip& MotionEngine::GetGestureClip(GestureId gesture) {
    const uint8_t idx = static_cast<uint8_t>(gesture);
    if (idx < static_cast<uint8_t>(GestureId::kCount)) {
        return kGestureClips[idx];
    }
    return kGestureClips[0];
}

void MotionEngine::Init(IServoHal* hal, const ServoCalibrationNvs& calibration, const MotionLimits& limits) {
    scene_mode_=SceneServoMode::kRelease;scene_recovery_=false;scene_recovery_settle_=0;
    scene_generation_=0;scene_pan_=scene_tilt_=0;scene_limits_=MotionLimits{};
    device_state_=DeviceUiState::kIdle;audio_rms_=0;anim_time_s_=0;
    active_clip_=nullptr;keyframe_idx_=0;auto_detach_after_settle_=false;
    music_dance_active_=false;music_blend_alpha_=0;coupled_gaze_x_=coupled_gaze_y_=0;
    hal_ = hal;
    cal_ = ValidateServoCalibration(calibration) ? calibration : MakeDefaultServoCalibration();
    limits_ = limits;

    pan_ = AxisState{};
    tilt_ = AxisState{};
    telemetry_ = MotionTelemetry{};
    telemetry_.pan_pulse_us = cal_.pan_center_us;
    telemetry_.tilt_pulse_us = cal_.tilt_center_us;
    StartClip(GetEmotionClip(EmotionId::kNeutral));
}

void MotionEngine::SetCalibration(const ServoCalibrationNvs& calibration) {
    if (ValidateServoCalibration(calibration)) {
        cal_ = calibration;
    }
}

void MotionEngine::PlayEmotion(EmotionId emotion) {
    if (IsSceneOwned()) return;
    music_dance_active_ = false;
    music_blend_alpha_ = 0.0f;
    StartClip(GetEmotionClip(emotion));
}

void MotionEngine::PlayGesture(GestureId gesture) {
    scene_mode_=SceneServoMode::kRelease;scene_recovery_=false;
    music_dance_active_ = false;
    music_blend_alpha_ = 0.0f;
    StartClip(GetGestureClip(gesture));
}

void MotionEngine::SetDeviceState(DeviceUiState state) {
    const auto previous_state=device_state_;
    device_state_ = state;
    if(state==DeviceUiState::kListening || state==DeviceUiState::kSleepy)scene_recovery_=false;
    if(state==DeviceUiState::kSleepy || (previous_state==DeviceUiState::kListening && state!=DeviceUiState::kListening))scene_mode_=SceneServoMode::kRelease;
    if (state != DeviceUiState::kIdle) {
        music_dance_active_ = false;
        music_blend_alpha_ = 0.0f;
    }
    if (IsSceneOwned() && state != DeviceUiState::kListening) return;
    if (state == DeviceUiState::kListening) {
        // Attentive head tilt up, then auto-detach PWM so MG90S produces ZERO acoustic noise into ES7210 mics.
        active_clip_ = nullptr;
        auto_detach_after_settle_ = (cal_.quiet_listen != 0U);
        BeginSegment(0.0f, 9.0f, 300, 0, EaseType::kMinJerk, 0.0f, -0.10f);
    } else if (state == DeviceUiState::kSleepy) {
        StartClip(GetEmotionClip(EmotionId::kSleepy));
    } else if (state == DeviceUiState::kThinking) {
        StartClip(GetEmotionClip(EmotionId::kThinking));
    } else if (state == DeviceUiState::kIdle) {
        auto_detach_after_settle_ = false;
        StartClip(GetEmotionClip(EmotionId::kNeutral));
    } else {
        auto_detach_after_settle_ = false;
    }
}

void MotionEngine::SetTargetPose(float pan_deg, float tilt_deg, float duration_ms, EaseType ease) {
    scene_mode_=SceneServoMode::kRelease;scene_recovery_=false;
    active_clip_ = nullptr;
    auto_detach_after_settle_ = false;
    BeginSegment(pan_deg, tilt_deg,
                 static_cast<uint16_t>(ClampF(duration_ms, 40.0f, 5000.0f)),
                 0, ease,
                 ClampF(pan_deg / 60.0f, -1.0f, 1.0f),
                 ClampF(-tilt_deg / 30.0f, -1.0f, 1.0f));
}

void MotionEngine::EmergencyDetach() {
    if (hal_ != nullptr) {
        hal_->Detach(ServoAxis::kPan);
        hal_->Detach(ServoAxis::kTilt);
    }
    pan_.attached = false;
    tilt_.attached = false;
    pan_.vel_dps = 0.0f;
    tilt_.vel_dps = 0.0f;
    pan_.acc_dps2 = 0.0f;
    tilt_.acc_dps2 = 0.0f;
    pan_.settle_timer_s = 0.0f;
    tilt_.settle_timer_s = 0.0f;
    active_clip_ = nullptr;
    scene_mode_ = SceneServoMode::kRelease;
    scene_recovery_ = false;
    auto_detach_after_settle_ = false;
    music_dance_active_ = false;
    music_blend_alpha_ = 0.0f;
    coupled_gaze_x_ = 0.0f;
    coupled_gaze_y_ = 0.0f;
    est_current_ma_ = 16.0f;
    telemetry_.pan_attached = false;
    telemetry_.tilt_attached = false;
    telemetry_.pan_vel_dps = 0.0f;
    telemetry_.tilt_vel_dps = 0.0f;
}

void MotionEngine::SetSceneReference(const SceneServoReference& ref) {
    if (static_cast<int32_t>(ref.generation-scene_generation_)<0) return;
    const bool new_generation=scene_generation_!=ref.generation;
    scene_generation_=ref.generation;
    const auto previous=scene_mode_;
    if (ref.mode==SceneServoMode::kRelease) {
        scene_mode_=SceneServoMode::kRelease;
        if (previous!=SceneServoMode::kRelease && ref.return_to_neutral && device_state_==DeviceUiState::kIdle) {
            const float distance=std::max(std::fabs(pan_.pos_deg),std::fabs(tilt_.pos_deg));
            const float seconds=std::max(1.875f*distance/50.0f,std::sqrt(5.774f*distance/180.0f));
            SetTargetPose(0,0,std::max(500.0f,(seconds*1.3f+.15f)*1000.0f));
            scene_recovery_=true;scene_recovery_settle_=0;
        }
        return;
    }
    if (device_state_==DeviceUiState::kSleepy)return;
    if (device_state_==DeviceUiState::kListening) { scene_mode_=SceneServoMode::kQuiet; return; }
    if (!std::isfinite(ref.pan_deg)||!std::isfinite(ref.tilt_deg)||!std::isfinite(ref.max_vel_dps)||!std::isfinite(ref.max_acc_dps2))return;
    if (ref.mode!=SceneServoMode::kTrack && (previous!=ref.mode || new_generation)) {
        scene_pan_=pan_.pos_deg;scene_tilt_=tilt_.pos_deg;
    }
    scene_mode_=ref.mode;scene_recovery_=false;active_clip_=nullptr;auto_detach_after_settle_=false;
    music_dance_active_=false;music_blend_alpha_=0;
    scene_limits_.max_vel_dps=std::clamp(ref.max_vel_dps>0?ref.max_vel_dps:50.0f,1.0f,limits_.max_vel_dps);
    scene_limits_.max_acc_dps2=std::clamp(ref.max_acc_dps2>0?ref.max_acc_dps2:180.0f,1.0f,limits_.max_acc_dps2);
    if(ref.mode==SceneServoMode::kTrack) {
        if (previous != SceneServoMode::kTrack || new_generation) {
            pan_.scene_filter_input_deg = pan_.scene_filter_output_deg = pan_.pos_deg;
            tilt_.scene_filter_input_deg = tilt_.scene_filter_output_deg = tilt_.pos_deg;
        }
        bool clamped=false;scene_pan_=ClampAxis(ServoAxis::kPan,ref.pan_deg,clamped);
        scene_tilt_=ClampAxis(ServoAxis::kTilt,ref.tilt_deg,clamped);telemetry_.soft_limit_clamped=clamped;
    }
    pan_.start_deg=pan_.target_deg=scene_pan_;tilt_.start_deg=tilt_.target_deg=scene_tilt_;
    seg_in_hold_=true;seg_hold_s_=0;
}

void MotionEngine::SetAudioRms(float rms) {
    audio_rms_ = ClampF(rms, 0.0f, 1.0f);
}

void MotionEngine::SetMusicDanceOverride(bool active, float pan_deg, float tilt_deg,
                                         float gaze_x, float gaze_y, float blend_alpha) {
    if (IsSceneOwned() || !active || device_state_ != DeviceUiState::kIdle) {
        music_dance_active_ = false;
        music_blend_alpha_ = 0.0f;
        return;
    }
    bool dummy_clamped = false;
    music_dance_active_ = true;
    music_pan_deg_ = ClampAxis(ServoAxis::kPan, pan_deg, dummy_clamped);
    music_tilt_deg_ = ClampAxis(ServoAxis::kTilt, tilt_deg, dummy_clamped);
    music_gaze_x_ = ClampF(gaze_x, -1.0f, 1.0f);
    music_gaze_y_ = ClampF(gaze_y, -1.0f, 1.0f);
    music_blend_alpha_ = ClampF(blend_alpha, 0.0f, 1.0f);
}

void MotionEngine::ClearMusicDanceOverride() {
    music_dance_active_ = false;
    music_blend_alpha_ = 0.0f;
}

void MotionEngine::StartClip(const MotionClip& clip) {
    if (clip.keyframes == nullptr || clip.count == 0) {
        return;
    }
    active_clip_ = &clip;
    keyframe_idx_ = 0;
    auto_detach_after_settle_ = clip.auto_detach_on_finish;
    const auto& kf = clip.keyframes[0];
    BeginSegment(kf.pan_deg, kf.tilt_deg, kf.duration_ms, kf.hold_ms, kf.ease, kf.gaze_x, kf.gaze_y);
}

void MotionEngine::BeginSegment(float target_pan, float target_tilt, uint16_t duration_ms,
                                uint16_t hold_ms, EaseType ease, float gaze_x, float gaze_y) {
    bool clamped = false;
    pan_.start_deg  = pan_.pos_deg;
    tilt_.start_deg = tilt_.pos_deg;
    pan_.target_deg  = ClampAxis(ServoAxis::kPan, target_pan, clamped);
    tilt_.target_deg = ClampAxis(ServoAxis::kTilt, target_tilt, clamped);
    telemetry_.soft_limit_clamped = clamped;

    seg_ease_ = ease;
    seg_duration_s_ = std::max(0.04f, static_cast<float>(duration_ms) * 0.001f);
    seg_elapsed_s_ = 0.0f;
    seg_hold_s_ = static_cast<float>(hold_ms) * 0.001f;
    seg_hold_elapsed_s_ = 0.0f;
    seg_in_hold_ = false;

    pan_.settle_timer_s = 0.0f;
    tilt_.settle_timer_s = 0.0f;

    coupled_gaze_x_ = ClampF(gaze_x, -1.0f, 1.0f);
    coupled_gaze_y_ = ClampF(gaze_y, -1.0f, 1.0f);
}

float MotionEngine::EvalEase(EaseType ease, float t) {
    t = ClampF(t, 0.0f, 1.0f);
    switch (ease) {
        case EaseType::kMinJerk: {
            // 5th-order minimum-jerk polynomial: zero velocity and zero acceleration at t=0 and t=1
            const float t2 = t * t;
            const float t3 = t2 * t;
            return t3 * (10.0f - 15.0f * t + 6.0f * t2);
        }
        case EaseType::kEaseOutBack: {
            // Subtle expressive overshoot (~6%) for happy/surprised motions
            constexpr float c1 = 1.15f;
            constexpr float c3 = c1 + 1.0f;
            const float u = t - 1.0f;
            return 1.0f + c3 * u * u * u + c1 * u * u;
        }
        case EaseType::kSpringDamped:
        case EaseType::kLinearClamped:
        default:
            return t;
    }
}

float MotionEngine::ClampAxis(ServoAxis axis, float deg, bool& clamped) const {
    const float lo = (axis == ServoAxis::kPan)
                         ? static_cast<float>(cal_.pan_min_decideg) * 0.1f
                         : static_cast<float>(cal_.tilt_min_decideg) * 0.1f;
    const float hi = (axis == ServoAxis::kPan)
                         ? static_cast<float>(cal_.pan_max_decideg) * 0.1f
                         : static_cast<float>(cal_.tilt_max_decideg) * 0.1f;
    if (deg < lo) {
        clamped = true;
        return lo;
    }
    if (deg > hi) {
        clamped = true;
        return hi;
    }
    return deg;
}

uint16_t MotionEngine::AngleToPulseUs(ServoAxis axis, float deg) const {
    const bool invert = (axis == ServoAxis::kPan) ? (cal_.pan_invert != 0U) : (cal_.tilt_invert != 0U);
    const uint16_t center = (axis == ServoAxis::kPan) ? cal_.pan_center_us : cal_.tilt_center_us;
    const float signed_deg = invert ? -deg : deg;
    const float pulse = static_cast<float>(center) + signed_deg * (static_cast<float>(cal_.us_per_90deg) / 90.0f);
    return static_cast<uint16_t>(ClampF(std::lround(pulse), 500.0f, 2500.0f));
}

void MotionEngine::StepAxis(ServoAxis axis, AxisState& st, float desired_pos, float dt_s, bool allow_detach) {
    bool dummy_clamped = false;
    desired_pos = ClampAxis(axis, desired_pos, dummy_clamped);

    const float err = desired_pos - st.pos_deg;
    // Critically-damped velocity command toward trajectory reference, clamped by max_vel & max_acc
    const bool scene=scene_mode_!=SceneServoMode::kRelease && device_state_!=DeviceUiState::kListening;
    const float velocity=scene?std::min(scene_limits_.max_vel_dps,limits_.max_vel_dps):limits_.max_vel_dps;
    const float acceleration=scene?std::min(scene_limits_.max_acc_dps2,limits_.max_acc_dps2):limits_.max_acc_dps2;
    const float desired_vel = ClampF(err / std::max(dt_s, 0.02f), -velocity, velocity);
    const float max_dv = acceleration * dt_s;
    const float new_vel = ClampF(desired_vel, st.vel_dps - max_dv, st.vel_dps + max_dv);

    st.acc_dps2 = (new_vel - st.vel_dps) / dt_s;
    st.vel_dps = new_vel;
    st.pos_deg += st.vel_dps * dt_s;
    bool position_clamped=false;
    st.pos_deg=ClampAxis(axis,st.pos_deg,position_clamped);
    if(position_clamped) {st.vel_dps=0;st.acc_dps2=0;telemetry_.soft_limit_clamped=true;}

    // Prevent micro-oscillation right on target
    if (std::fabs(desired_pos - st.pos_deg) < 0.08f && std::fabs(st.vel_dps) < 1.5f) {
        st.pos_deg = desired_pos;
        st.vel_dps = 0.0f;
        st.acc_dps2 = 0.0f;
    }

    if (allow_detach && std::fabs(desired_pos - st.pos_deg) < 0.4f && std::fabs(st.vel_dps) < 2.0f) {
        st.settle_timer_s += dt_s;
        if (st.settle_timer_s >= 0.25f) {
            if (st.attached && hal_ != nullptr) {
                hal_->Detach(axis);
            }
            st.attached = false;
            return;
        }
    } else {
        st.settle_timer_s = 0.0f;
    }

    st.attached = true;
    const uint16_t pulse_us = AngleToPulseUs(axis, st.pos_deg);
    if (hal_ != nullptr) {
        hal_->SetPulseUs(axis, pulse_us);
    }
}

void MotionEngine::Tick(uint32_t dt_ms) {
    const float dt_s = ClampF(static_cast<float>(dt_ms) * 0.001f, 0.001f, 0.050f);
    anim_time_s_ += dt_s;

    // Advance segment timeline
    float seg_t = 1.0f;
    if (!seg_in_hold_) {
        seg_elapsed_s_ += dt_s;
        seg_t = ClampF(seg_elapsed_s_ / seg_duration_s_, 0.0f, 1.0f);
        if (seg_t >= 1.0f) {
            seg_in_hold_ = true;
            seg_hold_elapsed_s_ = 0.0f;
        }
    } else {
        seg_hold_elapsed_s_ += dt_s;
        if (seg_hold_elapsed_s_ >= seg_hold_s_ && active_clip_ != nullptr) {
            const uint8_t next_idx = static_cast<uint8_t>(keyframe_idx_ + 1);
            if (next_idx < active_clip_->count) {
                keyframe_idx_ = next_idx;
                const auto& kf = active_clip_->keyframes[keyframe_idx_];
                BeginSegment(kf.pan_deg, kf.tilt_deg, kf.duration_ms, kf.hold_ms, kf.ease, kf.gaze_x, kf.gaze_y);
                seg_t = 0.0f;
            } else if (active_clip_->loop) {
                keyframe_idx_ = 0;
                const auto& kf = active_clip_->keyframes[0];
                BeginSegment(kf.pan_deg, kf.tilt_deg, kf.duration_ms, kf.hold_ms, kf.ease, kf.gaze_x, kf.gaze_y);
                seg_t = 0.0f;
            } else {
                active_clip_ = nullptr;
            }
        }
    }

    const float s = EvalEase(seg_ease_, seg_t);
    float ref_pan  = pan_.start_deg  + (pan_.target_deg  - pan_.start_deg)  * s;
    float ref_tilt = tilt_.start_deg + (tilt_.target_deg - tilt_.start_deg) * s;

    // Organic speaking head bob proportional to TTS audio RMS
    if (!IsSceneOwned() && device_state_ == DeviceUiState::kSpeaking && audio_rms_ > 0.05f) {
        ref_tilt += std::sin(anim_time_s_ * 6.5f) * (3.5f * audio_rms_);
        ref_pan  += std::sin(anim_time_s_ * 3.1f) * (4.5f * audio_rms_);
    }

    // Beat-locked 2-DOF dance blend (active only in kIdle; yields immediately on any state change)
    if (device_state_ != DeviceUiState::kIdle) {
        music_dance_active_ = false;
        music_blend_alpha_ = 0.0f;
    } else if (music_dance_active_ && music_blend_alpha_ > 0.001f) {
        ref_pan  += (music_pan_deg_  - ref_pan)  * music_blend_alpha_;
        ref_tilt += (music_tilt_deg_ - ref_tilt) * music_blend_alpha_;
        coupled_gaze_x_ = music_gaze_x_;
        coupled_gaze_y_ = music_gaze_y_;
    }

    if (scene_mode_ != SceneServoMode::kRelease && device_state_ != DeviceUiState::kListening) {
        ref_pan = scene_pan_;
        ref_tilt = scene_tilt_;
        if (scene_mode_ == SceneServoMode::kTrack) {
            // The 16 ms display producer and 20 ms servo loop sample at different
            // rates. Two short filter stages soften the held reference steps.
            constexpr float kReferenceTimeConstantS = 0.015f;
            const float alpha = dt_s / (kReferenceTimeConstantS + dt_s);
            const auto filter_reference = [alpha](AxisState& axis, float target) {
                axis.scene_filter_input_deg += alpha * (target - axis.scene_filter_input_deg);
                axis.scene_filter_output_deg += alpha *
                    (axis.scene_filter_input_deg - axis.scene_filter_output_deg);
                return axis.scene_filter_output_deg;
            };
            ref_pan = filter_reference(pan_, ref_pan);
            ref_tilt = filter_reference(tilt_, ref_tilt);
        }
    }
    const bool allow_detach = auto_detach_after_settle_ && (active_clip_ == nullptr) && seg_in_hold_ && !IsMusicDanceActive();
    StepAxis(ServoAxis::kPan,  pan_,  ref_pan,  dt_s, allow_detach);
    StepAxis(ServoAxis::kTilt, tilt_, ref_tilt, dt_s, allow_detach);

    if(scene_recovery_) {
        if(std::fabs(pan_.pos_deg)<.4f && std::fabs(tilt_.pos_deg)<.4f && std::fabs(pan_.vel_dps)<2 && std::fabs(tilt_.vel_dps)<2)scene_recovery_settle_+=dt_s;
        else scene_recovery_settle_=0;
        if(scene_recovery_settle_>=.25f)scene_recovery_=false;
    }
    // Estimate combined 2x MG90S current draw (mA) for brownout-margin telemetry
    auto axis_ma = [](const AxisState& st) -> float {
        if (!st.attached) return 8.0f; // Servo quiescent electronics current
        const float vel_load = std::fabs(st.vel_dps) * 1.15f;
        const float acc_load = std::fabs(st.acc_dps2) * 0.35f;
        return ClampF(28.0f + vel_load + acc_load, 28.0f, 820.0f);
    };
    est_current_ma_ = axis_ma(pan_) + axis_ma(tilt_);

    telemetry_.pan_deg         = pan_.pos_deg;
    telemetry_.tilt_deg        = tilt_.pos_deg;
    telemetry_.pan_target_deg  = pan_.target_deg;
    telemetry_.tilt_target_deg = tilt_.target_deg;
    telemetry_.pan_vel_dps     = pan_.vel_dps;
    telemetry_.tilt_vel_dps    = tilt_.vel_dps;
    telemetry_.pan_pulse_us    = AngleToPulseUs(ServoAxis::kPan, pan_.pos_deg);
    telemetry_.tilt_pulse_us   = AngleToPulseUs(ServoAxis::kTilt, tilt_.pos_deg);
    telemetry_.pan_attached    = pan_.attached;
    telemetry_.tilt_attached   = tilt_.attached;
}

} // namespace deskbot
