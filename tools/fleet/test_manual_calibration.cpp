// Host-only regression test. No device or PWM required.
#include "deskbot_manual_calibration.h"
#include <cassert>
#include <cstdio>

using M = deskbot_fw::ManualCalibration;
int main() {
    M m;
    auto cfg = deskbot::MakeDefaultServoCalibration();
    auto cal = deskbot::MakeDefaultImuCalibration();
    deskbot::ImuRawSample sample{};
    auto feed = [&](int count, float yaw_rate = 0, float pitch = 0) {
        sample.gz_dps = yaw_rate;
        sample.ay_g = std::sin(pitch * 0.01745329252f);
        sample.az_g = std::cos(pitch * 0.01745329252f);
        for (int i = 0; i < count; ++i) {
            sample.timestamp_ms += 20;
            m.Feed(sample);
        }
    };
    for (int rot = 0; rot < 360; rot += 90) {
        m.Start(M::Sleep);
        sample.ax_g = std::sin(rot * 0.01745329252f) * 0.94f;
        sample.ay_g = -0.342f;
        sample.az_g = std::cos(rot * 0.01745329252f) * 0.94f;
        for (int i=0; i<70; ++i) {
            sample.timestamp_ms += 20;
            m.Feed(sample);
            if (i == 19) m.Next(cfg);
        }
        assert(m.SleepResult(cal) && m.correction == rot);
        assert(std::fabs(cal.rest_pitch_deg + 20) < 0.1 && std::fabs(cal.rest_roll_deg) < 0.1);
    }
    sample = {};
    m.Start(M::Sleep);
    feed(20); m.Next(cfg); feed(30); feed(1, 20);
    assert(m.stage == M::Sleep && !m.SleepResult(cal));
    m.Start(M::Center);
    feed(40); m.Next(cfg); assert(m.stage == M::Left);
    feed(2300); assert(m.stage == M::Left); // longer than the old total timeout
    feed(50, 50); feed(20); m.Next(cfg); assert(m.stage == M::Right);
    feed(20); m.Next(cfg); assert(m.stage == M::Right);
    feed(90,-50); feed(20); m.Next(cfg); assert(m.stage == M::Recenter);
    feed(20); m.Next(cfg); assert(m.stage == M::Recenter);
    feed(40,50); feed(50); assert(m.AutoCenter()); m.Next(cfg); assert(m.stage == M::Down);
    assert(m.SecondsLeft() == 90);
    feed(4501); assert(m.stage == M::Retry && m.pan == 350 && m.timed_out);
    m.RetryAxis(); feed(40); m.Next(cfg); assert(m.stage == M::Down);
    feed(20,0,-18); m.Next(cfg); assert(m.stage == M::Up);
    // Allow the pitch EMA to settle and accumulate 12 quiet samples after large steps.
    feed(30,0,40); m.Next(cfg); assert(m.stage == M::Return);
    assert(!m.Limits(cfg));
    feed(60); assert(m.AutoCenter()); m.Next(cfg); feed(20); assert(m.stage == M::Review);
    assert(m.Limits(cfg) && deskbot::ValidateServoCalibration(cfg));
    assert(cfg.pan_max_decideg == 350 && cfg.pan_min_decideg == -350);
    assert(cfg.tilt_min_decideg >= -150 && cfg.tilt_max_decideg == 300);
    m.Start(M::Center); feed(40); m.Next(cfg);
    sample.timestamp_ms += 100;
    feed(1); assert(m.stage == M::Retry && !m.Limits(cfg));
    m.Start(M::Center); feed(40); m.Next(cfg);
    feed(4501); assert(m.timed_out && m.stage == M::Retry && !m.Limits(cfg));
    std::puts("PASS sleep orientation x4, motion rejection, opposite limits, centering, margin, CRC, dropout, timeout");
}
