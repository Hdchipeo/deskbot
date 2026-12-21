#pragma once
#include "deskbot_motion_types.h"
#include <cstddef>
#include <cstdint>
namespace deskbot {
struct ServoCue { uint32_t at_ms; float pan_deg, tilt_deg; const char* event; };
struct ServoPlan {
    const ServoCue* cues;
    uint16_t count;
    uint32_t duration_ms;
    SceneServoMode mode;
    float max_vel_dps, max_acc_dps2;
    bool music, hold_loop;
    uint16_t vocal_lead_ms = 0;
    uint32_t vocal_climax_ms = 0;
};
// Arrival-time knots, interpolated in absolute scene time; no allocation or IO.
SceneServoReference SampleServoPlan(const ServoPlan& plan, uint32_t elapsed_ms,
                                   uint32_t generation, uint32_t loop_count = 0);
float ServoTransitionMs(float delta_pan, float delta_tilt, float velocity, float acceleration);
} // namespace deskbot
