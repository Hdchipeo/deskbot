#pragma once

#include "deskbot_music_types.h"

#include <cstdint>

namespace deskbot {

// Portable C++17 Zero-Allocation Beat-Locked 2-DOF Dance Choreographer.
// Converts MusicFrame + thermal telemetry into smooth Pan/Tilt/Gaze targets at 50 Hz.
class DanceEngine {
public:
    DanceEngine() = default;
    // Initial mechanical compensation from the MG90S simulation.
    static constexpr float kNodLeadMs = 40.0f;

    void Init(const MusicConfigNvs& cfg = MakeDefaultMusicConfig());
    void SetConfig(const MusicConfigNvs& cfg);
    void SetStyleOverride(DanceStyle style);
    DanceStyle GetStyleOverride() const { return style_override_; }

    // Smoothly fades out or resets dance blend state (e.g., on WakeNet/Listening/Touch).
    void Reset(bool smooth_fade = true);

    // Evaluates one 50 Hz control step (dt_ms ~ 20 ms). Zero dynamic allocation.
    DancePoseOut Step(const MusicFrame& frame, float est_current_ma, uint32_t dt_ms);

    float GetThermalScale() const { return thermal_scale_; }
    float GetContinuousDanceSeconds() const { return continuous_dance_s_; }

private:
    void StepBeatNod(const MusicFrame& frame, float dt_s, float gain);

    float nod_phase_ = 0.0f;
    float nod_amplitude_ = 0.0f;
    float pan_gain_ = 0.0f;
    int8_t phrase_beat_ = 0;
    uint8_t phrase_meter_ = 4;
    bool nod_locked_ = false;

    MusicConfigNvs cfg_ = MakeDefaultMusicConfig();
    DanceStyle style_override_ = DanceStyle::kAuto;

    float blend_alpha_ = 0.0f;
    float continuous_dance_s_ = 0.0f;
    float thermal_load_ema_ = 0.0f;
    float thermal_scale_ = 1.0f;
    bool  fading_out_ = false;
    DancePoseOut last_pose_{};
};

} // namespace deskbot
