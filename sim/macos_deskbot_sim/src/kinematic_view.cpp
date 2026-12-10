#include "kinematic_view.h"

#include <algorithm>
#include <cmath>

namespace deskbot_sim {

namespace {

struct Vec3 {
    float x, y, z;
};

constexpr float kDeg2Rad = 3.14159265358979323846f / 180.0f;

Vec3 RotatePitch(Vec3 p, float deg) {
    const float r = deg * kDeg2Rad;
    const float c = std::cos(r);
    const float s = std::sin(r);
    return {p.x, p.y * c - p.z * s, p.y * s + p.z * c};
}

Vec3 RotateYaw(Vec3 p, float deg) {
    const float r = deg * kDeg2Rad;
    const float c = std::cos(r);
    const float s = std::sin(r);
    return {p.x * c + p.z * s, p.y, -p.x * s + p.z * c};
}

SDL_Point ProjectIso(Vec3 p, int32_t cx, int32_t cy, float scale) {
    // Camera elevated slightly above front-left so both Yaw (Pan) and Pitch (Tilt) read clearly
    const Vec3 v = RotatePitch(RotateYaw(p, -22.0f), 16.0f);
    const float persp = 3.6f / (3.6f - v.z * 0.45f);
    return {
        cx + static_cast<int>(v.x * scale * persp),
        cy - static_cast<int>(v.y * scale * persp)
    };
}

void DrawCircleRing3D(SDL_Renderer* r, int32_t cx, int32_t cy, float scale,
                      float radius, float y_off, float z_off,
                      float pan_deg, float tilt_deg, bool tilt_enabled, bool is_front_face) {
    constexpr int kSegs = 36;
    SDL_Point prev{};
    for (int i = 0; i <= kSegs; ++i) {
        const float a = static_cast<float>(i) * (2.0f * 3.14159265f / static_cast<float>(kSegs));
        Vec3 p = is_front_face
                     ? Vec3{std::cos(a) * radius, std::sin(a) * radius, z_off}
                     : Vec3{std::cos(a) * radius, y_off, std::sin(a) * radius};
        if (tilt_enabled) {
            p = RotatePitch(p, tilt_deg);
            p.y += 0.55f; // Head pivot height above base
        }
        p = RotateYaw(p, pan_deg);
        const SDL_Point cur = ProjectIso(p, cx, cy, scale);
        if (i > 0) {
            SDL_RenderDrawLine(r, prev.x, prev.y, cur.x, cur.y);
        }
        prev = cur;
    }
}

} // namespace

void KinematicView::PushSample(const deskbot::MotionTelemetry& tel, float current_ma) {
    history_[write_idx_] = Sample{tel.pan_deg, tel.tilt_deg, current_ma};
    write_idx_ = (write_idx_ + 1) % kHistoryLen;
}

void KinematicView::RenderToSdl(SDL_Renderer* renderer, int32_t x, int32_t y,
                                const deskbot::MotionTelemetry& tel, float current_ma) {
    if (renderer == nullptr) {
        return;
    }

    // Outer card container
    const SDL_Rect card{x, y, kWidth, kHeight};
    SDL_SetRenderDrawColor(renderer, 20, 25, 36, 255);
    SDL_RenderFillRect(renderer, &card);
    SDL_SetRenderDrawColor(renderer, 42, 54, 76, 255);
    SDL_RenderDrawRect(renderer, &card);

    // 1. 3D Isometric 2-Axis Deskbot Head Wireframe (Top half)
    const int32_t cx = x + kWidth / 2;
    const int32_t cy = y + 170;
    const float scale = 88.0f;

    // Stationary Base Cylinder (Desk foot)
    SDL_SetRenderDrawColor(renderer, 74, 88, 114, 255);
    DrawCircleRing3D(renderer, cx, cy, scale, 0.72f, -0.55f, 0.0f, 0.0f, 0.0f, false, false);
    DrawCircleRing3D(renderer, cx, cy, scale, 0.62f, -0.25f, 0.0f, 0.0f, 0.0f, false, false);

    // Pan Neck Turret (rotates with Pan / Yaw)
    SDL_SetRenderDrawColor(renderer, 60, 185, 255, 255);
    DrawCircleRing3D(renderer, cx, cy, scale, 0.34f, 0.05f, 0.0f, tel.pan_deg, 0.0f, false, false);
    {
        const SDL_Point b = ProjectIso(RotateYaw({0.0f, -0.25f, 0.0f}, tel.pan_deg), cx, cy, scale);
        const SDL_Point t = ProjectIso(RotateYaw({0.0f,  0.55f, 0.0f}, tel.pan_deg), cx, cy, scale);
        SDL_RenderDrawLine(renderer, b.x, b.y, t.x, t.y);
    }

    // Head Shell + Round AMOLED Face (rotates with Pan + Tilt)
    SDL_SetRenderDrawColor(renderer, 140, 170, 210, 255);
    DrawCircleRing3D(renderer, cx, cy, scale, 0.78f, 0.0f, -0.30f, tel.pan_deg, tel.tilt_deg, true, true);
    SDL_SetRenderDrawColor(renderer, 76, 242, 255, 255);
    DrawCircleRing3D(renderer, cx, cy, scale, 0.78f, 0.0f,  0.26f, tel.pan_deg, tel.tilt_deg, true, true);
    DrawCircleRing3D(renderer, cx, cy, scale, 0.64f, 0.0f,  0.28f, tel.pan_deg, tel.tilt_deg, true, true);

    // Forward nose vector (shows exact pointing direction)
    {
        Vec3 p0 = RotatePitch({0.0f, 0.0f, 0.26f}, tel.tilt_deg);
        Vec3 p1 = RotatePitch({0.0f, 0.0f, 0.92f}, tel.tilt_deg);
        p0.y += 0.55f;
        p1.y += 0.55f;
        const SDL_Point s0 = ProjectIso(RotateYaw(p0, tel.pan_deg), cx, cy, scale);
        const SDL_Point s1 = ProjectIso(RotateYaw(p1, tel.pan_deg), cx, cy, scale);
        SDL_SetRenderDrawColor(renderer, 46, 232, 154, 255);
        SDL_RenderDrawLine(renderer, s0.x, s0.y, s1.x, s1.y);
    }

    // 2. Pan & Tilt Gauge Bars
    auto draw_gauge = [&](int32_t gy, float val, float lo, float hi, uint8_t cr, uint8_t cg, uint8_t cb, bool attached) {
        const SDL_Rect bg{x + 16, gy, kWidth - 32, 16};
        SDL_SetRenderDrawColor(renderer, 12, 16, 24, 255);
        SDL_RenderFillRect(renderer, &bg);
        SDL_SetRenderDrawColor(renderer, 50, 62, 84, 255);
        SDL_RenderDrawRect(renderer, &bg);

        const float norm0 = (0.0f - lo) / (hi - lo);
        const float normV = std::clamp((val - lo) / (hi - lo), 0.0f, 1.0f);
        const int32_t x0 = bg.x + static_cast<int32_t>(norm0 * static_cast<float>(bg.w));
        const int32_t xv = bg.x + static_cast<int32_t>(normV * static_cast<float>(bg.w));
        const SDL_Rect fill{std::min(x0, xv), bg.y + 2, std::max(2, std::abs(xv - x0)), bg.h - 4};
        SDL_SetRenderDrawColor(renderer, attached ? cr : 95, attached ? cg : 105, attached ? cb : 120, 255);
        SDL_RenderFillRect(renderer, &fill);

        // Center zero tick
        SDL_SetRenderDrawColor(renderer, 200, 210, 230, 255);
        SDL_RenderDrawLine(renderer, x0, bg.y - 2, x0, bg.y + bg.h + 2);
    };

    draw_gauge(y + 336, tel.pan_deg,  -65.0f, 65.0f, 76, 242, 255, tel.pan_attached);
    draw_gauge(y + 368, tel.tilt_deg, -20.0f, 30.0f, 46, 232, 154, tel.tilt_attached);

    // 3. Real-time Waveform Plot (Pan = Cyan, Tilt = Emerald, Current = Amber)
    const SDL_Rect plot{x + 14, y + 410, kWidth - 28, 165};
    SDL_SetRenderDrawColor(renderer, 11, 14, 22, 255);
    SDL_RenderFillRect(renderer, &plot);
    SDL_SetRenderDrawColor(renderer, 42, 54, 76, 255);
    SDL_RenderDrawRect(renderer, &plot);

    // Zero midline
    const int32_t mid_y = plot.y + plot.h / 2;
    SDL_SetRenderDrawColor(renderer, 36, 46, 64, 255);
    SDL_RenderDrawLine(renderer, plot.x + 1, mid_y, plot.x + plot.w - 1, mid_y);

    for (size_t i = 1; i < kHistoryLen; ++i) {
        const size_t i0 = (write_idx_ + i - 1) % kHistoryLen;
        const size_t i1 = (write_idx_ + i) % kHistoryLen;
        const int32_t px0 = plot.x + static_cast<int32_t>((i - 1) * static_cast<size_t>(plot.w) / kHistoryLen);
        const int32_t px1 = plot.x + static_cast<int32_t>(i * static_cast<size_t>(plot.w) / kHistoryLen);

        // Pan curve (cyan, ±65 deg)
        const int32_t py0 = mid_y - static_cast<int32_t>((history_[i0].pan_deg / 70.0f) * (plot.h * 0.44f));
        const int32_t py1 = mid_y - static_cast<int32_t>((history_[i1].pan_deg / 70.0f) * (plot.h * 0.44f));
        SDL_SetRenderDrawColor(renderer, 76, 242, 255, 255);
        SDL_RenderDrawLine(renderer, px0, py0, px1, py1);

        // Tilt curve (emerald, ±35 deg)
        const int32_t ty0 = mid_y - static_cast<int32_t>((history_[i0].tilt_deg / 35.0f) * (plot.h * 0.44f));
        const int32_t ty1 = mid_y - static_cast<int32_t>((history_[i1].tilt_deg / 35.0f) * (plot.h * 0.44f));
        SDL_SetRenderDrawColor(renderer, 46, 232, 154, 255);
        SDL_RenderDrawLine(renderer, px0, ty0, px1, ty1);
    }

    // 4. Current Draw Meter Bar (0 .. 1200 mA — warns amber > 700 mA)
    const SDL_Rect cur_bg{x + 14, y + 595, kWidth - 28, 18};
    SDL_SetRenderDrawColor(renderer, 12, 16, 24, 255);
    SDL_RenderFillRect(renderer, &cur_bg);
    SDL_SetRenderDrawColor(renderer, 42, 54, 76, 255);
    SDL_RenderDrawRect(renderer, &cur_bg);
    const float cur_norm = std::clamp(current_ma / 1200.0f, 0.0f, 1.0f);
    const SDL_Rect cur_fill{cur_bg.x + 2, cur_bg.y + 2,
                            std::max(2, static_cast<int32_t>(cur_norm * static_cast<float>(cur_bg.w - 4))),
                            cur_bg.h - 4};
    if (current_ma > 700.0f) {
        SDL_SetRenderDrawColor(renderer, 255, 92, 92, 255);
    } else if (current_ma > 350.0f) {
        SDL_SetRenderDrawColor(renderer, 255, 190, 76, 255);
    } else {
        SDL_SetRenderDrawColor(renderer, 46, 232, 154, 255);
    }
    SDL_RenderFillRect(renderer, &cur_fill);

    // Soft-limit / Detach status pill at bottom
    const SDL_Rect badge{x + 14, y + 630, kWidth - 28, 28};
    if (tel.soft_limit_clamped) {
        SDL_SetRenderDrawColor(renderer, 180, 48, 56, 255);
    } else if (!tel.pan_attached && !tel.tilt_attached) {
        SDL_SetRenderDrawColor(renderer, 36, 62, 92, 255); // Quiet-Listen detached
    } else {
        SDL_SetRenderDrawColor(renderer, 24, 78, 62, 255); // Active 50Hz PWM
    }
    SDL_RenderFillRect(renderer, &badge);
}

} // namespace deskbot_sim
