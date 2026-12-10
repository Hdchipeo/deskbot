#pragma once

#include "deskbot_pixel_sprites.h"
#include "deskbot_scenario_types.h"
#include <lvgl.h>
#include <cstddef>
#include <cstdint>

namespace deskbot {

// Pre-allocated composite vector + glowing neon + 16x16 (3x3 -> 48x48 RGB565A8) pixel sprite slot.
// Zero heap allocation after CreateCompositeIcon(); never uses lv_arc.
struct CompositeIconWidget {
    static constexpr size_t kMaxParts = 8;

    struct PartCache {
        bool     valid = false;
        bool     vis = false;
        int32_t  x = 0;
        int32_t  y = 0;
        int32_t  w = 0;
        int32_t  h = 0;
        int32_t  radius = -1;
        uint32_t color_hex = 0xFFFFFFFFU;
        lv_opa_t bg_opa = 0;
        int32_t  rot_decideg = 0;
        int32_t  border_w = -1;
        uint32_t border_hex = 0xFFFFFFFFU;
        int32_t  glow_w = -1;
        uint32_t glow_hex = 0xFFFFFFFFU;
    };

    lv_obj_t*      root = nullptr;
    lv_obj_t*      parts[kMaxParts]{};
    PartCache      part_cache[kMaxParts]{};
    lv_obj_t*      sprite_img = nullptr;
    lv_image_dsc_t sprite_dsc{};
    alignas(4) uint8_t sprite_pixels[kPixelSpriteRgb565A8Bytes]{};

    bool          visible = false;
    bool          sprite_vis = false;
    IconType      active_type = IconType::kNone;
    PixelSpriteId cached_sprite = PixelSpriteId::kNone;
    uint8_t       cached_frame = 255;
    uint32_t      cached_primary = 0xFFFFFFFFU;
    uint32_t      cached_accent = 0xFFFFFFFFU;
    uint32_t      cached_sprite_zoom = 0;
    uint32_t      cached_sprite_shadow_hex = 0xFFFFFFFFU;
    int32_t       cached_root_x = -9999;
    int32_t       cached_root_y = -9999;
    int32_t       cached_root_box = -1;
};

// Creates a pre-allocated CompositeIconWidget on `parent` (initially hidden).
bool CreateCompositeIcon(lv_obj_t* parent, CompositeIconWidget& slot);

// Shows or hides the composite icon container cleanly.
void SetCompositeIconVisible(CompositeIconWidget& slot, bool visible);

// Shapes and animates the pre-allocated primitives or pixel sprite for `type`.
void UpdateCompositeIcon(CompositeIconWidget& slot,
                         IconType type,
                         float center_x,
                         float center_y,
                         uint32_t primary_hex,
                         uint32_t accent_hex,
                         float scale,
                         float anim_t_s,
                         float audio_rms,
                         const float* music_bands_5 = nullptr,
                         float beat_phase = 0.0f,
                         float bass_pulse = 0.0f);

} // namespace deskbot
