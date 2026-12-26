#pragma once

#include <lvgl.h>
#include <cstdint>
#include <cstring>

// Dark hardware cards from app/nemo_app/lib/core/theme/nemo_theme.dart.
// Use light semantic foregrounds against the AMOLED background.
namespace nemo_ui {
inline constexpr uint32_t canvas = 0x0B0B0E, card = 0x15171C, edge = 0x272A34;
inline constexpr uint32_t control = 0x272B33, pressed = 0x3B3E48, track = 0x383A44;
inline constexpr uint32_t accent = 0xFF5500, highlight = 0xFF7530, ink = 0x17120F;
inline constexpr uint32_t text = 0xF5F5F7, muted = 0xB7BBC5, secondary = 0xD1D5DB;
inline constexpr uint32_t good = 0x65D69B, online = 0x132820, warn = 0xFFD166, error = 0xFF8983;
inline constexpr uint32_t warm = 0x382018;

inline void Text(lv_obj_t* label, const char* value) {
    if (std::strcmp(lv_label_get_text(label), value) != 0) lv_label_set_text(label, value);
}

inline void Button(lv_obj_t* btn) {
    lv_obj_set_style_shadow_width(btn, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(btn, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(btn, lv_color_hex(pressed), LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(btn, lv_color_hex(control), LV_STATE_DISABLED);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_PART_MAIN);
}

// Animate a short distance on one non-interactive label, without an opacity
// layer or a second screen buffer. LVGL removes object animations on delete.
inline void Enter(lv_obj_t* obj, int32_t offset = 10) {
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, obj);
    lv_anim_set_values(&anim, offset, 0);
    lv_anim_set_duration(&anim, 150);
    lv_anim_set_path_cb(&anim, lv_anim_path_ease_out);
    lv_anim_set_exec_cb(&anim, [](void* target, int32_t dy) {
        lv_obj_set_style_translate_y(static_cast<lv_obj_t*>(target), dy, 0);
    });
    lv_anim_start(&anim);
}

// Keep hit targets stationary while the grip opens.
inline lv_obj_t* Grip(lv_obj_t* parent, bool bottom = true) {
    auto* grip = lv_obj_create(parent);
    lv_obj_remove_style_all(grip);
    lv_obj_remove_flag(grip, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(grip, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(grip, 24, 5);
    lv_obj_align(grip, bottom ? LV_ALIGN_BOTTOM_MID : LV_ALIGN_TOP_MID, 0, bottom ? -27 : 12);
    lv_obj_set_style_radius(grip, 3, 0);
    lv_obj_set_style_bg_color(grip, lv_color_hex(highlight), 0);
    lv_obj_set_style_bg_opa(grip, LV_OPA_COVER, 0);
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, grip);
    lv_anim_set_values(&anim, 24, 66);
    lv_anim_set_duration(&anim, 170);
    lv_anim_set_path_cb(&anim, lv_anim_path_ease_out);
    lv_anim_set_exec_cb(&anim, [](void* obj, int32_t width) {
        lv_obj_set_width(static_cast<lv_obj_t*>(obj), width);
    });
    lv_anim_start(&anim);
    return grip;
}

inline bool Vertical(int32_t dx, int32_t dy, int32_t threshold) {
    return dy >= threshold && dy * 4 > (dx < 0 ? -dx : dx) * 5;
}
} // namespace nemo_ui
