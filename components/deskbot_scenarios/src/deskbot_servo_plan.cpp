#include "deskbot_servo_plan.h"
#include <algorithm>
#include <cmath>
namespace deskbot {
float ServoTransitionMs(float pan, float tilt, float velocity, float acceleration) {
    const float distance = std::max(std::fabs(pan), std::fabs(tilt));
    const float seconds = std::max(1.875f * distance / std::max(1.0f, velocity),
        std::sqrt(5.774f * distance / std::max(1.0f, acceleration)));
    return distance < .1f ? 0.0f : std::ceil((seconds * 1.3f + .15f) * 50.0f) * 20.0f;
}
SceneServoReference SampleServoPlan(const ServoPlan& plan, uint32_t ms, uint32_t generation, uint32_t loops) {
    SceneServoReference out{};
    out.mode = plan.mode; out.generation = generation;
    out.max_vel_dps = plan.max_vel_dps; out.max_acc_dps2 = plan.max_acc_dps2;
    if (plan.mode != SceneServoMode::kTrack || !plan.count) return out;
    if (loops && plan.hold_loop) ms = plan.duration_ms;
    const ServoCue* before = &plan.cues[0];
    const ServoCue* after = before;
    for (uint16_t i = 1; i < plan.count; ++i) {
        after = &plan.cues[i];
        if (ms <= after->at_ms) break;
        before = after;
    }
    float u = after->at_ms > before->at_ms ? std::clamp(float(ms - std::min(ms,before->at_ms)) /
        float(after->at_ms-before->at_ms),0.0f,1.0f) : 1.0f;
    u = u*u*u*(10.0f+u*(-15.0f+6.0f*u));
    out.pan_deg = before->pan_deg + (after->pan_deg-before->pan_deg)*u;
    out.tilt_deg = before->tilt_deg + (after->tilt_deg-before->tilt_deg)*u;
    return out;
}
} // namespace deskbot
