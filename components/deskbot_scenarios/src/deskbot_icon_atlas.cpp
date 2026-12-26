#include "deskbot_icon_atlas.h"

#include <algorithm>
#include <cmath>

namespace deskbot {

namespace {

constexpr float kPi = 3.14159265358979323846f;

#ifdef ESP_PLATFORM
constexpr bool kUseSoftShadow = false;     // ESP32-S3: disable expensive 2D shadow blur
constexpr bool kAllowPartRotation = false; // Avoid LVGL 9 ARGB8888 software rotation layers in PSRAM
constexpr bool kUseOutlineGlow = false;    // Avoid double-pass semi-transparent rounded outlines on ESP32-S3
constexpr float kBaseBoxPx = 80.0f;        // Tight container (45% smaller dirty-rect vs 108px)
#else
constexpr bool kUseSoftShadow = true;      // Desktop simulator: full soft neon blur
constexpr bool kAllowPartRotation = true;
constexpr bool kUseOutlineGlow = false;
constexpr float kBaseBoxPx = 108.0f;
#endif

inline int32_t RoundI(float v) {
    return static_cast<int32_t>(std::lround(v));
}

inline int32_t S(float px, float scale) {
    return std::max<int32_t>(1, RoundI(px * scale));
}

void MakePlainBox(lv_obj_t* obj) {
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
}

void SetVis(lv_obj_t* obj, bool vis) {
    if (obj == nullptr) {
        return;
    }
    if (vis) {
        lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    }
}

void ApplyPartCached(CompositeIconWidget& slot,
                     size_t idx,
                     uint8_t& used_mask,
                     int32_t x,
                     int32_t y,
                     int32_t w,
                     int32_t h,
                     int32_t radius,
                     uint32_t color_hex,
                     lv_opa_t bg_opa,
                     int32_t rot_decideg,
                     int32_t border_w,
                     uint32_t border_hex,
                     int32_t glow_w,
                     uint32_t glow_hex) {
    if (idx >= CompositeIconWidget::kMaxParts || slot.parts[idx] == nullptr) {
        return;
    }
    used_mask |= static_cast<uint8_t>(1U << idx);
    lv_obj_t* p = slot.parts[idx];
    auto& pc = slot.part_cache[idx];
    const bool force = !pc.valid;
    const int32_t cw = std::max<int32_t>(1, w);
    const int32_t ch = std::max<int32_t>(1, h);
    const int32_t eff_rot = kAllowPartRotation ? rot_decideg : 0;
    const lv_opa_t eff_opa = (!kUseSoftShadow && bg_opa >= 200U) ? static_cast<lv_opa_t>(LV_OPA_COVER) : bg_opa;

    if (force || !pc.vis) {
        SetVis(p, true);
        pc.vis = true;
    }
    if (force || x != pc.x || y != pc.y) {
        lv_obj_set_pos(p, x, y);
        pc.x = x;
        pc.y = y;
    }
    const bool size_changed = (force || cw != pc.w || ch != pc.h);
    if (size_changed) {
        lv_obj_set_size(p, cw, ch);
        pc.w = cw;
        pc.h = ch;
    }
    if (force || radius != pc.radius) {
        lv_obj_set_style_radius(p, radius, 0);
        pc.radius = radius;
    }
    if (force || color_hex != pc.color_hex) {
        lv_obj_set_style_bg_color(p, lv_color_hex(color_hex), 0);
        pc.color_hex = color_hex;
    }
    if (force || eff_opa != pc.bg_opa) {
        lv_obj_set_style_bg_opa(p, eff_opa, 0);
        pc.bg_opa = eff_opa;
    }
    if (force || border_w != pc.border_w) {
        lv_obj_set_style_border_width(p, border_w, 0);
        pc.border_w = border_w;
    }
    if (border_w > 0 && (force || border_hex != pc.border_hex)) {
        lv_obj_set_style_border_color(p, lv_color_hex(border_hex), 0);
        pc.border_hex = border_hex;
    }
    if (force || glow_w != pc.glow_w || glow_hex != pc.glow_hex) {
        if (glow_w > 0 && kUseSoftShadow) {
            if (force || glow_w != pc.glow_w) {
                lv_obj_set_style_shadow_width(p, glow_w, 0);
                lv_obj_set_style_shadow_spread(p, 1, 0);
                lv_obj_set_style_shadow_opa(p, LV_OPA_70, 0);
                lv_obj_set_style_shadow_ofs_x(p, 0, 0);
                lv_obj_set_style_shadow_ofs_y(p, 0, 0);
            }
            if (force || glow_hex != pc.glow_hex) {
                lv_obj_set_style_shadow_color(p, lv_color_hex(glow_hex), 0);
            }
        } else if (glow_w > 0 && kUseOutlineGlow) {
            const int32_t out_w = (glow_w >= 10) ? 3 : 2;
            if (force || pc.glow_w <= 0 || ((pc.glow_w >= 10) != (glow_w >= 10))) {
                lv_obj_set_style_outline_width(p, out_w, 0);
                lv_obj_set_style_outline_pad(p, 0, 0);
                lv_obj_set_style_outline_opa(p, LV_OPA_40, 0);
            }
            if (force || glow_hex != pc.glow_hex) {
                lv_obj_set_style_outline_color(p, lv_color_hex(glow_hex), 0);
            }
        } else if (force || pc.glow_w > 0) {
            if (kUseSoftShadow) {
                lv_obj_set_style_shadow_width(p, 0, 0);
                lv_obj_set_style_shadow_opa(p, LV_OPA_TRANSP, 0);
            } else {
                lv_obj_set_style_shadow_width(p, 0, 0);
                lv_obj_set_style_outline_width(p, 0, 0);
                lv_obj_set_style_outline_opa(p, LV_OPA_TRANSP, 0);
            }
        }
        pc.glow_w = glow_w;
        pc.glow_hex = glow_hex;
    }
    if (eff_rot != pc.rot_decideg || (size_changed && eff_rot != 0)) {
        lv_obj_set_style_transform_pivot_x(p, cw / 2, 0);
        lv_obj_set_style_transform_pivot_y(p, ch / 2, 0);
        lv_obj_set_style_transform_rotation(p, eff_rot, 0);
        pc.rot_decideg = eff_rot;
    }
    pc.valid = true;
}

inline void SetPartRect(CompositeIconWidget& slot,
                        size_t idx,
                        uint8_t& used_mask,
                        int32_t x,
                        int32_t y,
                        int32_t w,
                        int32_t h,
                        int32_t radius,
                        uint32_t color_hex,
                        lv_opa_t bg_opa = LV_OPA_COVER,
                        int32_t rot_decideg = 0,
                        int32_t border_w = 0,
                        uint32_t border_hex = 0) {
    ApplyPartCached(slot, idx, used_mask, x, y, w, h, radius, color_hex, bg_opa,
                    rot_decideg, border_w, border_hex, 0, 0U);
}

inline void SetNeonPart(CompositeIconWidget& slot,
                        size_t idx,
                        uint8_t& used_mask,
                        int32_t x,
                        int32_t y,
                        int32_t w,
                        int32_t h,
                        int32_t radius,
                        uint32_t glow_hex,
                        lv_opa_t bg_opa = LV_OPA_COVER,
                        int32_t rot_decideg = 0,
                        int32_t border_w = 0,
                        uint32_t tube_hex = 0xFFFFFFU,
                        int32_t glow_width = 14) {
    ApplyPartCached(slot, idx, used_mask, x, y, w, h, radius, glow_hex, bg_opa,
                    rot_decideg, border_w, tube_hex, glow_width, glow_hex);
}

PixelSpriteId IconToPixelSprite(IconType type) {
    switch (type) {
        case IconType::kPixSanta:     return PixelSpriteId::kSanta;
        case IconType::kPixCat:       return PixelSpriteId::kCat;
        case IconType::kPixDog:       return PixelSpriteId::kDog;
        case IconType::kPixButterfly: return PixelSpriteId::kButterfly;
        case IconType::kPixGhost:     return PixelSpriteId::kGhost;
        case IconType::kPixCoffee:    return PixelSpriteId::kCoffee;
        case IconType::kPixRamen:     return PixelSpriteId::kRamen;
        case IconType::kPixMusicNote: return PixelSpriteId::kMusicNote;
        case IconType::kPixMagnifier: return PixelSpriteId::kMagnifier;
        case IconType::kPixLaptop:    return PixelSpriteId::kLaptop;
        case IconType::kPixSun:       return PixelSpriteId::kSun;
        case IconType::kPixRainCloud: return PixelSpriteId::kRainCloud;
        case IconType::kPixCake:      return PixelSpriteId::kCake;
        case IconType::kPixGamePad:   return PixelSpriteId::kGamePad;
        case IconType::kPixFish:      return PixelSpriteId::kFish;
        case IconType::kPixHeart:     return PixelSpriteId::kHeart;
        case IconType::kPixVinyl:     return PixelSpriteId::kVinyl;
        case IconType::kPixBoombox:   return PixelSpriteId::kBoombox;
        case IconType::kPixGuitar:    return PixelSpriteId::kGuitar;
        case IconType::kPixDiscoBall: return PixelSpriteId::kDiscoBall;
        case IconType::kPixDjDeck:    return PixelSpriteId::kDjDeck;
        default:                      return PixelSpriteId::kNone;
    }
}

} // namespace

bool CreateCompositeIcon(lv_obj_t* parent, CompositeIconWidget& slot) {
    if (parent == nullptr) {
        return false;
    }
    slot.root = lv_obj_create(parent);
    MakePlainBox(slot.root);
    lv_obj_set_style_bg_opa(slot.root, LV_OPA_TRANSP, 0);
    const int32_t init_box = static_cast<int32_t>(kBaseBoxPx);
    lv_obj_set_size(slot.root, init_box, init_box);
    SetVis(slot.root, false);

    for (size_t i = 0; i < CompositeIconWidget::kMaxParts; ++i) {
        slot.parts[i] = lv_obj_create(slot.root);
        MakePlainBox(slot.parts[i]);
        SetVis(slot.parts[i], false);
        slot.part_cache[i] = CompositeIconWidget::PartCache{};
    }

    slot.sprite_img = lv_image_create(slot.root);
    lv_obj_clear_flag(slot.sprite_img, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(slot.sprite_img, LV_OBJ_FLAG_CLICKABLE);
    lv_image_set_antialias(slot.sprite_img, false);
    SetVis(slot.sprite_img, false);

    // Pre-scaled 3x3 (48x48) RGB565A8: stride = color plane width in bytes (48*2 = 96)
    slot.sprite_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    slot.sprite_dsc.header.cf = LV_COLOR_FORMAT_RGB565A8;
    slot.sprite_dsc.header.flags = 0;
    slot.sprite_dsc.header.w = kPixelSpriteScaledSize;
    slot.sprite_dsc.header.h = kPixelSpriteScaledSize;
    slot.sprite_dsc.header.stride = kPixelSpriteScaledSize * 2U;
    slot.sprite_dsc.data_size = kPixelSpriteRgb565A8Bytes;
    slot.sprite_dsc.data = slot.sprite_pixels;

    slot.visible = false;
    slot.sprite_vis = false;
    slot.active_type = IconType::kNone;
    slot.cached_sprite = PixelSpriteId::kNone;
    slot.cached_frame = 255;
    slot.cached_sprite_zoom = 0;
    slot.cached_sprite_shadow_hex = 0xFFFFFFFFU;
    slot.cached_root_x = -9999;
    slot.cached_root_y = -9999;
    slot.cached_root_box = init_box;
    return true;
}

void SetCompositeIconVisible(CompositeIconWidget& slot, bool visible) {
    if (slot.root == nullptr) {
        return;
    }
    if (slot.visible != visible) {
        SetVis(slot.root, visible);
        slot.visible = visible;
    }
    if (!visible) {
        slot.active_type = IconType::kNone;
    }
}

void UpdateCompositeIcon(CompositeIconWidget& slot,
                         IconType type,
                         float center_x,
                         float center_y,
                         uint32_t primary_hex,
                         uint32_t accent_hex,
                         float scale,
                         float anim_t_s,
                         float audio_rms,
                         const float* music_bands_5,
                         float beat_phase,
                         float bass_pulse) {
    if (slot.root == nullptr || type == IconType::kNone) {
        SetCompositeIconVisible(slot, false);
        return;
    }

    const float sc = std::clamp(scale, 0.35f, 2.2f);
    const int32_t box = S(kBaseBoxPx, sc);
    const int32_t mid = box / 2;
    const int32_t rx = RoundI(center_x) - mid;
    const int32_t ry = RoundI(center_y) - mid;

    SetCompositeIconVisible(slot, true);
    if (box != slot.cached_root_box) {
        lv_obj_set_size(slot.root, box, box);
        slot.cached_root_box = box;
    }
    if (rx != slot.cached_root_x || ry != slot.cached_root_y) {
        lv_obj_set_pos(slot.root, rx, ry);
        slot.cached_root_x = rx;
        slot.cached_root_y = ry;
    }

    // 1. Check if this IconType is a 16x16 2-frame Pixel Art Sprite (pre-scaled 48x48 RGB565A8)
    const PixelSpriteId sprite_id = IconToPixelSprite(type);
    if (sprite_id != PixelSpriteId::kNone) {
        for (size_t i = 0; i < CompositeIconWidget::kMaxParts; ++i) {
            if (slot.part_cache[i].vis) {
                SetVis(slot.parts[i], false);
                slot.part_cache[i].vis = false;
            }
        }

        const uint8_t frame = (music_bands_5 != nullptr)
                                  ? static_cast<uint8_t>((beat_phase < 0.5f) ? 0U : 1U)
                                  : static_cast<uint8_t>(static_cast<int>(anim_t_s * 3.5f) & 1);
        if (slot.cached_sprite != sprite_id ||
            slot.cached_frame != frame ||
            slot.cached_primary != primary_hex ||
            slot.cached_accent != accent_hex) {
            DecodePixelSpriteRgb565A8(sprite_id, frame, primary_hex, accent_hex, slot.sprite_pixels);
            lv_image_set_src(slot.sprite_img, &slot.sprite_dsc);
            lv_obj_invalidate(slot.sprite_img);
            slot.cached_sprite = sprite_id;
            slot.cached_frame = frame;
            slot.cached_primary = primary_hex;
            slot.cached_accent = accent_hex;
        }

        // Snap near-1.0 scale to exact 256 so LVGL hits 1:1 RGB565A8 fast-path without transform matrix
        const uint32_t zoom = (sc >= 0.88f && sc <= 1.15f)
                                  ? 256U
                                  : std::max<uint32_t>(128U, static_cast<uint32_t>(std::lround(256.0f * sc)));
        if (zoom != slot.cached_sprite_zoom || !slot.sprite_vis) {
            lv_image_set_scale(slot.sprite_img, zoom);
            lv_obj_center(slot.sprite_img);
            slot.cached_sprite_zoom = zoom;
        }
        if (kUseSoftShadow) {
            if (primary_hex != slot.cached_sprite_shadow_hex || !slot.sprite_vis) {
                lv_obj_set_style_shadow_width(slot.sprite_img, 12, 0);
                lv_obj_set_style_shadow_color(slot.sprite_img, lv_color_hex(primary_hex), 0);
                lv_obj_set_style_shadow_opa(slot.sprite_img, LV_OPA_50, 0);
                slot.cached_sprite_shadow_hex = primary_hex;
            }
        } else if (slot.cached_sprite_shadow_hex != 0U) {
            lv_obj_set_style_shadow_width(slot.sprite_img, 0, 0);
            slot.cached_sprite_shadow_hex = 0U;
        }
        if (!slot.sprite_vis) {
            SetVis(slot.sprite_img, true);
            slot.sprite_vis = true;
        }
        slot.active_type = type;
        return;
    }

    if (slot.sprite_vis) {
        SetVis(slot.sprite_img, false);
        slot.sprite_vis = false;
    }

#ifdef ESP_PLATFORM
    // Quantize decorative prop animation time to 30 Hz while keeping eyes at 60 Hz
    const float t_anim = std::floor(anim_t_s * 30.0f) * (1.0f / 30.0f);
#else
    const float t_anim = anim_t_s;
#endif

    uint8_t used_mask = 0;

    switch (type) {
        case IconType::kChristmasTree: {
            SetPartRect(slot, 0, used_mask, mid - S(5, sc), mid + S(20, sc), S(10, sc), S(14, sc), 2, 0x8D5524U);
            SetNeonPart(slot, 1, used_mask, mid - S(26, sc), mid + S(4, sc), S(52, sc), S(18, sc), S(8, sc), primary_hex, LV_OPA_COVER, 0, 2, 0xA6FFD8U, 10);
            SetNeonPart(slot, 2, used_mask, mid - S(20, sc), mid - S(10, sc), S(40, sc), S(18, sc), S(8, sc), primary_hex, LV_OPA_COVER, 0, 2, 0xA6FFD8U, 10);
            SetNeonPart(slot, 3, used_mask, mid - S(12, sc), mid - S(24, sc), S(24, sc), S(18, sc), S(8, sc), primary_hex, LV_OPA_COVER, 0, 2, 0xA6FFD8U, 10);
            const bool blink = (static_cast<int>(t_anim * 3.0f) % 2) == 0;
            SetNeonPart(slot, 4, used_mask, mid - S(6, sc), mid - S(34, sc), S(12, sc), S(12, sc), 2, accent_hex, LV_OPA_COVER, 450, 1, 0xFFFFFFU, 14);
            SetNeonPart(slot, 5, used_mask, mid - S(11, sc), mid + S(8, sc), S(7, sc), S(7, sc), LV_RADIUS_CIRCLE, blink ? 0xFF4757U : 0xFFE66DU, LV_OPA_COVER, 0, 0, 0, 8);
            SetNeonPart(slot, 6, used_mask, mid + S(6, sc), mid - S(4, sc), S(7, sc), S(7, sc), LV_RADIUS_CIRCLE, blink ? 0x4CF2FFU : 0xFF4757U, LV_OPA_COVER, 0, 0, 0, 8);
            break;
        }
        case IconType::kSantaHat: {
            SetNeonPart(slot, 0, used_mask, mid - S(20, sc), mid - S(20, sc), S(38, sc), S(28, sc), S(12, sc), primary_hex, LV_OPA_COVER, -180, 0, 0, 12);
            SetNeonPart(slot, 1, used_mask, mid - S(26, sc), mid + S(4, sc), S(52, sc), S(12, sc), LV_RADIUS_CIRCLE, accent_hex, LV_OPA_COVER, 0, 0, 0, 10);
            SetNeonPart(slot, 2, used_mask, mid + S(14, sc), mid - S(24, sc), S(14, sc), S(14, sc), LV_RADIUS_CIRCLE, accent_hex, LV_OPA_COVER, 0, 0, 0, 10);
            break;
        }
        case IconType::kLantern: {
            const float sway = std::sin(t_anim * 2.5f) * 60.0f;
            SetPartRect(slot, 0, used_mask, mid - S(2, sc), mid - S(34, sc), S(4, sc), S(10, sc), 2, accent_hex);
            SetPartRect(slot, 1, used_mask, mid - S(14, sc), mid - S(24, sc), S(28, sc), S(7, sc), 3, accent_hex);
            SetNeonPart(slot, 2, used_mask, mid - S(20, sc), mid - S(18, sc), S(40, sc), S(36, sc), S(16, sc), primary_hex, LV_OPA_COVER, RoundI(sway), 2, 0xFF9FB0U, 16);
            SetNeonPart(slot, 3, used_mask, mid - S(10, sc), mid - S(10, sc), S(20, sc), S(20, sc), LV_RADIUS_CIRCLE, accent_hex, LV_OPA_70, 0, 0, 0, 10);
            SetPartRect(slot, 4, used_mask, mid - S(12, sc), mid + S(18, sc), S(24, sc), S(6, sc), 3, accent_hex);
            SetNeonPart(slot, 5, used_mask, mid - S(3, sc), mid + S(24, sc), S(6, sc), S(14, sc), 3, accent_hex, LV_OPA_COVER, 0, 0, 0, 8);
            break;
        }
        case IconType::kBirthdayCake: {
            SetNeonPart(slot, 0, used_mask, mid - S(24, sc), mid + S(2, sc), S(48, sc), S(24, sc), S(6, sc), primary_hex, LV_OPA_COVER, 0, 0, 0, 10);
            SetPartRect(slot, 1, used_mask, mid - S(26, sc), mid - S(4, sc), S(52, sc), S(10, sc), LV_RADIUS_CIRCLE, accent_hex);
            SetPartRect(slot, 2, used_mask, mid - S(3, sc), mid - S(20, sc), S(6, sc), S(16, sc), 2, 0xFFF3B0U);
            const float flicker = 1.0f + 0.22f * std::sin(t_anim * 14.0f);
            SetNeonPart(slot, 3, used_mask, mid - S(5, sc), mid - S(32, sc), S(10, sc), S(12.0f * flicker, sc), LV_RADIUS_CIRCLE, 0xFF9F1CU, LV_OPA_COVER, 0, 0, 0, 14);
            SetPartRect(slot, 4, used_mask, mid - S(3, sc), mid - S(28, sc), S(6, sc), S(7, sc), LV_RADIUS_CIRCLE, 0xFFE66DU);
            break;
        }
        case IconType::kMusicNote: {
            const float ns = sc * (1.0f + bass_pulse * 0.12f);
            const int32_t tilt = RoundI(std::sin(t_anim * 4.5f) * 80.0f);
            SetNeonPart(slot, 0, used_mask, mid - S(20, ns), mid + S(8, ns), S(15, ns), S(12, ns), LV_RADIUS_CIRCLE, primary_hex, LV_OPA_COVER, 0, 1, 0xFFFFFFU, 12);
            SetNeonPart(slot, 1, used_mask, mid + S(4, ns), mid + S(4, ns), S(15, ns), S(12, ns), LV_RADIUS_CIRCLE, primary_hex, LV_OPA_COVER, 0, 1, 0xFFFFFFU, 12);
            SetNeonPart(slot, 2, used_mask, mid - S(8, ns), mid - S(18, ns), S(5, ns), S(32, ns), 2, primary_hex, LV_OPA_COVER, 0, 0, 0, 10);
            SetNeonPart(slot, 3, used_mask, mid + S(14, ns), mid - S(22, ns), S(5, ns), S(32, ns), 2, primary_hex, LV_OPA_COVER, 0, 0, 0, 10);
            SetNeonPart(slot, 4, used_mask, mid - S(8, ns), mid - S(22, ns), S(27, ns), S(7, ns), 3, accent_hex, LV_OPA_COVER, tilt, 1, 0xFFFFFFU, 12);
            break;
        }
        case IconType::kEqualizer: {
            static constexpr float kPhase[5] = {0.0f, 1.3f, 2.5f, 3.8f, 5.0f};
            for (int i = 0; i < 5; ++i) {
                float lvl = 0.0f;
                if (music_bands_5 != nullptr) {
                    lvl = std::clamp(music_bands_5[i], 0.08f, 1.0f);
                } else {
                    const float amp = std::max(0.20f, audio_rms);
                    const float wave = 0.35f + 0.65f * (0.5f + 0.5f * std::sin(t_anim * 11.0f + kPhase[i]));
                    lvl = wave * std::min(1.25f, 0.55f + amp);
                }
                const int32_t bh = S(10.0f + 44.0f * lvl, sc);
                const int32_t bx = mid - S(28, sc) + i * S(12, sc);
                const uint32_t col = (i % 2 == 0) ? primary_hex : accent_hex;
                SetNeonPart(slot, static_cast<size_t>(i), used_mask, bx, mid + S(26, sc) - bh, S(8, sc), bh, 4, col, LV_OPA_COVER, 0, 1, 0xE6FFFFU, 12);
            }
            break;
        }
        case IconType::kHeadphones: {
            const float hs = sc * (1.0f + bass_pulse * 0.08f);
            SetNeonPart(slot, 0, used_mask, mid - S(26, hs), mid - S(22, hs), S(52, hs), S(34, hs), LV_RADIUS_CIRCLE,
                        primary_hex, LV_OPA_TRANSP, 0, S(5, hs), primary_hex, 14);
            SetNeonPart(slot, 1, used_mask, mid - S(30, hs), mid - S(4, hs), S(14, hs), S(26, hs), S(7, hs), accent_hex, LV_OPA_COVER, 0, 2, 0xFFFFFFU, 14);
            SetNeonPart(slot, 2, used_mask, mid + S(16, hs), mid - S(4, hs), S(14, hs), S(26, hs), S(7, hs), accent_hex, LV_OPA_COVER, 0, 2, 0xFFFFFFU, 14);
            break;
        }
        case IconType::kCoffeeCup: {
            SetNeonPart(slot, 0, used_mask, mid - S(20, sc), mid - S(4, sc), S(36, sc), S(28, sc), S(8, sc), primary_hex, LV_OPA_COVER, 0, 0, 0, 10);
            SetPartRect(slot, 1, used_mask, mid + S(12, sc), mid + S(2, sc), S(14, sc), S(14, sc), LV_RADIUS_CIRCLE,
                        0, LV_OPA_TRANSP, 0, S(4, sc), primary_hex);
            SetPartRect(slot, 2, used_mask, mid - S(26, sc), mid + S(24, sc), S(48, sc), S(6, sc), LV_RADIUS_CIRCLE, accent_hex);
            const float st1 = std::fmod(t_anim * 0.9f, 1.0f);
            const float st2 = std::fmod(t_anim * 0.9f + 0.5f, 1.0f);
            SetPartRect(slot, 3, used_mask, mid - S(10, sc) + RoundI(std::sin(st1 * kPi * 2.0f) * 3.0f),
                        mid - S(14, sc) - RoundI(st1 * 18.0f * sc), S(5, sc), S(11, sc), LV_RADIUS_CIRCLE,
                        accent_hex, static_cast<lv_opa_t>((1.0f - st1) * 200.0f));
            SetPartRect(slot, 4, used_mask, mid + S(4, sc) + RoundI(std::cos(st2 * kPi * 2.0f) * 3.0f),
                        mid - S(14, sc) - RoundI(st2 * 18.0f * sc), S(5, sc), S(11, sc), LV_RADIUS_CIRCLE,
                        accent_hex, static_cast<lv_opa_t>((1.0f - st2) * 200.0f));
            break;
        }
        case IconType::kFoodBowl: {
            SetNeonPart(slot, 0, used_mask, mid - S(24, sc), mid + S(2, sc), S(48, sc), S(24, sc), S(12, sc), primary_hex, LV_OPA_COVER, 0, 0, 0, 10);
            SetPartRect(slot, 1, used_mask, mid - S(18, sc), mid - S(6, sc), S(36, sc), S(12, sc), LV_RADIUS_CIRCLE, accent_hex);
            SetPartRect(slot, 2, used_mask, mid - S(22, sc), mid - S(18, sc), S(42, sc), S(4, sc), 2, 0xE8C39EU, LV_OPA_COVER, -180);
            SetPartRect(slot, 3, used_mask, mid - S(20, sc), mid - S(12, sc), S(42, sc), S(4, sc), 2, 0xE8C39EU, LV_OPA_COVER, -120);
            SetPartRect(slot, 4, used_mask, mid - S(6, sc), mid - S(4, sc), S(10, sc), S(10, sc), LV_RADIUS_CIRCLE, 0xFF6B6BU);
            break;
        }
        case IconType::kSun: {
            const int32_t rot1 = RoundI(std::fmod(t_anim * 35.0f, 360.0f) * 10.0f);
            const int32_t rot2 = (rot1 + 450) % 3600;
            SetNeonPart(slot, 0, used_mask, mid - S(24, sc), mid - S(4, sc), S(48, sc), S(8, sc), LV_RADIUS_CIRCLE, accent_hex, LV_OPA_80, rot1, 0, 0, 12);
            SetNeonPart(slot, 1, used_mask, mid - S(4, sc), mid - S(24, sc), S(8, sc), S(48, sc), LV_RADIUS_CIRCLE, accent_hex, LV_OPA_80, rot1, 0, 0, 12);
            SetPartRect(slot, 2, used_mask, mid - S(22, sc), mid - S(4, sc), S(44, sc), S(8, sc), LV_RADIUS_CIRCLE, accent_hex, LV_OPA_60, rot2);
            SetNeonPart(slot, 3, used_mask, mid - S(14, sc), mid - S(14, sc), S(28, sc), S(28, sc), LV_RADIUS_CIRCLE, primary_hex, LV_OPA_COVER, 0, 2, 0xFFFBE6U, 16);
            break;
        }
        case IconType::kCloud: {
            SetNeonPart(slot, 0, used_mask, mid - S(26, sc), mid - S(2, sc), S(52, sc), S(22, sc), LV_RADIUS_CIRCLE, primary_hex, LV_OPA_COVER, 0, 0, 0, 10);
            SetPartRect(slot, 1, used_mask, mid - S(18, sc), mid - S(16, sc), S(24, sc), S(24, sc), LV_RADIUS_CIRCLE, primary_hex);
            SetPartRect(slot, 2, used_mask, mid - S(2, sc), mid - S(12, sc), S(22, sc), S(22, sc), LV_RADIUS_CIRCLE, accent_hex);
            break;
        }
        case IconType::kLightning: {
            const lv_opa_t flash = (std::sin(t_anim * 12.0f) > 0.25f) ? LV_OPA_COVER : LV_OPA_60;
            SetNeonPart(slot, 0, used_mask, mid - S(4, sc), mid - S(22, sc), S(16, sc), S(18, sc), 3, primary_hex, flash, 250, 1, 0xFFFFFFU, 16);
            SetNeonPart(slot, 1, used_mask, mid - S(10, sc), mid - S(6, sc), S(20, sc), S(8, sc), 2, accent_hex, flash, 0, 0, 0, 14);
            SetNeonPart(slot, 2, used_mask, mid - S(8, sc), mid - S(2, sc), S(14, sc), S(20, sc), 3, primary_hex, flash, 250, 1, 0xFFFFFFU, 16);
            break;
        }
        case IconType::kUmbrella: {
            SetNeonPart(slot, 0, used_mask, mid - S(28, sc), mid - S(18, sc), S(56, sc), S(24, sc), S(24, sc), primary_hex, LV_OPA_COVER, 0, 2, 0xD8F8FFU, 14);
            SetPartRect(slot, 1, used_mask, mid - S(2, sc), mid - S(22, sc), S(4, sc), S(44, sc), 2, accent_hex);
            SetPartRect(slot, 2, used_mask, mid - S(2, sc), mid + S(16, sc), S(10, sc), S(10, sc), LV_RADIUS_CIRCLE,
                        0, LV_OPA_TRANSP, 0, S(3, sc), accent_hex);
            break;
        }
        case IconType::kFan: {
            const int32_t rot = RoundI(std::fmod(t_anim * 340.0f, 360.0f) * 10.0f);
            SetNeonPart(slot, 0, used_mask, mid - S(26, sc), mid - S(7, sc), S(52, sc), S(14, sc), LV_RADIUS_CIRCLE, primary_hex, LV_OPA_90, rot, 1, 0xE6FFFFU, 12);
            SetNeonPart(slot, 1, used_mask, mid - S(7, sc), mid - S(26, sc), S(14, sc), S(52, sc), LV_RADIUS_CIRCLE, primary_hex, LV_OPA_90, rot, 1, 0xE6FFFFU, 12);
            SetNeonPart(slot, 2, used_mask, mid - S(9, sc), mid - S(9, sc), S(18, sc), S(18, sc), LV_RADIUS_CIRCLE, accent_hex, LV_OPA_COVER, 0, 0, 0, 10);
            break;
        }
        case IconType::kWave: {
            const int32_t dx = RoundI(std::sin(t_anim * 3.0f) * 6.0f * sc);
            SetNeonPart(slot, 0, used_mask, mid - S(32, sc) + dx, mid - S(10, sc), S(64, sc), S(9, sc), LV_RADIUS_CIRCLE, primary_hex, LV_OPA_COVER, 0, 0, 0, 12);
            SetNeonPart(slot, 1, used_mask, mid - S(28, sc) - dx, mid + S(2, sc), S(56, sc), S(9, sc), LV_RADIUS_CIRCLE, accent_hex, LV_OPA_COVER, 0, 0, 0, 12);
            SetPartRect(slot, 2, used_mask, mid - S(22, sc) + dx, mid + S(14, sc), S(44, sc), S(8, sc), LV_RADIUS_CIRCLE, primary_hex, LV_OPA_70);
            break;
        }
        case IconType::kPopcorn: {
            SetNeonPart(slot, 0, used_mask, mid - S(18, sc), mid - S(4, sc), S(36, sc), S(30, sc), S(6, sc), primary_hex, LV_OPA_COVER, 0, 0, 0, 10);
            SetPartRect(slot, 1, used_mask, mid - S(8, sc), mid - S(4, sc), S(6, sc), S(30, sc), 2, accent_hex);
            SetPartRect(slot, 2, used_mask, mid + S(4, sc), mid - S(4, sc), S(6, sc), S(30, sc), 2, accent_hex);
            SetPartRect(slot, 3, used_mask, mid - S(18, sc), mid - S(16, sc), S(16, sc), S(16, sc), LV_RADIUS_CIRCLE, 0xFFF3B0U);
            SetPartRect(slot, 4, used_mask, mid - S(4, sc), mid - S(20, sc), S(16, sc), S(16, sc), LV_RADIUS_CIRCLE, 0xFFE66DU);
            SetPartRect(slot, 5, used_mask, mid + S(4, sc), mid - S(14, sc), S(14, sc), S(14, sc), LV_RADIUS_CIRCLE, 0xFFF3B0U);
            break;
        }
        case IconType::kMagnifier: {
            SetNeonPart(slot, 0, used_mask, mid - S(20, sc), mid - S(20, sc), S(34, sc), S(34, sc), LV_RADIUS_CIRCLE,
                        accent_hex, LV_OPA_30, 0, S(5, sc), primary_hex, 14);
            SetNeonPart(slot, 1, used_mask, mid + S(8, sc), mid + S(8, sc), S(20, sc), S(7, sc), LV_RADIUS_CIRCLE,
                        primary_hex, LV_OPA_COVER, 450, 0, 0, 10);
            SetPartRect(slot, 2, used_mask, mid - S(12, sc), mid - S(12, sc), S(8, sc), S(8, sc), LV_RADIUS_CIRCLE, 0xFFFFFFU, LV_OPA_70);
            break;
        }
        case IconType::kLaptop: {
            SetNeonPart(slot, 0, used_mask, mid - S(24, sc), mid - S(20, sc), S(48, sc), S(32, sc), S(5, sc),
                        0x0D1522U, LV_OPA_COVER, 0, S(3, sc), primary_hex, 12);
            const int32_t bar_w1 = S(16.0f + 14.0f * (0.5f + 0.5f * std::sin(t_anim * 5.0f)), sc);
            const int32_t bar_w2 = S(14.0f + 16.0f * (0.5f + 0.5f * std::cos(t_anim * 4.2f)), sc);
            SetNeonPart(slot, 1, used_mask, mid - S(16, sc), mid - S(11, sc), bar_w1, S(5, sc), 2, accent_hex, LV_OPA_COVER, 0, 0, 0, 8);
            SetNeonPart(slot, 2, used_mask, mid - S(16, sc), mid - S(2, sc), bar_w2, S(5, sc), 2, primary_hex, LV_OPA_COVER, 0, 0, 0, 8);
            SetNeonPart(slot, 3, used_mask, mid - S(30, sc), mid + S(13, sc), S(60, sc), S(7, sc), 3, primary_hex, LV_OPA_COVER, 0, 0, 0, 10);
            break;
        }
        case IconType::kThoughtBubbles: {
            const float b0 = 0.6f + 0.4f * std::sin(t_anim * 3.5f);
            const float b1 = 0.6f + 0.4f * std::sin(t_anim * 3.5f - 0.8f);
            const float b2 = 0.6f + 0.4f * std::sin(t_anim * 3.5f - 1.6f);
            SetNeonPart(slot, 0, used_mask, mid - S(18, sc), mid + S(10, sc), S(8, sc), S(8, sc), LV_RADIUS_CIRCLE,
                        primary_hex, static_cast<lv_opa_t>(b0 * 240.0f), 0, 0, 0, 10);
            SetNeonPart(slot, 1, used_mask, mid - S(8, sc), mid - S(2, sc), S(14, sc), S(14, sc), LV_RADIUS_CIRCLE,
                        primary_hex, static_cast<lv_opa_t>(b1 * 240.0f), 0, 0, 0, 12);
            SetNeonPart(slot, 2, used_mask, mid + S(4, sc), mid - S(22, sc), S(24, sc), S(22, sc), LV_RADIUS_CIRCLE,
                        accent_hex, static_cast<lv_opa_t>(b2 * 245.0f), 0, 2, 0xFFFFFFU, 14);
            break;
        }
        case IconType::kLightbulb: {
            const float glow = 0.78f + 0.22f * std::sin(t_anim * 6.0f);
            SetNeonPart(slot, 0, used_mask, mid - S(16, sc), mid - S(22, sc), S(32, sc), S(32, sc), LV_RADIUS_CIRCLE,
                        primary_hex, static_cast<lv_opa_t>(glow * 255.0f), 0, 2, 0xFFFBE6U, 18);
            SetPartRect(slot, 1, used_mask, mid - S(9, sc), mid + S(6, sc), S(18, sc), S(10, sc), 3, primary_hex);
            SetPartRect(slot, 2, used_mask, mid - S(7, sc), mid + S(17, sc), S(14, sc), S(6, sc), 3, accent_hex);
            SetNeonPart(slot, 3, used_mask, mid - S(28, sc), mid - S(10, sc), S(8, sc), S(4, sc), 2, accent_hex, LV_OPA_90, -250, 0, 0, 8);
            SetNeonPart(slot, 4, used_mask, mid + S(20, sc), mid - S(10, sc), S(8, sc), S(4, sc), 2, accent_hex, LV_OPA_90, 250, 0, 0, 8);
            SetNeonPart(slot, 5, used_mask, mid - S(2, sc), mid - S(34, sc), S(4, sc), S(9, sc), 2, accent_hex, LV_OPA_COVER, 0, 0, 0, 8);
            break;
        }
        case IconType::kButterfly: {
            const float flap = 0.35f + 0.65f * std::fabs(std::sin(t_anim * 9.5f));
            const int32_t wing_w = S(20.0f * flap, sc);
            SetNeonPart(slot, 0, used_mask, mid - wing_w - S(2, sc), mid - S(18, sc), wing_w, S(20, sc), LV_RADIUS_CIRCLE, primary_hex, LV_OPA_COVER, 0, 0, 0, 10);
            SetNeonPart(slot, 1, used_mask, mid + S(2, sc), mid - S(18, sc), wing_w, S(20, sc), LV_RADIUS_CIRCLE, primary_hex, LV_OPA_COVER, 0, 0, 0, 10);
            SetPartRect(slot, 2, used_mask, mid - S(14.0f * flap, sc) - S(2, sc), mid + S(2, sc), S(14.0f * flap, sc), S(14, sc), LV_RADIUS_CIRCLE, accent_hex);
            SetPartRect(slot, 3, used_mask, mid + S(2, sc), mid + S(2, sc), S(14.0f * flap, sc), S(14, sc), LV_RADIUS_CIRCLE, accent_hex);
            SetPartRect(slot, 4, used_mask, mid - S(2, sc), mid - S(16, sc), S(4, sc), S(32, sc), LV_RADIUS_CIRCLE, 0x222A3AU);
            break;
        }
        case IconType::kMiniCat: {
            const int32_t leg_step = RoundI(std::sin(t_anim * 11.0f) * 4.0f * sc);
            const int32_t tail_rot = RoundI(-350.0f + std::sin(t_anim * 6.0f) * 200.0f);
            SetNeonPart(slot, 0, used_mask, mid - S(20, sc), mid - S(4, sc), S(32, sc), S(18, sc), S(9, sc), primary_hex, LV_OPA_COVER, 0, 0, 0, 10);
            SetPartRect(slot, 1, used_mask, mid + S(6, sc), mid - S(16, sc), S(20, sc), S(18, sc), LV_RADIUS_CIRCLE, primary_hex);
            SetPartRect(slot, 2, used_mask, mid + S(7, sc), mid - S(22, sc), S(7, sc), S(9, sc), 2, accent_hex, LV_OPA_COVER, -150);
            SetPartRect(slot, 3, used_mask, mid + S(18, sc), mid - S(22, sc), S(7, sc), S(9, sc), 2, accent_hex, LV_OPA_COVER, 150);
            SetPartRect(slot, 4, used_mask, mid - S(30, sc), mid - S(14, sc), S(14, sc), S(5, sc), LV_RADIUS_CIRCLE, accent_hex, LV_OPA_COVER, tail_rot);
            SetPartRect(slot, 5, used_mask, mid - S(14, sc) + leg_step, mid + S(12, sc), S(6, sc), S(12, sc), 3, primary_hex);
            SetPartRect(slot, 6, used_mask, mid + S(2, sc) - leg_step, mid + S(12, sc), S(6, sc), S(12, sc), 3, primary_hex);
            break;
        }
        case IconType::kToyBall: {
            const int32_t rot = RoundI(std::fmod(t_anim * 180.0f, 360.0f) * 10.0f);
            SetNeonPart(slot, 0, used_mask, mid - S(16, sc), mid - S(16, sc), S(32, sc), S(32, sc), LV_RADIUS_CIRCLE, primary_hex, LV_OPA_COVER, 0, 2, 0xFFFFFFU, 14);
            SetPartRect(slot, 1, used_mask, mid - S(14, sc), mid - S(4, sc), S(28, sc), S(8, sc), LV_RADIUS_CIRCLE, accent_hex, LV_OPA_COVER, rot);
            break;
        }
        case IconType::kHourglass: {
            const float sand = 0.5f + 0.5f * std::sin(t_anim * 1.4f);
            SetNeonPart(slot, 0, used_mask, mid - S(18, sc), mid - S(26, sc), S(36, sc), S(5, sc), 2, primary_hex, LV_OPA_COVER, 0, 0, 0, 10);
            SetNeonPart(slot, 1, used_mask, mid - S(18, sc), mid + S(21, sc), S(36, sc), S(5, sc), 2, primary_hex, LV_OPA_COVER, 0, 0, 0, 10);
            SetPartRect(slot, 2, used_mask, mid - S(14, sc), mid - S(20, sc), S(28, sc), S(18, sc), S(8, sc),
                        0x101826U, LV_OPA_COVER, 0, S(3, sc), primary_hex);
            SetPartRect(slot, 3, used_mask, mid - S(14, sc), mid + S(2, sc), S(28, sc), S(18, sc), S(8, sc),
                        0x101826U, LV_OPA_COVER, 0, S(3, sc), primary_hex);
            SetNeonPart(slot, 4, used_mask, mid - S(9, sc), mid + S(18, sc) - S(12.0f * sand, sc), S(18, sc), S(12.0f * sand, sc), 4, accent_hex, LV_OPA_COVER, 0, 0, 0, 8);
            break;
        }
        case IconType::kBatteryBolt: {
            const float charge = std::fmod(t_anim * 0.65f, 1.0f);
            SetNeonPart(slot, 0, used_mask, mid - S(24, sc), mid - S(14, sc), S(44, sc), S(28, sc), S(6, sc),
                        0x0D1A14U, LV_OPA_COVER, 0, S(3, sc), primary_hex, 14);
            SetPartRect(slot, 1, used_mask, mid + S(20, sc), mid - S(6, sc), S(5, sc), S(12, sc), 2, primary_hex);
            SetNeonPart(slot, 2, used_mask, mid - S(19, sc), mid - S(9, sc), S(8.0f + 26.0f * charge, sc), S(18, sc), 3, primary_hex, LV_OPA_COVER, 0, 0, 0, 10);
            SetNeonPart(slot, 3, used_mask, mid - S(3, sc), mid - S(8, sc), S(8, sc), S(16, sc), 2, accent_hex, LV_OPA_COVER, 250, 1, 0xFFFFFFU, 10);
            break;
        }
        case IconType::kDizzyStars: {
            for (int i = 0; i < 3; ++i) {
                const float a = t_anim * 4.5f + static_cast<float>(i) * (kPi * 2.0f / 3.0f);
                const int32_t sx = mid + RoundI(std::cos(a) * 26.0f * sc) - S(6, sc);
                const int32_t sy = mid + RoundI(std::sin(a) * 10.0f * sc) - S(6, sc);
                SetNeonPart(slot, static_cast<size_t>(i), used_mask, sx, sy, S(12, sc), S(12, sc), 2, (i == 0) ? accent_hex : primary_hex, LV_OPA_COVER, 450, 1, 0xFFFFFFU, 12);
            }
            break;
        }
        case IconType::kNeonHeart: {
            const float pulse = 1.0f + 0.10f * std::sin(t_anim * 5.5f);
            const float hs = sc * pulse;
            SetNeonPart(slot, 0, used_mask, mid - S(19, hs), mid - S(15, hs), S(22, hs), S(22, hs), LV_RADIUS_CIRCLE, primary_hex, LV_OPA_COVER, 0, 2, accent_hex, 14);
            SetNeonPart(slot, 1, used_mask, mid - S(3, hs), mid - S(15, hs), S(22, hs), S(22, hs), LV_RADIUS_CIRCLE, primary_hex, LV_OPA_COVER, 0, 2, accent_hex, 14);
            SetNeonPart(slot, 2, used_mask, mid - S(13, hs), mid - S(7, hs), S(26, hs), S(26, hs), 4, primary_hex, LV_OPA_COVER, 450, 0, 0, 14);
            SetPartRect(slot, 3, used_mask, mid - S(10, hs), mid - S(10, hs), S(6, hs), S(6, hs), LV_RADIUS_CIRCLE, 0xFFFFFFU, LV_OPA_80);
            break;
        }
        case IconType::kNeonBolt: {
            const float flicker = 0.78f + 0.22f * std::sin(t_anim * 10.0f);
            const lv_opa_t op = static_cast<lv_opa_t>(flicker * 255.0f);
            SetNeonPart(slot, 0, used_mask, mid - S(2, sc), mid - S(26, sc), S(16, sc), S(24, sc), 4, primary_hex, op, 220, 2, accent_hex, 16);
            SetNeonPart(slot, 1, used_mask, mid - S(12, sc), mid - S(5, sc), S(24, sc), S(8, sc), 3, primary_hex, op, 0, 1, 0xFFFFFFU, 16);
            SetNeonPart(slot, 2, used_mask, mid - S(10, sc), mid - S(1, sc), S(15, sc), S(25, sc), 4, primary_hex, op, 220, 2, accent_hex, 16);
            break;
        }
        case IconType::kNeonStar: {
            const int32_t rot = RoundI(std::fmod(t_anim * 28.0f, 360.0f) * 10.0f);
            const float pulse = 0.85f + 0.15f * std::sin(t_anim * 5.0f);
            SetNeonPart(slot, 0, used_mask, mid - S(24 * pulse, sc), mid - S(5, sc), S(48 * pulse, sc), S(10, sc), LV_RADIUS_CIRCLE, primary_hex, LV_OPA_COVER, rot, 1, accent_hex, 16);
            SetNeonPart(slot, 1, used_mask, mid - S(5, sc), mid - S(24 * pulse, sc), S(10, sc), S(48 * pulse, sc), LV_RADIUS_CIRCLE, primary_hex, LV_OPA_COVER, rot, 1, accent_hex, 16);
            SetNeonPart(slot, 2, used_mask, mid - S(10, sc), mid - S(10, sc), S(20, sc), S(20, sc), LV_RADIUS_CIRCLE, accent_hex, LV_OPA_COVER, 0, 2, 0xFFFFFFU, 14);
            break;
        }
        case IconType::kNeonWifi: {
            const int phase = static_cast<int>(t_anim * 3.0f) % 4;
            SetNeonPart(slot, 0, used_mask, mid - S(5, sc), mid + S(12, sc), S(10, sc), S(10, sc), LV_RADIUS_CIRCLE, primary_hex, LV_OPA_COVER, 0, 0, 0, 14);
            SetNeonPart(slot, 1, used_mask, mid - S(14, sc), mid + S(1, sc), S(28, sc), S(20, sc), LV_RADIUS_CIRCLE,
                        primary_hex, LV_OPA_TRANSP, 0, S(4, sc), (phase >= 1) ? primary_hex : accent_hex, (phase >= 1) ? 14 : 4);
            SetNeonPart(slot, 2, used_mask, mid - S(24, sc), mid - S(10, sc), S(48, sc), S(32, sc), LV_RADIUS_CIRCLE,
                        primary_hex, LV_OPA_TRANSP, 0, S(4, sc), (phase >= 2) ? primary_hex : 0x26384AU, (phase >= 2) ? 14 : 2);
            SetPartRect(slot, 3, used_mask, mid - S(28, sc), mid + S(14, sc), S(56, sc), S(16, sc), 2, 0x000000U, LV_OPA_COVER);
            SetNeonPart(slot, 4, used_mask, mid - S(5, sc), mid + S(12, sc), S(10, sc), S(10, sc), LV_RADIUS_CIRCLE, accent_hex, LV_OPA_COVER, 0, 0, 0, 14);
            break;
        }
        case IconType::kNeonMoon: {
            SetNeonPart(slot, 0, used_mask, mid - S(20, sc), mid - S(20, sc), S(40, sc), S(40, sc), LV_RADIUS_CIRCLE, primary_hex, LV_OPA_COVER, 0, 2, accent_hex, 16);
            SetPartRect(slot, 1, used_mask, mid - S(8, sc), mid - S(22, sc), S(34, sc), S(34, sc), LV_RADIUS_CIRCLE, 0x000000U);
            SetNeonPart(slot, 2, used_mask, mid + S(12, sc), mid - S(16, sc), S(8, sc), S(8, sc), 2, accent_hex, LV_OPA_COVER, 450, 0, 0, 10);
            break;
        }
        case IconType::kKawaiiAnger: {
            const float pulse = 0.88f + 0.16f * std::sin(t_anim * 9.0f);
            const float ks = sc * pulse;
            SetNeonPart(slot, 0, used_mask, mid - S(16, ks), mid - S(12, ks), S(12, ks), S(12, ks), S(4, ks), 0x000000U, LV_OPA_TRANSP, 0, S(3, ks), primary_hex, 10);
            SetNeonPart(slot, 1, used_mask, mid + S(4, ks), mid - S(12, ks), S(12, ks), S(12, ks), S(4, ks), 0x000000U, LV_OPA_TRANSP, 0, S(3, ks), primary_hex, 10);
            SetNeonPart(slot, 2, used_mask, mid - S(16, ks), mid + S(4, ks), S(12, ks), S(12, ks), S(4, ks), 0x000000U, LV_OPA_TRANSP, 0, S(3, ks), primary_hex, 10);
            SetNeonPart(slot, 3, used_mask, mid + S(4, ks), mid + S(4, ks), S(12, ks), S(12, ks), S(4, ks), 0x000000U, LV_OPA_TRANSP, 0, S(3, ks), primary_hex, 10);
            break;
        }
        case IconType::kVinylDisc: {
            const float vs = sc * (1.0f + bass_pulse * 0.06f);
            const float spin = (music_bands_5 != nullptr) ? (beat_phase * 360.0f) : std::fmod(t_anim * 120.0f, 360.0f);
            const int32_t rot = RoundI(spin * 10.0f);
            // Outer dark vinyl disc with glowing rim
            SetNeonPart(slot, 0, used_mask, mid - S(26, vs), mid - S(26, vs), S(52, vs), S(52, vs), LV_RADIUS_CIRCLE, 0x10141EU, LV_OPA_COVER, 0, 2, primary_hex, 14);
            // Groove ring
            SetPartRect(slot, 1, used_mask, mid - S(18, vs), mid - S(18, vs), S(36, vs), S(36, vs), LV_RADIUS_CIRCLE, 0x000000U, LV_OPA_TRANSP, 0, 1, 0x35465CU);
            // Rotating specular glint bar
            SetPartRect(slot, 2, used_mask, mid - S(20, vs), mid - S(2, vs), S(40, vs), S(4, vs), 2, 0xFFFFFFU, LV_OPA_40, rot);
            // Center label & spindle hole
            SetNeonPart(slot, 3, used_mask, mid - S(10, vs), mid - S(10, vs), S(20, vs), S(20, vs), LV_RADIUS_CIRCLE, accent_hex, LV_OPA_COVER, 0, 1, 0xFFFFFFU, 10);
            SetPartRect(slot, 4, used_mask, mid - S(3, vs), mid - S(3, vs), S(6, vs), S(6, vs), LV_RADIUS_CIRCLE, 0x080A10U, LV_OPA_COVER);
            break;
        }
        case IconType::kDiscoBall: {
            const float ds = sc * (1.0f + bass_pulse * 0.08f);
            const int phase = (music_bands_5 != nullptr)
                                  ? ((beat_phase < 0.5f) ? 0 : 1)
                                  : (static_cast<int>(t_anim * 4.0f) & 1);
            SetPartRect(slot, 0, used_mask, mid - S(2, ds), mid - S(34, ds), S(4, ds), S(12, ds), 2, 0xD8E4FFU);
            SetNeonPart(slot, 1, used_mask, mid - S(22, ds), mid - S(22, ds), S(44, ds), S(44, ds), LV_RADIUS_CIRCLE, primary_hex, LV_OPA_COVER, 0, 2, 0xFFFFFFU, 16);
            // 6 sparkling mirror facets alternating on half-beat
            static constexpr int8_t kFx[6] = {-13, 3, -15, 5, -9, 1};
            static constexpr int8_t kFy[6] = {-13, -13, -2, -2, 9, 9};
            for (int i = 0; i < 6; ++i) {
                const bool lit = (((i + phase) & 1) == 0);
                const uint32_t fcol = lit ? 0xFFFFFFU : accent_hex;
                SetPartRect(slot, static_cast<size_t>(2 + i), used_mask,
                            mid + S(kFx[i], ds), mid + S(kFy[i], ds),
                            S(9, ds), S(8, ds), 2, fcol, lit ? LV_OPA_COVER : LV_OPA_70);
            }
            break;
        }
        case IconType::kSpeakerSub: {
            const float sub = (music_bands_5 != nullptr) ? std::clamp(music_bands_5[0], 0.0f, 1.0f) : bass_pulse;
            const float cone_sc = sc * (1.0f + sub * 0.22f);
            SetNeonPart(slot, 0, used_mask, mid - S(24, sc), mid - S(28, sc), S(48, sc), S(56, sc), S(10, sc), 0x101622U, LV_OPA_COVER, 0, 2, primary_hex, 12);
            SetNeonPart(slot, 1, used_mask, mid - S(18, cone_sc), mid - S(14, cone_sc), S(36, cone_sc), S(36, cone_sc), LV_RADIUS_CIRCLE, primary_hex, LV_OPA_TRANSP, 0, S(3, sc), accent_hex, 12);
            SetNeonPart(slot, 2, used_mask, mid - S(9, cone_sc), mid - S(5, cone_sc), S(18, cone_sc), S(18, cone_sc), LV_RADIUS_CIRCLE, accent_hex, LV_OPA_COVER, 0, 1, 0xFFFFFFU, 10);
            SetPartRect(slot, 3, used_mask, mid - S(4, sc), mid - S(23, sc), S(8, sc), S(5, sc), LV_RADIUS_CIRCLE, accent_hex);
            break;
        }
        case IconType::kSoundWave: {
            // 7 symmetric waveform bars driven by 5-band spectrum (or sine wave fallback)
            static constexpr int kBandMap[7] = {4, 2, 1, 0, 1, 2, 4};
            for (int i = 0; i < 7; ++i) {
                float lvl = 0.0f;
                if (music_bands_5 != nullptr) {
                    lvl = std::clamp(music_bands_5[kBandMap[i]], 0.12f, 1.0f);
                } else {
                    lvl = 0.25f + 0.70f * (0.5f + 0.5f * std::sin(t_anim * 9.0f - static_cast<float>(std::abs(i - 3)) * 0.9f));
                }
                const int32_t bh = S(10.0f + 44.0f * lvl, sc);
                const int32_t bx = mid - S(28, sc) + i * S(8, sc);
                const uint32_t col = ((i & 1) == 0) ? primary_hex : accent_hex;
                SetNeonPart(slot, static_cast<size_t>(i), used_mask, bx, mid - bh / 2, S(6, sc), bh, 3, col, LV_OPA_COVER, 0, 0, 0, 10);
            }
            break;
        }
        case IconType::kNeonSpotlight: {
            const float sw = (music_bands_5 != nullptr)
                                 ? std::sin(beat_phase * kPi * 2.0f)
                                 : std::sin(t_anim * 2.4f);
            const int32_t r1 = -280 + RoundI(sw * 180.0f);
            const int32_t r2 = 280 - RoundI(sw * 180.0f);
            const lv_opa_t op = static_cast<lv_opa_t>(110 + RoundI(bass_pulse * 110.0f));
            SetNeonPart(slot, 0, used_mask, mid - S(18, sc), mid - S(26, sc), S(14, sc), S(58, sc), 6, primary_hex, op, r1, 0, 0, 14);
            SetNeonPart(slot, 1, used_mask, mid + S(4, sc), mid - S(26, sc), S(14, sc), S(58, sc), 6, accent_hex, op, r2, 0, 0, 14);
            break;
        }
        case IconType::kNone:
        case IconType::kCount:
        default:
            break;
    }

    // Hide only unused parts that were previously visible (eliminates hide-all/show-all thrashing)
    for (size_t i = 0; i < CompositeIconWidget::kMaxParts; ++i) {
        if (slot.part_cache[i].vis && (used_mask & static_cast<uint8_t>(1U << i)) == 0U) {
            SetVis(slot.parts[i], false);
            slot.part_cache[i].vis = false;
        }
    }
    slot.active_type = type;
}

} // namespace deskbot
