#include "deskbot_eye_sdf.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace deskbot {

namespace {

constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;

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

inline float SdEyeBox(float px, float py, float hw, float hh, float rt, float rb) {
    // Fast linear blend between top & bottom radius over [-8, +8] px around midline
    const float blend = ClampF((py + 8.0f) * (1.0f / 16.0f), 0.0f, 1.0f);
    const float r = rt + (rb - rt) * blend;
    const float qx = std::fabs(px) - (hw - r);
    const float qy = std::fabs(py) - (hh - r);
    const float ox = (qx > 0.0f) ? qx : 0.0f;
    const float oy = (qy > 0.0f) ? qy : 0.0f;
    // Skip sqrt completely for ~88% of pixels not on an outer rounded corner
    const float outside = (ox > 0.0f && oy > 0.0f) ? std::sqrt(ox * ox + oy * oy) : (ox + oy);
    const float inside = (qx > qy) ? qx : qy;
    return ((inside < 0.0f) ? inside : 0.0f) + outside - r;
}

} // namespace

void RenderEyeSdfRgb565(const EyeSdfParams& params,
                        uint16_t out_rgb565[kEyeBufPixels],
                        int32_t* out_vis_y0,
                        int32_t* out_vis_h) {
    if (out_rgb565 == nullptr) {
        if (out_vis_y0 != nullptr) *out_vis_y0 = 0;
        if (out_vis_h != nullptr) *out_vis_h = kEyeBufH;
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

    int32_t x0 = static_cast<int32_t>(std::floor(kCx - hw - 3.0f));
    int32_t x1 = static_cast<int32_t>(std::ceil(kCx + hw + 3.0f));
    int32_t y0 = static_cast<int32_t>(std::floor(kCy - hh - 3.0f));
    int32_t y1 = static_cast<int32_t>(std::ceil(kCy + hh + 3.0f));

    if (has_upper && ul > 0.12f && std::fabs(brow) < 2.0f && k_up < 8.0f) {
        y0 = std::max(y0, static_cast<int32_t>(std::floor(kCy + ul_y - k_up - 4.0f)));
    }

    x0 = std::clamp<int32_t>(x0, 0, kEyeBufW);
    x1 = std::clamp<int32_t>(x1, 0, kEyeBufW);
    y0 = std::clamp<int32_t>(y0, 0, kEyeBufH);
    y1 = std::clamp<int32_t>(y1, 0, kEyeBufH);

    if (y0 > 0) {
        std::memset(out_rgb565, 0, static_cast<size_t>(y0 * kEyeBufW) * sizeof(uint16_t));
    }
    if (y1 < kEyeBufH) {
        std::memset(out_rgb565 + y1 * kEyeBufW, 0,
                    static_cast<size_t>((kEyeBufH - y1) * kEyeBufW) * sizeof(uint16_t));
    }

    if (x0 >= x1 || y0 >= y1) {
        if (y0 < y1) {
            std::memset(out_rgb565 + y0 * kEyeBufW, 0,
                        static_cast<size_t>((y1 - y0) * kEyeBufW) * sizeof(uint16_t));
        }
        if (out_vis_y0 != nullptr) *out_vis_y0 = 0;
        if (out_vis_h != nullptr) *out_vis_h = 2;
        return;
    }

    const float base_r = static_cast<float>((params.eye_color_hex >> 16) & 0xFFU);
    const float base_g = static_cast<float>((params.eye_color_hex >> 8) & 0xFFU);
    const float base_b = static_cast<float>(params.eye_color_hex & 0xFFU);

    const float pup_r = static_cast<float>((params.pupil_color_hex >> 16) & 0xFFU);
    const float pup_g = static_cast<float>((params.pupil_color_hex >> 8) & 0xFFU);
    const float pup_b = static_cast<float>(params.pupil_color_hex & 0xFFU);

    // Gentle cool-tinted mint-aqua reflection (strictly capped below white)
    constexpr float kSheenR = 148.0f;
    constexpr float kSheenG = 250.0f;
    constexpr float kSheenB = 225.0f;

    const float inv_hh = 1.0f / std::max(1.0f, hh);
    const float inv_hw = 1.0f / std::max(1.0f, hw);
    const float interior_thresh = -(k_max + 2.5f);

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

        const float py_min_upper = py - ul_y;
        const float dy_lo = py - ll_cy;
        const float dy_lo2 = dy_lo * dy_lo;

        for (int32_t x = x0; x < x1; ++x) {
            const float px = (static_cast<float>(x) + 0.5f) - kCx;
            const float lo_d2 = px * px + dy_lo2;

            // Instant lower-lid full occlusion check (0 sqrt)
            if (has_lower && lo_d2 <= lo_inner_r2) {
                row_buf[x] = 0U;
                continue;
            }

            float d = SdEyeBox(px, py, hw, hh, rt, rb);
            if (d >= 1.5f) {
                row_buf[x] = 0U;
                continue;
            }

            // Fast interior path when away from outer rim, lids, pupil, and sheen
            if (!params.has_pupil && !params.cool_sheen && d < interior_thresh) {
                const bool safe_up = !has_upper || ((py_min_upper * cos_a - px * sin_a) > (k_up + 2.0f));
                const bool safe_lo = !has_lower || (lo_d2 >= lo_outer_r2);
                if (safe_up && safe_lo) {
                    row_buf[x] = row_solid;
                    row_has_lit = (row_solid != 0U);
                    continue;
                }
            }

            if (has_upper) {
                const float d_up = py_min_upper * cos_a - px * sin_a;
                d = SmoothMax(d, -d_up, k_up);
            }
            if (has_lower && d < 1.5f && lo_d2 < lo_outer_r2) {
                const float d_lo = std::sqrt(lo_d2) - ll_rad;
                d = SmoothMax(d, -d_lo, k_lo);
            }

            if (d >= 1.25f) {
                row_buf[x] = 0U;
                continue;
            }

            const float cov = ClampF(0.5f - d * 0.85f, 0.0f, 1.0f);

            float pr = row_r;
            float pg = row_g;
            float pb = row_b;

            if (params.cool_sheen) {
                const float diag = (px * 0.76f + py * 0.65f) * inv_hw;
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

            if (params.has_pupil) {
                const float dxp = px - params.pupil_ox;
                const float dyp = py - params.pupil_oy;
                const float dp = std::sqrt(dxp * dxp + dyp * dyp) - params.pupil_radius;
                if (dp < 1.25f) {
                    const float p_cov = ClampF(0.5f - dp * 0.85f, 0.0f, 1.0f);
                    pr += (pup_r - pr) * p_cov;
                    pg += (pup_g - pg) * p_cov;
                    pb += (pup_b - pb) * p_cov;
                }
            }

            uint16_t packed;
            if (cov >= 0.995f) {
                packed = PackRgb565(static_cast<uint8_t>(pr + 0.5f),
                                    static_cast<uint8_t>(pg + 0.5f),
                                    static_cast<uint8_t>(pb + 0.5f));
            } else {
                packed = PackRgb565(static_cast<uint8_t>(pr * cov + 0.5f),
                                    static_cast<uint8_t>(pg * cov + 0.5f),
                                    static_cast<uint8_t>(pb * cov + 0.5f));
            }
            row_buf[x] = packed;
            if (packed != 0U) {
                row_has_lit = true;
            }
        }

        if (row_has_lit) {
            if (y < min_lit_y) min_lit_y = y;
            if (y > max_lit_y) max_lit_y = y;
        }
        std::memcpy(out_rgb565 + y * kEyeBufW, row_buf, static_cast<size_t>(kEyeBufW) * sizeof(uint16_t));
    }

    if (max_lit_y >= min_lit_y) {
        const int32_t cy0 = std::clamp<int32_t>(min_lit_y - 1, 0, kEyeBufH - 2);
        const int32_t ch = std::clamp<int32_t>(max_lit_y - cy0 + 2, 2, kEyeBufH - cy0);
        if (out_vis_y0 != nullptr) *out_vis_y0 = cy0;
        if (out_vis_h != nullptr) *out_vis_h = ch;
    } else {
        if (out_vis_y0 != nullptr) *out_vis_y0 = 0;
        if (out_vis_h != nullptr) *out_vis_h = 2;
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

    if (a.eye_color_hex != b.eye_color_hex ||
        a.has_pupil != b.has_pupil ||
        a.cool_sheen != b.cool_sheen ||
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
    if (left.has_pupil || right.has_pupil || left.cool_sheen || right.cool_sheen) {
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

} // namespace deskbot
