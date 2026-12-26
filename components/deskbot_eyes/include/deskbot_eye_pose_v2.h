#pragma once

#include <algorithm>
#include <cstdint>

namespace deskbot {

// Bounded additive pose overlay mixed continuously on top of DeskbotEyes' live emotion/idle pose.
// Guarantees zero heap allocation, zero teleport/jumps on start/cancel, and preserves ESP32-S3
// L/R horizontal mirror fast-path whenever asymmetry == 0.0f.
struct EyePoseOverlayV2 {
    bool  active = false;
    float weight = 0.0f;          // Target blend weight [0.0 .. 1.0]
    float gaze_offset_x = 0.0f;   // Additive normalized gaze X [-1.0 .. +1.0]
    float gaze_offset_y = 0.0f;   // Additive normalized gaze Y [-1.0 .. +1.0]
    float squash_x = 0.0f;        // Multiplicative width bias [-0.18 .. +0.18]
    float squash_y = 0.0f;        // Multiplicative height bias [-0.18 .. +0.18]
    float asymmetry = 0.0f;       // L/R height & lid asymmetry [-0.25 .. +0.25]
    float upper_lid_bias = 0.0f;  // Additive upper lid close [-0.25 .. +0.45]
    float lower_lid_bias = 0.0f;  // Additive lower lid squint [-0.25 .. +0.45]
    float brow_bias_deg = 0.0f;   // Additive symmetric brow tilt [-16 .. +16] deg

    static EyePoseOverlayV2 Clamped(const EyePoseOverlayV2& in) {
        EyePoseOverlayV2 out = in;
        out.weight         = std::clamp(in.weight,         0.0f,  1.0f);
        out.gaze_offset_x  = std::clamp(in.gaze_offset_x, -1.0f,  1.0f);
        out.gaze_offset_y  = std::clamp(in.gaze_offset_y, -1.0f,  1.0f);
        out.squash_x       = std::clamp(in.squash_x,      -0.18f,  0.18f);
        out.squash_y       = std::clamp(in.squash_y,      -0.18f,  0.18f);
        out.asymmetry      = std::clamp(in.asymmetry,     -0.25f,  0.25f);
        out.upper_lid_bias = std::clamp(in.upper_lid_bias,-0.25f,  0.45f);
        out.lower_lid_bias = std::clamp(in.lower_lid_bias,-0.25f,  0.45f);
        out.brow_bias_deg  = std::clamp(in.brow_bias_deg, -16.0f, 16.0f);
        return out;
    }
};

} // namespace deskbot
