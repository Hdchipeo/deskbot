#include "deskbot_eye_sdf.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#ifdef ESP_PLATFORM
#include <esp_heap_caps.h>
#endif

namespace deskbot {

namespace {

constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
// Quantized positive ramp of clamp(-sin(2*pi*k/256) * 2.2, 0, 1) * 255 for 0..19 phase steps
constexpr uint8_t kSpiralEdgeRamp[20] = {
    0, 14, 28, 41, 55, 69, 82, 96, 109, 123,
    136, 150, 163, 176, 189, 202, 215, 227, 240, 252
};

inline float ClampF(float v, float lo, float hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline uint16_t PackRgb565(uint8_t r, uint8_t g, uint8_t b) {
    return static_cast<uint16_t>(
        ((static_cast<uint16_t>(r) & 0xF8U) << 8) |
        ((static_cast<uint16_t>(g) & 0xFCU) << 3) |
        (static_cast<uint16_t>(b) >> 3));
}

// Polynomial smooth-max (Inigo Quilez): rounds concave cut corners with fillet radius k (px) without exp/log.
inline float SmoothMax(float a, float b, float k) {
    if (k <= 0.05f) {
        return (a > b) ? a : b;
    }
    const float h = std::max(k - std::fabs(a - b), 0.0f);
    return std::max(a, b) + (h * h) * (0.25f / k);
}

// Per-row hoisted rounded-box SDF (avoids recomputing vertical blend, qy, oy, oy2 per pixel).
inline float SdEyeBoxRow(float px, float hw_r, float qy, float oy, float oy2, float r) {
    const float qx = std::fabs(px) - hw_r;
    const float ox = (qx > 0.0f) ? qx : 0.0f;
    // Skip sqrt completely for ~88% of pixels not on an outer rounded corner
    const float outside = (ox > 0.0f && oy > 0.0f) ? std::sqrt(ox * ox + oy2) : (ox + oy);
    const float inside = (qx > qy) ? qx : qy;
    return ((inside < 0.0f) ? inside : 0.0f) + outside - r;
}

} // namespace

void RenderEyeSdfRgb565(const EyeSdfParams& params,
                        uint16_t out_rgb565[kEyeBufPixels],
                        int32_t* out_vis_y0,
                        int32_t* out_vis_h,
                        int32_t* out_vis_x0,
                        int32_t* out_vis_w) {
    if (out_rgb565 == nullptr) {
        if (out_vis_y0 != nullptr) *out_vis_y0 = 0;
        if (out_vis_h != nullptr) *out_vis_h = kEyeBufH;
        if (out_vis_x0 != nullptr) *out_vis_x0 = 0;
        if (out_vis_w != nullptr) *out_vis_w = kEyeBufW;
        return;
    }

    const float w = ClampF(params.width_px, 20.0f, static_cast<float>(kEyeBufW - 4));
    const float h = ClampF(params.height_px, 20.0f, static_cast<float>(kEyeBufH - 4));
    const float hw = 0.5f * w;
    const float hh = 0.5f * h;
    const float max_r = std::max(4.0f, std::min(hw, hh));
    const float rt = ClampF(params.r_top_px, 4.0f, max_r);
    const float rb = ClampF(params.r_bot_px, 4.0f, max_r);

    const float ul = ClampF(params.upper_lid, 0.0f, 1.0f);
    const float ll = ClampF(params.lower_lid, 0.0f, 0.90f);
    const float brow = ClampF(params.brow_angle_deg, -45.0f, 45.0f);

    const bool has_upper = (ul > 0.005f || std::fabs(brow) > 0.30f);
    const bool has_lower = (ll > 0.005f);

    // Upper eyelid slanted line signed distance parameters
    const float ang_rad = brow * kDegToRad;
    const float cos_a = std::cos(ang_rad);
    const float sin_a = std::sin(ang_rad);
    const float ul_y = -hh - 2.0f + ul * (h + 6.0f);
    float k_up = 0.0f;
    if (has_upper) {
        const float active_f = ClampF(ul * 3.0f + std::fabs(brow) * 0.06f, 0.25f, 1.0f);
        const float close_fade = (ul > 0.82f) ? ClampF((1.0f - ul) * (1.0f / 0.18f), 0.12f, 1.0f) : 1.0f;
        k_up = params.upper_fillet_px * active_f * close_fade;
    }

    // Lower eyelid upward crescent arc + squared radius bands to avoid ~85% of sqrt calls
    const float ll_rad = w * 0.74f + 18.0f;
    const float ll_top_y = hh + 3.0f - ll * (h * 0.88f);
    const float ll_cy = ll_top_y + ll_rad;
    const float k_lo = has_lower ? (params.lower_fillet_px * ClampF(ll * 2.5f, 0.30f, 1.0f)) : 0.0f;
    const float lo_outer_r = ll_rad + k_lo + 2.0f;
    const float lo_inner_r = std::max(0.0f, ll_rad - k_lo - 2.0f);
    const float lo_outer_r2 = lo_outer_r * lo_outer_r;
    const float lo_inner_r2 = lo_inner_r * lo_inner_r;

    const float k_max = std::max(k_up, k_lo);

    // Tight pixel bounding box centered at (cx, cy) = (kEyeBufW/2, kEyeBufH/2)
    constexpr float kCx = 0.5f * static_cast<float>(kEyeBufW);
    constexpr float kCy = 0.5f * static_cast<float>(kEyeBufH);

    const bool rolled = std::fabs(params.roll_deg) > 0.03f;
    const float roll = ClampF(params.roll_deg, -16.0f, 16.0f) * kDegToRad;
    const float roll_cos = rolled ? std::cos(roll) : 1.0f;
    const float roll_sin = rolled ? std::sin(roll) : 0.0f;
    const float bound_w = hw * roll_cos + hh * std::fabs(roll_sin);
    const float bound_h = hh * roll_cos + hw * std::fabs(roll_sin);

    int32_t x0 = static_cast<int32_t>(std::floor(kCx - bound_w - 3.0f));
    int32_t x1 = static_cast<int32_t>(std::ceil(kCx + bound_w + 3.0f));
    int32_t y0 = static_cast<int32_t>(std::floor(kCy - bound_h - 3.0f));
    int32_t y1 = static_cast<int32_t>(std::ceil(kCy + bound_h + 3.0f));

    if (!rolled && has_upper && ul > 0.12f && std::fabs(brow) < 2.0f && k_up < 8.0f) {
        y0 = std::max(y0, static_cast<int32_t>(std::floor(kCy + ul_y - k_up - 4.0f)));
    }

    x0 = std::clamp<int32_t>(x0, 0, kEyeBufW);
    x1 = std::clamp<int32_t>(x1, 0, kEyeBufW);
    y0 = std::clamp<int32_t>(y0, 0, kEyeBufH);
    y1 = std::clamp<int32_t>(y1, 0, kEyeBufH);

    if (x0 >= x1 || y0 >= y1) {
        std::memset(out_rgb565, 0, static_cast<size_t>(2 * kEyeBufW) * sizeof(uint16_t));
        if (out_vis_y0 != nullptr) *out_vis_y0 = 0;
        if (out_vis_h != nullptr) *out_vis_h = 2;
        if (out_vis_x0 != nullptr) *out_vis_x0 = 0;
        if (out_vis_w != nullptr) *out_vis_w = 2;
        return;
    }

    const float base_r = static_cast<float>((params.eye_color_hex >> 16) & 0xFFU);
    const float base_g = static_cast<float>((params.eye_color_hex >> 8) & 0xFFU);
    const float base_b = static_cast<float>(params.eye_color_hex & 0xFFU);

    const float pup_r = static_cast<float>((params.pupil_color_hex >> 16) & 0xFFU);
    const float pup_g = static_cast<float>((params.pupil_color_hex >> 8) & 0xFFU);
    const float pup_b = static_cast<float>(params.pupil_color_hex & 0xFFU);
    const uint16_t pup_solid = PackRgb565(static_cast<uint8_t>(pup_r + 0.5f),
                                          static_cast<uint8_t>(pup_g + 0.5f),
                                          static_cast<uint8_t>(pup_b + 0.5f));
    float spiral_phase_256 = 0.0f;
    if (params.spiral_active) {
        spiral_phase_256 = std::fmod(params.spiral_phase * 40.7436654f, 256.0f);
        if (spiral_phase_256 < 0.0f) {
            spiral_phase_256 += 256.0f;
        }
    }

    // Gentle cool-tinted mint-aqua reflection (strictly capped below white)
    constexpr float kSheenR = 148.0f;
    constexpr float kSheenG = 250.0f;
    constexpr float kSheenB = 225.0f;

    const float inv_hh = 1.0f / std::max(1.0f, hh);
    const float inv_hw = 1.0f / std::max(1.0f, hw);
    const float interior_thresh = -(k_max + 2.5f);
    const bool sym_x = (!rolled && !params.has_pupil && !params.cool_sheen && !params.spiral_active &&
                        std::fabs(brow) < 0.05f &&
                        x0 < (kEyeBufW / 2) && x1 > (kEyeBufW / 2));
    const int32_t x_loop_end = sym_x ? (kEyeBufW / 2) : x1;

    // Stage each scanline in L1 internal SRAM (248 bytes) then burst-memcpy to PSRAM
    uint16_t row_buf[kEyeBufW]{};
    if (x0 > 0) {
        std::memset(row_buf, 0, static_cast<size_t>(x0) * sizeof(uint16_t));
    }
    if (x1 < kEyeBufW) {
        std::memset(row_buf + x1, 0, static_cast<size_t>(kEyeBufW - x1) * sizeof(uint16_t));
    }

    int32_t min_lit_y = kEyeBufH;
    int32_t max_lit_y = -1;
    int32_t min_lit_x = kEyeBufW;
    int32_t max_lit_x = -1;

    for (int32_t y = y0; y < y1; ++y) {
        const float py = (static_cast<float>(y) + 0.5f) - kCy;
        bool row_has_lit = false;

        float shade = 1.0f;
        if (params.enable_inner_depth) {
            const float vn = ClampF((py + hh) * (0.5f * inv_hh), 0.0f, 1.0f);
            shade = 1.0f - 0.16f * (vn * vn);
        }
        if (params.scanline_fx && ((y & 3) == 0)) {
            shade *= 0.62f;
        }

        const float row_r = base_r * shade;
        const float row_g = base_g * shade;
        const float row_b = base_b * shade;
        const uint16_t row_solid = PackRgb565(static_cast<uint8_t>(row_r + 0.5f),
                                              static_cast<uint8_t>(row_g + 0.5f),
                                              static_cast<uint8_t>(row_b + 0.5f));

        // Hoist y-invariant rounded-box SDF constants outside the x loop
        const float blend = ClampF((py + 8.0f) * (1.0f / 16.0f), 0.0f, 1.0f);
        const float r_row = rt + (rb - rt) * blend;
        const float hw_r = hw - r_row;
        const float qy = std::fabs(py) - (hh - r_row);
        const float oy = (qy > 0.0f) ? qy : 0.0f;
        const float oy2 = oy * oy;

        const float py_min_upper = py - ul_y;
        const float dy_lo = py - ll_cy;
        const float dy_lo2 = dy_lo * dy_lo;
        const bool fast_up_row = !has_upper || ((py_min_upper * cos_a) > (k_up + 2.0f));
        const bool fast_lo_row = !has_lower || (dy_lo2 >= lo_outer_r2);

        // R12-B exact row span fast-paths (100% bit-exact vs per-pixel path)
        int32_t solid_span_x0 = x_loop_end;
        int32_t solid_span_x1 = x_loop_end;
        const bool simple_mode = (!rolled && !params.has_pupil && !params.cool_sheen && !params.spiral_active);
        const float x_lo_inner = (simple_mode && has_lower && dy_lo2 < lo_inner_r2)
                                     ? std::sqrt(lo_inner_r2 - dy_lo2)
                                     : -1.0f;
        const float x_lo_outer = (simple_mode && has_lower && dy_lo2 < lo_outer_r2)
                                     ? std::sqrt(lo_outer_r2 - dy_lo2)
                                     : -1.0f;
        if (simple_mode && qy <= interior_thresh) {
            const float box_hw = hw_r + interior_thresh;
            if (box_hw > 0.0f) {
                float sx_lo = -box_hw;
                float sx_hi = box_hw;
                bool ok_span = true;
                if (has_upper) {
                    const float c_up = py_min_upper * cos_a - (k_up + 2.0f);
                    if (std::fabs(sin_a) < 1e-5f) {
                        if (c_up <= 0.0f) ok_span = false;
                    } else if (sin_a > 0.0f) {
                        sx_hi = std::min(sx_hi, c_up / sin_a);
                    } else {
                        sx_lo = std::max(sx_lo, c_up / sin_a);
                    }
                }
                if (ok_span && sym_x && x_lo_outer >= 0.0f) {
                    // For sym_x, px is strictly negative inside [x0, kEyeBufW/2)
                    sx_hi = std::min(sx_hi, -x_lo_outer);
                } else if (ok_span && x_lo_outer >= 0.0f) {
                    // Non-symmetric lower lid: skip span fast-path if it crosses the lower arc
                    if (sx_lo < x_lo_outer && sx_hi > -x_lo_outer) {
                        if (sx_lo < -x_lo_outer) {
                            sx_hi = -x_lo_outer;
                        } else if (sx_hi > x_lo_outer) {
                            sx_lo = x_lo_outer;
                        } else {
                            ok_span = false;
                        }
                    }
                }
                if (ok_span && sx_hi > sx_lo) {
                    const int32_t ix0 = std::max(x0, static_cast<int32_t>(std::ceil(kCx + sx_lo - 0.5f)) + 1);
                    const int32_t ix1 = std::min(x_loop_end, static_cast<int32_t>(std::floor(kCx + sx_hi - 0.5f)));
                    if (ix1 > ix0) {
                        solid_span_x0 = ix0;
                        solid_span_x1 = ix1;
                    }
                }
            }
        }

        for (int32_t x = x0; x < x_loop_end; ++x) {
            if (x == solid_span_x0 && solid_span_x1 > solid_span_x0) {
                if (row_solid != 0U) {
                    row_has_lit = true;
                    if (x < min_lit_x) min_lit_x = x;
                    const int32_t end_x = solid_span_x1 - 1;
                    if (sym_x) {
                        const int32_t mx = kEyeBufW - 1 - x;
                        if (mx > max_lit_x) max_lit_x = mx;
                    } else if (end_x > max_lit_x) {
                        max_lit_x = end_x;
                    }
                }
                for (int32_t sx = solid_span_x0; sx < solid_span_x1; ++sx) {
                    row_buf[sx] = row_solid;
                    if (sym_x) {
                        row_buf[kEyeBufW - 1 - sx] = row_solid;
                    }
                }
                x = solid_span_x1 - 1;
                continue;
            }
            const float screen_x = (static_cast<float>(x) + 0.5f) - kCx;
            if (x_lo_inner >= 0.0f && std::fabs(screen_x) <= x_lo_inner) {
                row_buf[x] = 0U;
                if (sym_x) {
                    row_buf[kEyeBufW - 1 - x] = 0U;
                }
                continue;
            }
            const float px = rolled ? roll_cos * screen_x + roll_sin * py : screen_x;
            const float local_y = rolled ? roll_cos * py - roll_sin * screen_x : py;
            float local_r = r_row;
            float local_qy = qy;
            float local_oy = oy;
            float local_oy2 = oy2;
            float local_dy_lo2 = dy_lo2;
            if (rolled) {
                const float corner_mix = ClampF((local_y + 8.0f) * (1.0f / 16.0f), 0.0f, 1.0f);
                local_r = rt + (rb - rt) * corner_mix;
                local_qy = std::fabs(local_y) - (hh - local_r);
                local_oy = std::max(0.0f, local_qy);
                local_oy2 = local_oy * local_oy;
                const float local_dy = local_y - ll_cy;
                local_dy_lo2 = local_dy * local_dy;
            }
            const float lo_d2 = px * px + local_dy_lo2;
            const float upper_distance = (local_y - ul_y) * cos_a - px * sin_a;

            uint16_t packed = 0U;
            // Instant lower-lid full occlusion check (0 sqrt)
            if (has_lower && lo_d2 <= lo_inner_r2) {
                packed = 0U;
            } else {
                float d = SdEyeBoxRow(px, rolled ? hw - local_r : hw_r, local_qy, local_oy, local_oy2, local_r);
                if (d >= 1.5f) {
                    packed = 0U;
                } else if (!params.has_pupil && !params.cool_sheen && !params.spiral_active &&
                           d < interior_thresh &&
                           ((!rolled && fast_up_row) || !has_upper || upper_distance > (k_up + 2.0f)) &&
                           ((!rolled && fast_lo_row) || !has_lower || lo_d2 >= lo_outer_r2)) {
                    // Fast interior path when away from outer rim, lids, pupil, and sheen
                    packed = row_solid;
                } else {
                    if (has_upper) {
                        const float d_up = upper_distance;
                        d = SmoothMax(d, -d_up, k_up);
                    }
                    if (has_lower && d < 1.5f && lo_d2 < lo_outer_r2) {
                        const float d_lo = std::sqrt(lo_d2) - ll_rad;
                        d = SmoothMax(d, -d_lo, k_lo);
                    }

                    if (d >= 1.25f) {
                        packed = 0U;
                    } else {
                        const float cov = ClampF(0.5f - d * 0.85f, 0.0f, 1.0f);
                        float pr = row_r;
                        float pg = row_g;
                        float pb = row_b;

                        if (params.cool_sheen) {
                            const float diag = (px * 0.76f + local_y * 0.65f) * inv_hw;
                            const float dist1 = std::fabs(diag - params.sheen_phase);
                            const float dist2 = std::fabs(diag - (params.sheen_phase - 0.34f));
                            float s_mix = 0.0f;
                            if (dist1 < 0.22f) {
                                s_mix = std::max(s_mix, (1.0f - dist1 * (1.0f / 0.22f)) * 0.42f);
                            }
                            if (dist2 < 0.11f) {
                                s_mix = std::max(s_mix, (1.0f - dist2 * (1.0f / 0.11f)) * 0.26f);
                            }
                            if (s_mix > 0.0f) {
                                pr += (kSheenR - pr) * s_mix;
                                pg += (kSheenG - pg) * s_mix;
                                pb += (kSheenB - pb) * s_mix;
                            }
                        }

                        uint8_t s_cov_u8 = 0U;
                        bool spiral_solid_handled = false;
                        if (params.spiral_active) {
                            const float ax = std::fabs(px);
                            const float ay = std::fabs(local_y);
                            const float mx = (ax >= ay) ? ax : ay;
                            const float mn = (ax >= ay) ? ay : ax;
                            float r = 0.0f;
                            float theta_256 = 0.0f;
                            if (mx >= 1e-4f) {
                                // Two-segment alpha-max+beta-min (<1% error, 0 sqrt) + octant atan2 (<0.2 deg error, 1 div)
                                r = (mn <= 0.41421356f * mx)
                                        ? (0.99f * mx + 0.197f * mn)
                                        : (0.84f * mx + 0.561f * mn);
                                const float t = mn / mx;
                                const float oct = t * (43.123f - 11.123f * t);
                                float a = (ax >= ay) ? oct : (64.0f - oct);
                                if (px < 0.0f) {
                                    a = 128.0f - a;
                                }
                                theta_256 = (local_y < 0.0f) ? (256.0f - a) : a;
                            }
                            const int32_t idx =
                                static_cast<int32_t>(r * 14.66772f - theta_256 - spiral_phase_256 + 1024.0f) & 255;
                            if (idx >= 128) {
                                const int32_t edge = std::min(idx - 128, 256 - idx);
                                s_cov_u8 = (edge >= 20) ? 255U : kSpiralEdgeRamp[edge];
                            }
                            if (r < 5.5f) {
                                const uint8_t center_u8 =
                                    static_cast<uint8_t>(ClampF((5.5f - r) * 127.5f, 0.0f, 255.0f));
                                if (center_u8 > s_cov_u8) {
                                    s_cov_u8 = center_u8;
                                }
                            }
                            if (!params.has_pupil && !params.cool_sheen && cov >= 0.995f &&
                                (s_cov_u8 == 0U || s_cov_u8 == 255U)) {
                                packed = (s_cov_u8 == 0U) ? row_solid : pup_solid;
                                spiral_solid_handled = true;
                            } else if (s_cov_u8 > 0U) {
                                const float s_cov = static_cast<float>(s_cov_u8) * (1.0f / 255.0f);
                                pr += (pup_r - pr) * s_cov;
                                pg += (pup_g - pg) * s_cov;
                                pb += (pup_b - pb) * s_cov;
                            }
                        }

                        if (!spiral_solid_handled) {
                            if (params.has_pupil) {
                                const float dxp = px - params.pupil_ox;
                                const float dyp = local_y - params.pupil_oy;
                                const float dp = std::sqrt(dxp * dxp + dyp * dyp) - params.pupil_radius;
                                if (dp < 1.25f) {
                                    const float p_cov = ClampF(0.5f - dp * 0.85f, 0.0f, 1.0f);
                                    pr += (pup_r - pr) * p_cov;
                                    pg += (pup_g - pg) * p_cov;
                                    pb += (pup_b - pb) * p_cov;
                                }
                            }

                            if (cov >= 0.995f) {
                                packed = PackRgb565(static_cast<uint8_t>(pr + 0.5f),
                                                    static_cast<uint8_t>(pg + 0.5f),
                                                    static_cast<uint8_t>(pb + 0.5f));
                            } else {
                                packed = PackRgb565(static_cast<uint8_t>(pr * cov + 0.5f),
                                                    static_cast<uint8_t>(pg * cov + 0.5f),
                                                    static_cast<uint8_t>(pb * cov + 0.5f));
                            }
                        }
                    }
                }
            }

            row_buf[x] = packed;
            if (sym_x) {
                const int32_t mx = kEyeBufW - 1 - x;
                row_buf[mx] = packed;
                if (packed != 0U) {
                    row_has_lit = true;
                    if (x < min_lit_x) min_lit_x = x;
                    if (mx > max_lit_x) max_lit_x = mx;
                }
            } else if (packed != 0U) {
                row_has_lit = true;
                if (x < min_lit_x) min_lit_x = x;
                if (x > max_lit_x) max_lit_x = x;
            }
        }

        if (row_has_lit) {
            if (y < min_lit_y) min_lit_y = y;
            if (y > max_lit_y) max_lit_y = y;
        }
        std::memcpy(out_rgb565 + y * kEyeBufW, row_buf, static_cast<size_t>(kEyeBufW) * sizeof(uint16_t));
    }

    if (max_lit_y >= min_lit_y && max_lit_x >= min_lit_x) {
        const int32_t cy0 = std::clamp<int32_t>(min_lit_y - 1, y0, kEyeBufH - 2);
        const int32_t cy1 = std::min<int32_t>(y1, max_lit_y + 2);
        const int32_t ch = std::clamp<int32_t>(cy1 - cy0, 2, kEyeBufH - cy0);
        const int32_t cx0 = std::clamp<int32_t>(min_lit_x - 1, 0, kEyeBufW - 2);
        const int32_t cw = std::clamp<int32_t>(max_lit_x - cx0 + 2, 2, kEyeBufW - cx0);
        if (out_vis_y0 != nullptr) *out_vis_y0 = cy0;
        if (out_vis_h != nullptr) *out_vis_h = ch;
        if (out_vis_x0 != nullptr) *out_vis_x0 = cx0;
        if (out_vis_w != nullptr) *out_vis_w = cw;
    } else {
        std::memset(out_rgb565, 0, static_cast<size_t>(2 * kEyeBufW) * sizeof(uint16_t));
        if (out_vis_y0 != nullptr) *out_vis_y0 = 0;
        if (out_vis_h != nullptr) *out_vis_h = 2;
        if (out_vis_x0 != nullptr) *out_vis_x0 = 0;
        if (out_vis_w != nullptr) *out_vis_w = 2;
    }
}

void MirrorEyeRgb565HorizontalRows(const uint16_t src_rgb565[kEyeBufPixels],
                                   uint16_t dst_rgb565[kEyeBufPixels],
                                   int32_t y0,
                                   int32_t h) {
    if (src_rgb565 == nullptr || dst_rgb565 == nullptr) {
        return;
    }
    const int32_t start_y = std::clamp<int32_t>(y0, 0, kEyeBufH);
    const int32_t end_y = std::clamp<int32_t>(y0 + h, start_y, kEyeBufH);
    uint16_t row_buf[kEyeBufW];
    for (int32_t y = start_y; y < end_y; ++y) {
        const uint16_t* srow = src_rgb565 + y * kEyeBufW;
        for (int32_t x = 0; x < kEyeBufW; ++x) {
            row_buf[x] = srow[kEyeBufW - 1 - x];
        }
        std::memcpy(dst_rgb565 + y * kEyeBufW, row_buf, static_cast<size_t>(kEyeBufW) * sizeof(uint16_t));
    }
}

bool AreEyeSdfParamsNearEqual(const EyeSdfParams& a, const EyeSdfParams& b) {
#ifdef ESP_PLATFORM
    constexpr float kSizeTol = 0.60f;
    constexpr float kLidTol = 0.008f;
    constexpr float kBrowTol = 0.45f;
    constexpr float kFilletTol = 0.50f;
    constexpr float kSheenTol = 0.040f;
#else
    constexpr float kSizeTol = 0.35f;
    constexpr float kLidTol = 0.004f;
    constexpr float kBrowTol = 0.25f;
    constexpr float kFilletTol = 0.40f;
    constexpr float kSheenTol = 0.025f;
#endif

    if (std::fabs(a.roll_deg - b.roll_deg) > 0.15f ||
        ((a.roll_deg == 0.0f) != (b.roll_deg == 0.0f)) ||
        a.eye_color_hex != b.eye_color_hex ||
        a.has_pupil != b.has_pupil ||
        a.cool_sheen != b.cool_sheen ||
        a.spiral_active != b.spiral_active ||
        a.enable_inner_depth != b.enable_inner_depth ||
        a.scanline_fx != b.scanline_fx) {
        return false;
    }
    if (std::fabs(a.width_px - b.width_px) > kSizeTol ||
        std::fabs(a.height_px - b.height_px) > kSizeTol ||
        std::fabs(a.r_top_px - b.r_top_px) > kSizeTol ||
        std::fabs(a.r_bot_px - b.r_bot_px) > kSizeTol ||
        std::fabs(a.upper_lid - b.upper_lid) > kLidTol ||
        std::fabs(a.lower_lid - b.lower_lid) > kLidTol ||
        std::fabs(a.brow_angle_deg - b.brow_angle_deg) > kBrowTol ||
        std::fabs(a.upper_fillet_px - b.upper_fillet_px) > kFilletTol ||
        std::fabs(a.lower_fillet_px - b.lower_fillet_px) > kFilletTol) {
        return false;
    }
    if (a.has_pupil) {
        if (a.pupil_color_hex != b.pupil_color_hex ||
            std::fabs(a.pupil_ox - b.pupil_ox) > kSizeTol ||
            std::fabs(a.pupil_oy - b.pupil_oy) > kSizeTol ||
            std::fabs(a.pupil_radius - b.pupil_radius) > kSizeTol) {
            return false;
        }
    }
    if (a.cool_sheen && std::fabs(a.sheen_phase - b.sheen_phase) > kSheenTol) {
        return false;
    }
    if (a.spiral_active && std::fabs(a.spiral_phase - b.spiral_phase) > 0.14f) {
        return false;
    }
    return true;
}

bool AreEyeSdfParamsHorizontalMirror(const EyeSdfParams& left, const EyeSdfParams& right) {
#ifdef ESP_PLATFORM
    constexpr float kMirrorSizeTol = 1.15f; // Allow mild gaze perspective to reuse mirror fast-path on ESP32-S3
    constexpr float kMirrorLidTol  = 0.008f;
    constexpr float kMirrorBrowTol = 0.45f;
#else
    constexpr float kMirrorSizeTol = 0.35f;
    constexpr float kMirrorLidTol  = 0.004f;
    constexpr float kMirrorBrowTol = 0.25f;
#endif
    if (std::fabs(left.roll_deg + right.roll_deg) > 0.03f ||
        left.has_pupil || right.has_pupil || left.cool_sheen || right.cool_sheen ||
        left.spiral_active != right.spiral_active ||
        (left.spiral_active && std::fabs(left.spiral_phase - right.spiral_phase) > 0.14f)) {
        return false;
    }
    if (left.eye_color_hex != right.eye_color_hex ||
        left.enable_inner_depth != right.enable_inner_depth ||
        left.scanline_fx != right.scanline_fx) {
        return false;
    }
    return (std::fabs(left.width_px - right.width_px) <= kMirrorSizeTol &&
            std::fabs(left.height_px - right.height_px) <= kMirrorSizeTol &&
            std::fabs(left.r_top_px - right.r_top_px) <= 0.45f &&
            std::fabs(left.r_bot_px - right.r_bot_px) <= 0.45f &&
            std::fabs(left.upper_lid - right.upper_lid) <= kMirrorLidTol &&
            std::fabs(left.lower_lid - right.lower_lid) <= kMirrorLidTol &&
            std::fabs(left.brow_angle_deg + right.brow_angle_deg) <= kMirrorBrowTol &&
            std::fabs(left.upper_fillet_px - right.upper_fillet_px) <= 0.5f &&
            std::fabs(left.lower_fillet_px - right.lower_fillet_px) <= 0.5f);
}

namespace {

// Lossless RLE-16 encoder over visible rows [vis_y0 .. vis_y0+vis_h).
// Control word: bit15=1 => run of (word & 0x7FFF) copies of next uint16_t;
//               bit15=0 => literal count (word) followed by that many uint16_t words.
size_t EncodeEyeRle16(const uint16_t src_rgb565[kEyeBufPixels],
                      int32_t vis_y0,
                      int32_t vis_h,
                      uint16_t* dst_words,
                      size_t dst_cap_words) {
    size_t wp = 0U;
    const int32_t y_end = std::clamp<int32_t>(vis_y0 + vis_h, 0, kEyeBufH);
    const int32_t y_beg = std::clamp<int32_t>(vis_y0, 0, y_end);
    for (int32_t y = y_beg; y < y_end; ++y) {
        const uint16_t* row = src_rgb565 + y * kEyeBufW;
        int32_t x = 0;
        while (x < kEyeBufW) {
            int32_t run = 1;
            const uint16_t v = row[x];
            while (x + run < kEyeBufW && row[x + run] == v && run < 0x7FFF) {
                run++;
            }
            if (run >= 3) {
                if (wp + 2U > dst_cap_words) return 0U;
                dst_words[wp++] = static_cast<uint16_t>(0x8000U | static_cast<uint16_t>(run));
                dst_words[wp++] = v;
                x += run;
            } else {
                const int32_t lit_start = x;
                x += run;
                while (x < kEyeBufW && (x - lit_start) < 0x7FFF) {
                    if (x + 2 < kEyeBufW && row[x] == row[x + 1] && row[x] == row[x + 2]) {
                        break;
                    }
                    x++;
                }
                const int32_t lit_len = x - lit_start;
                if (wp + 1U + static_cast<size_t>(lit_len) > dst_cap_words) return 0U;
                dst_words[wp++] = static_cast<uint16_t>(lit_len);
                std::memcpy(dst_words + wp, row + lit_start, static_cast<size_t>(lit_len) * sizeof(uint16_t));
                wp += static_cast<size_t>(lit_len);
            }
        }
    }
    return wp;
}

bool DecodeEyeRle16(const uint16_t* src_words,
                    size_t src_len_words,
                    int32_t vis_y0,
                    int32_t vis_h,
                    uint16_t dst_rgb565[kEyeBufPixels]) {
    const int32_t y_end = std::clamp<int32_t>(vis_y0 + vis_h, 0, kEyeBufH);
    const int32_t y_beg = std::clamp<int32_t>(vis_y0, 0, y_end);
    const size_t total_px = static_cast<size_t>(y_end - y_beg) * static_cast<size_t>(kEyeBufW);
    uint16_t* out = dst_rgb565 + y_beg * kEyeBufW;
    size_t rp = 0U;
    size_t op = 0U;
    while (rp < src_len_words && op < total_px) {
        const uint16_t ctrl = src_words[rp++];
        if ((ctrl & 0x8000U) != 0U) {
            const size_t cnt = static_cast<size_t>(ctrl & 0x7FFFU);
            if (rp >= src_len_words || op + cnt > total_px) return false;
            const uint16_t v = src_words[rp++];
            for (size_t i = 0; i < cnt; ++i) {
                out[op + i] = v;
            }
            op += cnt;
        } else {
            const size_t cnt = static_cast<size_t>(ctrl);
            if (rp + cnt > src_len_words || op + cnt > total_px) return false;
            std::memcpy(out + op, src_words + rp, cnt * sizeof(uint16_t));
            rp += cnt;
            op += cnt;
        }
    }
    return rp == src_len_words && op == total_px;
}

} // namespace

EyeSdfCache::~EyeSdfCache() {
    if (pool_ != nullptr) {
#ifdef ESP_PLATFORM
        heap_caps_free(pool_);
#else
        std::free(pool_);
#endif
        pool_ = nullptr;
    }
}

bool EyeSdfCache::EnsurePool() {
    if (pool_ != nullptr) return true;
#ifdef ESP_PLATFORM
    if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM) < kMinFreePsramBytes) {
        return false;
    }
    pool_ = static_cast<uint16_t*>(heap_caps_malloc(kPoolBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
#else
    pool_ = static_cast<uint16_t*>(std::malloc(kPoolBytes));
#endif
    if (pool_ == nullptr) return false;
    pool_cap_words_ = kPoolBytes / sizeof(uint16_t);
    pool_used_ = 0U;
    return true;
}

void EyeSdfCache::Clear() {
    for (auto& e : entries_) e = Entry{};
    entry_count_ = 0U;
    pool_used_ = 0U;
    hits_ = 0U;
    misses_ = 0U;
}

void EyeSdfCache::EvictLru() {
    size_t victim = kMaxEntries;
    uint32_t oldest = UINT32_MAX;
    for (size_t i = 0; i < kMaxEntries; ++i) {
        if (entries_[i].valid && entries_[i].lru_tick < oldest) {
            oldest = entries_[i].lru_tick;
            victim = i;
        }
    }
    if (victim < kMaxEntries) {
        entries_[victim].valid = false;
        if (entry_count_ > 0U) entry_count_--;
    }
}

void EyeSdfCache::Compact() {
    if (pool_ == nullptr) return;
    size_t order[kMaxEntries]{};
    size_t n = 0U;
    for (size_t i = 0; i < kMaxEntries; ++i) {
        if (entries_[i].valid) order[n++] = i;
    }
    for (size_t i = 1; i < n; ++i) {
        const size_t key = order[i];
        size_t j = i;
        while (j > 0U && entries_[order[j - 1U]].offset > entries_[key].offset) {
            order[j] = order[j - 1U];
            --j;
        }
        order[j] = key;
    }
    size_t write_words = 0U;
    for (size_t k = 0; k < n; ++k) {
        Entry& e = entries_[order[k]];
        if (e.offset != write_words) {
            std::memmove(pool_ + write_words, pool_ + e.offset, static_cast<size_t>(e.word_len) * sizeof(uint16_t));
            e.offset = static_cast<uint32_t>(write_words);
        }
        write_words += e.word_len;
    }
    pool_used_ = write_words * sizeof(uint16_t);
}

bool EyeSdfCache::Lookup(const EyeSdfParams& params,
                         uint16_t out_rgb565[kEyeBufPixels],
                         int32_t& out_vis_y0,
                         int32_t& out_vis_h,
                         int32_t& out_vis_x0,
                         int32_t& out_vis_w) {
    if (pool_ == nullptr || out_rgb565 == nullptr) {
        misses_++;
        return false;
    }
    for (auto& e : entries_) {
        if (!e.valid) continue;
        if (AreEyeSdfParamsNearEqual(e.params, params)) {
            if (DecodeEyeRle16(pool_ + e.offset, e.word_len, e.vis_y0, e.vis_h, out_rgb565)) {
                e.lru_tick = ++tick_;
                out_vis_y0 = e.vis_y0;
                out_vis_h = e.vis_h;
                out_vis_x0 = e.vis_x0;
                out_vis_w = e.vis_w;
                hits_++;
                return true;
            }
            e.valid = false;
            if (entry_count_ > 0U) entry_count_--;
            break;
        }
    }
    misses_++;
    return false;
}

bool EyeSdfCache::Store(const EyeSdfParams& params,
                        const uint16_t src_rgb565[kEyeBufPixels],
                        int32_t vis_y0,
                        int32_t vis_h,
                        int32_t vis_x0,
                        int32_t vis_w) {
    if (src_rgb565 == nullptr || vis_h <= 0 || !EnsurePool()) {
        return false;
    }
    // Skip if already present
    for (auto& e : entries_) {
        if (e.valid && AreEyeSdfParamsNearEqual(e.params, params)) {
            e.lru_tick = ++tick_;
            return true;
        }
    }
    // Compact & evict until space is guaranteed for one encoded pose (up to 4 KiB typical).
    constexpr size_t kReserveWords = 4096U; // 8 KiB temporary encode ceiling
    Compact();
    while (entry_count_ >= kMaxEntries || (pool_cap_words_ - (pool_used_ / sizeof(uint16_t))) < kReserveWords) {
        if (entry_count_ == 0U) break;
        EvictLru();
        Compact();
    }
    const size_t free_words = pool_cap_words_ - (pool_used_ / sizeof(uint16_t));
    if (free_words < 256U) return false;
    size_t slot = kMaxEntries;
    for (size_t i = 0; i < kMaxEntries; ++i) {
        if (!entries_[i].valid) { slot = i; break; }
    }
    if (slot == kMaxEntries) return false;

    const size_t off_words = pool_used_ / sizeof(uint16_t);
    const size_t enc_words = EncodeEyeRle16(src_rgb565, vis_y0, vis_h, pool_ + off_words, free_words);
    if (enc_words == 0U || enc_words > 0xFFFFU) {
        return false;
    }
    Entry& e = entries_[slot];
    e.valid = true;
    e.params = params;
    e.vis_x0 = static_cast<int16_t>(vis_x0);
    e.vis_w = static_cast<int16_t>(vis_w);
    e.vis_y0 = static_cast<int16_t>(vis_y0);
    e.vis_h = static_cast<int16_t>(vis_h);
    e.lru_tick = ++tick_;
    e.offset = static_cast<uint32_t>(off_words);
    e.word_len = static_cast<uint16_t>(enc_words);
    pool_used_ = (off_words + enc_words) * sizeof(uint16_t);
    entry_count_++;
    return true;
}

} // namespace deskbot
