#pragma once
#include <lvgl.h>
#include <algorithm>
#include <cstdint>

// Same Nayuki encoder linked by Deskbot's existing pairing screen.
extern "C" {
bool qrcodegen_encodeText(const char*, uint8_t[], uint8_t[], int, int, int, int, bool);
int qrcodegen_getSize(const uint8_t[]);
bool qrcodegen_getModule(const uint8_t[], int, int);
}

namespace nemo_ui {
// Integer module size and four white modules on every side. Merge horizontal
// black runs and skip rows outside the current partial framebuffer strip.
inline void DrawQr(lv_event_t* event, const uint8_t* matrix) {
    auto* layer = lv_event_get_layer(event);
    if (!layer || !matrix || !matrix[0]) return;
    const int n = qrcodegen_getSize(matrix);
    lv_area_t box{};
    lv_obj_get_coords(static_cast<lv_obj_t*>(lv_event_get_current_target(event)), &box);
    const int width = lv_area_get_width(&box), height = lv_area_get_height(&box);
    const int scale = std::min(width, height) / (n + 8);
    if (scale < 1) return;
    const int left = box.x1 + (width - scale*n)/2, top = box.y1 + (height - scale*n)/2;
    lv_draw_rect_dsc_t black;
    lv_draw_rect_dsc_init(&black);
    black.bg_color = lv_color_black();
    black.bg_opa = LV_OPA_COVER;
    for (int y = 0; y < n; ++y) {
        const int row = top + y*scale;
        if (row + scale <= layer->_clip_area.y1 || row > layer->_clip_area.y2) continue;
        for (int x = 0; x < n;) {
            if (!qrcodegen_getModule(matrix, x, y)) { ++x; continue; }
            const int start = x++;
            while (x < n && qrcodegen_getModule(matrix, x, y)) ++x;
            lv_area_t run{left + start*scale, row, left + x*scale - 1, row + scale - 1};
            lv_draw_rect(layer, &black, &run);
        }
    }
}
} // namespace nemo_ui
