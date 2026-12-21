#pragma once

#include "deskbot_imu_types.h"
#include <cstdint>

namespace deskbot {

// Portable 50 Hz 6-axis IMU fusion, self-motion suppressor, and 10-scenario classifier.
// Zero dynamic memory allocation during Update().
class DeskbotImuEngine {
public:
    DeskbotImuEngine() = default;

    void Init(const ImuCalibrationNvs& cal = MakeDefaultImuCalibration());
    void ResetState();

    void SetCalibration(const ImuCalibrationNvs& cal);
    const ImuCalibrationNvs& GetCalibration() const { return cal_; }

    // Collects 50 stationary samples (~1s @ 50 Hz) to zero gyro biases and resting angles.
    void BeginCalibration(uint16_t sample_count = 50U);
    bool IsCalibrating() const { return calibrating_; }
    bool ConsumeCalibrationFinished();

    // Advance filter and classifier by dt_ms (typically 20 ms at 50 Hz).
    ImuEvent Update(const ImuRawSample& raw, const ImuServoHint& hint, uint32_t dt_ms);

    const ImuPose& GetPose() const { return pose_; }
    ImuEventType GetLastEvent() const { return last_event_type_; }

private:
    bool CooldownReady(uint32_t now_ms, uint32_t last_ms, uint32_t cd_ms) const;

    ImuCalibrationNvs cal_ = MakeDefaultImuCalibration();
    ImuPose pose_{};
    ImuEventType last_event_type_ = ImuEventType::kNone;

    bool filter_primed_ = false;
    float grav_x_ = 0.0f;
    float grav_y_ = 0.0f;
    float grav_z_ = 1.0f;
    float pitch_raw_deg_ = 0.0f;
    float roll_raw_deg_ = 0.0f;

    uint32_t sim_time_ms_ = 0U;
    uint32_t still_ms_ = 0U;
    uint32_t freefall_ms_ = 0U;
    uint32_t stall_ms_ = 0U;
    uint32_t upside_ms_ = 0U;
    uint32_t tilt_ms_ = 0U;
    uint32_t pickup_ms_ = 0U;
    uint32_t putdown_ms_ = 0U;

    uint32_t shake_active_ms_ = 0U;
    uint32_t shake_idle_ms_ = 0U;
    float shake_peak_ = 0.0f;

    uint32_t last_knock_ms_ = 0U;
    uint32_t knock_calm_ms_ = 100U;
    bool has_first_knock_ = false;

    uint32_t nudge_active_ms_ = 0U;
    float nudge_angle_deg_ = 0.0f;

    // Cooldown timestamps
    uint32_t last_freefall_ev_ms_ = 0U;
    uint32_t last_impact_ev_ms_ = 0U;
    uint32_t last_stall_ev_ms_ = 0U;
    uint32_t last_shake_ev_ms_ = 0U;
    uint32_t last_alarm_ev_ms_ = 0U;
    uint32_t last_knock_ev_ms_ = 0U;
    uint32_t last_nudge_ev_ms_ = 0U;

    // Stationary calibration accumulator
    bool calibrating_ = false;
    bool calibration_just_finished_ = false;
    uint16_t cal_target_samples_ = 50U;
    uint16_t cal_collected_ = 0U;
    double sum_gx_ = 0.0;
    double sum_gy_ = 0.0;
    double sum_gz_ = 0.0;
    double sum_pitch_ = 0.0;
    double sum_roll_ = 0.0;
};

} // namespace deskbot
