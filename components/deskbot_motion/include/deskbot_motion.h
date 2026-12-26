#pragma once

#include "deskbot_eyes_types.h"
#include "deskbot_motion_types.h"
#include <cstddef>
#include <cstdint>

namespace deskbot {

enum class GestureId : uint8_t {
    kHome = 0,
    kNodYes,
    kShakeNo,
    kLookAround,
    kWakeUp,
    kCount
};

struct MotionClip {
    const MotionKeyframe* keyframes;
    uint8_t count;
    bool loop;
    bool auto_detach_on_finish;
};

struct MotionLimits {
    float max_vel_dps  = 160.0f; // Smooth & gear-safe for MG90S
    float max_acc_dps2 = 520.0f; // Prevents current spikes & mechanical shock
};

// Portable 2-DOF (Pan/Tilt) smooth trajectory planner & choreography sequencer.
// Zero dynamic memory allocation in Tick(); deterministic 50 Hz (20 ms) control loop.
class MotionEngine {
public:
    MotionEngine() = default;

    void Init(IServoHal* hal,
              const ServoCalibrationNvs& calibration = MakeDefaultServoCalibration(),
              const MotionLimits& limits = MotionLimits{});

    void SetCalibration(const ServoCalibrationNvs& calibration);
    const ServoCalibrationNvs& GetCalibration() const { return cal_; }

    void SetLimits(const MotionLimits& limits) { limits_ = limits; }
    const MotionLimits& GetLimits() const { return limits_; }

    // Trigger emotion-coupled choreography (21 Xiaozhi emotions).
    void PlayEmotion(EmotionId emotion);

    // Trigger explicit MCP/UI gesture.
    void PlayGesture(GestureId gesture);

    // Synchronize with Xiaozhi device state (enables Quiet-Listen PWM detach).
    void SetDeviceState(DeviceUiState state);

    // Direct target override (e.g., manual slider, MCP look_at, touch tracking).
    void SetTargetPose(float pan_deg, float tilt_deg, float duration_ms = 350.0f,
                       EaseType ease = EaseType::kMinJerk);

    // Immediately detach both servo axes and reset internal velocity/clip state for physical safety.
    void EmergencyDetach();

    // Audio RMS [0..1] drives subtle organic head bobbing while Speaking.
    void SetAudioRms(float rms);
    void SetSceneReference(const SceneServoReference& reference);
    bool IsSceneOwned() const { return scene_mode_ != SceneServoMode::kRelease || scene_recovery_; }

    // Beat-locked 2-DOF dance override (active only in DeviceUiState::kIdle).
    void SetMusicDanceOverride(bool active, float pan_deg, float tilt_deg,
                               float gaze_x, float gaze_y, float blend_alpha);
    void ClearMusicDanceOverride();
    bool IsMusicDanceActive() const { return music_dance_active_ && music_blend_alpha_ > 0.001f; }

    // Advance physics/trajectory by dt_ms (typically 20 ms on ESP32-S3, 16 ms on macOS sim).
    void Tick(uint32_t dt_ms);

    const MotionTelemetry& GetTelemetry() const { return telemetry_; }
    float GetCoupledGazeX() const { return coupled_gaze_x_; }
    float GetCoupledGazeY() const { return coupled_gaze_y_; }
    bool  HasGazeLead() const { return active_clip_ != nullptr || IsMusicDanceActive(); }
    float GetEstimatedCurrentMa() const { return est_current_ma_; }

    static const MotionClip& GetEmotionClip(EmotionId emotion);
    static const MotionClip& GetGestureClip(GestureId gesture);

private:
    struct AxisState {
        float pos_deg = 0.0f;
        float vel_dps = 0.0f;
        float acc_dps2 = 0.0f;
        float start_deg = 0.0f;
        float target_deg = 0.0f;
        float settle_timer_s = 0.0f;
        float scene_filter_input_deg = 0.0f;
        float scene_filter_output_deg = 0.0f;
        bool  attached = false;
    };

    void StartClip(const MotionClip& clip);
    void BeginSegment(float target_pan, float target_tilt, uint16_t duration_ms,
                      uint16_t hold_ms, EaseType ease, float gaze_x, float gaze_y);
    static float EvalEase(EaseType ease, float t);
    float ClampAxis(ServoAxis axis, float deg, bool& clamped) const;
    uint16_t AngleToPulseUs(ServoAxis axis, float deg) const;
    void StepAxis(ServoAxis axis, AxisState& st, float desired_pos, float dt_s, bool allow_detach);

    IServoHal* hal_ = nullptr;
    ServoCalibrationNvs cal_ = MakeDefaultServoCalibration();
    MotionLimits limits_{};

    AxisState pan_{};
    AxisState tilt_{};

    DeviceUiState device_state_ = DeviceUiState::kIdle;
    float audio_rms_ = 0.0f;
    float anim_time_s_ = 0.0f;

    const MotionClip* active_clip_ = nullptr;
    uint8_t keyframe_idx_ = 0;

    EaseType seg_ease_ = EaseType::kMinJerk;
    float seg_duration_s_ = 0.4f;
    float seg_elapsed_s_ = 0.0f;
    float seg_hold_s_ = 0.0f;
    float seg_hold_elapsed_s_ = 0.0f;
    bool  seg_in_hold_ = false;
    bool  auto_detach_after_settle_ = false;

    float coupled_gaze_x_ = 0.0f;
    float coupled_gaze_y_ = 0.0f;
    float est_current_ma_ = 25.0f;

    bool  music_dance_active_ = false;
    float music_pan_deg_ = 0.0f;
    float music_tilt_deg_ = 0.0f;
    float music_gaze_x_ = 0.0f;
    float music_gaze_y_ = 0.0f;
    float music_blend_alpha_ = 0.0f;

    SceneServoMode scene_mode_ = SceneServoMode::kRelease;
    bool scene_recovery_ = false;
    float scene_recovery_settle_ = 0;
    uint32_t scene_generation_ = 0;
    float scene_pan_ = 0, scene_tilt_ = 0;
    MotionLimits scene_limits_{};
    MotionTelemetry telemetry_{};
};

} // namespace deskbot
