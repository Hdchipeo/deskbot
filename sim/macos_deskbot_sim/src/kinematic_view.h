#pragma once

#include "deskbot_motion.h"
#include <SDL.h>
#include <array>
#include <cstdint>

namespace deskbot_sim {

// Renders a live 2.5D isometric 2-axis (Pan/Tilt) Deskbot head projection + real-time angle/current oscilloscope.
class KinematicView {
public:
    static constexpr int32_t kWidth  = 260;
    static constexpr int32_t kHeight = 680;

    void PushSample(const deskbot::MotionTelemetry& tel, float current_ma);
    void RenderToSdl(SDL_Renderer* renderer, int32_t x, int32_t y,
                     const deskbot::MotionTelemetry& tel, float current_ma);

private:
    struct Sample {
        float pan_deg = 0.0f;
        float tilt_deg = 0.0f;
        float current_ma = 0.0f;
    };

    static constexpr size_t kHistoryLen = 180;
    std::array<Sample, kHistoryLen> history_{};
    size_t write_idx_ = 0;
};

} // namespace deskbot_sim
