#include "deskbot_auto_calibration.h"
#include "deskbot_motion.h"
#include <cassert>
#include <cstdio>

using A = deskbot_fw::AutoCalibration;
enum Case { Normal, Unconfirmed, Detached, Rattle, Dropped, PanStuck, TiltStuck, WrongWay, NoRoom };
static void run(Case mode, A::Stage expected) {
    auto cfg = deskbot::MakeDefaultServoCalibration();
    auto cal = deskbot::MakeDefaultImuCalibration();
    cal.rest_pitch_deg = -17;
    deskbot::FinalizeImuCalibration(cal);
    deskbot::MotionEngine motion;
    motion.Init(nullptr, cfg);
    motion.SetTargetPose(mode == NoRoom ? 64 : 0, 0, 1000, deskbot::EaseType::kMinJerk);
    for (int i = 0; i < 80; ++i) motion.Tick(20);
    if (mode == Detached) motion.EmergencyDetach();
    A test;
    deskbot::ImuRawSample s{};
    s.timestamp_ms = 0xfffff800u; // wrap during the countdown
    test.Begin(s.timestamp_ms, cal, cfg, motion.GetTelemetry(), mode != Unconfirmed);
    float prev = 0;
    for (int i = 0; i < 900 && A::Running(test.stage) && test.stage != A::Save; ++i) {
        s.timestamp_ms += mode == Dropped && i == 183 ? 100 : 20;
        const auto& pose = motion.GetTelemetry();
        float yaw = mode == PanStuck || mode == NoRoom ? 0 : pose.pan_deg;
        if (mode == WrongWay) yaw = std::fabs(yaw);
        const float pitch = mode == TiltStuck ? 0 : pose.tilt_deg * .01745329252f;
        s.ay_g = std::sin(pitch);
        s.az_g = std::cos(pitch);
        s.gz_dps = (yaw-prev)*50 + .5f;
        s.gx_dps = mode == Rattle || (mode == Normal && i == 175) ? 8 : 0;
        prev = yaw;
        test.Feed(s);
        if (test.stage == A::Pan || test.stage == A::Tilt) {
            assert(mode != Unconfirmed && mode != Detached && mode != NoRoom);
            assert(std::fabs(test.offset) <= 5.001f);
            motion.SetTargetPose(test.stage == A::Pan ? test.offset : 0,
                                 test.stage == A::Tilt ? test.offset : 0, 40,
                                 deskbot::EaseType::kLinearClamped);
            motion.Tick(20);
        }
    }
    if (test.stage == A::Save) {
        assert(deskbot::ValidateImuCalibration(test.candidate));
        assert(test.candidate.rest_pitch_deg == -17 && test.candidate.gz_bias_dps == .5f);
        assert(test.result == expected);
    } else assert(test.stage == expected);
}
// Replay a stationary DB-001 sample at mechanical zero. A tilted board
// away from that reference must remain IMU-only.
static void checkMount(float pan, float y, float z, A::Stage expected) {
    A test;
    deskbot::MotionTelemetry pose{};
    pose.pan_attached = pose.tilt_attached = true;
    pose.pan_deg = pan;
    test.Begin(0, deskbot::MakeDefaultImuCalibration(), deskbot::MakeDefaultServoCalibration(), pose, true);
    deskbot::ImuRawSample sample{};
    sample.ax_g = -.01f;
    sample.ay_g = y;
    sample.az_g = z;
    sample.gx_dps = 1.8f;
    for (int i = 0; i < 50; ++i) {
        sample.timestamp_ms = 3000 + 20 * i;
        test.Feed(sample);
    }
    assert(test.stage == expected);
    if (expected == A::Save) assert(test.result == A::NoPose);
}

int main() {
    checkMount(0, .39f, .87f, A::Pan);
    checkMount(2, .39f, .87f, A::Save);
    checkMount(0, .50f, .82f, A::Save);
    run(Normal, A::Done);
    run(Unconfirmed, A::NoLimits);
    run(Detached, A::NoPose);
    run(NoRoom, A::NoPose);
    run(Rattle, A::Unstable);
    run(Dropped, A::Sensor);
    run(PanStuck, A::PanError);
    run(TiltStuck, A::TiltError);
    run(WrongWay, A::PanError);
    std::puts("PASS one-touch IMU, preserved rest, trajectory, skipped axes, dropout, vibration and servo faults");
}
