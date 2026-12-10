#include "deskbot_eyes.h"

#include <algorithm>
#include <cmath>

namespace deskbot {

namespace {

constexpr float kPi = 3.14159265358979323846f;

inline float ClampF(float v, float lo, float hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline float ExpSmooth(float current, float target, float speed, float dt_s) {
    const float alpha = 1.0f - std::exp(-speed * dt_s);
    return current + (target - current) * alpha;
}

inline uint32_t PackRgb(float r, float g, float b) {
    const int32_t ri = std::clamp<int32_t>(static_cast<int32_t>(std::lround(r)), 0, 255);
    const int32_t gi = std::clamp<int32_t>(static_cast<int32_t>(std::lround(g)), 0, 255);
    const int32_t bi = std::clamp<int32_t>(static_cast<int32_t>(std::lround(b)), 0, 255);
    return (static_cast<uint32_t>(ri) << 16) |
           (static_cast<uint32_t>(gi) << 8) |
           static_cast<uint32_t>(bi);
}

inline void UnpackRgb(uint32_t hex, float& r, float& g, float& b) {
    r = static_cast<float>((hex >> 16) & 0xFFU);
    g = static_cast<float>((hex >> 8) & 0xFFU);
    b = static_cast<float>(hex & 0xFFU);
}

void MakePlainRect(lv_obj_t* obj) {
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
}

void SetObjVisible(lv_obj_t* obj, bool visible) {
    if (obj == nullptr) {
        return;
    }
    if (visible) {
        lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    }
}

inline lv_point_precise_t EvalCubicBezier(float t,
                                          float x0, float y0,
                                          float x1, float y1,
                                          float x2, float y2,
                                          float x3, float y3) {
    const float u = 1.0f - t;
    const float uu = u * u;
    const float tt = t * t;
    const float uuu = uu * u;
    const float ttt = tt * t;
    const float b1 = 3.0f * uu * t;
    const float b2 = 3.0f * u * tt;
    return {
        static_cast<lv_value_precise_t>(std::lround(uuu * x0 + b1 * x1 + b2 * x2 + ttt * x3)),
        static_cast<lv_value_precise_t>(std::lround(uuu * y0 + b1 * y1 + b2 * y2 + ttt * y3)),
    };
}

} // namespace

EyePose DeskbotEyes::GetPresetPose(EmotionId emotion) {
    // Baseline expressive cyan Deskbot pose tuned for 466x466 round AMOLED (Living.AI EMO inspired)
    EyePose p{};
    p.left_width_px     = 86.0f;
    p.left_height_px    = 122.0f;
    p.right_width_px    = 86.0f;
    p.right_height_px   = 122.0f;
    p.corner_radius_px  = 38.0f;
    p.bottom_radius_px  = -1.0f; // <0 mirrors corner_radius_px
    p.eye_spacing_px    = 78.0f;
    p.left_upper_lid    = 0.0f;
    p.right_upper_lid   = 0.0f;
    p.left_lower_lid    = 0.0f;
    p.right_lower_lid   = 0.0f;
    p.left_brow_angle   = 0.0f;
    p.right_brow_angle  = 0.0f;
    p.upper_fillet_px   = 13.0f;
    p.lower_fillet_px   = 16.0f;
    p.gaze_x            = 0.0f;
    p.gaze_y            = 0.0f;
    p.cheek_blush_alpha = 0.0f;
    p.eye_color_hex     = 0x35DCFFU;
    p.glow_color_hex    = 0x00A8E8U;
    p.accent            = EyeAccent::kNone;

    switch (emotion) {
        case EmotionId::kNeutral:
            break;

        case EmotionId::kHappy:
            p.left_width_px     = 98.0f;
            p.right_width_px    = 98.0f;
            p.left_height_px    = 112.0f;
            p.right_height_px   = 112.0f;
            p.corner_radius_px  = 42.0f;
            p.left_lower_lid    = 0.60f;
            p.right_lower_lid   = 0.60f;
            p.lower_fillet_px   = 16.0f;
            p.cheek_blush_alpha = 0.55f;
            p.eye_color_hex     = 0x4CF2FFU;
            break;

        case EmotionId::kLaughing:
            p.left_width_px     = 104.0f;
            p.right_width_px    = 104.0f;
            p.left_height_px    = 108.0f;
            p.right_height_px   = 108.0f;
            p.corner_radius_px  = 42.0f;
            p.left_lower_lid    = 0.70f;
            p.right_lower_lid   = 0.70f;
            p.lower_fillet_px   = 16.0f;
            p.cheek_blush_alpha = 0.80f;
            p.eye_color_hex     = 0x62F7D8U;
            p.accent            = EyeAccent::kSparkles;
            break;

        case EmotionId::kFunny:
            p.left_width_px     = 96.0f;
            p.left_height_px    = 128.0f;
            p.right_width_px    = 80.0f;
            p.right_height_px   = 96.0f;
            p.left_lower_lid    = 0.30f;
            p.right_lower_lid   = 0.48f;
            p.left_brow_angle   = -10.0f;
            p.right_brow_angle  = 12.0f;
            p.lower_fillet_px   = 14.0f;
            p.cheek_blush_alpha = 0.50f;
            p.eye_color_hex     = 0x7CFF9EU;
            p.accent            = EyeAccent::kSillyPupils;
            break;

        case EmotionId::kSad:
            p.left_height_px    = 104.0f;
            p.right_height_px   = 104.0f;
            p.left_upper_lid    = 0.36f;
            p.right_upper_lid   = 0.36f;
            p.left_brow_angle   = -20.0f;
            p.right_brow_angle  = 20.0f;
            p.upper_fillet_px   = 15.0f;
            p.gaze_y            = 0.36f;
            p.eye_color_hex     = 0x4F8CFFU;
            break;

        case EmotionId::kAngry:
            p.left_width_px     = 92.0f;
            p.right_width_px    = 92.0f;
            p.left_height_px    = 104.0f;
            p.right_height_px   = 104.0f;
            p.left_upper_lid    = 0.42f;
            p.right_upper_lid   = 0.42f;
            p.left_brow_angle   = 22.0f;
            p.right_brow_angle  = -22.0f;
            p.upper_fillet_px   = 12.0f;
            p.eye_color_hex     = 0xFF4F5EU;
            break;

        case EmotionId::kCrying:
            p.left_height_px    = 96.0f;
            p.right_height_px   = 96.0f;
            p.left_upper_lid    = 0.40f;
            p.right_upper_lid   = 0.40f;
            p.left_lower_lid    = 0.30f;
            p.right_lower_lid   = 0.30f;
            p.left_brow_angle   = -22.0f;
            p.right_brow_angle  = 22.0f;
            p.upper_fillet_px   = 14.0f;
            p.lower_fillet_px   = 14.0f;
            p.gaze_y            = 0.30f;
            p.eye_color_hex     = 0x5CA8FFU;
            p.accent            = EyeAccent::kTears;
            break;

        case EmotionId::kLoving:
            p.left_width_px     = 98.0f;
            p.right_width_px    = 98.0f;
            p.left_height_px    = 118.0f;
            p.right_height_px   = 118.0f;
            p.corner_radius_px  = 42.0f;
            p.left_lower_lid    = 0.42f;
            p.right_lower_lid   = 0.42f;
            p.lower_fillet_px   = 16.0f;
            p.cheek_blush_alpha = 0.90f;
            p.eye_color_hex     = 0xFF6BB5U;
            p.accent            = EyeAccent::kHearts;
            break;

        case EmotionId::kEmbarrassed:
            p.left_height_px    = 98.0f;
            p.right_height_px   = 98.0f;
            p.left_upper_lid    = 0.26f;
            p.right_upper_lid   = 0.26f;
            p.left_brow_angle   = -12.0f;
            p.right_brow_angle  = 12.0f;
            p.upper_fillet_px   = 14.0f;
            p.gaze_x            = -0.45f;
            p.gaze_y            = 0.25f;
            p.cheek_blush_alpha = 0.92f;
            p.eye_color_hex     = 0xFF96C0U;
            p.accent            = EyeAccent::kSweatDrop;
            break;

        case EmotionId::kSurprised:
            p.left_width_px     = 100.0f;
            p.right_width_px    = 100.0f;
            p.left_height_px    = 142.0f;
            p.right_height_px   = 142.0f;
            p.corner_radius_px  = 48.0f;
            p.eye_color_hex     = 0x7CF5FFU;
            p.accent            = EyeAccent::kShockPupil;
            break;

        case EmotionId::kShocked:
            p.left_width_px     = 108.0f;
            p.right_width_px    = 108.0f;
            p.left_height_px    = 148.0f;
            p.right_height_px   = 148.0f;
            p.corner_radius_px  = 52.0f;
            p.eye_spacing_px    = 82.0f;
            p.eye_color_hex     = 0xFFF275U;
            p.accent            = EyeAccent::kShockPupil;
            break;

        case EmotionId::kThinking:
            p.left_height_px    = 104.0f;
            p.right_height_px   = 126.0f;
            p.left_upper_lid    = 0.28f;
            p.right_upper_lid   = 0.06f;
            p.left_brow_angle   = 8.0f;
            p.right_brow_angle  = -8.0f;
            p.upper_fillet_px   = 14.0f;
            p.gaze_x            = 0.58f;
            p.gaze_y            = -0.52f;
            p.eye_color_hex     = 0x4AD4FFU;
            break;

        case EmotionId::kWinking:
            p.left_width_px     = 90.0f;
            p.left_height_px    = 122.0f;
            p.right_width_px    = 102.0f;
            p.right_height_px   = 106.0f;
            p.right_upper_lid   = 0.44f;
            p.right_lower_lid   = 0.42f;
            p.upper_fillet_px   = 12.0f;
            p.lower_fillet_px   = 15.0f;
            p.cheek_blush_alpha = 0.45f;
            p.eye_color_hex     = 0x4CF2FFU;
            break;

        case EmotionId::kCool:
            // Living.AI EMO Wayfarer sunglasses silhouette (flatter rounded top, deep curved bottom + sheen)
            p.left_width_px     = 102.0f;
            p.right_width_px    = 102.0f;
            p.left_height_px    = 84.0f;
            p.right_height_px   = 84.0f;
            p.left_upper_lid    = 0.18f;
            p.right_upper_lid   = 0.18f;
            p.corner_radius_px  = 14.0f;
            p.bottom_radius_px  = 36.0f;
            p.upper_fillet_px   = 10.0f;
            p.eye_color_hex     = 0x2CE8C2U;
            p.accent            = EyeAccent::kCoolBridge;
            break;

        case EmotionId::kRelaxed:
            p.left_width_px     = 92.0f;
            p.right_width_px    = 92.0f;
            p.left_height_px    = 96.0f;
            p.right_height_px   = 96.0f;
            p.left_upper_lid    = 0.40f;
            p.right_upper_lid   = 0.40f;
            p.left_lower_lid    = 0.28f;
            p.right_lower_lid   = 0.28f;
            p.upper_fillet_px   = 13.0f;
            p.lower_fillet_px   = 15.0f;
            p.cheek_blush_alpha = 0.30f;
            p.eye_color_hex     = 0x5CE6E6U;
            break;

        case EmotionId::kDelicious:
            p.left_width_px     = 96.0f;
            p.right_width_px    = 96.0f;
            p.left_height_px    = 110.0f;
            p.right_height_px   = 110.0f;
            p.corner_radius_px  = 40.0f;
            p.left_lower_lid    = 0.62f;
            p.right_lower_lid   = 0.62f;
            p.lower_fillet_px   = 16.0f;
            p.gaze_x            = 0.35f;
            p.gaze_y            = -0.25f;
            p.cheek_blush_alpha = 0.70f;
            p.eye_color_hex     = 0xFFB84DU;
            p.accent            = EyeAccent::kSparkles;
            break;

        case EmotionId::kKissy:
            p.left_width_px     = 92.0f;
            p.right_width_px    = 96.0f;
            p.left_height_px    = 112.0f;
            p.right_height_px   = 104.0f;
            p.left_lower_lid    = 0.54f;
            p.right_upper_lid   = 0.44f;
            p.right_lower_lid   = 0.40f;
            p.upper_fillet_px   = 12.0f;
            p.lower_fillet_px   = 15.0f;
            p.cheek_blush_alpha = 0.88f;
            p.eye_color_hex     = 0xFF7AC6U;
            p.accent            = EyeAccent::kHearts;
            break;

        case EmotionId::kConfident:
            p.left_width_px     = 94.0f;
            p.right_width_px    = 94.0f;
            p.left_height_px    = 106.0f;
            p.right_height_px   = 106.0f;
            p.left_upper_lid    = 0.22f;
            p.right_upper_lid   = 0.14f;
            p.left_lower_lid    = 0.24f;
            p.right_lower_lid   = 0.24f;
            p.left_brow_angle   = 10.0f;
            p.right_brow_angle  = -14.0f;
            p.upper_fillet_px   = 12.0f;
            p.lower_fillet_px   = 14.0f;
            p.corner_radius_px  = 28.0f;
            p.eye_color_hex     = 0x3CE8B5U;
            p.accent            = EyeAccent::kSparkles;
            break;

        case EmotionId::kSleepy:
            p.left_height_px    = 90.0f;
            p.right_height_px   = 90.0f;
            p.left_upper_lid    = 0.66f;
            p.right_upper_lid   = 0.66f;
            p.upper_fillet_px   = 11.0f;
            p.gaze_y            = 0.25f;
            p.eye_color_hex     = 0x3A78B8U;
            p.accent            = EyeAccent::kSleepZzz;
            break;

        case EmotionId::kSilly:
            p.left_width_px     = 94.0f;
            p.left_height_px    = 126.0f;
            p.right_width_px    = 78.0f;
            p.right_height_px   = 98.0f;
            p.left_brow_angle   = -14.0f;
            p.right_brow_angle  = 16.0f;
            p.upper_fillet_px   = 13.0f;
            p.cheek_blush_alpha = 0.45f;
            p.eye_color_hex     = 0x9F7BFFU;
            p.accent            = EyeAccent::kSillyPupils;
            break;

        case EmotionId::kConfused:
            p.left_width_px     = 76.0f;
            p.left_height_px    = 94.0f;
            p.right_width_px    = 98.0f;
            p.right_height_px   = 134.0f;
            p.left_upper_lid    = 0.28f;
            p.left_brow_angle   = 14.0f;
            p.right_brow_angle  = -12.0f;
            p.upper_fillet_px   = 13.0f;
            p.gaze_x            = 0.28f;
            p.gaze_y            = -0.15f;
            p.eye_color_hex     = 0x57C8FFU;
            break;

        default:
            break;
    }
    return p;
}

float DeskbotEyes::SpringScalar::Step(float target, float omega_n, float zeta, float dt_s) {
    const float f = 1.0f + 2.0f * dt_s * zeta * omega_n;
    const float oo = omega_n * omega_n;
    const float hoo = dt_s * oo;
    const float hhoo = dt_s * hoo;
    const float det_inv = 1.0f / (f + hhoo);
    const float det_x = f * value + dt_s * vel + hhoo * target;
    const float det_v = vel + hoo * (target - value);
    value = det_x * det_inv;
    vel = det_v * det_inv;
    return value;
}

void DeskbotEyes::ResetSprings(const EyePose& pose) {
    sp_left_w_.Reset(pose.left_width_px);
    sp_left_h_.Reset(pose.left_height_px);
    sp_right_w_.Reset(pose.right_width_px);
    sp_right_h_.Reset(pose.right_height_px);
    sp_radius_.Reset(pose.corner_radius_px);
    const float bot_r = (pose.bottom_radius_px >= 0.0f) ? pose.bottom_radius_px : pose.corner_radius_px;
    sp_bot_radius_.Reset(bot_r);
    sp_spacing_.Reset(pose.eye_spacing_px);
    sp_left_upper_.Reset(pose.left_upper_lid);
    sp_right_upper_.Reset(pose.right_upper_lid);
    sp_left_lower_.Reset(pose.left_lower_lid);
    sp_right_lower_.Reset(pose.right_lower_lid);
    sp_left_brow_.Reset(pose.left_brow_angle);
    sp_right_brow_.Reset(pose.right_brow_angle);
    sp_gaze_x_.Reset(pose.gaze_x);
    sp_gaze_y_.Reset(pose.gaze_y);
    sp_blush_.Reset(pose.cheek_blush_alpha);
    UnpackRgb(pose.eye_color_hex, cur_color_r_, cur_color_g_, cur_color_b_);
}

bool DeskbotEyes::Init(lv_obj_t* parent, const EyesConfig& cfg) {
    if (parent == nullptr) {
        return false;
    }

    cfg_ = cfg;
    root_ = lv_obj_create(parent);
    MakePlainRect(root_);
    lv_obj_set_size(root_, cfg_.screen_size_px, cfg_.screen_size_px);
    lv_obj_set_pos(root_, 0, 0);
    lv_obj_set_style_bg_color(root_, lv_color_black(), 0);

    // Transparent background overlay layer behind eyes (for scenario clouds, waves, ambient glow)
    bg_layer_ = lv_obj_create(root_);
    MakePlainRect(bg_layer_);
    lv_obj_set_size(bg_layer_, cfg_.screen_size_px, cfg_.screen_size_px);
    lv_obj_set_pos(bg_layer_, 0, 0);
    lv_obj_set_style_bg_opa(bg_layer_, LV_OPA_TRANSP, 0);

    // Left & right eye RGB565 Smooth-SDF widgets (created before cool_bridge_ so bridge spans cleanly across gap)
    CreateEyeWidgets(root_, left_eye_);
    CreateEyeWidgets(root_, right_eye_);

    // Bridge bar for kCool sunglasses style (connects inner lens rims across center gap)
    cool_bridge_ = lv_obj_create(root_);
    MakePlainRect(cool_bridge_);
    lv_obj_set_style_bg_color(cool_bridge_, lv_color_hex(0x1C9E88), 0);
    lv_obj_set_style_radius(cool_bridge_, 6, 0);
    SetObjVisible(cool_bridge_, false);

    // Embarrassed temple sweat drop
    sweat_drop_ = lv_obj_create(root_);
    MakePlainRect(sweat_drop_);
    lv_obj_set_size(sweat_drop_, 18, 28);
    lv_obj_set_style_radius(sweat_drop_, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(sweat_drop_, lv_color_hex(0x7AD8FF), 0);
    lv_obj_set_style_bg_opa(sweat_drop_, LV_OPA_80, 0);
    SetObjVisible(sweat_drop_, false);

    // Sleepy floating "z Z" label
    sleep_zzz_ = lv_label_create(root_);
    lv_obj_clear_flag(sleep_zzz_, LV_OBJ_FLAG_CLICKABLE);
    lv_label_set_text(sleep_zzz_, "z Z");
#if defined(LV_FONT_MONTSERRAT_16) && LV_FONT_MONTSERRAT_16
    lv_obj_set_style_text_font(sleep_zzz_, &lv_font_montserrat_16, 0);
#else
    lv_obj_set_style_text_font(sleep_zzz_, LV_FONT_DEFAULT, 0);
#endif
    lv_obj_set_style_text_color(sleep_zzz_, lv_color_hex(0x6FA8FF), 0);
    SetObjVisible(sleep_zzz_, false);

    // Kawaii vector mouth & D-laugh parts (created below fg_layer_)
    mouth_ring_ = lv_obj_create(root_);
    MakePlainRect(mouth_ring_);
    lv_obj_set_style_radius(mouth_ring_, LV_RADIUS_CIRCLE, 0);
    SetObjVisible(mouth_ring_, false);

    mouth_tongue_ = lv_obj_create(mouth_ring_);
    MakePlainRect(mouth_tongue_);
    lv_obj_set_style_radius(mouth_tongue_, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(mouth_tongue_, lv_color_hex(0xFF8DB8U), 0);
    SetObjVisible(mouth_tongue_, false);

    mouth_top_mask_ = lv_obj_create(root_);
    MakePlainRect(mouth_top_mask_);
    lv_obj_set_style_bg_color(mouth_top_mask_, lv_color_black(), 0);
    SetObjVisible(mouth_top_mask_, false);

    mouth_line_ = lv_line_create(root_);
    lv_obj_remove_style_all(mouth_line_);
    lv_obj_clear_flag(mouth_line_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(mouth_line_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_line_width(mouth_line_, 5, 0);
    lv_obj_set_style_line_rounded(mouth_line_, true, 0);
    lv_obj_set_style_line_color(mouth_line_, lv_color_hex(0x35DCFF), 0);
    SetObjVisible(mouth_line_, false);

    for (size_t i = 0; i < 3; ++i) {
        left_blush_lines_[i] = lv_line_create(root_);
        lv_obj_remove_style_all(left_blush_lines_[i]);
        lv_obj_clear_flag(left_blush_lines_[i], LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_clear_flag(left_blush_lines_[i], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_line_width(left_blush_lines_[i], 4, 0);
        lv_obj_set_style_line_rounded(left_blush_lines_[i], true, 0);
        lv_obj_set_style_line_color(left_blush_lines_[i], lv_color_hex(0xFF6B9D), 0);
        lv_line_set_points(left_blush_lines_[i], blush_stroke_pts_, 2);
        SetObjVisible(left_blush_lines_[i], false);

        right_blush_lines_[i] = lv_line_create(root_);
        lv_obj_remove_style_all(right_blush_lines_[i]);
        lv_obj_clear_flag(right_blush_lines_[i], LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_clear_flag(right_blush_lines_[i], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_line_width(right_blush_lines_[i], 4, 0);
        lv_obj_set_style_line_rounded(right_blush_lines_[i], true, 0);
        lv_obj_set_style_line_color(right_blush_lines_[i], lv_color_hex(0xFF6B9D), 0);
        lv_line_set_points(right_blush_lines_[i], blush_stroke_pts_, 2);
        SetObjVisible(right_blush_lines_[i], false);
    }

    // Transparent foreground overlay layer on top of eyes (for props, particles, weather badge)
    fg_layer_ = lv_obj_create(root_);
    MakePlainRect(fg_layer_);
    lv_obj_set_size(fg_layer_, cfg_.screen_size_px, cfg_.screen_size_px);
    lv_obj_set_pos(fg_layer_, 0, 0);
    lv_obj_set_style_bg_opa(fg_layer_, LV_OPA_TRANSP, 0);

    target_pose_ = GetPresetPose(EmotionId::kNeutral);
    ApplyThemeToPose(target_pose_, EmotionId::kNeutral);
    current_pose_ = target_pose_;
    ResetSprings(target_pose_);
    initialized_ = true;

    Tick(16);
    return true;
}

void DeskbotEyes::CreateEyeWidgets(lv_obj_t* parent, SingleEyeWidgets& eye) {
    eye.blush = lv_obj_create(parent);
    MakePlainRect(eye.blush);
    lv_obj_set_style_radius(eye.blush, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(eye.blush, lv_color_hex(0xFF5D8F), 0);
    lv_obj_set_style_bg_opa(eye.blush, LV_OPA_TRANSP, 0);

    // Single opaque RGB565 lv_image widget (1:1 blit, zero rotation layer, zero white highlight)
    eye.eye_img = lv_image_create(parent);
    lv_obj_clear_flag(eye.eye_img, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(eye.eye_img, LV_OBJ_FLAG_CLICKABLE);
    lv_image_set_antialias(eye.eye_img, false);
    lv_obj_set_size(eye.eye_img, kEyeBufW, kEyeBufH);

    eye.img_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    eye.img_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    eye.img_dsc.header.flags = 0;
    eye.img_dsc.header.w = kEyeBufW;
    eye.img_dsc.header.h = kEyeBufH;
    eye.img_dsc.header.stride = kEyeBufW * 2U;
    eye.img_dsc.data_size = static_cast<uint32_t>(kEyeBufPixels * sizeof(uint16_t));
    eye.img_dsc.data = reinterpret_cast<const uint8_t*>(eye.pixels);
    lv_image_set_src(eye.eye_img, &eye.img_dsc);

    eye.tear = lv_obj_create(parent);
    MakePlainRect(eye.tear);
    lv_obj_set_size(eye.tear, 14, 22);
    lv_obj_set_style_radius(eye.tear, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(eye.tear, lv_color_hex(0x70E4FF), 0);
    SetObjVisible(eye.tear, false);

    eye.sparkle_h = lv_obj_create(parent);
    MakePlainRect(eye.sparkle_h);
    lv_obj_set_style_radius(eye.sparkle_h, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(eye.sparkle_h, lv_color_hex(0xFFF6A8), 0);
    SetObjVisible(eye.sparkle_h, false);

    eye.sparkle_v = lv_obj_create(parent);
    MakePlainRect(eye.sparkle_v);
    lv_obj_set_style_radius(eye.sparkle_v, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(eye.sparkle_v, lv_color_hex(0xFFF6A8), 0);
    SetObjVisible(eye.sparkle_v, false);

    eye.sdf_valid = false;
    eye.cache = AppliedEyeCache{};
}

void DeskbotEyes::ApplyThemeToPose(EyePose& pose, EmotionId emotion) const {
    const float cs = ClampF(eye_theme_.corner_scale, 0.35f, 1.25f);
    pose.corner_radius_px = std::max(4.0f, pose.corner_radius_px * cs);
    if (pose.bottom_radius_px >= 0.0f) {
        pose.bottom_radius_px = std::max(4.0f, pose.bottom_radius_px * cs);
    }

    if (!eye_theme_.override_emotion_color) {
        return;
    }

    // Preserve distinct semantic alert/affection colors while tinting the core cyan/blue palette
    switch (emotion) {
        case EmotionId::kAngry:
        case EmotionId::kLoving:
        case EmotionId::kEmbarrassed:
        case EmotionId::kShocked:
        case EmotionId::kDelicious:
        case EmotionId::kKissy:
            return;
        case EmotionId::kSleepy:
        case EmotionId::kSad: {
            const uint32_t c = eye_theme_.primary_hex;
            const uint32_t r = (((c >> 16) & 0xFFU) * 72U) / 100U;
            const uint32_t g = (((c >> 8) & 0xFFU) * 72U) / 100U;
            const uint32_t b = ((c & 0xFFU) * 72U) / 100U;
            pose.eye_color_hex = (r << 16) | (g << 8) | b;
            pose.glow_color_hex = eye_theme_.glow_hex;
            return;
        }
        default:
            pose.eye_color_hex = eye_theme_.primary_hex;
            pose.glow_color_hex = eye_theme_.glow_hex;
            return;
    }
}

void DeskbotEyes::SetEmotion(EmotionId emotion) {
    if (static_cast<uint8_t>(emotion) >= static_cast<uint8_t>(EmotionId::kCount)) {
        emotion = EmotionId::kNeutral;
    }
    current_emotion_ = emotion;
    target_pose_ = GetPresetPose(emotion);
    ApplyThemeToPose(target_pose_, emotion);
    current_pose_.accent = target_pose_.accent;
    current_pose_.upper_fillet_px = target_pose_.upper_fillet_px;
    current_pose_.lower_fillet_px = target_pose_.lower_fillet_px;
    sdf_tick_accum_ms_ = 33U;
}

void DeskbotEyes::ApplyEyeTheme(const EyeThemeDef& theme) {
    eye_theme_ = theme;
    if (initialized_) {
        const lv_color_t blush_col = lv_color_hex(eye_theme_.blush_hex);
        if (left_eye_.blush != nullptr) {
            lv_obj_set_style_bg_color(left_eye_.blush, blush_col, 0);
        }
        if (right_eye_.blush != nullptr) {
            lv_obj_set_style_bg_color(right_eye_.blush, blush_col, 0);
        }
        for (size_t i = 0; i < 3; ++i) {
            if (left_blush_lines_[i] != nullptr) {
                lv_obj_set_style_line_color(left_blush_lines_[i], blush_col, 0);
            }
            if (right_blush_lines_[i] != nullptr) {
                lv_obj_set_style_line_color(right_blush_lines_[i], blush_col, 0);
            }
        }
        kawaii_cache_.valid = false;
        SetEmotion(current_emotion_);
    }
}

void DeskbotEyes::SetEmotion(const char* emotion_name) {
    SetEmotion(EmotionFromName(emotion_name));
}

void DeskbotEyes::SetDeviceState(DeviceUiState state) {
    device_state_ = state;
    if (state == DeviceUiState::kSleepy) {
        SetEmotion(EmotionId::kSleepy);
    } else if (state == DeviceUiState::kError) {
        SetEmotion(EmotionId::kShocked);
    } else if (state == DeviceUiState::kThinking) {
        SetEmotion(EmotionId::kThinking);
    }
}

void DeskbotEyes::SetGazeTarget(float gaze_x, float gaze_y, bool override_idle) {
    override_gaze_x_ = ClampF(gaze_x, -1.0f, 1.0f);
    override_gaze_y_ = ClampF(gaze_y, -1.0f, 1.0f);
    gaze_override_ = override_idle;
}

void DeskbotEyes::ClearGazeOverride() {
    gaze_override_ = false;
}

void DeskbotEyes::SetAudioRms(float rms) {
    audio_rms_ = ClampF(rms, 0.0f, 1.0f);
}

void DeskbotEyes::SetMusicReactive(bool active, float bass_pulse, float beat_phase,
                                   float vocal_energy, float energy) {
    music_reactive_active_ = active;
    if (active) {
        music_bass_pulse_ = ClampF(bass_pulse, 0.0f, 1.0f);
        music_beat_phase_ = ClampF(beat_phase, 0.0f, 1.0f);
        music_vocal_energy_ = ClampF(vocal_energy, 0.0f, 1.0f);
        music_energy_ = ClampF(energy, 0.0f, 1.0f);
    } else {
        music_bass_pulse_ = 0.0f;
        music_vocal_energy_ = 0.0f;
        music_energy_ = 0.0f;
    }
}

void DeskbotEyes::OnTouch(int32_t x, int32_t y, bool pressed) {
    const float half = static_cast<float>(cfg_.screen_size_px) * 0.5f;
    const float nx = ClampF((static_cast<float>(x) - half) / (half * 0.85f), -1.0f, 1.0f);
    const float ny = ClampF((static_cast<float>(y) - half) / (half * 0.85f), -1.0f, 1.0f);

    if (pressed) {
        const bool is_forehead = (y < 145);
        const bool near_eye_y  = (y >= 165 && y <= 300);
        const bool near_left   = (std::abs(x - (cfg_.screen_size_px / 2 - 78)) < 55);
        const bool near_right  = (std::abs(x - (cfg_.screen_size_px / 2 + 78)) < 55);

        if (!touch_active_) {
            TriggerBlink();
            if (near_eye_y && (near_left || near_right)) {
                touch_wince_boost_ = 1.0f;
            } else if (is_forehead) {
                touch_happy_boost_ = 1.0f;
            }
        } else if (is_forehead && std::abs(x - last_touch_x_) > 2) {
            touch_happy_boost_ = ClampF(touch_happy_boost_ + 0.15f, 0.0f, 1.0f);
        }

        last_touch_x_ = x;
        touch_active_ = true;
        touch_react_timer_s_ = 0.8f;
        SetGazeTarget(nx, ny, true);
    } else {
        touch_active_ = false;
    }
}

void DeskbotEyes::SetBlinkCallback(BlinkCallback cb, void* user_data) {
    blink_cb_ = cb;
    blink_cb_user_data_ = user_data;
}

void DeskbotEyes::TriggerBlink(BlinkKind kind) {
    if (blink_phase_ < 0.0f) {
        active_blink_kind_ = kind;
        blink_phase_ = 0.0f;
        switch (kind) {
            case BlinkKind::kDoubleFirst:
                blink_duration_s_ = 0.16f;
                blink_max_close_ = 1.0f;
                double_blink_pending_ = true;
                break;
            case BlinkKind::kDoubleSecond:
                blink_duration_s_ = 0.16f;
                blink_max_close_ = 1.0f;
                break;
            case BlinkKind::kSlowSleepy:
                blink_duration_s_ = 0.34f;
                blink_max_close_ = 1.0f;
                break;
            case BlinkKind::kCuriousHalf:
                blink_duration_s_ = 0.24f;
                blink_max_close_ = 0.58f;
                break;
            case BlinkKind::kWinkLeft:
            case BlinkKind::kWinkRight:
                blink_duration_s_ = 0.24f;
                blink_max_close_ = 0.96f;
                break;
            case BlinkKind::kNormal:
            default:
                blink_duration_s_ = 0.19f;
                blink_max_close_ = 1.0f;
                break;
        }
        sdf_tick_accum_ms_ = 33U;
        if (blink_cb_ != nullptr && eye_theme_.blink_sound && kind != BlinkKind::kDoubleSecond) {
            blink_cb_(kind, blink_cb_user_data_);
        }
    }
}

void DeskbotEyes::SetKawaiiFaceEnabled(bool enabled) {
    cfg_.enable_kawaii_face = enabled;
    kawaii_cache_.valid = false;
}

void DeskbotEyes::SetMouthOverride(KawaiiMouthType mouth, bool active) {
    mouth_override_ = mouth;
    mouth_override_active_ = active;
    kawaii_cache_.valid = false;
}

uint32_t DeskbotEyes::NextRand() {
    rng_state_ = rng_state_ * 1664525U + 1013904223U;
    return rng_state_;
}

EyeSdfParams DeskbotEyes::BuildEyeSdfParams(float width_px,
                                            float height_px,
                                            float top_radius_px,
                                            float bot_radius_px,
                                            float upper_lid_ratio,
                                            float lower_lid_ratio,
                                            float brow_angle_deg,
                                            uint32_t eye_color_hex,
                                            bool is_right_eye,
                                            float cool_sheen_phase) const {
    EyeSdfParams p{};
    p.width_px = width_px;
    p.height_px = height_px;
    p.r_top_px = top_radius_px;
    p.r_bot_px = bot_radius_px;
    p.upper_lid = upper_lid_ratio;
    p.lower_lid = lower_lid_ratio;
    p.brow_angle_deg = brow_angle_deg;
    p.upper_fillet_px = current_pose_.upper_fillet_px;
    p.lower_fillet_px = current_pose_.lower_fillet_px;
    p.eye_color_hex = eye_color_hex;
    p.enable_inner_depth = cfg_.enable_inner_depth;

    const bool show_shock = (current_pose_.accent == EyeAccent::kShockPupil);
    const bool show_silly = (current_pose_.accent == EyeAccent::kSillyPupils);
    p.has_pupil = (show_shock || show_silly);
    if (p.has_pupil) {
        if (show_silly) {
            p.pupil_radius = is_right_eye ? 11.0f : 14.0f;
            p.pupil_ox = is_right_eye ? -10.0f : 12.0f;
            p.pupil_oy = is_right_eye ? -12.0f : 14.0f;
            p.pupil_color_hex = 0x101422U;
        } else {
            p.pupil_radius = (current_emotion_ == EmotionId::kShocked) ? 9.0f : 13.0f;
            p.pupil_ox = 0.0f;
            p.pupil_oy = 0.0f;
            p.pupil_color_hex = 0x0A101AU;
        }
    }

    p.cool_sheen = (current_pose_.accent == EyeAccent::kCoolBridge && cool_sheen_phase > -1.8f && upper_lid_ratio < 0.72f);
    p.sheen_phase = cool_sheen_phase;
    p.scanline_fx = eye_theme_.scanline_fx;
    return p;
}

void DeskbotEyes::ApplyEyePositionAndBlush(SingleEyeWidgets& eye,
                                           int32_t cx,
                                           int32_t cy,
                                           int32_t /*w*/,
                                           int32_t h,
                                           uint8_t blush_opa) {
    AppliedEyeCache& c = eye.cache;
    const bool force = !c.valid;

    const int32_t img_x = cx - kEyeBufW / 2;
    const int32_t img_y = cy - kEyeBufH / 2 + eye.vis_y0;
    if (force || img_x != c.img_x || img_y != c.img_y) {
        lv_obj_set_pos(eye.eye_img, img_x, img_y);
        c.img_x = img_x;
        c.img_y = img_y;
    }

    const int32_t blush_w = 56;
    const int32_t blush_h = 22;
    const int32_t blush_x = cx - blush_w / 2;
    const int32_t blush_y = cy + h / 2 + 16;
    if (force) {
        lv_obj_set_size(eye.blush, blush_w, blush_h);
    }
    if (force || blush_x != c.blush_x || blush_y != c.blush_y) {
        lv_obj_set_pos(eye.blush, blush_x, blush_y);
        c.blush_x = blush_x;
        c.blush_y = blush_y;
    }
    if (force || blush_opa != c.blush_opa) {
        const uint8_t soft_opa = cfg_.enable_kawaii_face ? static_cast<uint8_t>(blush_opa / 3U) : blush_opa;
        lv_obj_set_style_bg_opa(eye.blush, soft_opa, 0);
        c.blush_opa = blush_opa;
    }

    c.valid = true;
}

void DeskbotEyes::Tick(uint32_t dt_ms) {
    if (!initialized_) {
        return;
    }

    const float dt_s = ClampF(static_cast<float>(dt_ms) * 0.001f, 0.001f, 0.050f);
    anim_time_s_ += dt_s;

    smooth_audio_rms_ = ExpSmooth(smooth_audio_rms_, audio_rms_, 18.0f, dt_s);

    if (!touch_active_ && touch_react_timer_s_ > 0.0f) {
        touch_react_timer_s_ -= dt_s;
        if (touch_react_timer_s_ <= 0.0f) {
            ClearGazeOverride();
        }
    }
    touch_happy_boost_ = ExpSmooth(touch_happy_boost_, touch_active_ ? touch_happy_boost_ : 0.0f, 4.5f, dt_s);
    touch_wince_boost_ = ExpSmooth(touch_wince_boost_, 0.0f, 7.0f, dt_s);

    // Natural randomized auto-blink with 5 EMO blink styles
    if (cfg_.enable_auto_blink && current_emotion_ != EmotionId::kSleepy) {
        if (blink_phase_ >= 0.0f) {
            blink_phase_ += dt_s / std::max(0.08f, blink_duration_s_);
            if (blink_phase_ >= 1.0f) {
                blink_phase_ = -1.0f;
                if (double_blink_pending_) {
                    double_blink_pending_ = false;
                    active_blink_kind_ = BlinkKind::kDoubleSecond;
                    blink_timer_s_ = 0.11f;
                } else {
                    const float r01 = static_cast<float>(NextRand() & 0xFFFFU) / 65535.0f;
                    blink_timer_s_ = 2.4f + r01 * 3.8f;
                    active_blink_kind_ = BlinkKind::kNormal;
                }
            }
        } else {
            blink_timer_s_ -= dt_s;
            if (blink_timer_s_ <= 0.0f) {
                if (active_blink_kind_ == BlinkKind::kDoubleSecond) {
                    TriggerBlink(BlinkKind::kDoubleSecond);
                } else {
                    const uint32_t roll = NextRand() % 100U;
                    if (roll < 16U) {
                        TriggerBlink(BlinkKind::kDoubleFirst);
                    } else if (roll < 26U) {
                        TriggerBlink(BlinkKind::kSlowSleepy);
                    } else if (roll < 32U) {
                        TriggerBlink(BlinkKind::kCuriousHalf);
                    } else {
                        TriggerBlink(BlinkKind::kNormal);
                    }
                }
            }
        }
    } else {
        blink_phase_ = -1.0f;
        double_blink_pending_ = false;
    }

    // Organic idle micro-saccades
    if (cfg_.enable_idle_saccade && !gaze_override_) {
        saccade_timer_s_ -= dt_s;
        if (saccade_timer_s_ <= 0.0f) {
            const float rx = (static_cast<float>(NextRand() & 0xFFFFU) / 32767.5f) - 1.0f;
            const float ry = (static_cast<float>(NextRand() & 0xFFFFU) / 32767.5f) - 1.0f;
            idle_gaze_x_ = rx * 0.32f;
            idle_gaze_y_ = ry * 0.20f;
            const float rt = static_cast<float>(NextRand() & 0xFFFFU) / 65535.0f;
            saccade_timer_s_ = 1.4f + rt * 2.8f;
        }
    }

    // 2nd-order implicit spring-damper integration
    constexpr float kGeomOmega  = 13.5f;
    constexpr float kGeomZeta   = 0.84f;
    constexpr float kLidOmega   = 15.0f;
    constexpr float kLidZeta    = 0.88f;
    constexpr float kBrowOmega  = 14.0f;
    constexpr float kBrowZeta   = 0.86f;
    constexpr float kGazeOmega  = 15.5f;
    constexpr float kGazeZeta   = 0.90f;
    constexpr float kBlushOmega = 9.0f;
    constexpr float kBlushZeta  = 0.95f;

    current_pose_.left_width_px    = std::max(20.0f, sp_left_w_.Step(target_pose_.left_width_px, kGeomOmega, kGeomZeta, dt_s));
    current_pose_.left_height_px   = std::max(20.0f, sp_left_h_.Step(target_pose_.left_height_px, kGeomOmega, kGeomZeta, dt_s));
    current_pose_.right_width_px   = std::max(20.0f, sp_right_w_.Step(target_pose_.right_width_px, kGeomOmega, kGeomZeta, dt_s));
    current_pose_.right_height_px  = std::max(20.0f, sp_right_h_.Step(target_pose_.right_height_px, kGeomOmega, kGeomZeta, dt_s));
    current_pose_.corner_radius_px = std::max(4.0f, sp_radius_.Step(target_pose_.corner_radius_px, kGeomOmega, kGeomZeta, dt_s));
    const float target_bot_r = (target_pose_.bottom_radius_px >= 0.0f) ? target_pose_.bottom_radius_px : target_pose_.corner_radius_px;
    current_pose_.bottom_radius_px = std::max(4.0f, sp_bot_radius_.Step(target_bot_r, kGeomOmega, kGeomZeta, dt_s));
    current_pose_.eye_spacing_px   = std::max(46.0f, sp_spacing_.Step(target_pose_.eye_spacing_px, kGeomOmega, kGeomZeta, dt_s));

    current_pose_.left_upper_lid   = ClampF(sp_left_upper_.Step(target_pose_.left_upper_lid, kLidOmega, kLidZeta, dt_s), 0.0f, 1.0f);
    current_pose_.right_upper_lid  = ClampF(sp_right_upper_.Step(target_pose_.right_upper_lid, kLidOmega, kLidZeta, dt_s), 0.0f, 1.0f);
    current_pose_.left_lower_lid   = ClampF(sp_left_lower_.Step(target_pose_.left_lower_lid, kLidOmega, kLidZeta, dt_s), 0.0f, 1.0f);
    current_pose_.right_lower_lid  = ClampF(sp_right_lower_.Step(target_pose_.right_lower_lid, kLidOmega, kLidZeta, dt_s), 0.0f, 1.0f);

    current_pose_.left_brow_angle  = ClampF(sp_left_brow_.Step(target_pose_.left_brow_angle, kBrowOmega, kBrowZeta, dt_s), -45.0f, 45.0f);
    current_pose_.right_brow_angle = ClampF(sp_right_brow_.Step(target_pose_.right_brow_angle, kBrowOmega, kBrowZeta, dt_s), -45.0f, 45.0f);
    current_pose_.cheek_blush_alpha = ClampF(sp_blush_.Step(target_pose_.cheek_blush_alpha, kBlushOmega, kBlushZeta, dt_s), 0.0f, 1.0f);

    // Smooth RGB in float space
    float tr = 0.0f, tg = 0.0f, tb = 0.0f;
    UnpackRgb(target_pose_.eye_color_hex, tr, tg, tb);
    cur_color_r_ = ExpSmooth(cur_color_r_, tr, 9.0f, dt_s);
    cur_color_g_ = ExpSmooth(cur_color_g_, tg, 9.0f, dt_s);
    cur_color_b_ = ExpSmooth(cur_color_b_, tb, 9.0f, dt_s);
    current_pose_.eye_color_hex = PackRgb(cur_color_r_, cur_color_g_, cur_color_b_);

    const bool has_pose_gaze = (std::fabs(target_pose_.gaze_x) > 0.10f || std::fabs(target_pose_.gaze_y) > 0.10f);
    const float idle_scale = has_pose_gaze ? 0.35f : 1.0f;
    const float micro_drift_x = (!gaze_override_ && cfg_.enable_idle_saccade) ? (std::sin(anim_time_s_ * 0.70f) * 0.025f) : 0.0f;
    const float micro_drift_y = (!gaze_override_ && cfg_.enable_idle_saccade) ? (std::cos(anim_time_s_ * 0.55f) * 0.018f) : 0.0f;

    const float desired_gaze_x = gaze_override_
                                     ? override_gaze_x_
                                     : (target_pose_.gaze_x + idle_gaze_x_ * idle_scale + micro_drift_x);
    const float desired_gaze_y = gaze_override_
                                     ? override_gaze_y_
                                     : (target_pose_.gaze_y + idle_gaze_y_ * idle_scale + micro_drift_y);
    current_pose_.gaze_x = ClampF(sp_gaze_x_.Step(ClampF(desired_gaze_x, -1.0f, 1.0f), kGazeOmega, kGazeZeta, dt_s), -1.0f, 1.0f);
    current_pose_.gaze_y = ClampF(sp_gaze_y_.Step(ClampF(desired_gaze_y, -1.0f, 1.0f), kGazeOmega, kGazeZeta, dt_s), -1.0f, 1.0f);

    // Asymmetric blink curve: snappy close (0..0.35), smooth cubic ease-out open (0.35..1.0)
    float blink_close = 0.0f;
    if (blink_phase_ >= 0.0f) {
        if (blink_phase_ <= 0.35f) {
            const float u = blink_phase_ / 0.35f;
            blink_close = u * u * blink_max_close_;
        } else {
            const float v = (blink_phase_ - 0.35f) / 0.65f;
            const float inv = 1.0f - ClampF(v, 0.0f, 1.0f);
            blink_close = inv * inv * inv * blink_max_close_;
        }
    }
    const float blink_close_left =
        (active_blink_kind_ == BlinkKind::kWinkRight) ? 0.0f : blink_close;
    const float blink_close_right =
        (active_blink_kind_ == BlinkKind::kWinkLeft) ? 0.0f : blink_close;

    // Subtle organic breathing + EMO kinetic bounce (laughing/angry shiver)
    float extra_y = std::sin(anim_time_s_ * 1.8f) * 2.6f + blink_close * 2.5f;
    float extra_x = 0.0f;
    if (current_emotion_ == EmotionId::kLaughing) {
#ifdef ESP_PLATFORM
        extra_y += std::sin(anim_time_s_ * 12.0f) * 3.5f;
#else
        extra_y += std::sin(anim_time_s_ * 14.0f) * 4.5f;
#endif
    } else if (current_emotion_ == EmotionId::kAngry || current_emotion_ == EmotionId::kShocked) {
        extra_x += std::sin(anim_time_s_ * 34.0f) * 2.5f;
    }

    const bool music_idle_active = (music_reactive_active_ && device_state_ == DeviceUiState::kIdle);
    if (music_idle_active) {
#ifdef ESP_PLATFORM
        // Elastic vertical beat-bounce without per-frame software SDF re-rasterization
        extra_y -= music_bass_pulse_ * 7.5f;
#else
        extra_y -= music_bass_pulse_ * 5.0f;
#endif
    }

#ifdef ESP_PLATFORM
    const float audio_scale_w = (device_state_ == DeviceUiState::kSpeaking || device_state_ == DeviceUiState::kListening)
                                    ? (1.0f + smooth_audio_rms_ * 0.14f)
                                    : 1.0f;
    const float audio_scale_h = audio_scale_w;
#else
    const float audio_scale_w = (device_state_ == DeviceUiState::kSpeaking || device_state_ == DeviceUiState::kListening)
                                    ? (1.0f + smooth_audio_rms_ * 0.14f)
                                    : (music_idle_active ? (1.0f + music_bass_pulse_ * 0.05f) : 1.0f);
    const float audio_scale_h = (device_state_ == DeviceUiState::kSpeaking || device_state_ == DeviceUiState::kListening)
                                    ? (1.0f + smooth_audio_rms_ * 0.14f)
                                    : (music_idle_active ? (1.0f + music_bass_pulse_ * 0.09f) : 1.0f);
#endif
    const float heart_pulse = (current_pose_.accent == EyeAccent::kHearts)
                                  ? (1.0f + 0.035f * std::sin(anim_time_s_ * 5.2f))
                                  : 1.0f;

    // Velocity-driven squash-and-stretch + 2.5D gaze perspective depth
#ifdef ESP_PLATFORM
    // Keep W/H constant during gaze/dance swings on ESP32-S3 so lv_obj_set_pos moves eyes without SDF re-raster
    const float stretch_x = 0.0f;
    const float stretch_y = 0.0f;
#else
    const float stretch_x = ClampF(std::fabs(sp_gaze_x_.vel) * 0.018f - std::fabs(sp_gaze_y_.vel) * 0.012f, -0.06f, 0.07f);
    const float stretch_y = ClampF(std::fabs(sp_gaze_y_.vel) * 0.018f - std::fabs(sp_gaze_x_.vel) * 0.012f, -0.06f, 0.07f);
#endif
    const float blink_w_scale = 1.0f + blink_close * 0.045f;
#ifdef ESP_PLATFORM
    // Preserve L/R horizontal mirror symmetry so RenderEyeSdfRgb565 runs once instead of twice on ESP32-S3.
    const float left_persp = 1.0f;
    const float right_persp = 1.0f;
#else
    const float left_persp = 1.0f - current_pose_.gaze_x * 0.045f;
    const float right_persp = 1.0f + current_pose_.gaze_x * 0.045f;
#endif

    const float left_w  = std::min<float>(current_pose_.left_width_px * audio_scale_w * heart_pulse * blink_w_scale * (1.0f + stretch_x) * left_persp, static_cast<float>(kEyeBufW - 4));
    const float left_h  = std::min<float>(current_pose_.left_height_px * audio_scale_h * heart_pulse * (1.0f + stretch_y) * left_persp, static_cast<float>(kEyeBufH - 4));
    const float right_w = std::min<float>(current_pose_.right_width_px * audio_scale_w * heart_pulse * blink_w_scale * (1.0f + stretch_x) * right_persp, static_cast<float>(kEyeBufW - 4));
    const float right_h = std::min<float>(current_pose_.right_height_px * audio_scale_h * heart_pulse * (1.0f + stretch_y) * right_persp, static_cast<float>(kEyeBufH - 4));

    const float half = static_cast<float>(cfg_.screen_size_px) * 0.5f;
    const float gaze_px_x = current_pose_.gaze_x * 34.0f;
    const float gaze_px_y = current_pose_.gaze_y * 26.0f;

    float offset_x = gaze_px_x + extra_x;
    float offset_y = -6.0f + gaze_px_y + extra_y;

    // Keep outermost eye bounding corners strictly inside circular safe_radius_px
    const float max_hw = 0.5f * std::max(left_w, right_w);
    const float max_hh = 0.5f * std::max(left_h, right_h);
    const float outer_x = current_pose_.eye_spacing_px + std::fabs(offset_x) + max_hw;
    const float outer_y = std::fabs(offset_y) + max_hh;
    const float safe_r = static_cast<float>(cfg_.safe_radius_px);
    if (std::sqrt(outer_x * outer_x + outer_y * outer_y) > safe_r) {
        const float max_ox = std::max(0.0f, std::sqrt(std::max(0.0f, safe_r * safe_r - outer_y * outer_y)) - current_pose_.eye_spacing_px - max_hw);
        if (std::fabs(offset_x) > max_ox) {
            offset_x = (offset_x >= 0.0f) ? max_ox : -max_ox;
        }
        const float clamped_ox = current_pose_.eye_spacing_px + std::fabs(offset_x) + max_hw;
        const float max_oy = std::max(0.0f, std::sqrt(std::max(0.0f, safe_r * safe_r - clamped_ox * clamped_ox)) - max_hh);
        if (std::fabs(offset_y) > max_oy) {
            offset_y = (offset_y >= 0.0f) ? max_oy : -max_oy;
        }
    }

    const float left_cx_f  = half - current_pose_.eye_spacing_px + offset_x;
    const float right_cx_f = half + current_pose_.eye_spacing_px + offset_x;
    const float eye_cy_f   = half + offset_y;

    const float eff_left_upper  = ClampF(std::max({current_pose_.left_upper_lid, blink_close_left, touch_wince_boost_ * 0.72f}), 0.0f, 1.0f);
    const float eff_right_upper = ClampF(std::max({current_pose_.right_upper_lid, blink_close_right, touch_wince_boost_ * 0.72f}), 0.0f, 1.0f);
    const float eff_left_lower  = ClampF(current_pose_.left_lower_lid + touch_happy_boost_ * 0.45f, 0.0f, 0.85f);
    const float eff_right_lower = ClampF(current_pose_.right_lower_lid + touch_happy_boost_ * 0.45f, 0.0f, 0.85f);

    const float eff_left_brow  = current_pose_.left_brow_angle + touch_wince_boost_ * 14.0f;
    const float eff_right_brow = current_pose_.right_brow_angle - touch_wince_boost_ * 14.0f;

    // Periodic diagonal specular sheen sweep for EMO Cool sunglasses (0.9s sweep every 2.8s)
    float sheen_phase = -2.0f;
    if (current_pose_.accent == EyeAccent::kCoolBridge) {
        const float cycle = std::fmod(anim_time_s_, 2.8f);
        if (cycle < 0.90f) {
            sheen_phase = -1.6f + (cycle / 0.90f) * 3.2f;
        }
    }

    const float sheen_phase_r = (sheen_phase > -1.8f) ? (sheen_phase - 0.18f) : -2.0f;

#ifdef ESP_PLATFORM
    sdf_tick_accum_ms_ += dt_ms;
    const bool run_sdf_tick = (!left_eye_.sdf_valid || !right_eye_.sdf_valid ||
                               blink_phase_ >= 0.0f || sdf_tick_accum_ms_ >= 30U);
    if (run_sdf_tick) {
        sdf_tick_accum_ms_ = 0;
#else
    {
#endif
        const EyeSdfParams left_sdf = BuildEyeSdfParams(
            left_w, left_h, current_pose_.corner_radius_px, current_pose_.bottom_radius_px,
            eff_left_upper, eff_left_lower, eff_left_brow,
            current_pose_.eye_color_hex, false, sheen_phase);

        const EyeSdfParams right_sdf = BuildEyeSdfParams(
            right_w, right_h, current_pose_.corner_radius_px, current_pose_.bottom_radius_px,
            eff_right_upper, eff_right_lower, eff_right_brow,
            current_pose_.eye_color_hex, true, sheen_phase_r);

        auto apply_eye_crop = [](SingleEyeWidgets& eye, int32_t vis_y0, int32_t vis_h) {
            eye.vis_y0 = vis_y0;
            eye.vis_h = vis_h;
            eye.img_dsc.header.h = static_cast<uint32_t>(vis_h);
            eye.img_dsc.data_size = static_cast<uint32_t>(kEyeBufW * vis_h * static_cast<int32_t>(sizeof(uint16_t)));
            eye.img_dsc.data = reinterpret_cast<const uint8_t*>(eye.pixels + vis_y0 * kEyeBufW);
            lv_obj_set_size(eye.eye_img, kEyeBufW, vis_h);
            lv_image_set_src(eye.eye_img, &eye.img_dsc);
            lv_obj_invalidate(eye.eye_img);
        };

        const bool mirror_fast = AreEyeSdfParamsHorizontalMirror(left_sdf, right_sdf);
        bool left_redrawn = false;
        if (!left_eye_.sdf_valid || !AreEyeSdfParamsNearEqual(left_sdf, left_eye_.last_sdf)) {
            int32_t vis_y0 = 0;
            int32_t vis_h = kEyeBufH;
            RenderEyeSdfRgb565(left_sdf, left_eye_.pixels, &vis_y0, &vis_h);
            left_eye_.last_sdf = left_sdf;
            left_eye_.sdf_valid = true;
            apply_eye_crop(left_eye_, vis_y0, vis_h);
            left_redrawn = true;
        }

        if (mirror_fast) {
            if (left_redrawn || !right_eye_.sdf_valid || !AreEyeSdfParamsNearEqual(right_sdf, right_eye_.last_sdf)) {
                MirrorEyeRgb565HorizontalRows(left_eye_.pixels, right_eye_.pixels, left_eye_.vis_y0, left_eye_.vis_h);
                right_eye_.last_sdf = right_sdf;
                right_eye_.sdf_valid = true;
                apply_eye_crop(right_eye_, left_eye_.vis_y0, left_eye_.vis_h);
            }
        } else if (!right_eye_.sdf_valid || !AreEyeSdfParamsNearEqual(right_sdf, right_eye_.last_sdf)) {
            int32_t vis_y0 = 0;
            int32_t vis_h = kEyeBufH;
            RenderEyeSdfRgb565(right_sdf, right_eye_.pixels, &vis_y0, &vis_h);
            right_eye_.last_sdf = right_sdf;
            right_eye_.sdf_valid = true;
            apply_eye_crop(right_eye_, vis_y0, vis_h);
        }
    }

    const uint8_t blush_opa = static_cast<uint8_t>(
        ClampF(current_pose_.cheek_blush_alpha + touch_happy_boost_ * 0.45f, 0.0f, 1.0f) * 190.0f);

    const int32_t lcx_i = static_cast<int32_t>(std::lround(left_cx_f));
    const int32_t rcx_i = static_cast<int32_t>(std::lround(right_cx_f));
    const int32_t ecy_i = static_cast<int32_t>(std::lround(eye_cy_f));
    const int32_t lw_i  = static_cast<int32_t>(std::lround(left_w));
    const int32_t lh_i  = static_cast<int32_t>(std::lround(left_h));
    const int32_t rw_i  = static_cast<int32_t>(std::lround(right_w));
    const int32_t rh_i  = static_cast<int32_t>(std::lround(right_h));

    ApplyEyePositionAndBlush(left_eye_, lcx_i, ecy_i, lw_i, lh_i, blush_opa);
    ApplyEyePositionAndBlush(right_eye_, rcx_i, ecy_i, rw_i, rh_i, blush_opa);

    UpdateKawaiiFace(lcx_i, rcx_i, ecy_i, current_pose_.eye_color_hex, blush_opa);
    UpdateAccents(lcx_i, rcx_i, ecy_i, dt_s);
}

void DeskbotEyes::UpdateAccents(int32_t left_cx, int32_t right_cx, int32_t eye_cy, float /*dt_s*/) {
    const EyeAccent acc = current_pose_.accent;
    auto& ac = accent_cache_;
    const bool force = !ac.valid;

    // 1. Crying teardrops
    const bool show_tears = (acc == EyeAccent::kTears);
    if (force || show_tears != ac.tears_vis) {
        SetObjVisible(left_eye_.tear, show_tears);
        SetObjVisible(right_eye_.tear, show_tears);
        ac.tears_vis = show_tears;
    }
    if (show_tears) {
        const float t1 = std::fmod(anim_time_s_ * 0.85f, 1.0f);
        const float t2 = std::fmod(anim_time_s_ * 0.85f + 0.5f, 1.0f);
        lv_obj_set_pos(left_eye_.tear, left_cx - 28, eye_cy + 44 + static_cast<int32_t>(t1 * 62.0f));
        lv_obj_set_style_bg_opa(left_eye_.tear, static_cast<lv_opa_t>((1.0f - t1) * 230.0f), 0);
        lv_obj_set_pos(right_eye_.tear, right_cx + 14, eye_cy + 44 + static_cast<int32_t>(t2 * 62.0f));
        lv_obj_set_style_bg_opa(right_eye_.tear, static_cast<lv_opa_t>((1.0f - t2) * 230.0f), 0);
    }

    // 2. Twinkling 4-point sparkles
    const bool show_sparkles = (acc == EyeAccent::kSparkles || acc == EyeAccent::kHearts);
    if (force || show_sparkles != ac.sparkles_vis) {
        SetObjVisible(left_eye_.sparkle_h, show_sparkles);
        SetObjVisible(left_eye_.sparkle_v, show_sparkles);
        SetObjVisible(right_eye_.sparkle_h, show_sparkles);
        SetObjVisible(right_eye_.sparkle_v, show_sparkles);
        ac.sparkles_vis = show_sparkles;
    }
    if (show_sparkles) {
        const uint32_t sp_hex = (acc == EyeAccent::kHearts) ? 0xFF8CC8U : 0xFFF6A8U;
        if (force || sp_hex != ac.sparkle_color_hex) {
            const lv_color_t sp_color = lv_color_hex(sp_hex);
            lv_obj_set_style_bg_color(left_eye_.sparkle_h, sp_color, 0);
            lv_obj_set_style_bg_color(left_eye_.sparkle_v, sp_color, 0);
            lv_obj_set_style_bg_color(right_eye_.sparkle_h, sp_color, 0);
            lv_obj_set_style_bg_color(right_eye_.sparkle_v, sp_color, 0);
            ac.sparkle_color_hex = sp_hex;
        }

        const float s1 = 0.5f + 0.5f * std::sin(anim_time_s_ * 6.0f);
        const float s2 = 0.5f + 0.5f * std::sin(anim_time_s_ * 6.0f + 1.8f);
        const int32_t len1 = (10 + static_cast<int32_t>(s1 * 14.0f)) & ~1;
        const int32_t len2 = (10 + static_cast<int32_t>(s2 * 14.0f)) & ~1;

        const int32_t lx = left_cx - 60;
        const int32_t ly = eye_cy - 68;
        if (force || lx != ac.sp_lx || ly != ac.sp_ly || len1 != ac.sp_len1) {
            lv_obj_set_size(left_eye_.sparkle_h, len1, 4);
            lv_obj_set_pos(left_eye_.sparkle_h, lx - len1 / 2, ly - 2);
            lv_obj_set_size(left_eye_.sparkle_v, 4, len1);
            lv_obj_set_pos(left_eye_.sparkle_v, lx - 2, ly - len1 / 2);
            ac.sp_lx = lx;
            ac.sp_ly = ly;
            ac.sp_len1 = len1;
        }

        const int32_t rx = right_cx + 60;
        const int32_t ry = eye_cy - 64;
        if (force || rx != ac.sp_rx || ry != ac.sp_ry || len2 != ac.sp_len2) {
            lv_obj_set_size(right_eye_.sparkle_h, len2, 4);
            lv_obj_set_pos(right_eye_.sparkle_h, rx - len2 / 2, ry - 2);
            lv_obj_set_size(right_eye_.sparkle_v, 4, len2);
            lv_obj_set_pos(right_eye_.sparkle_v, rx - 2, ry - len2 / 2);
            ac.sp_rx = rx;
            ac.sp_ry = ry;
            ac.sp_len2 = len2;
        }
    }

    // 3. Cool sunglasses visor bridge connecting inner lens rims across center gap
    const bool show_bridge = (acc == EyeAccent::kCoolBridge);
    if (force || show_bridge != ac.bridge_vis) {
        SetObjVisible(cool_bridge_, show_bridge);
        ac.bridge_vis = show_bridge;
    }
    if (show_bridge) {
        const int32_t left_inner  = left_cx + static_cast<int32_t>(std::lround(current_pose_.left_width_px * 0.5f)) - 6;
        const int32_t right_inner = right_cx - static_cast<int32_t>(std::lround(current_pose_.right_width_px * 0.5f)) + 6;
        const int32_t bx = left_inner;
        const int32_t bw = std::max<int32_t>(14, right_inner - left_inner);
        const int32_t by = eye_cy - 20;
        if (force || bw != ac.bridge_w) {
            lv_obj_set_size(cool_bridge_, bw, 12);
            ac.bridge_w = bw;
        }
        if (force || bx != ac.bridge_x || by != ac.bridge_y) {
            lv_obj_set_pos(cool_bridge_, bx, by);
            ac.bridge_x = bx;
            ac.bridge_y = by;
        }
    }

    // 4. Embarrassed sweat drop
    const bool show_sweat = (acc == EyeAccent::kSweatDrop);
    if (force || show_sweat != ac.sweat_vis) {
        SetObjVisible(sweat_drop_, show_sweat);
        ac.sweat_vis = show_sweat;
    }
    if (show_sweat) {
        const float drop_t = std::fmod(anim_time_s_ * 0.55f, 1.0f);
        lv_obj_set_pos(sweat_drop_, right_cx + 58, eye_cy - 66 + static_cast<int32_t>(drop_t * 36.0f));
        lv_obj_set_style_bg_opa(sweat_drop_, static_cast<lv_opa_t>((1.0f - drop_t * 0.5f) * 210.0f), 0);
    }

    // 5. Sleepy floating Zzz
    const bool show_zzz = (acc == EyeAccent::kSleepZzz);
    if (force || show_zzz != ac.zzz_vis) {
        SetObjVisible(sleep_zzz_, show_zzz);
        ac.zzz_vis = show_zzz;
    }
    if (show_zzz) {
        const float zt = std::fmod(anim_time_s_ * 0.45f, 1.0f);
        lv_obj_set_pos(sleep_zzz_, right_cx + 34 + static_cast<int32_t>(std::sin(zt * kPi * 2.0f) * 6.0f),
                       eye_cy - 68 - static_cast<int32_t>(zt * 34.0f));
        lv_obj_set_style_text_opa(sleep_zzz_, static_cast<lv_opa_t>((1.0f - zt) * 235.0f), 0);
    }

    ac.valid = true;
}

KawaiiMouthType DeskbotEyes::DefaultMouthForEmotion(EmotionId emotion) const {
    switch (emotion) {
        case EmotionId::kHappy:
        case EmotionId::kLoving:
        case EmotionId::kWinking:
        case EmotionId::kFunny:
            return KawaiiMouthType::kCatW;
        case EmotionId::kLaughing:
        case EmotionId::kDelicious:
            return KawaiiMouthType::kOpenLaugh;
        case EmotionId::kConfident:
        case EmotionId::kRelaxed:
            return KawaiiMouthType::kSmileArc;
        case EmotionId::kKissy:
            return KawaiiMouthType::kKissy;
        case EmotionId::kSurprised:
        case EmotionId::kShocked:
            return KawaiiMouthType::kSurprisedO;
        case EmotionId::kEmbarrassed:
        case EmotionId::kConfused:
        case EmotionId::kSilly:
            return KawaiiMouthType::kWavySquiggle;
        case EmotionId::kSad:
        case EmotionId::kCrying:
            return KawaiiMouthType::kSadFrown;
        case EmotionId::kNeutral:
        case EmotionId::kAngry:
        case EmotionId::kThinking:
        case EmotionId::kCool:
        case EmotionId::kSleepy:
        case EmotionId::kCount:
        default:
            return KawaiiMouthType::kNone;
    }
}

void DeskbotEyes::UpdateKawaiiFace(int32_t left_cx, int32_t right_cx, int32_t eye_cy,
                                   uint32_t eye_color_hex, uint8_t blush_opa) {
    const KawaiiMouthType mtype = cfg_.enable_kawaii_face
                                      ? (mouth_override_active_ ? mouth_override_ : DefaultMouthForEmotion(current_emotion_))
                                      : KawaiiMouthType::kNone;
    int32_t speak_drop = 0;
    if (cfg_.enable_kawaii_face) {
        if (device_state_ == DeviceUiState::kSpeaking) {
            speak_drop = static_cast<int32_t>(std::lround(smooth_audio_rms_ * 8.0f));
        } else if (music_reactive_active_ && device_state_ == DeviceUiState::kIdle) {
            speak_drop = static_cast<int32_t>(std::lround(music_vocal_energy_ * 6.0f));
        }
    }
    const uint8_t q_blush = (cfg_.enable_kawaii_face && blush_opa > 12U)
                                ? static_cast<uint8_t>(blush_opa & ~3U)
                                : 0U;

    if (kawaii_cache_.valid &&
        kawaii_cache_.enabled == cfg_.enable_kawaii_face &&
        kawaii_cache_.mtype == mtype &&
        kawaii_cache_.left_cx == left_cx &&
        kawaii_cache_.right_cx == right_cx &&
        kawaii_cache_.eye_cy == eye_cy &&
        kawaii_cache_.speak_drop == speak_drop &&
        kawaii_cache_.eye_color_hex == eye_color_hex &&
        kawaii_cache_.blush_opa == q_blush) {
        return;
    }

    const bool prev_valid = kawaii_cache_.valid;
    const bool shape_dirty = (!prev_valid ||
                              kawaii_cache_.cached_mouth_shape != mtype ||
                              kawaii_cache_.cached_mouth_speak_drop != speak_drop);

    kawaii_cache_.valid = true;
    kawaii_cache_.enabled = cfg_.enable_kawaii_face;
    kawaii_cache_.mtype = mtype;
    kawaii_cache_.left_cx = left_cx;
    kawaii_cache_.right_cx = right_cx;
    kawaii_cache_.eye_cy = eye_cy;
    kawaii_cache_.speak_drop = speak_drop;
    kawaii_cache_.eye_color_hex = eye_color_hex;
    kawaii_cache_.blush_opa = q_blush;

    if (!cfg_.enable_kawaii_face) {
        SetObjVisible(mouth_line_, false);
        SetObjVisible(mouth_ring_, false);
        SetObjVisible(mouth_tongue_, false);
        SetObjVisible(mouth_top_mask_, false);
        for (size_t i = 0; i < 3; ++i) {
            SetObjVisible(left_blush_lines_[i], false);
            SetObjVisible(right_blush_lines_[i], false);
        }
        return;
    }

    const int32_t mx_i = (left_cx + right_cx) / 2;
    const int32_t my_i = eye_cy + 72 + speak_drop / 2;
    const lv_color_t mcol = lv_color_hex(eye_color_hex);

    if (mtype == KawaiiMouthType::kOpenLaugh) {
        // Rounded D-shaped open smile with enclosed tongue (no clip_corner layer!) and local ~44x10 upper lip
        const int32_t mw = 38;
        const int32_t mh = 28 + speak_drop;
        const int32_t rx = mx_i - mw / 2;
        const int32_t ry = my_i - mh / 3;
        const int32_t mask_h = mh / 3 + 3;

        SetObjVisible(mouth_ring_, true);
        lv_obj_set_size(mouth_ring_, mw, mh);
        lv_obj_set_pos(mouth_ring_, rx, ry);
        lv_obj_set_style_bg_color(mouth_ring_, lv_color_hex(0xB82D5EU), 0);
        lv_obj_set_style_bg_opa(mouth_ring_, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(mouth_ring_, 3, 0);
        lv_obj_set_style_border_color(mouth_ring_, mcol, 0);
        lv_obj_set_style_radius(mouth_ring_, LV_RADIUS_CIRCLE, 0);

        SetObjVisible(mouth_tongue_, true);
        lv_obj_set_size(mouth_tongue_, 20, 10);
        lv_obj_set_pos(mouth_tongue_, (mw - 20) / 2, mh - 14);

        SetObjVisible(mouth_top_mask_, true);
        lv_obj_set_size(mouth_top_mask_, mw + 6, mask_h);
        lv_obj_set_pos(mouth_top_mask_, rx - 3, ry - 2);

        SetObjVisible(mouth_line_, true);
        lv_obj_set_style_line_color(mouth_line_, mcol, 0);
        lv_obj_set_pos(mouth_line_, mx_i - 22, ry + mask_h - 9);
        if (shape_dirty) {
#ifdef ESP_PLATFORM
            constexpr uint32_t kLipSteps = 6;
#else
            constexpr uint32_t kLipSteps = 8;
#endif
            constexpr float kLx = 22.0f;
            constexpr float kLy = 6.0f;
            for (uint32_t i = 0; i <= kLipSteps; ++i) {
                const float t = static_cast<float>(i) / static_cast<float>(kLipSteps);
                mouth_pts_[i] = EvalCubicBezier(t,
                                                kLx - 19.0f, kLy - 1.5f,
                                                kLx - 8.0f,  kLy + 1.5f,
                                                kLx + 8.0f,  kLy + 1.5f,
                                                kLx + 19.0f, kLy - 1.5f);
            }
            lv_line_set_points(mouth_line_, mouth_pts_, kLipSteps + 1U);
            kawaii_cache_.cached_mouth_shape = mtype;
            kawaii_cache_.cached_mouth_speak_drop = speak_drop;
        }
    } else if (mtype == KawaiiMouthType::kSurprisedO) {
        SetObjVisible(mouth_line_, false);
        SetObjVisible(mouth_tongue_, false);
        SetObjVisible(mouth_top_mask_, false);
        SetObjVisible(mouth_ring_, true);

        const int32_t dw = 18 + speak_drop / 2;
        const int32_t dh = 22 + speak_drop;
        lv_obj_set_size(mouth_ring_, dw, dh);
        lv_obj_set_pos(mouth_ring_, mx_i - dw / 2, my_i - dh / 2);
        lv_obj_set_style_bg_opa(mouth_ring_, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(mouth_ring_, 4, 0);
        lv_obj_set_style_border_color(mouth_ring_, mcol, 0);
        lv_obj_set_style_radius(mouth_ring_, LV_RADIUS_CIRCLE, 0);
    } else if (mtype != KawaiiMouthType::kNone) {
        SetObjVisible(mouth_ring_, false);
        SetObjVisible(mouth_tongue_, false);
        SetObjVisible(mouth_top_mask_, false);
        SetObjVisible(mouth_line_, true);
        lv_obj_set_style_line_color(mouth_line_, mcol, 0);

        // Local 56x28 bounding box centered at (28, 14) -> strictly avoids 100k-px full-screen lv_line bbox!
        lv_obj_set_pos(mouth_line_, mx_i - 28, my_i - 14);
        if (shape_dirty) {
            constexpr float kCx = 28.0f;
            constexpr float kCy = 14.0f;
            uint32_t pt_count = 0;
#ifdef ESP_PLATFORM
            constexpr uint32_t kHalfLobe = 6;
            constexpr uint32_t kArcSegs  = 10;
            constexpr uint32_t kKissLobe = 5;
#else
            constexpr uint32_t kHalfLobe = 10;
            constexpr uint32_t kArcSegs  = 14;
            constexpr uint32_t kKissLobe = 8;
#endif
            switch (mtype) {
                case KawaiiMouthType::kCatW: {
                    for (uint32_t i = 0; i <= kHalfLobe; ++i) {
                        const float t = static_cast<float>(i) / static_cast<float>(kHalfLobe);
                        mouth_pts_[i] = EvalCubicBezier(t,
                                                        kCx - 23.0f, kCy - 3.5f,
                                                        kCx - 19.0f, kCy + 8.5f,
                                                        kCx - 4.0f,  kCy + 8.5f,
                                                        kCx,         kCy - 1.5f);
                    }
                    for (uint32_t i = 1; i <= kHalfLobe; ++i) {
                        const float t = static_cast<float>(i) / static_cast<float>(kHalfLobe);
                        mouth_pts_[kHalfLobe + i] = EvalCubicBezier(t,
                                                                    kCx,         kCy - 1.5f,
                                                                    kCx + 4.0f,  kCy + 8.5f,
                                                                    kCx + 19.0f, kCy + 8.5f,
                                                                    kCx + 23.0f, kCy - 3.5f);
                    }
                    pt_count = 2U * kHalfLobe + 1U;
                    break;
                }
                case KawaiiMouthType::kSmileArc: {
                    const float drop = 11.0f + static_cast<float>(speak_drop) * 0.45f;
                    for (uint32_t i = 0; i <= kArcSegs; ++i) {
                        const float t = static_cast<float>(i) / static_cast<float>(kArcSegs);
                        mouth_pts_[i] = EvalCubicBezier(t,
                                                        kCx - 20.0f, kCy - 4.0f,
                                                        kCx - 9.0f,  kCy + drop,
                                                        kCx + 9.0f,  kCy + drop,
                                                        kCx + 20.0f, kCy - 4.0f);
                    }
                    pt_count = kArcSegs + 1U;
                    break;
                }
                case KawaiiMouthType::kKissy: {
                    for (uint32_t i = 0; i <= kKissLobe; ++i) {
                        const float t = static_cast<float>(i) / static_cast<float>(kKissLobe);
                        mouth_pts_[i] = EvalCubicBezier(t,
                                                        kCx - 7.0f, kCy - 9.0f,
                                                        kCx + 8.0f, kCy - 8.5f,
                                                        kCx + 8.0f, kCy - 0.5f,
                                                        kCx - 2.0f, kCy);
                    }
                    for (uint32_t i = 1; i <= kKissLobe; ++i) {
                        const float t = static_cast<float>(i) / static_cast<float>(kKissLobe);
                        mouth_pts_[kKissLobe + i] = EvalCubicBezier(t,
                                                                    kCx - 2.0f, kCy,
                                                                    kCx + 8.0f, kCy + 0.5f,
                                                                    kCx + 8.0f, kCy + 8.5f,
                                                                    kCx - 7.0f, kCy + 9.0f);
                    }
                    pt_count = 2U * kKissLobe + 1U;
                    break;
                }
                case KawaiiMouthType::kWavySquiggle: {
#ifdef ESP_PLATFORM
                    constexpr uint32_t kWaveSegs = 10;
#else
                    constexpr uint32_t kWaveSegs = 18;
#endif
                    for (uint32_t i = 0; i <= kWaveSegs; ++i) {
                        const float u = static_cast<float>(i) / static_cast<float>(kWaveSegs);
                        const float x = (kCx - 22.0f) + u * 44.0f;
                        const float env = std::sin(u * kPi);
                        const float y = kCy + std::sin(u * 3.0f * kPi) * 5.0f * env;
                        mouth_pts_[i] = {
                            static_cast<lv_value_precise_t>(std::lround(x)),
                            static_cast<lv_value_precise_t>(std::lround(y)),
                        };
                    }
                    pt_count = kWaveSegs + 1U;
                    break;
                }
                case KawaiiMouthType::kSadFrown: {
                    for (uint32_t i = 0; i <= kArcSegs; ++i) {
                        const float t = static_cast<float>(i) / static_cast<float>(kArcSegs);
                        mouth_pts_[i] = EvalCubicBezier(t,
                                                        kCx - 18.0f, kCy + 7.0f,
                                                        kCx - 8.0f,  kCy - 6.0f,
                                                        kCx + 8.0f,  kCy - 6.0f,
                                                        kCx + 18.0f, kCy + 7.0f);
                    }
                    pt_count = kArcSegs + 1U;
                    break;
                }
                default:
                    break;
            }
            if (pt_count > 0) {
                lv_line_set_points(mouth_line_, mouth_pts_, pt_count);
            }
            kawaii_cache_.cached_mouth_shape = mtype;
            kawaii_cache_.cached_mouth_speak_drop = speak_drop;
        }
    } else {
        SetObjVisible(mouth_line_, false);
        SetObjVisible(mouth_ring_, false);
        SetObjVisible(mouth_tongue_, false);
        SetObjVisible(mouth_top_mask_, false);
    }

    // Move compact 10x16px anime '///' cheek blush strokes via lv_obj_set_pos only (zero lv_line_set_points!)
    const bool show_blush = (q_blush > 0U);
    for (size_t i = 0; i < 3; ++i) {
        SetObjVisible(left_blush_lines_[i], show_blush);
        SetObjVisible(right_blush_lines_[i], show_blush);
    }
    if (show_blush) {
        const int32_t by = eye_cy + 62;
        for (size_t i = 0; i < 3; ++i) {
            const int32_t dx = static_cast<int32_t>(i) * 11 - 11;
            lv_obj_set_pos(left_blush_lines_[i], left_cx + dx - 5, by - 7);
            lv_obj_set_style_line_opa(left_blush_lines_[i], q_blush, 0);

            lv_obj_set_pos(right_blush_lines_[i], right_cx + dx - 5, by - 7);
            lv_obj_set_style_line_opa(right_blush_lines_[i], q_blush, 0);
        }
    }
}

} // namespace deskbot
