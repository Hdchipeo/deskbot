#pragma once

#include "deskbot_imu_types.h"
#include "deskbot_motion_types.h"
#include <algorithm>
#include <cmath>

namespace deskbot_fw {

// Only the motion task feeds this estimator. No motor commands are generated.
class ManualCalibration {
public:
    enum Stage { Idle, Sleep, Sampling, Saved, Center, Left, Right, Recenter,
                 Down, Up, Return, Review, Done, Retry, Failed };
    Stage stage = Idle;
    float yaw = 0, pitch = 0;
    int pan = 0, down = 0, up = 0;
    int correction = 0;
    bool stable = false;
    bool timed_out = false;
    static constexpr uint32_t kAxisMs = 90000;

    int SecondsLeft() const {
        return int((kAxisMs - (last_ - start_) + 999) / 1000);
    }
    bool AutoCenter() const {
        return (stage == Recenter || stage == Return) && centered_ >= 35;
    }
    void RetryAxis() {
        const int saved_pan = pan;
        Start(Center);
        pan = saved_pan;
    }

    void Start(Stage target) {
        *this = ManualCalibration{};
        stage = target;
    }

    void Miss() {
        if (stage >= Left && stage <= Review) {
            const int saved_pan = stage >= Down ? pan : 0;
            Start(Retry);
            pan = saved_pan;
        }
        if (stage == Sampling) Start(Sleep);
        quiet_ = 0;
        stable = false;
    }

    void Feed(const deskbot::ImuRawSample& s) {
        const float a = std::sqrt(s.ax_g*s.ax_g + s.ay_g*s.ay_g + s.az_g*s.az_g);
        const float g = std::sqrt(s.gx_dps*s.gx_dps + s.gy_dps*s.gy_dps + s.gz_dps*s.gz_dps);
        if (!(a > 0.75f && a < 1.25f && g < 200)) { Miss(); return; }
        const uint32_t dt = s.timestamp_ms - last_;
        last_ = s.timestamp_ms;
        if (dt > 80 && (stage == Sampling || (stage >= Left && stage <= Return))) {
            Miss();
            return;
        }
        const float raw_pitch = std::atan2(s.ay_g, std::hypot(s.ax_g, s.az_g)) * 57.29578f;
        if (!pitch_primed_) {
            pitch_filt_ = raw_pitch;
            last_pitch_ = raw_pitch;
            pitch_primed_ = true;
        } else {
            // Light EMA suppresses single-sample QMI8658 accel jitter without lagging hand motion.
            pitch_filt_ += 0.25f * (raw_pitch - pitch_filt_);
        }
        pitch = pitch_filt_;
        if (stage == Review && (g > 12 || std::fabs(pitch-center_) > 5 || std::fabs(s.ax_g) > 0.18f)) {
            Miss();
            return;
        }
        if (stage >= Left && stage <= Return) {
            // Short-term yaw about gravity, with stationary bias measured at center.
            const bool expired = s.timestamp_ms - start_ >= kAxisMs;
            if (expired || s.az_g < 0.45f || std::fabs(s.ax_g) > 0.25f) {
                Miss();
                timed_out = expired;
                return;
            }
            const float rate = ((s.gx_dps-bx_)*s.ax_g + (s.gy_dps-by_)*s.ay_g +
                                (s.gz_dps-bz_)*s.az_g) / a;
            if (std::fabs(rate) > 0.4f) yaw += rate * dt * 0.001f;
            pitch -= center_;
        }
        const float dp = std::fabs(pitch_filt_ - last_pitch_);
        last_pitch_ = pitch_filt_;
        // Hysteresis + leaky counter: ignores 1-sample accel noise and screen-tap vibration,
        // while immediately clearing stability on intentional head movement.
        if (g <= 6.0f && std::fabs(a - 1.0f) <= 0.10f && dp <= 0.8f) {
            quiet_ = std::min(quiet_ + 1, 100);
        } else if (g > 15.0f || std::fabs(a - 1.0f) > 0.20f || dp > 2.5f) {
            quiet_ = 0;
        } else {
            quiet_ = std::max(quiet_ - 2, 0);
        }
        if (!stable && quiet_ >= 12) stable = true;
        else if (stable && quiet_ <= 2) stable = false;
        if (stage == Sampling) {
            if (!stable || std::fabs(pitch) > 43) { Start(Sleep); return; }
            sum_.gx_dps += s.gx_dps; sum_.gy_dps += s.gy_dps; sum_.gz_dps += s.gz_dps;
            sum_.ax_g += s.ax_g; sum_.ay_g += s.ay_g; sum_.az_g += s.az_g;
            ++count_;
        }
        if (stage == Center && quiet_ > 0) {
            const float k = 1.f / quiet_;
            bx_ += k * (s.gx_dps-bx_);
            by_ += k * (s.gy_dps-by_);
            bz_ += k * (s.gz_dps-bz_);
        }
        raw_ = s;
        centered_ = (stage == Recenter || stage == Return) && Ready() ? centered_ + 1 : 0;
    }

    int SampleCount() const { return count_; }

    bool SleepResult(deskbot::ImuCalibrationNvs& cal) {
        if (stage != Sampling || count_ < 50) return false;
        float x = sum_.ax_g, z = sum_.az_g;
        correction = 0;
        while (correction < 360 && z < std::fabs(x)) {
            const float old = x;
            x = -z;
            z = old;
            correction += 90;
        }
        if (z < 32 || std::fabs(x) > 0.25f*z) { Start(Sleep); return false; }
        cal.gx_bias_dps = sum_.gx_dps / count_;
        cal.gy_bias_dps = sum_.gy_dps / count_;
        cal.gz_bias_dps = sum_.gz_dps / count_;
        for (int i = 0; i < correction; i += 90) {
            const float old = cal.gx_bias_dps;
            cal.gx_bias_dps = -cal.gz_bias_dps;
            cal.gz_bias_dps = old;
        }
        cal.rest_pitch_deg = std::atan2(sum_.ay_g, std::hypot(x,z)) * 57.29578f;
        cal.rest_roll_deg = std::atan2(x,z) * 57.29578f;
        deskbot::FinalizeImuCalibration(cal);
        if (!deskbot::ValidateImuCalibration(cal)) { Start(Sleep); return false; }
        return true;
    }

    bool Ready() const {
        if (!stable) return false;
        switch (stage) {
            case Sleep: return std::fabs(pitch) <= 43;
            case Center: return quiet_ >= 20 && std::fabs(pitch) <= 12 &&
                                raw_.az_g >= 0.85f && std::fabs(raw_.ax_g) <= 0.15f;
            case Left:
            case Right: return std::fabs(pitch) <= 6 && std::fabs(yaw) >= 10 &&
                               std::fabs(yaw) <= 90 && (stage == Left || yaw*first_ < 0);
            case Recenter:
            case Return: return std::fabs(yaw) <= 4 && std::fabs(pitch) <= 4;
            case Down:
            case Up: return std::fabs(yaw) <= 5 && std::fabs(pitch) >= 8 &&
                            std::fabs(pitch) <= (stage == Down ? 45 : 55) &&
                            (stage == Down || pitch*first_ < 0);
            case Sampling:
            case Failed: return false;
            default: return true;
        }
    }

    void Next(const deskbot::ServoCalibrationNvs& cfg) {
        if (!Ready()) return;
        switch (stage) {
            case Sleep: stage = Sampling; return;
            case Center:
                start_ = last_;
                center_ = pitch;
                stage = pan ? Down : Left;
                break;
            case Left:
                first_ = yaw;
                stage = Right;
                break;
            case Right:
                // No absolute yaw encoder. Use the smaller side for both signs.
                pan = std::min({650, int(cfg.pan_max_decideg), -int(cfg.pan_min_decideg),
                                int(10 * std::min(std::fabs(first_),std::fabs(yaw))) - 50});
                stage = Recenter;
                break;
            case Recenter:
                start_ = last_;
                yaw = 0;
                stage = Down;
                break;
            case Down:
                first_ = pitch;
                down = std::min({200, -int(cfg.tilt_min_decideg), int(10*std::fabs(pitch))-30});
                stage = Up;
                break;
            case Up:
                up = std::min({300, int(cfg.tilt_max_decideg), int(10*std::fabs(pitch))-30});
                stage = Return;
                break;
            case Return:
                stage = Review;
                break;
            default: return;
        }
        quiet_ = 0;
        stable = false;
    }

    bool Limits(deskbot::ServoCalibrationNvs& cfg) const {
        if (stage != Review || !Ready() || pan < 50 || down < 50 || up < 50 ||
            pan > cfg.pan_max_decideg || -pan < cfg.pan_min_decideg ||
            up > cfg.tilt_max_decideg || -down < cfg.tilt_min_decideg) return false;
        cfg.pan_min_decideg = -pan;
        cfg.pan_max_decideg = pan;
        cfg.tilt_min_decideg = -down;
        cfg.tilt_max_decideg = up;
        cfg.crc32 = deskbot::ComputeCrc32(reinterpret_cast<const uint8_t*>(&cfg),
                                         offsetof(deskbot::ServoCalibrationNvs, crc32));
        return deskbot::ValidateServoCalibration(cfg);
    }

private:
    uint32_t last_ = 0, start_ = 0;
    int quiet_ = 0, count_ = 0, centered_ = 0;
    bool pitch_primed_ = false;
    float first_ = 0, center_ = 0, pitch_filt_ = 0, last_pitch_ = 0, bx_ = 0, by_ = 0, bz_ = 0;
    deskbot::ImuRawSample raw_{}, sum_{0,0,0};
};
} // namespace deskbot_fw
