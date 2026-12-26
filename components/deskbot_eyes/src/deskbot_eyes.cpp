#include "deskbot_eyes.h"

#include <algorithm>
#include <cmath>
#ifdef ESP_PLATFORM
#include <esp_timer.h>
#else
#include <chrono>
#endif

namespace deskbot {

namespace {
inline uint64_t EyesNowUs() {
#ifdef ESP_PLATFORM
    return static_cast<uint64_t>(esp_timer_get_time());
#else
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
#endif
}
struct EyeMotionPose {
    float gaze_x, gaze_y;
    float left_width, left_height, right_width, right_height;
    float left_roll, right_roll, corner_scale, left_lid, right_lid;
};
struct EyeMotionKey {
    uint16_t ms;
    float channels[11];
};
struct EyeMotionClip {
    const char* name;
    const EyeMotionKey* keys;
    size_t count;
};
#include "eye_motion_generated.inc"

EyeMotionPose SampleEyeMotion(int index, uint32_t elapsed_ms) {
    if (index < 0) return {0, 0, 1, 1, 1, 1, 0, 0, 1, 0, 0};
    const auto& clip = kEyeMotionClips[index];
    size_t right = 1;
    while (right + 1 < clip.count && clip.keys[right].ms < elapsed_ms) ++right;
    const auto& a = clip.keys[right - 1];
    const auto& b = clip.keys[right];
    const float t = std::clamp(static_cast<float>(elapsed_ms - a.ms) / (b.ms - a.ms), 0.0f, 1.0f);
    const float eased = t * t * (3.0f - 2.0f * t);
    float values[11];
    for (size_t i = 0; i < 11; ++i) values[i] = a.channels[i] + (b.channels[i] - a.channels[i]) * eased;
    return {values[0], values[1], values[2], values[3], values[4], values[5],
            values[6], values[7], values[8], values[9], values[10]};
}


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

uint8_t DeskbotEyes::GetEmotionVariantCount(EmotionId emotion) {
    switch (emotion) {
        case EmotionId::kHappy:
            return 5U;
        case EmotionId::kLaughing:
        case EmotionId::kLoving:
            return 4U;
        case EmotionId::kSurprised:
        case EmotionId::kThinking:
        case EmotionId::kConfused:
            return 3U;
        case EmotionId::kSad:
        case EmotionId::kAngry:
        case EmotionId::kSleepy:
            return 2U;
        default:
            return 1U;
    }
}

EyePose DeskbotEyes::GetPresetPose(EmotionId emotion, uint8_t variant) {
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
            // Eyes-only happy presets: no cheek blush, no mouth, no icon/sparkles.
            p.cheek_blush_alpha = 0.0f;
            p.accent            = EyeAccent::kNone;
            p.left_width_px     = 98.0f;
            p.right_width_px    = 98.0f;
            p.left_height_px    = 112.0f;
            p.right_height_px   = 112.0f;
            p.corner_radius_px  = 42.0f;
            p.left_lower_lid    = 0.60f;
            p.right_lower_lid   = 0.60f;
            p.lower_fillet_px   = 16.0f;
            p.eye_color_hex     = 0x4CF2FFU;
            switch (variant % 5U) {
                case 1U:
                    // Variant 1: Deep beaming squint (^ ^)
                    p.left_width_px   = 104.0f;
                    p.right_width_px  = 104.0f;
                    p.left_height_px  = 106.0f;
                    p.right_height_px = 106.0f;
                    p.corner_radius_px = 44.0f;
                    p.left_lower_lid  = 0.72f;
                    p.right_lower_lid = 0.72f;
                    p.lower_fillet_px = 18.0f;
                    p.eye_color_hex   = 0x64F8E6U;
                    break;
                case 2U:
                    // Variant 2: Playful side-glance smile
                    p.left_width_px   = 96.0f;
                    p.right_width_px  = 96.0f;
                    p.corner_radius_px = 40.0f;
                    p.left_lower_lid  = 0.52f;
                    p.right_lower_lid = 0.66f;
                    p.left_brow_angle = -6.0f;
                    p.right_brow_angle = 6.0f;
                    p.gaze_x          = 0.24f;
                    break;
                case 3U:
                    // Variant 3: Gentle soft smile (eyes only)
                    p.left_width_px   = 92.0f;
                    p.right_width_px  = 92.0f;
                    p.left_height_px  = 118.0f;
                    p.right_height_px = 118.0f;
                    p.corner_radius_px = 44.0f;
                    p.eye_spacing_px  = 80.0f;
                    p.left_lower_lid  = 0.44f;
                    p.right_lower_lid = 0.44f;
                    p.lower_fillet_px = 20.0f;
                    p.gaze_y          = -0.12f;
                    p.eye_color_hex   = 0x4CF2FFU;
                    break;
                case 4U:
                    // Variant 4: Cheeky happy wink-squint (eyes only)
                    p.left_width_px   = 100.0f;
                    p.right_width_px  = 100.0f;
                    p.left_height_px  = 110.0f;
                    p.right_height_px = 110.0f;
                    p.corner_radius_px = 42.0f;
                    p.left_lower_lid  = 0.76f;
                    p.right_lower_lid = 0.46f;
                    p.left_upper_lid  = 0.14f;
                    p.right_upper_lid = 0.0f;
                    p.left_brow_angle = 5.0f;
                    p.right_brow_angle = -5.0f;
                    p.gaze_x          = -0.18f;
                    p.gaze_y          = -0.08f;
                    p.eye_color_hex   = 0x5BF5F2U;
                    break;
                case 0U:
                default:
                    break;
            }
            break;

        case EmotionId::kLaughing:
            // Eyes-only laughing presets: no cheek blush, no mouth, no star/sparkle accent.
            p.cheek_blush_alpha = 0.0f;
            p.accent            = EyeAccent::kNone;
            p.left_width_px     = 104.0f;
            p.right_width_px    = 104.0f;
            p.left_height_px    = 108.0f;
            p.right_height_px   = 108.0f;
            p.corner_radius_px  = 42.0f;
            p.left_lower_lid    = 0.70f;
            p.right_lower_lid   = 0.70f;
            p.lower_fillet_px   = 16.0f;
            p.eye_color_hex     = 0x62F7D8U;
            switch (variant % 4U) {
                case 1U:
                    // Variant 1: Cười đểu (một mắt nheo, một mắt mở to tinh ranh + liếc ngang)
                    p.left_width_px    = 98.0f;
                    p.right_width_px   = 104.0f;
                    p.left_height_px   = 96.0f;
                    p.right_height_px  = 132.0f;
                    p.corner_radius_px = 42.0f;
                    p.bottom_radius_px = 40.0f;
                    p.left_upper_lid   = 0.44f;
                    p.right_upper_lid  = 0.0f;
                    p.left_lower_lid   = 0.46f;
                    p.right_lower_lid  = 0.30f;
                    p.left_brow_angle  = 14.0f;
                    p.right_brow_angle = 0.0f;
                    p.upper_fillet_px  = 10.0f;
                    p.lower_fillet_px  = 16.0f;
                    p.gaze_x           = 0.42f;
                    p.gaze_y           = -0.04f;
                    p.eye_color_hex    = 0x45F2D6U;
                    break;
                case 2U:
                    // Variant 2: Cười khoái chí (gleeful plump high-energy crescent squint)
                    p.left_width_px    = 110.0f;
                    p.right_width_px   = 110.0f;
                    p.left_height_px   = 104.0f;
                    p.right_height_px  = 104.0f;
                    p.corner_radius_px = 46.0f;
                    p.eye_spacing_px   = 82.0f;
                    p.left_lower_lid   = 0.78f;
                    p.right_lower_lid  = 0.78f;
                    p.lower_fillet_px  = 20.0f;
                    p.gaze_y           = -0.14f;
                    p.eye_color_hex    = 0x70FFE0U;
                    break;
                case 3U:
                    // Variant 3: Cười toét (bold wide high-arched laughing crescents, full dome top)
                    p.left_width_px    = 112.0f;
                    p.right_width_px   = 112.0f;
                    p.left_height_px   = 118.0f;
                    p.right_height_px  = 118.0f;
                    p.corner_radius_px = 54.0f;
                    p.eye_spacing_px   = 82.0f;
                    p.left_upper_lid   = 0.0f;
                    p.right_upper_lid  = 0.0f;
                    p.left_lower_lid   = 0.82f;
                    p.right_lower_lid  = 0.82f;
                    p.lower_fillet_px  = 10.0f;
                    p.gaze_y           = -0.10f;
                    p.eye_color_hex    = 0x7AFFC8U;
                    break;
                case 0U:
                default:
                    break;
            }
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
            if ((variant % 2U) == 1U) {
                p.gaze_x = -0.34f;
                p.gaze_y = 0.32f;
            }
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
            if ((variant % 2U) == 1U) {
                p.left_upper_lid  = 0.48f;
                p.right_upper_lid = 0.34f;
                p.gaze_x          = -0.35f;
            }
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
            // Eyes-only loving presets: no cheek blush, no mouth, no heart/sparkle accents.
            p.cheek_blush_alpha = 0.0f;
            p.accent            = EyeAccent::kNone;
            p.left_width_px     = 98.0f;
            p.right_width_px    = 98.0f;
            p.left_height_px    = 118.0f;
            p.right_height_px   = 118.0f;
            p.corner_radius_px  = 42.0f;
            p.left_lower_lid    = 0.42f;
            p.right_lower_lid   = 0.42f;
            p.lower_fillet_px   = 16.0f;
            p.eye_color_hex     = 0xFF6BB5U;
            switch (variant % 4U) {
                case 1U:
                    // Variant 1: Ngọt ngào / say đắm (sweet adoring upward squint)
                    p.left_lower_lid   = 0.58f;
                    p.right_lower_lid  = 0.58f;
                    p.lower_fillet_px  = 18.0f;
                    p.gaze_y           = -0.14f;
                    p.eye_color_hex    = 0xFF77C2U;
                    break;
                case 2U:
                    // Variant 2: E ấp / ngượng yêu (shy affectionate puppy-love side-glance)
                    p.left_width_px    = 96.0f;
                    p.right_width_px   = 96.0f;
                    p.left_height_px   = 122.0f;
                    p.right_height_px  = 122.0f;
                    p.corner_radius_px = 44.0f;
                    p.left_upper_lid   = 0.16f;
                    p.right_upper_lid  = 0.16f;
                    p.left_lower_lid   = 0.34f;
                    p.right_lower_lid  = 0.34f;
                    p.left_brow_angle  = -11.0f;
                    p.right_brow_angle = 11.0f;
                    p.upper_fillet_px  = 14.0f;
                    p.lower_fillet_px  = 16.0f;
                    p.gaze_x           = -0.26f;
                    p.gaze_y           = 0.06f;
                    p.eye_color_hex    = 0xFF85C8U;
                    break;
                case 3U:
                    // Variant 3: Si mê / tan chảy (dreamy blissful wide pink crescents)
                    p.left_width_px    = 108.0f;
                    p.right_width_px   = 108.0f;
                    p.left_height_px   = 114.0f;
                    p.right_height_px  = 114.0f;
                    p.corner_radius_px = 50.0f;
                    p.eye_spacing_px   = 82.0f;
                    p.left_lower_lid   = 0.76f;
                    p.right_lower_lid  = 0.76f;
                    p.lower_fillet_px  = 14.0f;
                    p.gaze_y           = -0.12f;
                    p.eye_color_hex    = 0xFF5CA8U;
                    break;
                case 0U:
                default:
                    break;
            }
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
            if ((variant % 3U) == 1U) {
                // Variant 1: Alert sparkle surprise
                p.left_width_px     = 96.0f;
                p.right_width_px    = 96.0f;
                p.left_height_px    = 136.0f;
                p.right_height_px   = 136.0f;
                p.corner_radius_px  = 44.0f;
                p.gaze_y            = -0.18f;
                p.cheek_blush_alpha = 0.35f;
                p.eye_color_hex     = 0x7CF8FFU;
                p.accent            = EyeAccent::kSparkles;
            } else if ((variant % 3U) == 2U) {
                // Variant 2: Startled asymmetric "Huh?!"
                p.left_width_px     = 88.0f;
                p.left_height_px    = 124.0f;
                p.right_width_px    = 104.0f;
                p.right_height_px   = 144.0f;
                p.corner_radius_px  = 46.0f;
                p.left_upper_lid    = 0.14f;
                p.left_brow_angle   = -10.0f;
                p.right_brow_angle  = 6.0f;
                p.gaze_x            = 0.22f;
                p.gaze_y            = -0.12f;
                p.eye_color_hex     = 0x6CEBFFU;
                p.accent            = EyeAccent::kShockPupil;
            } else {
                // Variant 0: Classic wide-eyed surprise
                p.left_width_px     = 100.0f;
                p.right_width_px    = 100.0f;
                p.left_height_px    = 142.0f;
                p.right_height_px   = 142.0f;
                p.corner_radius_px  = 48.0f;
                p.eye_color_hex     = 0x7CF5FFU;
                p.accent            = EyeAccent::kShockPupil;
            }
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
            if ((variant % 3U) == 1U) {
                // Variant 1: Deep ponder glancing up-left
                p.left_height_px    = 128.0f;
                p.right_height_px   = 100.0f;
                p.left_upper_lid    = 0.06f;
                p.right_upper_lid   = 0.28f;
                p.left_brow_angle   = -10.0f;
                p.right_brow_angle  = 10.0f;
                p.upper_fillet_px   = 14.0f;
                p.gaze_x            = -0.56f;
                p.gaze_y            = -0.46f;
                p.eye_color_hex     = 0x5AD8FFU;
            } else if ((variant % 3U) == 2U) {
                // Variant 2: Curious pondering squint "Hmm..."
                p.left_width_px     = 88.0f;
                p.right_width_px    = 92.0f;
                p.left_height_px    = 104.0f;
                p.right_height_px   = 112.0f;
                p.left_upper_lid    = 0.24f;
                p.right_upper_lid   = 0.16f;
                p.left_lower_lid    = 0.18f;
                p.right_lower_lid   = 0.14f;
                p.left_brow_angle   = 8.0f;
                p.right_brow_angle  = -12.0f;
                p.upper_fillet_px   = 13.0f;
                p.gaze_x            = 0.36f;
                p.gaze_y            = -0.20f;
                p.eye_color_hex     = 0x43CEFFU;
            } else {
                // Variant 0: Classic look up-right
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
            }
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
            if ((variant % 2U) == 1U) {
                p.left_upper_lid  = 0.74f;
                p.right_upper_lid = 0.56f;
            }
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
            if ((variant % 3U) == 1U) {
                // Variant 1: Mirrored curious head-cocked question
                p.left_width_px     = 98.0f;
                p.left_height_px    = 134.0f;
                p.right_width_px    = 76.0f;
                p.right_height_px   = 94.0f;
                p.right_upper_lid   = 0.28f;
                p.left_brow_angle   = -12.0f;
                p.right_brow_angle  = 14.0f;
                p.upper_fillet_px   = 13.0f;
                p.gaze_x            = -0.30f;
                p.gaze_y            = -0.22f;
                p.eye_color_hex     = 0x61D0FFU;
            } else if ((variant % 3U) == 2U) {
                // Variant 2: Raised eyebrow open inquiry ("Wait, really?")
                p.left_width_px     = 88.0f;
                p.left_height_px    = 118.0f;
                p.right_width_px    = 96.0f;
                p.right_height_px   = 128.0f;
                p.left_upper_lid    = 0.16f;
                p.left_brow_angle   = 10.0f;
                p.right_brow_angle  = -16.0f;
                p.upper_fillet_px   = 13.0f;
                p.gaze_x            = 0.18f;
                p.gaze_y            = -0.42f;
                p.eye_color_hex     = 0x5CE0FFU;
            } else {
                // Variant 0: Classic tilted question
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
            }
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
    const float init_island_y = (island_mode_ == 2U) ? 44.0f : ((island_mode_ == 1U) ? 26.0f : 0.0f);
    const float init_island_scale = (island_mode_ == 2U) ? 0.88f : ((island_mode_ == 1U) ? 0.94f : 1.0f);
    sp_notify_y_.Reset(init_island_y);
    sp_notify_scale_.Reset(init_island_scale);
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

    // Background blush ovals behind eyes, then single direct-RGB565 eyes canvas, then tears/sparkles above eyes
    CreateEyeBlush(root_, left_eye_);
    CreateEyeBlush(root_, right_eye_);

    eyes_canvas_ = lv_obj_create(root_);
    MakePlainRect(eyes_canvas_);
    lv_obj_set_size(eyes_canvas_, cfg_.screen_size_px, cfg_.screen_size_px);
    lv_obj_set_pos(eyes_canvas_, 0, 0);
    lv_obj_set_style_bg_opa(eyes_canvas_, LV_OPA_TRANSP, 0);
    lv_obj_add_event_cb(eyes_canvas_, DrawEyesCb, LV_EVENT_DRAW_MAIN, this);

    CreateEyeAccents(root_, left_eye_);
    CreateEyeAccents(root_, right_eye_);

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

    for (size_t i = 0; i < 3; ++i) {
        vomit_drops_[i] = lv_obj_create(root_);
        MakePlainRect(vomit_drops_[i]);
        lv_obj_set_size(vomit_drops_[i], 10, 14);
        lv_obj_set_style_radius(vomit_drops_[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(vomit_drops_[i], lv_color_hex(0x88FF4DU), 0);
        lv_obj_set_style_bg_opa(vomit_drops_[i], LV_OPA_COVER, 0);
        SetObjVisible(vomit_drops_[i], false);
    }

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

    std::memset(last_variant_per_emotion_, 0xFF, sizeof(last_variant_per_emotion_));
    wake_cycle_index_ = 0U;
    target_pose_ = GetPresetPose(EmotionId::kNeutral, 0U);
    ApplyThemeToPose(target_pose_, EmotionId::kNeutral);
    current_pose_ = target_pose_;
    ResetSprings(target_pose_);
    initialized_ = true;

    Tick(16);
    return true;
}

void DeskbotEyes::CreateEyeBlush(lv_obj_t* parent, SingleEyeWidgets& eye) {
    eye.blush = lv_obj_create(parent);
    MakePlainRect(eye.blush);
    lv_obj_set_size(eye.blush, 56, 22);
    lv_obj_set_style_radius(eye.blush, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(eye.blush, lv_color_hex(0xFF5D8F), 0);
    lv_obj_set_style_bg_opa(eye.blush, LV_OPA_TRANSP, 0);
    SetObjVisible(eye.blush, false);

    eye.img_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    eye.img_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    eye.img_dsc.header.flags = 0;
    eye.img_dsc.header.w = kEyeBufW;
    eye.img_dsc.header.h = kEyeBufH;
    eye.img_dsc.header.stride = kEyeBufW * 2U;
    eye.img_dsc.data_size = static_cast<uint32_t>(kEyeBufPixels * sizeof(uint16_t));
    eye.img_dsc.data = reinterpret_cast<const uint8_t*>(eye.pixels);

    eye.sdf_valid = false;
    eye.pixels_dirty = false;
    eye.vis_x0 = 0;
    eye.vis_w = kEyeBufW;
    eye.vis_y0 = 0;
    eye.vis_h = kEyeBufH;
    eye.prev_x1 = 466;
    eye.prev_y1 = 466;
    eye.prev_x2 = -1;
    eye.prev_y2 = -1;
    eye.cache = AppliedEyeCache{};
}

void DeskbotEyes::CreateEyeAccents(lv_obj_t* parent, SingleEyeWidgets& eye) {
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
}

namespace {
void BlitEyeToBuffer(uint8_t* dst_base,
                     int32_t dst_stride,
                     int32_t buf_x1,
                     int32_t buf_y1,
                     int32_t clip_x1,
                     int32_t clip_y1,
                     int32_t clip_x2,
                     int32_t clip_y2,
                     const uint16_t* src_pixels,
                     int32_t vis_x0,
                     int32_t vis_w,
                     int32_t vis_y0,
                     int32_t vis_h,
                     int32_t draw_x,
                     int32_t draw_y,
                     bool mirror_x) {
    if (src_pixels == nullptr || vis_w <= 0 || vis_h <= 0) {
        return;
    }
    const int32_t ex1 = draw_x;
    const int32_t ey1 = draw_y;
    const int32_t ex2 = draw_x + vis_w - 1;
    const int32_t ey2 = draw_y + vis_h - 1;

    const int32_t ix1 = std::max(ex1, clip_x1);
    const int32_t iy1 = std::max(ey1, clip_y1);
    const int32_t ix2 = std::min(ex2, clip_x2);
    const int32_t iy2 = std::min(ey2, clip_y2);
    if (ix1 > ix2 || iy1 > iy2) {
        return;
    }

    const int32_t count = ix2 - ix1 + 1;
    const int32_t sx_start = ix1 - ex1;
    for (int32_t y = iy1; y <= iy2; ++y) {
        const int32_t src_y = vis_y0 + (y - ey1);
        const uint16_t* src_row = src_pixels + src_y * kEyeBufW;
        uint16_t* dst_row =
            reinterpret_cast<uint16_t*>(dst_base + (y - buf_y1) * dst_stride) + (ix1 - buf_x1);
        if (!mirror_x) {
            std::memcpy(dst_row, src_row + vis_x0 + sx_start,
                        static_cast<size_t>(count) * sizeof(uint16_t));
        } else {
            const int32_t left_vis_x1 = (kEyeBufW - 1) - (vis_x0 + sx_start);
            for (int32_t i = 0; i < count; ++i) {
                dst_row[i] = src_row[left_vis_x1 - i];
            }
        }
    }
}
} // namespace

void DeskbotEyes::DrawEyesCb(lv_event_t* event) {
    auto* self = static_cast<DeskbotEyes*>(lv_event_get_user_data(event));
    if (self != nullptr) {
        self->RenderEyesToLayer(lv_event_get_layer(event));
    }
}

void DeskbotEyes::RenderEyesToLayer(lv_layer_t* layer) const {
    if (layer == nullptr || !left_eye_.sdf_valid || !right_eye_.sdf_valid) {
        return;
    }
    if (layer->draw_buf != nullptr &&
        layer->draw_buf->header.cf == LV_COLOR_FORMAT_RGB565) {
        // Flush prior background/blush draw tasks into this strip buffer before direct eye blit.
        if (lv_display_t* disp = lv_obj_get_display(eyes_canvas_); disp != nullptr) {
            for (int iter = 0; iter < 512 && layer->draw_task_head != nullptr; ++iter) {
                if (!lv_draw_dispatch_layer(disp, layer)) {
                    break;
                }
            }
        }
        const int32_t cx1 = std::max<int32_t>(layer->buf_area.x1, layer->_clip_area.x1);
        const int32_t cy1 = std::max<int32_t>(layer->buf_area.y1, layer->_clip_area.y1);
        const int32_t cx2 = std::min<int32_t>(layer->buf_area.x2, layer->_clip_area.x2);
        const int32_t cy2 = std::min<int32_t>(layer->buf_area.y2, layer->_clip_area.y2);
        if (cx1 > cx2 || cy1 > cy2) {
            return;
        }
        uint8_t* base = layer->draw_buf->data;
        const int32_t stride = static_cast<int32_t>(layer->draw_buf->header.stride);
        const int32_t bx1 = layer->buf_area.x1;
        const int32_t by1 = layer->buf_area.y1;

        BlitEyeToBuffer(base, stride, bx1, by1, cx1, cy1, cx2, cy2,
                        left_eye_.pixels, left_eye_.vis_x0, left_eye_.vis_w,
                        left_eye_.vis_y0, left_eye_.vis_h,
                        left_eye_.draw_x, left_eye_.draw_y, false);

        const uint16_t* right_src = right_uses_left_mirror_ ? left_eye_.pixels : right_eye_.pixels;
        BlitEyeToBuffer(base, stride, bx1, by1, cx1, cy1, cx2, cy2,
                        right_src, right_eye_.vis_x0, right_eye_.vis_w,
                        right_eye_.vis_y0, right_eye_.vis_h,
                        right_eye_.draw_x, right_eye_.draw_y, right_uses_left_mirror_);
        return;
    }

    // Fallback for non-RGB565 layers (host simulator / snapshot)
    auto draw_eye_fallback = [layer](const SingleEyeWidgets& eye) {
        lv_draw_image_dsc_t dsc;
        lv_draw_image_dsc_init(&dsc);
        dsc.src = &eye.img_dsc;
        lv_area_t coords{eye.draw_x, eye.draw_y,
                         eye.draw_x + eye.vis_w - 1, eye.draw_y + eye.vis_h - 1};
        lv_draw_image(layer, &dsc, &coords);
    };
    draw_eye_fallback(left_eye_);
    draw_eye_fallback(right_eye_);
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

void DeskbotEyes::SetEmotionVariant(EmotionId emotion, uint8_t variant) {
    if (static_cast<uint8_t>(emotion) >= static_cast<uint8_t>(EmotionId::kCount)) {
        emotion = EmotionId::kNeutral;
    }
    const uint8_t count = GetEmotionVariantCount(emotion);
    const uint8_t clamped_v = (count > 0U) ? static_cast<uint8_t>(variant % count) : 0U;
    current_emotion_ = emotion;
    current_emotion_variant_ = clamped_v;
    last_variant_per_emotion_[static_cast<size_t>(emotion)] = clamped_v;
    target_pose_ = GetPresetPose(emotion, clamped_v);
    ApplyThemeToPose(target_pose_, emotion);
    current_pose_.accent = target_pose_.accent;
    current_pose_.upper_fillet_px = target_pose_.upper_fillet_px;
    current_pose_.lower_fillet_px = target_pose_.lower_fillet_px;
    kawaii_cache_.valid = false;
}

void DeskbotEyes::SetEmotion(EmotionId emotion) {
    if (static_cast<uint8_t>(emotion) >= static_cast<uint8_t>(EmotionId::kCount)) {
        emotion = EmotionId::kNeutral;
    }
    const uint8_t count = GetEmotionVariantCount(emotion);
    const uint8_t prev = last_variant_per_emotion_[static_cast<size_t>(emotion)];
    const uint8_t next_v = (prev == 0xFFU || count <= 1U) ? 0U : static_cast<uint8_t>((prev + 1U) % count);
    SetEmotionVariant(emotion, next_v);
}

EmotionId DeskbotEyes::TriggerWakeExpression() {
    static constexpr EmotionId kWakeFamilies[3] = {
        EmotionId::kSurprised,
        EmotionId::kThinking,
        EmotionId::kConfused,
    };
    const uint8_t slot = static_cast<uint8_t>(wake_cycle_index_ % 9U);
    wake_cycle_index_ = static_cast<uint8_t>((slot + 1U) % 9U);
    const EmotionId chosen = kWakeFamilies[slot % 3U];
    const uint8_t variant = static_cast<uint8_t>((slot / 3U) % 3U);
    SetEmotionVariant(chosen, variant);
    return chosen;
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
        SetEmotionVariant(current_emotion_, current_emotion_variant_);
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

void DeskbotEyes::SetDynamicIslandMode(uint8_t mode) {
    island_mode_ = std::min<uint8_t>(mode, 2U);
}

void DeskbotEyes::SetNotificationLookUp(bool active) {
    SetDynamicIslandMode(active ? 2U : 0U);
}

void DeskbotEyes::SetPoseOverlayV2(const EyePoseOverlayV2& overlay, uint32_t blend_ms) {
    pose_v2_target_ = EyePoseOverlayV2::Clamped(overlay);
    pose_v2_tgt_w_ = pose_v2_target_.active ? pose_v2_target_.weight : 0.0f;
    pose_v2_blend_s_ = std::max(0.016f, static_cast<float>(blend_ms) / 1000.0f);
}

void DeskbotEyes::ClearPoseOverlayV2(uint32_t release_ms) {
    pose_v2_tgt_w_ = 0.0f;
    pose_v2_blend_s_ = std::max(0.016f, static_cast<float>(release_ms) / 1000.0f);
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

void DeskbotEyes::TriggerImuEyeEffect(ImuEyeEffect fx, uint32_t duration_ms) {
    imu_fx_ = fx;
    imu_fx_timer_s_ = (fx == ImuEyeEffect::kNone)
                          ? 0.0f
                          : std::max(0.25f, static_cast<float>(duration_ms) * 0.001f);
    kawaii_cache_.valid = false;
    accent_cache_.valid = false;
}

void DeskbotEyes::ClearImuEyeEffect() {
    imu_fx_ = ImuEyeEffect::kNone;
    imu_fx_timer_s_ = 0.0f;
    kawaii_cache_.valid = false;
    accent_cache_.valid = false;
}

void DeskbotEyes::SetImuGravity(float ax_g, float ay_g, float az_g, bool falling) {
    imu_grav_active_ = true;
    imu_grav_ax_ = ClampF(ax_g, -1.5f, 1.5f);
    imu_grav_ay_ = ClampF(ay_g, -1.5f, 1.5f);
    imu_grav_az_ = ClampF(az_g, -1.5f, 1.5f);
    imu_falling_ = falling;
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
                                            float cool_sheen_phase,
                                            bool spiral_active,
                                            float spiral_phase) const {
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

    p.spiral_active = spiral_active;
    p.spiral_phase = spiral_phase;

    const bool show_shock = (!spiral_active && current_pose_.accent == EyeAccent::kShockPupil);
    const bool show_silly = (!spiral_active && current_pose_.accent == EyeAccent::kSillyPupils);
    p.has_pupil = (show_shock || show_silly);
    p.pupil_color_hex = 0x0A101AU;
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

    p.cool_sheen = (!spiral_active && current_pose_.accent == EyeAccent::kCoolBridge && cool_sheen_phase > -1.8f && upper_lid_ratio < 0.72f);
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

    const int32_t new_x = cx - kEyeBufW / 2 + eye.vis_x0;
    const int32_t new_y = cy - kEyeBufH / 2 + eye.vis_y0;
    const int32_t cur_x1 = new_x;
    const int32_t cur_y1 = new_y;
    const int32_t cur_x2 = new_x + eye.vis_w - 1;
    const int32_t cur_y2 = new_y + eye.vis_h - 1;

    const bool pos_changed = force ||
                             cur_x1 != eye.prev_x1 || cur_y1 != eye.prev_y1 ||
                             cur_x2 != eye.prev_x2 || cur_y2 != eye.prev_y2;

    if (eye.pixels_dirty || pos_changed) {
        auto hash_tile = [&eye](int32_t tx, int32_t ty) -> uint32_t {
            const int32_t x0 = tx * kEyeTileW;
            const int32_t x1 = std::min<int32_t>(x0 + kEyeTileW, kEyeBufW);
            const int32_t y0 = ty * kEyeTileH;
            const int32_t y1 = std::min<int32_t>(y0 + kEyeTileH, kEyeBufH);
            const int32_t vy0 = eye.vis_y0;
            const int32_t vy1 = eye.vis_y0 + eye.vis_h;
            uint32_t h_fnv = 2166136261U;
            for (int32_t y = y0; y < y1; ++y) {
                const bool in_v = (y >= vy0 && y < vy1);
                if (!in_v) {
                    h_fnv = (h_fnv ^ 0U) * 16777619U;
                    continue;
                }
                const uint16_t* row = eye.pixels + y * kEyeBufW;
                for (int32_t x = x0; x < x1; x += 2) {
                    uint32_t w32 = static_cast<uint32_t>(row[x]);
                    if (x + 1 < x1) {
                        w32 |= (static_cast<uint32_t>(row[x + 1]) << 16U);
                    }
                    h_fnv = (h_fnv ^ w32) * 16777619U;
                }
            }
            return h_fnv;
        };

        int32_t inv_x1 = 0, inv_y1 = 0, inv_x2 = -1, inv_y2 = -1;
        if (!pos_changed && eye.tile_hash_valid && eye.pixels_dirty) {
            // Band-split dirty-tile fast path: group contiguous dirty tile rows into separate
            // horizontal bands so disjoint top/bottom lid changes never collapse into one huge bbox.
            const int32_t eye_orig_x = cx - kEyeBufW / 2;
            const int32_t eye_orig_y = cy - kEyeBufH / 2;
            bool band_open = false;
            int32_t b_min_x = 0, b_min_y = 0, b_max_x = -1, b_max_y = -1;
            auto emit_band = [&]() {
                if (!band_open) return;
                band_open = false;
                if (eyes_canvas_ == nullptr) return;
                int32_t bx1 = std::max<int32_t>(cur_x1, b_min_x);
                int32_t by1 = std::max<int32_t>(cur_y1, b_min_y);
                int32_t bx2 = std::min<int32_t>(cur_x2, b_max_x);
                int32_t by2 = std::min<int32_t>(cur_y2, b_max_y);
                if (bx1 <= bx2 && by1 <= by2) {
                    bx1 = std::max<int32_t>(0, (bx1 >> 1) << 1);
                    by1 = std::max<int32_t>(0, (by1 >> 1) << 1);
                    bx2 = std::min<int32_t>(cfg_.screen_size_px - 1, ((bx2 >> 1) << 1) + 1);
                    by2 = std::min<int32_t>(cfg_.screen_size_px - 1, ((by2 >> 1) << 1) + 1);
                    eye_inv_px_sum_ += static_cast<uint32_t>((bx2 - bx1 + 1) * (by2 - by1 + 1));
                    eye_inv_count_++;
                    lv_area_t dirty{bx1, by1, bx2, by2};
                    lv_obj_invalidate_area(eyes_canvas_, &dirty);
                }
            };
            for (int32_t ty = 0; ty < kEyeTileRows; ++ty) {
                int32_t row_min_x = cfg_.screen_size_px;
                int32_t row_max_x = -1;
                for (int32_t tx = 0; tx < kEyeTileCols; ++tx) {
                    const size_t tidx = static_cast<size_t>(ty * kEyeTileCols + tx);
                    const uint32_t nh = hash_tile(tx, ty);
                    if (nh != eye.tile_hash[tidx]) {
                        eye.tile_hash[tidx] = nh;
                        const int32_t tx1 = eye_orig_x + tx * kEyeTileW;
                        const int32_t tx2 = eye_orig_x + std::min<int32_t>((tx + 1) * kEyeTileW, kEyeBufW) - 1;
                        if (tx1 < row_min_x) row_min_x = tx1;
                        if (tx2 > row_max_x) row_max_x = tx2;
                    }
                }
                if (row_max_x >= row_min_x) {
                    const int32_t ty1 = eye_orig_y + ty * kEyeTileH;
                    const int32_t ty2 = eye_orig_y + std::min<int32_t>((ty + 1) * kEyeTileH, kEyeBufH) - 1;
                    if (!band_open) {
                        band_open = true;
                        b_min_x = row_min_x;
                        b_min_y = ty1;
                        b_max_x = row_max_x;
                        b_max_y = ty2;
                    } else {
                        b_min_x = std::min(b_min_x, row_min_x);
                        b_max_x = std::max(b_max_x, row_max_x);
                        b_max_y = ty2;
                    }
                } else {
                    emit_band();
                }
            }
            emit_band();
            inv_x1 = 0; inv_y1 = 0; inv_x2 = -1; inv_y2 = -1;
        } else {
            // Position changed or first paint: invalidate full old U new union (zero ghosting) and refresh tile hashes.
            for (int32_t ty = 0; ty < kEyeTileRows; ++ty) {
                for (int32_t tx = 0; tx < kEyeTileCols; ++tx) {
                    eye.tile_hash[static_cast<size_t>(ty * kEyeTileCols + tx)] = hash_tile(tx, ty);
                }
            }
            eye.tile_hash_valid = true;
            inv_x1 = std::max<int32_t>(0, std::min(eye.prev_x1, cur_x1));
            inv_y1 = std::max<int32_t>(0, std::min(eye.prev_y1, cur_y1));
            inv_x2 = std::min<int32_t>(cfg_.screen_size_px - 1, std::max(eye.prev_x2, cur_x2));
            inv_y2 = std::min<int32_t>(cfg_.screen_size_px - 1, std::max(eye.prev_y2, cur_y2));
        }

        eye.draw_x = new_x;
        eye.draw_y = new_y;
        eye.prev_x1 = cur_x1;
        eye.prev_y1 = cur_y1;
        eye.prev_x2 = cur_x2;
        eye.prev_y2 = cur_y2;
        eye.pixels_dirty = false;
        if (eyes_canvas_ != nullptr && inv_x1 <= inv_x2 && inv_y1 <= inv_y2) {
            // CO5300 2-px even start / odd end rounding
            inv_x1 = std::max<int32_t>(0, (inv_x1 >> 1) << 1);
            inv_y1 = std::max<int32_t>(0, (inv_y1 >> 1) << 1);
            inv_x2 = std::min<int32_t>(cfg_.screen_size_px - 1, ((inv_x2 >> 1) << 1) + 1);
            inv_y2 = std::min<int32_t>(cfg_.screen_size_px - 1, ((inv_y2 >> 1) << 1) + 1);
            eye_inv_px_sum_ += static_cast<uint32_t>((inv_x2 - inv_x1 + 1) * (inv_y2 - inv_y1 + 1));
            eye_inv_count_++;
            lv_area_t dirty{inv_x1, inv_y1, inv_x2, inv_y2};
            lv_obj_invalidate_area(eyes_canvas_, &dirty);
        }
    }

    const bool show_blush = (blush_opa > 0U);
    if (force || show_blush != c.blush_visible) {
        SetObjVisible(eye.blush, show_blush);
        c.blush_visible = show_blush;
    }
    if (show_blush) {
        const int32_t blush_w = 56;
        const int32_t blush_x = cx - blush_w / 2;
        const int32_t blush_y = cy + h / 2 + 16;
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
    } else if (force) {
        c.blush_opa = 0U;
    }

    c.valid = true;
}

size_t DeskbotEyes::EyeMotionCount() { return sizeof(kEyeMotionClips) / sizeof(*kEyeMotionClips); }
const char* DeskbotEyes::EyeMotionName(size_t index) {
    return index < EyeMotionCount() ? kEyeMotionClips[index].name : nullptr;
}
uint32_t DeskbotEyes::EyeMotionDurationMs(size_t index) {
    if (index >= EyeMotionCount()) return 0;
    const auto& clip = kEyeMotionClips[index];
    return clip.keys[clip.count - 1].ms;
}
bool DeskbotEyes::PlayEyeMotion(const char* name) {
    if (!initialized_ || !name || device_state_ != DeviceUiState::kIdle || eye_motion_index_ >= 0) return false;
    for (size_t i = 0; i < EyeMotionCount(); ++i) {
        if (std::strcmp(name, EyeMotionName(i)) == 0) {
            eye_motion_index_ = static_cast<int>(i);
            eye_motion_ms_ = 0;
            return true;
        }
    }
    return false;
}

void DeskbotEyes::Tick(uint32_t dt_ms) {
    if (!initialized_) {
        return;
    }

    const float dt_s = ClampF(static_cast<float>(dt_ms) * 0.001f, 0.001f, 0.050f);
    const float wall_dt_s = ClampF(static_cast<float>(dt_ms) * 0.001f, 0.001f, 1.0f);
    anim_time_s_ += std::min(wall_dt_s, 0.25f);
    if (eye_motion_index_ >= 0) {
        eye_motion_ms_ += std::min<uint32_t>(dt_ms, 50U);
        if (device_state_ != DeviceUiState::kIdle || eye_motion_ms_ >= EyeMotionDurationMs(eye_motion_index_)) {
            StopEyeMotion();
        }
    }
    const auto eye_motion = SampleEyeMotion(eye_motion_index_, eye_motion_ms_);

    smooth_audio_rms_ = ExpSmooth(smooth_audio_rms_, audio_rms_, 18.0f, dt_s);

    if (imu_fx_ != ImuEyeEffect::kNone) {
        imu_fx_timer_s_ -= wall_dt_s;
        if (imu_fx_timer_s_ <= 0.0f) {
            ClearImuEyeEffect();
        }
    }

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
                    blink_timer_s_ = 5.5f + r01 * 6.5f;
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
                    if (roll < 8U) {
                        TriggerBlink(BlinkKind::kDoubleFirst);
                    } else if (roll < 18U) {
                        TriggerBlink(BlinkKind::kSlowSleepy);
                    } else if (roll < 24U) {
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

    const bool island_active = (island_mode_ > 0U);
    const float island_gaze_y = (island_mode_ == 2U) ? -0.28f : -0.18f;
    const float desired_gaze_x = gaze_override_
                                     ? override_gaze_x_
                                     : (island_active
                                            ? micro_drift_x
                                            : (target_pose_.gaze_x + idle_gaze_x_ * idle_scale + micro_drift_x));
    const float desired_gaze_y = gaze_override_
                                     ? override_gaze_y_
                                     : (island_active
                                            ? (island_gaze_y + micro_drift_y)
                                            : (target_pose_.gaze_y + idle_gaze_y_ * idle_scale + micro_drift_y));
    current_pose_.gaze_x = ClampF(sp_gaze_x_.Step(ClampF(desired_gaze_x, -1.0f, 1.0f), kGazeOmega, kGazeZeta, dt_s), -1.0f, 1.0f);
    current_pose_.gaze_y = ClampF(sp_gaze_y_.Step(ClampF(desired_gaze_y, -1.0f, 1.0f), kGazeOmega, kGazeZeta, dt_s), -1.0f, 1.0f);

    // Dynamic Island accommodation: spring eyes gently downward & slightly smaller so there is zero overlap.
    constexpr float kNotifyOmega = 10.5f;
    constexpr float kNotifyZeta = 0.72f;
    const float target_island_y = (island_mode_ == 2U) ? 44.0f : ((island_mode_ == 1U) ? 26.0f : 0.0f);
    const float target_island_scale = (island_mode_ == 2U) ? 0.88f : ((island_mode_ == 1U) ? 0.94f : 1.0f);
    const float notify_y_px = sp_notify_y_.Step(target_island_y, kNotifyOmega, kNotifyZeta, dt_s);
    const float notify_scale = ClampF(sp_notify_scale_.Step(target_island_scale, kNotifyOmega, kNotifyZeta, dt_s), 0.75f, 1.05f);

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
        switch (current_emotion_variant_ % 4U) {
            case 1U:
                // Cười đểu: subtle sly chuckle
                extra_y += std::sin(anim_time_s_ * 9.0f) * 1.8f;
                break;
            case 2U:
                // Cười khoái chí: lively bounce + playful sway
#ifdef ESP_PLATFORM
                extra_y += std::sin(anim_time_s_ * 15.0f) * 4.5f;
#else
                extra_y += std::sin(anim_time_s_ * 16.0f) * 5.2f;
#endif
                extra_x += std::sin(anim_time_s_ * 7.5f) * 2.0f;
                break;
            case 3U:
                // Cười toét: energetic burst-laugh bounce
#ifdef ESP_PLATFORM
                extra_y += std::sin(anim_time_s_ * 18.0f) * 5.0f;
#else
                extra_y += std::sin(anim_time_s_ * 19.0f) * 5.5f;
#endif
                break;
            case 0U:
            default:
#ifdef ESP_PLATFORM
                extra_y += std::sin(anim_time_s_ * 12.0f) * 3.5f;
#else
                extra_y += std::sin(anim_time_s_ * 14.0f) * 4.5f;
#endif
                break;
        }
    } else if (current_emotion_ == EmotionId::kAngry || current_emotion_ == EmotionId::kShocked) {
        extra_x += std::sin(anim_time_s_ * 34.0f) * 2.5f;
    }

    if (imu_fx_ == ImuEyeEffect::kNauseousVomit) {
        extra_y += std::sin(anim_time_s_ * 14.0f) * 4.0f;
    }

    float grav_x = 0.0f;
    float grav_y = 0.0f;
    float grav_tilt_y = 0.0f;
    if (imu_grav_active_) {
        float tgt_gx = 0.0f;
        float tgt_gy = 0.0f;
        float tgt_tilt_y = 0.0f;
        if (imu_falling_) {
            tgt_gy = -30.0f;
            extra_x += std::sin(anim_time_s_ * 32.0f) * 3.0f;
        } else if (imu_grav_az_ < -0.50f) {
            tgt_gx = ClampF(imu_grav_ax_ * 34.0f, -28.0f, 28.0f);
            tgt_gy = -32.0f;
            tgt_tilt_y = ClampF(-imu_grav_ax_ * 14.0f, -14.0f, 14.0f);
        } else if (std::fabs(imu_grav_ax_) >= 0.16f || imu_grav_az_ < 0.75f) {
            tgt_gx = ClampF(imu_grav_ax_ * 46.0f, -38.0f, 38.0f);
            tgt_gy = ClampF((1.0f - std::max(0.0f, imu_grav_az_)) * 28.0f, 0.0f, 22.0f);
            tgt_tilt_y = ClampF(imu_grav_ax_ * 20.0f, -18.0f, 18.0f);
        }
        constexpr float kGravSpringOmega = 11.0f;
        constexpr float kGravSpringZeta  = 0.68f;
        grav_x = ClampF(sp_grav_x_.Step(tgt_gx, kGravSpringOmega, kGravSpringZeta, dt_s), -40.0f, 40.0f);
        grav_y = ClampF(sp_grav_y_.Step(tgt_gy, kGravSpringOmega, kGravSpringZeta, dt_s), -36.0f, 28.0f);
        grav_tilt_y = ClampF(sp_grav_tilt_y_.Step(tgt_tilt_y, kGravSpringOmega, kGravSpringZeta, dt_s), -20.0f, 20.0f);
    }

    const bool music_idle_active = (music_reactive_active_ && device_state_ == DeviceUiState::kIdle);
    if (music_idle_active) {
#ifdef ESP_PLATFORM
        // Elastic vertical beat-bounce without per-frame software SDF re-rasterization.
        // Dampen micro-jitter during active V2 prop scenes to prevent continuous ~22k px eye invalidations.
        extra_y -= v2_scene_active_ ? (std::floor(music_bass_pulse_ * 3.0f) * 2.0f)
                                    : (music_bass_pulse_ * 7.5f);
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
    const float heart_pulse = (current_pose_.accent == EyeAccent::kHearts ||
                               current_emotion_ == EmotionId::kLoving)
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

    float eff_left_w  = std::min<float>(current_pose_.left_width_px * audio_scale_w * heart_pulse * blink_w_scale * (1.0f + stretch_x) * left_persp * notify_scale, static_cast<float>(kEyeBufW - 4));
    float eff_left_h  = std::min<float>(current_pose_.left_height_px * audio_scale_h * heart_pulse * (1.0f + stretch_y) * left_persp * notify_scale, static_cast<float>(kEyeBufH - 4));
    float eff_right_w = std::min<float>(current_pose_.right_width_px * audio_scale_w * heart_pulse * blink_w_scale * (1.0f + stretch_x) * right_persp * notify_scale, static_cast<float>(kEyeBufW - 4));
    float eff_right_h = std::min<float>(current_pose_.right_height_px * audio_scale_h * heart_pulse * (1.0f + stretch_y) * right_persp * notify_scale, static_cast<float>(kEyeBufH - 4));

    if (imu_fx_ == ImuEyeEffect::kDizzySpiral) {
        // Keep L/R eye dimensions symmetric during dizzy spiral so mirror fast-path renders once per frame
        const float sym_w = std::clamp<float>(0.5f * (eff_left_w + eff_right_w), 94.0f, 112.0f);
        const float sym_h = std::clamp<float>(0.5f * (eff_left_h + eff_right_h), 104.0f, 118.0f);
        eff_left_w  = sym_w;
        eff_right_w = sym_w;
        eff_left_h  = sym_h;
        eff_right_h = sym_h;
    }

    const float left_w = eff_left_w * eye_motion.left_width;
    const float left_h = eff_left_h * eye_motion.left_height;
    const float right_w = eff_right_w * eye_motion.right_width;
    const float right_h = eff_right_h * eye_motion.right_height;

    // P3 Eye Engine V2 bounded additive pose overlay (monotonic blend, live recovery, zero heap alloc).
    if (pose_v2_cur_w_ != pose_v2_tgt_w_) {
        const float rate = (pose_v2_blend_s_ > 0.001f) ? (dt_s / pose_v2_blend_s_) : 1.0f;
        if (pose_v2_cur_w_ < pose_v2_tgt_w_) {
            pose_v2_cur_w_ = std::min(pose_v2_tgt_w_, pose_v2_cur_w_ + rate);
        } else {
            pose_v2_cur_w_ = std::max(pose_v2_tgt_w_, pose_v2_cur_w_ - rate);
        }
    }
    const float v2_alpha = ClampF(dt_s * 12.0f, 0.0f, 1.0f);
    if (pose_v2_cur_w_ > 0.0005f || pose_v2_tgt_w_ > 0.0f) {
        pose_v2_cur_.gaze_offset_x  += (pose_v2_target_.gaze_offset_x  - pose_v2_cur_.gaze_offset_x)  * v2_alpha;
        pose_v2_cur_.gaze_offset_y  += (pose_v2_target_.gaze_offset_y  - pose_v2_cur_.gaze_offset_y)  * v2_alpha;
        pose_v2_cur_.squash_x       += (pose_v2_target_.squash_x       - pose_v2_cur_.squash_x)       * v2_alpha;
        pose_v2_cur_.squash_y       += (pose_v2_target_.squash_y       - pose_v2_cur_.squash_y)       * v2_alpha;
        pose_v2_cur_.asymmetry      += (pose_v2_target_.asymmetry      - pose_v2_cur_.asymmetry)      * v2_alpha;
        pose_v2_cur_.upper_lid_bias += (pose_v2_target_.upper_lid_bias - pose_v2_cur_.upper_lid_bias) * v2_alpha;
        pose_v2_cur_.lower_lid_bias += (pose_v2_target_.lower_lid_bias - pose_v2_cur_.lower_lid_bias) * v2_alpha;
        pose_v2_cur_.brow_bias_deg  += (pose_v2_target_.brow_bias_deg  - pose_v2_cur_.brow_bias_deg)  * v2_alpha;
    } else {
        pose_v2_cur_ = EyePoseOverlayV2{};
    }
    const float v2_w = pose_v2_cur_w_;
    const float v2_asym = pose_v2_cur_.asymmetry * v2_w;
    const float v2_lw = std::min<float>(left_w  * (1.0f + pose_v2_cur_.squash_x * v2_w), static_cast<float>(kEyeBufW - 4));
    const float v2_lh = std::min<float>(left_h  * (1.0f + (pose_v2_cur_.squash_y + v2_asym * 0.5f) * v2_w), static_cast<float>(kEyeBufH - 4));
    const float v2_rw = std::min<float>(right_w * (1.0f + pose_v2_cur_.squash_x * v2_w), static_cast<float>(kEyeBufW - 4));
    const float v2_rh = std::min<float>(right_h * (1.0f + (pose_v2_cur_.squash_y - v2_asym * 0.5f) * v2_w), static_cast<float>(kEyeBufH - 4));

    const float half = static_cast<float>(cfg_.screen_size_px) * 0.5f;
    const float gaze_px_x = ClampF(current_pose_.gaze_x + eye_motion.gaze_x + pose_v2_cur_.gaze_offset_x * v2_w, -1.0f, 1.0f) * 34.0f;
    const float gaze_px_y = ClampF(current_pose_.gaze_y + eye_motion.gaze_y + pose_v2_cur_.gaze_offset_y * v2_w, -1.0f, 1.0f) * 26.0f;

    float offset_x = gaze_px_x + extra_x + grav_x;
    float offset_y = -6.0f + gaze_px_y + extra_y + grav_y + notify_y_px;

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

    auto clamp_eye_cy = [half, safe_r](float cx_f, float cy_f, float ew, float eh) {
        const float dx_outer = std::fabs(cx_f - half) + ew * 0.5f;
        const float max_dy = std::max(0.0f, std::sqrt(std::max(0.0f, safe_r * safe_r - dx_outer * dx_outer)) - eh * 0.5f);
        const float dy = ClampF(cy_f - half, -max_dy, max_dy);
        return half + dy;
    };
    const float left_cy_f  = clamp_eye_cy(left_cx_f, eye_cy_f - grav_tilt_y, v2_lw, v2_lh);
    const float right_cy_f = clamp_eye_cy(right_cx_f, eye_cy_f + grav_tilt_y, v2_rw, v2_rh);

    float eff_left_upper  = ClampF(std::max({current_pose_.left_upper_lid, blink_close_left, eye_motion.left_lid, touch_wince_boost_ * 0.72f}) + (pose_v2_cur_.upper_lid_bias + v2_asym * 0.25f) * v2_w, 0.0f, 1.0f);
    float eff_right_upper = ClampF(std::max({current_pose_.right_upper_lid, blink_close_right, eye_motion.right_lid, touch_wince_boost_ * 0.72f}) + (pose_v2_cur_.upper_lid_bias - v2_asym * 0.25f) * v2_w, 0.0f, 1.0f);
    float eff_left_lower  = ClampF(current_pose_.left_lower_lid + touch_happy_boost_ * 0.45f + pose_v2_cur_.lower_lid_bias * v2_w, 0.0f, 0.85f);
    float eff_right_lower = ClampF(current_pose_.right_lower_lid + touch_happy_boost_ * 0.45f + pose_v2_cur_.lower_lid_bias * v2_w, 0.0f, 0.85f);

    float eff_left_brow  = current_pose_.left_brow_angle + touch_wince_boost_ * 14.0f + pose_v2_cur_.brow_bias_deg * v2_w;
    float eff_right_brow = current_pose_.right_brow_angle - touch_wince_boost_ * 14.0f - pose_v2_cur_.brow_bias_deg * v2_w;
    uint32_t eff_eye_color = current_pose_.eye_color_hex;
    EyeAccent eff_accent = current_pose_.accent;
    bool spiral_active = false;
    float spiral_phase = 0.0f;

    if (imu_fx_ == ImuEyeEffect::kDizzySpiral) {
        spiral_active = true;
        spiral_phase = anim_time_s_ * 8.5f;
        const float sym_upper = std::min(std::min(eff_left_upper, eff_right_upper), 0.10f);
        const float sym_lower = std::min(std::min(eff_left_lower, eff_right_lower), 0.06f);
        eff_left_upper = sym_upper;
        eff_right_upper = sym_upper;
        eff_left_lower = sym_lower;
        eff_right_lower = sym_lower;
        eff_left_brow = 0.0f;
        eff_right_brow = 0.0f;
        eff_accent = EyeAccent::kNone;
    } else if (imu_fx_ == ImuEyeEffect::kNauseousVomit) {
        eff_eye_color = 0x74E84AU;
        eff_left_upper = std::max(eff_left_upper, 0.42f);
        eff_right_upper = std::max(eff_right_upper, 0.42f);
        eff_left_lower = std::max(eff_left_lower, 0.36f);
        eff_right_lower = std::max(eff_right_lower, 0.36f);
        eff_left_brow = 20.0f;
        eff_right_brow = -20.0f;
        eff_accent = EyeAccent::kSweatDrop;
    }

    // Periodic diagonal specular sheen sweep for EMO Cool sunglasses (0.9s sweep every 2.8s)
    float sheen_phase = -2.0f;
    if (eff_accent == EyeAccent::kCoolBridge) {
        const float cycle = std::fmod(anim_time_s_, 2.8f);
        if (cycle < 0.90f) {
            sheen_phase = -1.6f + (cycle / 0.90f) * 3.2f;
        }
    }

    const float sheen_phase_r = (sheen_phase > -1.8f) ? (sheen_phase - 0.18f) : -2.0f;

    {
        EyeSdfParams left_sdf = BuildEyeSdfParams(
            v2_lw, v2_lh, current_pose_.corner_radius_px * eye_motion.corner_scale, current_pose_.bottom_radius_px * eye_motion.corner_scale,
            eff_left_upper, eff_left_lower, eff_left_brow,
            eff_eye_color, false, sheen_phase, spiral_active, spiral_phase);

        EyeSdfParams right_sdf = BuildEyeSdfParams(
            v2_rw, v2_rh, current_pose_.corner_radius_px * eye_motion.corner_scale, current_pose_.bottom_radius_px * eye_motion.corner_scale,
            eff_right_upper, eff_right_lower, eff_right_brow,
            eff_eye_color, true, sheen_phase_r, spiral_active, spiral_phase);

        auto fit_roll = [](EyeSdfParams& sdf, float degrees) {
            if (degrees == 0.0f) return;
            sdf.roll_deg = degrees;
            // Conservative rotated extent with a two-pixel raster margin.
            const float sine_bound = std::fabs(degrees) * 0.0174533f;
            const float fit = std::min({1.0f,
                (kEyeBufW - 4.0f) / (sdf.width_px + sine_bound * sdf.height_px),
                (kEyeBufH - 4.0f) / (sdf.height_px + sine_bound * sdf.width_px)});
            sdf.width_px *= fit;
            sdf.height_px *= fit;
        };
        // Roll is a cue for confusion and mischief; suppress roll during spiral to preserve L/R mirror fast-path.
        if (!spiral_active && (current_emotion_ == EmotionId::kConfused || current_emotion_ == EmotionId::kSilly)) {
            fit_roll(left_sdf, eye_motion.left_roll);
            fit_roll(right_sdf, eye_motion.right_roll);
        }
        auto update_eye_desc = [](SingleEyeWidgets& eye, int32_t vis_x0, int32_t vis_w,
                                  int32_t vis_y0, int32_t vis_h) {
            eye.vis_x0 = vis_x0;
            eye.vis_w = vis_w;
            eye.vis_y0 = vis_y0;
            eye.vis_h = vis_h;
            eye.img_dsc.header.h = static_cast<uint32_t>(vis_h);
            eye.img_dsc.data_size = static_cast<uint32_t>(kEyeBufW * vis_h * static_cast<int32_t>(sizeof(uint16_t)));
            eye.img_dsc.data = reinterpret_cast<const uint8_t*>(eye.pixels + vis_y0 * kEyeBufW);
            eye.pixels_dirty = true;
        };

        const bool mirror_fast = AreEyeSdfParamsHorizontalMirror(left_sdf, right_sdf);
        right_uses_left_mirror_ = mirror_fast;
        bool left_redrawn = false;
        if (!left_eye_.sdf_valid || !AreEyeSdfParamsNearEqual(left_sdf, left_eye_.last_sdf)) {
            int32_t vis_x0 = 0;
            int32_t vis_w = kEyeBufW;
            int32_t vis_y0 = 0;
            int32_t vis_h = kEyeBufH;
            const uint64_t sdf_t0 = EyesNowUs();
            RenderEyeSdfRgb565(left_sdf, left_eye_.pixels, &vis_y0, &vis_h, &vis_x0, &vis_w);
            const uint64_t sdf_dt = EyesNowUs() - sdf_t0;
            sdf_calls_++;
            sdf_total_us_ += sdf_dt;
            if (sdf_dt > sdf_max_us_) sdf_max_us_ = static_cast<uint32_t>(sdf_dt);
            left_eye_.last_sdf = left_sdf;
            left_eye_.sdf_valid = true;
            update_eye_desc(left_eye_, vis_x0, vis_w, vis_y0, vis_h);
            left_redrawn = true;
        }

        if (mirror_fast) {
            if (left_redrawn || !right_eye_.sdf_valid || !AreEyeSdfParamsNearEqual(right_sdf, right_eye_.last_sdf)) {
#ifndef ESP_PLATFORM
                MirrorEyeRgb565HorizontalRows(left_eye_.pixels, right_eye_.pixels, left_eye_.vis_y0, left_eye_.vis_h);
#endif
                right_eye_.last_sdf = right_sdf;
                right_eye_.sdf_valid = true;
                const int32_t r_x0 = std::clamp<int32_t>(kEyeBufW - (left_eye_.vis_x0 + left_eye_.vis_w), 0, kEyeBufW - 2);
                update_eye_desc(right_eye_, r_x0, left_eye_.vis_w, left_eye_.vis_y0, left_eye_.vis_h);
            }
        } else if (!right_eye_.sdf_valid || !AreEyeSdfParamsNearEqual(right_sdf, right_eye_.last_sdf)) {
            int32_t vis_x0 = 0;
            int32_t vis_w = kEyeBufW;
            int32_t vis_y0 = 0;
            int32_t vis_h = kEyeBufH;
            const uint64_t sdf_t0 = EyesNowUs();
            RenderEyeSdfRgb565(right_sdf, right_eye_.pixels, &vis_y0, &vis_h, &vis_x0, &vis_w);
            const uint64_t sdf_dt = EyesNowUs() - sdf_t0;
            sdf_calls_++;
            sdf_total_us_ += sdf_dt;
            if (sdf_dt > sdf_max_us_) sdf_max_us_ = static_cast<uint32_t>(sdf_dt);
            right_eye_.last_sdf = right_sdf;
            right_eye_.sdf_valid = true;
            update_eye_desc(right_eye_, vis_x0, vis_w, vis_y0, vis_h);
        }
    }

    const uint8_t blush_opa = (current_emotion_ == EmotionId::kHappy ||
                               current_emotion_ == EmotionId::kLaughing ||
                               current_emotion_ == EmotionId::kLoving)
        ? 0U
        : static_cast<uint8_t>(
              ClampF(current_pose_.cheek_blush_alpha + touch_happy_boost_ * 0.45f, 0.0f, 1.0f) * 190.0f);

    int32_t lcx_i = static_cast<int32_t>(std::lround(left_cx_f));
    int32_t rcx_i = static_cast<int32_t>(std::lround(right_cx_f));
    int32_t ecy_i = static_cast<int32_t>(std::lround(eye_cy_f));
    int32_t lcy_i = static_cast<int32_t>(std::lround(left_cy_f));
    int32_t rcy_i = static_cast<int32_t>(std::lround(right_cy_f));
    if (v2_scene_active_) {
        // Quantize to CO5300 2-px even grid to suppress 1-px micro-jitter invalidations during V2 scenes.
        lcx_i &= ~1;
        rcx_i &= ~1;
        ecy_i &= ~1;
        lcy_i &= ~1;
        rcy_i &= ~1;
    }
    const int32_t lw_i  = static_cast<int32_t>(std::lround(left_w));
    const int32_t lh_i  = static_cast<int32_t>(std::lround(left_h));
    const int32_t rw_i  = static_cast<int32_t>(std::lround(right_w));
    const int32_t rh_i  = static_cast<int32_t>(std::lround(right_h));

    face_layout_ = {left_cx_f, right_cx_f, eye_cy_f, left_w, right_w, left_h, right_h,
                    (left_cx_f + right_cx_f) * 0.5f, eye_cy_f + 72.0f};
    ApplyEyePositionAndBlush(left_eye_, lcx_i, lcy_i, lw_i, lh_i, blush_opa);
    ApplyEyePositionAndBlush(right_eye_, rcx_i, rcy_i, rw_i, rh_i, blush_opa);

    UpdateKawaiiFace(lcx_i, rcx_i, ecy_i, eff_eye_color, blush_opa);
    const EyeAccent saved_acc = current_pose_.accent;
    current_pose_.accent = eff_accent;
    UpdateAccents(lcx_i, rcx_i, ecy_i, dt_s);
    current_pose_.accent = saved_acc;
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
    const bool show_sparkles = !scene_sparkles_suppressed_ && (acc == EyeAccent::kSparkles || acc == EyeAccent::kHearts);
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

KawaiiMouthType DeskbotEyes::DefaultMouthForEmotion(EmotionId emotion, uint8_t variant) const {
    switch (emotion) {
        case EmotionId::kWinking:
        case EmotionId::kFunny:
            return KawaiiMouthType::kCatW;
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
        case EmotionId::kThinking:
            return ((variant % 3U) == 2U) ? KawaiiMouthType::kWavySquiggle : KawaiiMouthType::kNone;
        case EmotionId::kConfused:
            return ((variant % 3U) == 2U) ? KawaiiMouthType::kSurprisedO : KawaiiMouthType::kWavySquiggle;
        case EmotionId::kEmbarrassed:
        case EmotionId::kSilly:
            return KawaiiMouthType::kWavySquiggle;
        case EmotionId::kSad:
        case EmotionId::kCrying:
            return KawaiiMouthType::kSadFrown;
        case EmotionId::kHappy:
        case EmotionId::kLaughing:
        case EmotionId::kLoving:
        case EmotionId::kNeutral:
        case EmotionId::kAngry:
        case EmotionId::kCool:
        case EmotionId::kSleepy:
        case EmotionId::kCount:
        default:
            return KawaiiMouthType::kNone;
    }
}

void DeskbotEyes::UpdateKawaiiFace(int32_t left_cx, int32_t right_cx, int32_t eye_cy,
                                   uint32_t eye_color_hex, uint8_t blush_opa) {
    KawaiiMouthType mtype = KawaiiMouthType::kNone;
    if (cfg_.enable_kawaii_face) {
        if (imu_fx_ == ImuEyeEffect::kDizzySpiral) {
            mtype = KawaiiMouthType::kWavySquiggle;
        } else if (imu_fx_ == ImuEyeEffect::kNauseousVomit) {
            mtype = KawaiiMouthType::kVomitStream;
        } else {
            mtype = mouth_override_active_ ? mouth_override_
                                           : DefaultMouthForEmotion(current_emotion_, current_emotion_variant_);
        }
    }
    int32_t speak_drop = 0;
    if (cfg_.enable_kawaii_face) {
        if (device_state_ == DeviceUiState::kSpeaking ||
            (scene_voice_active_ && device_state_ == DeviceUiState::kIdle)) {
            speak_drop = static_cast<int32_t>(std::lround(smooth_audio_rms_ * 8.0f));
        } else if (music_reactive_active_ && device_state_ == DeviceUiState::kIdle) {
            speak_drop = static_cast<int32_t>(std::lround(music_vocal_energy_ * 6.0f));
        }
    }
    const uint8_t q_blush = (cfg_.enable_kawaii_face && blush_opa > 12U)
                                ? static_cast<uint8_t>(blush_opa & ~3U)
                                : 0U;

    if (kawaii_cache_.valid &&
        mtype != KawaiiMouthType::kVomitStream &&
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
    const KawaiiMouthType eff_mode = cfg_.enable_kawaii_face ? mtype : KawaiiMouthType::kNone;
    const bool vis_dirty = (!prev_valid || kawaii_cache_.cached_visible_mode != eff_mode);
    const bool col_dirty = (!prev_valid || vis_dirty || kawaii_cache_.cached_mouth_color_hex != eye_color_hex);
    const bool shape_dirty = (!prev_valid ||
                              kawaii_cache_.cached_mouth_shape != mtype ||
                              kawaii_cache_.cached_mouth_speak_drop != speak_drop);

    kawaii_cache_.valid = true;
    kawaii_cache_.enabled = cfg_.enable_kawaii_face;
    kawaii_cache_.mtype = mtype;
    kawaii_cache_.cached_visible_mode = eff_mode;
    kawaii_cache_.left_cx = left_cx;
    kawaii_cache_.right_cx = right_cx;
    kawaii_cache_.eye_cy = eye_cy;
    kawaii_cache_.speak_drop = speak_drop;
    kawaii_cache_.eye_color_hex = eye_color_hex;
    kawaii_cache_.blush_opa = q_blush;

    if (!cfg_.enable_kawaii_face) {
        if (vis_dirty) {
            SetObjVisible(mouth_line_, false);
            SetObjVisible(mouth_ring_, false);
            SetObjVisible(mouth_tongue_, false);
            SetObjVisible(mouth_top_mask_, false);
            for (size_t i = 0; i < 3; ++i) {
                SetObjVisible(vomit_drops_[i], false);
            }
        }
        if (!prev_valid || kawaii_cache_.cached_blush_vis) {
            for (size_t i = 0; i < 3; ++i) {
                SetObjVisible(left_blush_lines_[i], false);
                SetObjVisible(right_blush_lines_[i], false);
            }
            kawaii_cache_.cached_blush_vis = false;
        }
        return;
    }

    const int32_t mx_i = (left_cx + right_cx) / 2;
    const int32_t my_i = eye_cy + 72 + speak_drop / 2;
    face_layout_.mouth_x=static_cast<float>(mx_i);
    face_layout_.mouth_y=static_cast<float>(my_i);
    const lv_color_t mcol = lv_color_hex(eye_color_hex);

    if (vis_dirty && mtype != KawaiiMouthType::kVomitStream) {
        for (size_t i = 0; i < 3; ++i) {
            SetObjVisible(vomit_drops_[i], false);
        }
    }

    if (mtype == KawaiiMouthType::kVomitStream) {
        if (vis_dirty) {
            SetObjVisible(mouth_line_, false);
            SetObjVisible(mouth_tongue_, false);
            SetObjVisible(mouth_top_mask_, false);
            SetObjVisible(mouth_ring_, true);
            lv_obj_set_style_bg_color(mouth_ring_, lv_color_hex(0x3B9E24U), 0);
            lv_obj_set_style_bg_opa(mouth_ring_, LV_OPA_COVER, 0);
            lv_obj_set_style_border_width(mouth_ring_, 3, 0);
            lv_obj_set_style_border_color(mouth_ring_, lv_color_hex(0x95FF5CU), 0);
            lv_obj_set_style_radius(mouth_ring_, LV_RADIUS_CIRCLE, 0);
            for (size_t i = 0; i < 3; ++i) {
                SetObjVisible(vomit_drops_[i], true);
            }
        }
        const int32_t heave = static_cast<int32_t>(std::lround(std::sin(anim_time_s_ * 14.0f) * 3.0f));
        const int32_t mw = 34 + heave;
        const int32_t mh = 26 - heave / 2;
        lv_obj_set_size(mouth_ring_, mw, mh);
        lv_obj_set_pos(mouth_ring_, mx_i - mw / 2, my_i - mh / 2);

        static constexpr int32_t kDropOffsetX[3] = {-10, 0, 9};
        for (size_t i = 0; i < 3; ++i) {
            const float ph = std::fmod(anim_time_s_ * 1.9f + static_cast<float>(i) * 0.33f, 1.0f);
            const int32_t dx = mx_i + kDropOffsetX[i] - 5;
            const int32_t dy = std::min<int32_t>(cfg_.screen_size_px - 36, my_i + 6 + static_cast<int32_t>(ph * 52.0f));
            lv_obj_set_pos(vomit_drops_[i], dx, dy);
            lv_obj_set_style_bg_opa(vomit_drops_[i], static_cast<lv_opa_t>((1.0f - ph * 0.65f) * 235.0f), 0);
        }
    } else if (mtype == KawaiiMouthType::kOpenLaugh) {
        // Rounded D-shaped open smile with enclosed tongue (no clip_corner layer!) and local ~44x10 upper lip
        const int32_t mw = 38;
        const int32_t mh = 28 + speak_drop;
        const int32_t rx = mx_i - mw / 2;
        const int32_t ry = my_i - mh / 3;
        const int32_t mask_h = mh / 3 + 3;

        if (vis_dirty) {
            SetObjVisible(mouth_ring_, true);
            SetObjVisible(mouth_tongue_, true);
            SetObjVisible(mouth_top_mask_, true);
            SetObjVisible(mouth_line_, true);
            lv_obj_set_style_bg_color(mouth_ring_, lv_color_hex(0xB82D5EU), 0);
            lv_obj_set_style_bg_opa(mouth_ring_, LV_OPA_COVER, 0);
            lv_obj_set_style_border_width(mouth_ring_, 3, 0);
            lv_obj_set_style_radius(mouth_ring_, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_size(mouth_tongue_, 20, 10);
        }
        if (shape_dirty || vis_dirty) {
            lv_obj_set_size(mouth_ring_, mw, mh);
            lv_obj_set_pos(mouth_tongue_, (mw - 20) / 2, mh - 14);
            lv_obj_set_size(mouth_top_mask_, mw + 6, mask_h);
        }
        if (col_dirty) {
            lv_obj_set_style_border_color(mouth_ring_, mcol, 0);
            lv_obj_set_style_line_color(mouth_line_, mcol, 0);
            kawaii_cache_.cached_mouth_color_hex = eye_color_hex;
        }
        lv_obj_set_pos(mouth_ring_, rx, ry);
        lv_obj_set_pos(mouth_top_mask_, rx - 3, ry - 2);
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
        if (vis_dirty) {
            SetObjVisible(mouth_line_, false);
            SetObjVisible(mouth_tongue_, false);
            SetObjVisible(mouth_top_mask_, false);
            SetObjVisible(mouth_ring_, true);
            lv_obj_set_style_bg_opa(mouth_ring_, LV_OPA_TRANSP, 0);
            lv_obj_set_style_border_width(mouth_ring_, 4, 0);
            lv_obj_set_style_radius(mouth_ring_, LV_RADIUS_CIRCLE, 0);
        }
        if (col_dirty) {
            lv_obj_set_style_border_color(mouth_ring_, mcol, 0);
            kawaii_cache_.cached_mouth_color_hex = eye_color_hex;
        }

        const int32_t dw = 18 + speak_drop / 2;
        const int32_t dh = 22 + speak_drop;
        if (shape_dirty || vis_dirty) {
            lv_obj_set_size(mouth_ring_, dw, dh);
        }
        lv_obj_set_pos(mouth_ring_, mx_i - dw / 2, my_i - dh / 2);
    } else if (mtype != KawaiiMouthType::kNone) {
        if (vis_dirty) {
            SetObjVisible(mouth_ring_, false);
            SetObjVisible(mouth_tongue_, false);
            SetObjVisible(mouth_top_mask_, false);
            SetObjVisible(mouth_line_, true);
        }
        if (col_dirty) {
            lv_obj_set_style_line_color(mouth_line_, mcol, 0);
            kawaii_cache_.cached_mouth_color_hex = eye_color_hex;
        }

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
    } else if (vis_dirty) {
        SetObjVisible(mouth_line_, false);
        SetObjVisible(mouth_ring_, false);
        SetObjVisible(mouth_tongue_, false);
        SetObjVisible(mouth_top_mask_, false);
    }

    // Move compact 10x16px anime '///' cheek blush strokes via lv_obj_set_pos only (zero lv_line_set_points!)
    const bool show_blush = (q_blush > 0U);
    if (!prev_valid || kawaii_cache_.cached_blush_vis != show_blush) {
        for (size_t i = 0; i < 3; ++i) {
            SetObjVisible(left_blush_lines_[i], show_blush);
            SetObjVisible(right_blush_lines_[i], show_blush);
        }
        kawaii_cache_.cached_blush_vis = show_blush;
    }
    if (show_blush) {
        const int32_t by = eye_cy + 62;
        const bool opa_dirty = (!prev_valid || kawaii_cache_.cached_blush_lines_opa != q_blush);
        for (size_t i = 0; i < 3; ++i) {
            const int32_t dx = static_cast<int32_t>(i) * 11 - 11;
            lv_obj_set_pos(left_blush_lines_[i], left_cx + dx - 5, by - 7);
            lv_obj_set_pos(right_blush_lines_[i], right_cx + dx - 5, by - 7);
            if (opa_dirty) {
                lv_obj_set_style_line_opa(left_blush_lines_[i], q_blush, 0);
                lv_obj_set_style_line_opa(right_blush_lines_[i], q_blush, 0);
            }
        }
        if (opa_dirty) {
            kawaii_cache_.cached_blush_lines_opa = q_blush;
        }
    }
}

} // namespace deskbot
