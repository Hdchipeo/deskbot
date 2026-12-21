#pragma once
#include <algorithm>
#include "deskbot_imu_types.h"
#include "deskbot_motion_types.h"
#include <cmath>

namespace deskbot_fw {
// Pure 50 Hz estimator. The board owns the PWM interlock, session and persistence.
struct AutoCalibration {
    enum Stage { Countdown, Still, Pan, Tilt, Save, Done, NoLimits, NoPose,
                 Stopped, Unstable, Sensor, Busy, Power, Lost, PanError, TiltError, WriteError, Locked };
    static bool Running(Stage s) { return s <= Save; }
    static const char* Message(Stage s) {
        switch (s) {
            case Countdown: return "Đặt Nemo trên mặt phẳng.\nThả tay và để đầu xoay tự do.";
            case Still: return "Đang đo IMU\nGiữ yên Nemo một chút.";
            case Pan: return "Đang thử xoay ngang\nĐừng chạm vào đầu Nemo.";
            case Tilt: return "Đang thử cúi và ngẩng\nĐừng chạm vào đầu Nemo.";
            case Save: return "Đang lưu kết quả";
            case Done: return "Đã hiệu chuẩn IMU.\nCả hai servo phản hồi tốt.";
            case NoLimits: return "Đã hiệu chuẩn IMU.\nMở IMU → Servo để đặt mốc\ntrước khi thử servo.";
            case NoPose: return "Đã hiệu chuẩn IMU.\nChưa thử servo. Để đầu ở giữa\nrồi thử lại khi Nemo rảnh.";
            case Stopped: return "Đã dừng theo yêu cầu.";
            case Unstable: return "Nemo vẫn đang rung.\nĐặt trên bàn chắc rồi thử lại.";
            case Sensor: return "Mất tín hiệu IMU.\nKiểm tra cảm biến.";
            case Busy: return "Nemo đang bận.\nThử lại khi Nemo rảnh.";
            case Power: return "Kiểm tra nguồn hoặc sạc pin\ntrước khi thử lại.";
            case Lost: return "Mất kết nối với app.\nNemo đã dừng.";
            case PanError: return "Xoay ngang chưa đạt.\nKiểm tra vật cản và servo.";
            case TiltError: return "Cúi và ngẩng chưa đạt.\nKiểm tra vật cản và servo.";
            case WriteError: return "Chưa lưu được kết quả.\nKiểm tra bộ nhớ.";
            case Locked: return "Cần đặt lại mốc.\nMở IMU và làm theo hướng dẫn.";
        }
        return "";
    }

    deskbot::ImuCalibrationNvs candidate{};
    Stage stage = Countdown, result = Done;
    uint32_t start = 0, last = 0, leg_start = 0;
    int count = 0, leg = 0, quiet = 0;
    float pan = 0, tilt = 0, yaw = 0, pitch0 = 0, offset = 0;
    float sx = 0, sy = 0, sz = 0, pitch_sum = 0;
    deskbot::ImuRawSample first{};
    int pan_sign = 0, tilt_sign = 0;

    void Begin(uint32_t now, const deskbot::ImuCalibrationNvs& cal,
               const deskbot::ServoCalibrationNvs& cfg, const deskbot::MotionTelemetry& pose,
               bool confirmed) {
        *this = AutoCalibration{};
        start = now;
        candidate = cal;
        pan = pose.pan_deg;
        tilt = pose.tilt_deg;
        if (!confirmed || !deskbot::ValidateServoCalibration(cfg)) result = NoLimits;
        // Only start within the verified envelope, with 1° extra tracking margin.
        else if (!pose.pan_attached || !pose.tilt_attached ||
                 std::fabs(pose.pan_vel_dps) > 10 || std::fabs(pose.tilt_vel_dps) > 10 ||
                 std::fabs(pan) > 6 || std::fabs(tilt) > 6 ||
                 pan - 6 < cfg.pan_min_decideg / 10.f || pan + 6 > cfg.pan_max_decideg / 10.f ||
                 tilt - 6 < cfg.tilt_min_decideg / 10.f || tilt + 6 > cfg.tilt_max_decideg / 10.f)
            result = NoPose;
    }

    void Feed(const deskbot::ImuRawSample& s) {
        const uint32_t now = s.timestamp_ms, dt = now - last;
        const float a = std::sqrt(s.ax_g*s.ax_g + s.ay_g*s.ay_g + s.az_g*s.az_g);
        const float g = std::sqrt(s.gx_dps*s.gx_dps + s.gy_dps*s.gy_dps + s.gz_dps*s.gz_dps);
        if ((last && (!dt || dt > 80)) || !(a > .75f && a < 1.25f && g < 120)) {
            stage = Sensor;
            return;
        }
        last = now;
        const float pitch = std::atan2(s.ay_g, std::hypot(s.ax_g,s.az_g)) * 57.29578f;
        if (stage == Countdown && now - start < 3000) return;
        if (stage == Countdown || stage == Still) {
            stage = Still;
            if (now - start > 13000) { stage = Unstable; return; }
            if (!count) first = s;
            if (g > 4 || std::fabs(a - 1) > .08f ||
                std::fabs(s.ax_g-first.ax_g) > .02f || std::fabs(s.ay_g-first.ay_g) > .02f ||
                std::fabs(s.az_g-first.az_g) > .02f || std::fabs(s.gx_dps-first.gx_dps) > 2.5f ||
                std::fabs(s.gy_dps-first.gy_dps) > 2.5f || std::fabs(s.gz_dps-first.gz_dps) > 2.5f) {
                count = 0;
                sx = sy = sz = pitch_sum = 0;
                return;
            }
            sx += s.gx_dps; sy += s.gy_dps; sz += s.gz_dps; pitch_sum += pitch;
            if (++count < 50) return;
            candidate.gx_bias_dps = sx / count;
            candidate.gy_bias_dps = sy / count;
            candidate.gz_bias_dps = sz / count;
            deskbot::FinalizeImuCalibration(candidate);
            pitch0 = pitch_sum / count;
            // The PCB is inclined even at mechanical zero on DB-001. Only
            // allow that offset when both attached axes are at verified zero.
            const bool centered = std::fabs(pan) <= .5f && std::fabs(tilt) <= .5f;
            if (result == Done && (s.az_g < .85f || std::fabs(s.ax_g) > .15f ||
                                   std::fabs(pitch0) > (centered ? 27.f : 15.f))) result = NoPose;
            stage = result == Done ? Pan : Save;
            leg_start = now;
            return;
        }
        if (stage != Pan && stage != Tilt) return;
        const Stage failure = stage == Pan ? PanError : TiltError;
        yaw += ((s.gx_dps-candidate.gx_bias_dps)*s.ax_g +
                (s.gy_dps-candidate.gy_bias_dps)*s.ay_g +
                (s.gz_dps-candidate.gz_bias_dps)*s.az_g) / a * dt * .001f;
        const float vertical = pitch - pitch0;
        const float measured = stage == Pan ? yaw : vertical;
        const float cross = stage == Pan ? vertical : yaw;
        const uint32_t elapsed = now - leg_start;
        if (s.az_g < .75f || std::fabs(s.ax_g-first.ax_g) > .12f ||
            std::fabs(cross) > 3 || std::fabs(measured) > 9 || elapsed > 1800) {
            stage = failure;
            return;
        }
        // Four low-speed legs per axis, always returning to the initial command.
        constexpr float targets[] = {0, 5, 0, -5, 0};
        const float t = std::min(1.f, elapsed / 600.f);
        offset = targets[leg] + (targets[leg+1]-targets[leg]) * t*t*(3-2*t);
        quiet = elapsed >= 650 && g < 5 && std::fabs(a-1) < .08f ? quiet+1 : 0;
        if (quiet < 10) return;
        // Learn the mounting polarity on the first excursion. The opposite leg
        // must reverse the measured direction and both returns must be centered.
        int& sign = stage == Pan ? pan_sign : tilt_sign;
        if (!leg) sign = measured > 0 ? 1 : -1;
        if (std::fabs(measured * sign - targets[leg+1]) > 2.5f) {
            stage = failure;
            return;
        }
        quiet = 0;
        leg_start = now;
        if (++leg == 4) {
            leg = 0;
            stage = stage == Pan ? Tilt : Save;
        }
    }
};
} // namespace deskbot_fw
