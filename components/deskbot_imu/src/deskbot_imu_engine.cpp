#include "deskbot_imu_engine.h"

#include <algorithm>
#include <cmath>

namespace deskbot {

namespace {

constexpr float kRadToDeg = 57.2957795f;

float Norm3(float x, float y, float z) {
    return std::sqrt(x * x + y * y + z * z);
}

} // namespace

void DeskbotImuEngine::Init(const ImuCalibrationNvs& cal) {
    SetCalibration(cal);
    ResetState();
}

void DeskbotImuEngine::ResetState() {
    pose_ = ImuPose{};
    last_event_type_ = ImuEventType::kNone;
    filter_primed_ = false;
    grav_x_ = 0.0f;
    grav_y_ = 0.0f;
    grav_z_ = 1.0f;
    pitch_raw_deg_ = 0.0f;
    roll_raw_deg_ = 0.0f;

    sim_time_ms_ = 0U;
    still_ms_ = 0U;
    freefall_ms_ = 0U;
    stall_ms_ = 0U;
    upside_ms_ = 0U;
    tilt_ms_ = 0U;
    pickup_ms_ = 0U;
    putdown_ms_ = 0U;

    shake_active_ms_ = 0U;
    shake_idle_ms_ = 0U;
    shake_peak_ = 0.0f;

    last_knock_ms_ = 0U;
    knock_calm_ms_ = 100U;
    has_first_knock_ = false;

    nudge_active_ms_ = 0U;
    nudge_angle_deg_ = 0.0f;

    last_freefall_ev_ms_ = 0U;
    last_impact_ev_ms_ = 0U;
    last_stall_ev_ms_ = 0U;
    last_shake_ev_ms_ = 0U;
    last_alarm_ev_ms_ = 0U;
    last_knock_ev_ms_ = 0U;
    last_nudge_ev_ms_ = 0U;
}

void DeskbotImuEngine::SetCalibration(const ImuCalibrationNvs& cal) {
    cal_ = ValidateImuCalibration(cal) ? cal : MakeDefaultImuCalibration();
}

void DeskbotImuEngine::BeginCalibration(uint16_t sample_count) {
    calibrating_ = true;
    calibration_just_finished_ = false;
    cal_target_samples_ = std::max<uint16_t>(10U, sample_count);
    cal_collected_ = 0U;
    sum_gx_ = 0.0;
    sum_gy_ = 0.0;
    sum_gz_ = 0.0;
    sum_pitch_ = 0.0;
    sum_roll_ = 0.0;
}

bool DeskbotImuEngine::ConsumeCalibrationFinished() {
    const bool done = calibration_just_finished_;
    calibration_just_finished_ = false;
    return done;
}

bool DeskbotImuEngine::CooldownReady(uint32_t now_ms, uint32_t last_ms, uint32_t cd_ms) const {
    return (last_ms == 0U) || ((now_ms - last_ms) >= cd_ms);
}

ImuEvent DeskbotImuEngine::Update(const ImuRawSample& raw, const ImuServoHint& hint, uint32_t dt_ms) {
    ImuEvent out{};
    if (cal_.enabled == 0U) {
        return out;
    }

    const uint32_t dt = std::clamp<uint32_t>(dt_ms, 1U, 100U);
    sim_time_ms_ += dt;
    const float dt_s = static_cast<float>(dt) * 0.001f;

    const float total_acc = Norm3(raw.ax_g, raw.ay_g, raw.az_g);
    pose_.total_acc_g = total_acc;
    pose_.temp_c = raw.temp_c;

    const float gx = raw.gx_dps - cal_.gx_bias_dps;
    const float gy = raw.gy_dps - cal_.gy_bias_dps;
    const float gz = raw.gz_dps - cal_.gz_bias_dps;
    const float gyro_mag = Norm3(gx, gy, gz);

    const float servo_speed_dps = std::fabs(hint.pan_vel_dps) + std::fabs(hint.tilt_vel_dps);
    const float gyro_res = std::max(0.0f, gyro_mag - 1.25f * servo_speed_dps);
    pose_.gyro_res_dps = gyro_res;

    // Stationary calibration capture (raw values before subtracting old bias)
    if (calibrating_) {
        const float acc_roll = std::atan2(raw.ax_g, std::max(0.05f, std::fabs(raw.az_g))) * kRadToDeg;
        const float acc_pitch =
            std::atan2(raw.ay_g, std::max(0.05f, std::sqrt(raw.ax_g * raw.ax_g + raw.az_g * raw.az_g))) * kRadToDeg;
        sum_gx_ += static_cast<double>(raw.gx_dps);
        sum_gy_ += static_cast<double>(raw.gy_dps);
        sum_gz_ += static_cast<double>(raw.gz_dps);
        sum_pitch_ += static_cast<double>(acc_pitch);
        sum_roll_ += static_cast<double>(acc_roll);
        cal_collected_++;
        if (cal_collected_ >= cal_target_samples_) {
            const double inv = 1.0 / static_cast<double>(cal_collected_);
            cal_.gx_bias_dps = static_cast<float>(sum_gx_ * inv);
            cal_.gy_bias_dps = static_cast<float>(sum_gy_ * inv);
            cal_.gz_bias_dps = static_cast<float>(sum_gz_ * inv);
            cal_.rest_pitch_deg = static_cast<float>(sum_pitch_ * inv);
            cal_.rest_roll_deg = static_cast<float>(sum_roll_ * inv);
            FinalizeImuCalibration(cal_);
            calibrating_ = false;
            calibration_just_finished_ = true;
            filter_primed_ = false;
        }
        return out;
    }

    // Online slow gyro bias tracking when completely stationary
    if (servo_speed_dps < 2.0f && std::fabs(total_acc - 1.0f) < 0.04f && gyro_mag < 2.5f) {
        still_ms_ += dt;
        if (still_ms_ >= 3000U) {
            constexpr float kBiasAlpha = 0.002f;
            cal_.gx_bias_dps += kBiasAlpha * gx;
            cal_.gy_bias_dps += kBiasAlpha * gy;
            cal_.gz_bias_dps += kBiasAlpha * gz;
        }
    } else {
        still_ms_ = 0U;
    }

    // Gravity low-pass filter & linear acceleration residual
    if (!filter_primed_) {
        grav_x_ = raw.ax_g;
        grav_y_ = raw.ay_g;
        grav_z_ = raw.az_g;
        roll_raw_deg_ = std::atan2(raw.ax_g, raw.az_g) * kRadToDeg;
        pitch_raw_deg_ = std::atan2(raw.ay_g, std::sqrt(raw.ax_g * raw.ax_g + raw.az_g * raw.az_g)) * kRadToDeg;
        filter_primed_ = true;
    } else {
        constexpr float kGravAlpha = 0.90f;
        grav_x_ = kGravAlpha * grav_x_ + (1.0f - kGravAlpha) * raw.ax_g;
        grav_y_ = kGravAlpha * grav_y_ + (1.0f - kGravAlpha) * raw.ay_g;
        grav_z_ = kGravAlpha * grav_z_ + (1.0f - kGravAlpha) * raw.az_g;

        const float acc_roll = std::atan2(raw.ax_g, raw.az_g) * kRadToDeg;
        const float acc_pitch = std::atan2(raw.ay_g, std::sqrt(raw.ax_g * raw.ax_g + raw.az_g * raw.az_g)) * kRadToDeg;
        constexpr float kCompAlpha = 0.96f;
        roll_raw_deg_ = kCompAlpha * (roll_raw_deg_ - gy * dt_s) + (1.0f - kCompAlpha) * acc_roll;
        pitch_raw_deg_ = kCompAlpha * (pitch_raw_deg_ + gx * dt_s) + (1.0f - kCompAlpha) * acc_pitch;
    }

    pose_.roll_deg = roll_raw_deg_ - cal_.rest_roll_deg;
    pose_.pitch_deg = pitch_raw_deg_ - cal_.rest_pitch_deg;
    pose_.lin_ax_g = raw.ax_g - grav_x_;
    pose_.lin_ay_g = raw.ay_g - grav_y_;
    pose_.lin_az_g = raw.az_g - grav_z_;
    const float lin_acc_mag = Norm3(pose_.lin_ax_g, pose_.lin_ay_g, pose_.lin_az_g);

    auto emit = [&](ImuEventType type, float intensity, float angle_deg) {
        out.type = type;
        out.intensity = intensity;
        out.angle_deg = angle_deg;
        out.timestamp_ms = sim_time_ms_;
        last_event_type_ = type;
        return out;
    };

    // 1. Free-fall shield (highest safety priority)
    if (total_acc < 0.28f) {
        freefall_ms_ += dt;
        if (freefall_ms_ >= 120U && CooldownReady(sim_time_ms_, last_freefall_ev_ms_, 1500U)) {
            last_freefall_ev_ms_ = sim_time_ms_;
            return emit(ImuEventType::kFreeFall, 1.0f - total_acc, 0.0f);
        }
    } else {
        freefall_ms_ = 0U;
    }

    // 2. Heavy impact shock
    if (total_acc > 3.2f && CooldownReady(sim_time_ms_, last_impact_ev_ms_, 1500U)) {
        last_impact_ev_ms_ = sim_time_ms_;
        return emit(ImuEventType::kImpactShock, total_acc, 0.0f);
    }

    // 3. Servo stall guard (servo commanded fast, but head is physically blocked)
    if ((hint.pan_attached || hint.tilt_attached) && servo_speed_dps > 35.0f && gyro_mag < 5.0f) {
        stall_ms_ += dt;
        if (stall_ms_ >= 350U) {
            pose_.stall_detected = true;
            if (CooldownReady(sim_time_ms_, last_stall_ev_ms_, 2000U)) {
                last_stall_ev_ms_ = sim_time_ms_;
                return emit(ImuEventType::kServoStall, servo_speed_dps, 0.0f);
            }
        }
    } else {
        stall_ms_ = 0U;
        pose_.stall_detected = false;
    }

    // 4. Upside-down detection
    if (raw.az_g < -0.70f) {
        upside_ms_ += dt;
        if (upside_ms_ >= 500U && !pose_.upside_down) {
            pose_.upside_down = true;
            pose_.tilted_side = false;
            return emit(ImuEventType::kUpsideDown, -raw.az_g, pose_.roll_deg);
        }
    } else {
        upside_ms_ = 0U;
        if (raw.az_g > -0.30f) {
            pose_.upside_down = false;
        }
    }

    // 5. Tilted sideways (Roll axis has no servo -> nearly 0 servo artifact)
    if (!pose_.upside_down && std::fabs(pose_.roll_deg) > 24.0f && gyro_res < 120.0f) {
        tilt_ms_ += dt;
        if (tilt_ms_ >= 400U && !pose_.tilted_side) {
            pose_.tilted_side = true;
            return emit(ImuEventType::kTiltedSide, std::fabs(pose_.roll_deg), pose_.roll_deg);
        }
    } else {
        tilt_ms_ = 0U;
        if (std::fabs(pose_.roll_deg) < 16.0f) {
            pose_.tilted_side = false;
        }
    }

    // 6. Shaking classifier (Alarm shake / Dizzy shake / Quick shake roll)
    const bool shaking_now = (gyro_res > 220.0f) || (lin_acc_mag > 0.85f && servo_speed_dps < 40.0f);
    if (shaking_now) {
        shake_active_ms_ += dt;
        shake_idle_ms_ = 0U;
        shake_peak_ = std::max(shake_peak_, std::max(gyro_res / 300.0f, lin_acc_mag));

        if (hint.alarm_ringing && shake_active_ms_ >= 500U &&
            CooldownReady(sim_time_ms_, last_alarm_ev_ms_, 1500U)) {
            last_alarm_ev_ms_ = sim_time_ms_;
            const float peak = shake_peak_;
            shake_active_ms_ = 0U;
            shake_peak_ = 0.0f;
            return emit(ImuEventType::kAlarmShake, peak, 0.0f);
        }
        if (shake_active_ms_ >= 900U && CooldownReady(sim_time_ms_, last_shake_ev_ms_, 2500U)) {
            last_shake_ev_ms_ = sim_time_ms_;
            const float peak = shake_peak_;
            shake_active_ms_ = 0U;
            shake_peak_ = 0.0f;
            return emit(ImuEventType::kDizzyShake, peak, 0.0f);
        }
    } else if (shake_active_ms_ > 0U) {
        shake_idle_ms_ += dt;
        if (shake_idle_ms_ >= 160U) {
            if (shake_active_ms_ >= 300U && shake_active_ms_ < 900U &&
                CooldownReady(sim_time_ms_, last_shake_ev_ms_, 1500U)) {
                last_shake_ev_ms_ = sim_time_ms_;
                const float peak = shake_peak_;
                shake_active_ms_ = 0U;
                shake_idle_ms_ = 0U;
                shake_peak_ = 0.0f;
                return emit(ImuEventType::kQuickShakeRoll, peak, 0.0f);
            }
            shake_active_ms_ = 0U;
            shake_idle_ms_ = 0U;
            shake_peak_ = 0.0f;
        }
    }

    // 7. Picked-up & Put-down
    if (!pose_.upside_down && servo_speed_dps < 8.0f &&
        lin_acc_mag >= 0.12f && lin_acc_mag <= 0.70f) {
        pickup_ms_ += dt;
        putdown_ms_ = 0U;
        if (pickup_ms_ >= 450U && !pose_.picked_up) {
            pose_.picked_up = true;
            return emit(ImuEventType::kPickedUp, lin_acc_mag, 0.0f);
        }
    } else if (pose_.picked_up && lin_acc_mag < 0.05f && gyro_res < 8.0f) {
        pickup_ms_ = 0U;
        putdown_ms_ += dt;
        if (putdown_ms_ >= 500U) {
            pose_.picked_up = false;
            putdown_ms_ = 0U;
            return emit(ImuEventType::kPutDown, 1.0f, 0.0f);
        }
    } else {
        pickup_ms_ = 0U;
        putdown_ms_ = 0U;
    }

    // 8. Desk Double-Knock Wake (muted during self audio, servo motion, or handheld)
    if (cal_.knock_wake_enabled != 0U && !hint.audio_playing &&
        servo_speed_dps < 5.0f && !pose_.picked_up && !pose_.upside_down) {
        const float az_imp = std::fabs(pose_.lin_az_g);
        if (az_imp >= 0.35f && az_imp <= 1.60f && knock_calm_ms_ >= 60U) {
            knock_calm_ms_ = 0U;
            if (has_first_knock_) {
                const uint32_t gap = sim_time_ms_ - last_knock_ms_;
                if (gap >= 120U && gap <= 450U && CooldownReady(sim_time_ms_, last_knock_ev_ms_, 1200U)) {
                    has_first_knock_ = false;
                    last_knock_ev_ms_ = sim_time_ms_;
                    return emit(ImuEventType::kDeskDoubleKnock, az_imp, 0.0f);
                }
            }
            has_first_knock_ = true;
            last_knock_ms_ = sim_time_ms_;
        } else if (az_imp < 0.15f) {
            knock_calm_ms_ = std::min<uint32_t>(1000U, knock_calm_ms_ + dt);
        }
        if (has_first_knock_ && (sim_time_ms_ - last_knock_ms_) > 450U) {
            has_first_knock_ = false;
        }
    } else {
        has_first_knock_ = false;
        knock_calm_ms_ = 0U;
    }

    // 9. Compliant manual head nudge (when both servos are detached)
    if (!hint.pan_attached && !hint.tilt_attached && !pose_.picked_up && !pose_.upside_down) {
        if (gyro_mag >= 12.0f && gyro_mag <= 140.0f) {
            nudge_active_ms_ += dt;
            nudge_angle_deg_ += gz * dt_s;
        } else if (nudge_active_ms_ > 0U && gyro_mag < 6.0f) {
            if (nudge_active_ms_ >= 180U && std::fabs(nudge_angle_deg_) >= 5.0f &&
                CooldownReady(sim_time_ms_, last_nudge_ev_ms_, 1000U)) {
                last_nudge_ev_ms_ = sim_time_ms_;
                const float ang = nudge_angle_deg_;
                nudge_active_ms_ = 0U;
                nudge_angle_deg_ = 0.0f;
                return emit(ImuEventType::kManualHeadNudge, std::fabs(ang), ang);
            }
            nudge_active_ms_ = 0U;
            nudge_angle_deg_ = 0.0f;
        } else if (gyro_mag > 140.0f) {
            nudge_active_ms_ = 0U;
            nudge_angle_deg_ = 0.0f;
        }
    } else {
        nudge_active_ms_ = 0U;
        nudge_angle_deg_ = 0.0f;
    }

    return out;
}

} // namespace deskbot
