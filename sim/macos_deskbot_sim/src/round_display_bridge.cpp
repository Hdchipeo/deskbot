#include "round_display_bridge.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace deskbot_sim {

RoundDisplayBridge::~RoundDisplayBridge() {
    if (screen_tex_ != nullptr) {
        SDL_DestroyTexture(screen_tex_);
        screen_tex_ = nullptr;
    }
    if (bezel_mask_tex_ != nullptr) {
        SDL_DestroyTexture(bezel_mask_tex_);
        bezel_mask_tex_ = nullptr;
    }
}

bool RoundDisplayBridge::Init(SDL_Renderer* renderer, int32_t window_x, int32_t window_y) {
    win_x_ = window_x;
    win_y_ = window_y;

    framebuffer_.assign(static_cast<size_t>(kRes * kRes), 0U);
    lvgl_draw_buf_.assign(static_cast<size_t>(kRes * 80), 0U);

    disp_ = lv_display_create(kRes, kRes);
    if (disp_ == nullptr) {
        return false;
    }

    lv_display_set_color_format(disp_, LV_COLOR_FORMAT_RGB565);
    lv_display_set_user_data(disp_, this);
    lv_display_set_flush_cb(disp_, FlushCb);
    lv_display_set_buffers(disp_,
                           lvgl_draw_buf_.data(),
                           nullptr,
                           static_cast<uint32_t>(lvgl_draw_buf_.size() * sizeof(uint16_t)),
                           LV_DISPLAY_RENDER_MODE_PARTIAL);

    lv_display_add_event_cb(disp_, Co5300RounderCb, LV_EVENT_INVALIDATE_AREA, nullptr);

    // Event-driven indev guarantees zero dropped taps even for sub-millisecond macOS trackpad clicks
    lv_display_set_default(disp_);
    indev_ = lv_indev_create();
    lv_indev_set_type(indev_, LV_INDEV_TYPE_POINTER);
    lv_indev_set_display(indev_, disp_);
    lv_indev_set_user_data(indev_, this);
    lv_indev_set_read_cb(indev_, TouchReadCb);
    lv_indev_set_mode(indev_, LV_INDEV_MODE_EVENT);

    if (renderer != nullptr) {
        screen_tex_ = SDL_CreateTexture(renderer,
                                        SDL_PIXELFORMAT_RGB565,
                                        SDL_TEXTUREACCESS_STREAMING,
                                        kRes, kRes);
        if (screen_tex_ == nullptr) {
            return false;
        }
        BuildBezelOverlayTexture(renderer);
    }
    return true;
}

void RoundDisplayBridge::Co5300RounderCb(lv_event_t* e) {
    auto* area = static_cast<lv_area_t*>(lv_event_get_param(e));
    if (area == nullptr) {
        return;
    }
    area->x1 = (area->x1 >> 1) << 1;
    area->y1 = (area->y1 >> 1) << 1;
    area->x2 = ((area->x2 >> 1) << 1) + 1;
    area->y2 = ((area->y2 >> 1) << 1) + 1;
}

void RoundDisplayBridge::FlushCb(lv_display_t* disp, const lv_area_t* area, uint8_t* px_map) {
    auto* self = static_cast<RoundDisplayBridge*>(lv_display_get_user_data(disp));
    if (self == nullptr || area == nullptr || px_map == nullptr) {
        lv_display_flush_ready(disp);
        return;
    }

    const int32_t x1 = std::max<int32_t>(0, area->x1);
    const int32_t y1 = std::max<int32_t>(0, area->y1);
    const int32_t x2 = std::min<int32_t>(kRes - 1, area->x2);
    const int32_t y2 = std::min<int32_t>(kRes - 1, area->y2);

    if ((x1 & 1) != 0 || (y1 & 1) != 0 || (x2 & 1) != 1 || (y2 & 1) != 1) {
        self->stats_.all_aligned_2px = false;
    }

    const int32_t copy_w = x2 - x1 + 1;
    const auto* src = reinterpret_cast<const uint16_t*>(px_map);
    const int32_t src_stride = area->x2 - area->x1 + 1;

    for (int32_t y = y1; y <= y2; ++y) {
        uint16_t* dst_row = &self->framebuffer_[static_cast<size_t>(y * kRes + x1)];
        const uint16_t* src_row = src + static_cast<size_t>((y - area->y1) * src_stride + (x1 - area->x1));
        std::memcpy(dst_row, src_row, static_cast<size_t>(copy_w) * sizeof(uint16_t));
    }

    self->stats_.flushes_in_window++;
    self->stats_.last_x1 = x1;
    self->stats_.last_y1 = y1;
    self->stats_.last_x2 = x2;
    self->stats_.last_y2 = y2;
    self->tex_dirty_ = true;

    lv_display_flush_ready(disp);
}

void RoundDisplayBridge::TouchReadCb(lv_indev_t* indev, lv_indev_data_t* data) {
    auto* self = static_cast<RoundDisplayBridge*>(lv_indev_get_user_data(indev));
    if (self == nullptr) {
        return;
    }
    data->point.x = self->touch_x_;
    data->point.y = self->touch_y_;
    data->state = self->touch_pressed_ ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

bool RoundDisplayBridge::HitTestCircle(int32_t win_x, int32_t win_y, int32_t& out_x, int32_t& out_y) const {
    const int32_t lx = win_x - win_x_;
    const int32_t ly = win_y - win_y_;
    const float dx = static_cast<float>(lx) - static_cast<float>(kRes) * 0.5f;
    const float dy = static_cast<float>(ly) - static_cast<float>(kRes) * 0.5f;
    const float r = static_cast<float>(kRes) * 0.5f;
    if ((dx * dx + dy * dy) <= (r * r)) {
        out_x = std::clamp<int32_t>(lx, 0, kRes - 1);
        out_y = std::clamp<int32_t>(ly, 0, kRes - 1);
        return true;
    }
    return false;
}

void RoundDisplayBridge::SetTouchState(int32_t disp_x, int32_t disp_y, bool pressed) {
    touch_x_ = std::clamp<int32_t>(disp_x, 0, kRes - 1);
    touch_y_ = std::clamp<int32_t>(disp_y, 0, kRes - 1);
    touch_pressed_ = pressed;
    if (indev_ != nullptr) {
        lv_indev_read(indev_);
    }
}

void RoundDisplayBridge::BuildBezelOverlayTexture(SDL_Renderer* renderer) {
    constexpr int32_t kPad = 20;
    constexpr int32_t kSize = kRes + kPad * 2;
    const float cx = static_cast<float>(kSize) * 0.5f;
    const float cy = static_cast<float>(kSize) * 0.5f;
    const float r_inner = static_cast<float>(kRes) * 0.5f;
    const float r_bezel_outer = r_inner + 14.0f;

    std::vector<uint32_t> pixels(static_cast<size_t>(kSize * kSize), 0U);
    for (int32_t y = 0; y < kSize; ++y) {
        for (int32_t x = 0; x < kSize; ++x) {
            const float dx = (static_cast<float>(x) + 0.5f) - cx;
            const float dy = (static_cast<float>(y) + 0.5f) - cy;
            const float d = std::sqrt(dx * dx + dy * dy);

            uint8_t r = 16, g = 19, b = 26, a = 255;
            if (d < r_inner - 1.0f) {
                a = 0;
            } else if (d <= r_inner + 1.5f) {
                const float t = std::clamp((d - (r_inner - 1.0f)) / 2.5f, 0.0f, 1.0f);
                r = 36; g = 42; b = 54;
                a = static_cast<uint8_t>(t * 255.0f);
            } else if (d <= r_bezel_outer) {
                const float shade = 0.5f - 0.5f * ((dx + dy) / (r_bezel_outer * 1.414f));
                const uint8_t base = static_cast<uint8_t>(28 + shade * 38);
                r = base;
                g = static_cast<uint8_t>(base + 3);
                b = static_cast<uint8_t>(base + 9);
                a = 255;
            }
            pixels[static_cast<size_t>(y * kSize + x)] =
                (static_cast<uint32_t>(a) << 24) |
                (static_cast<uint32_t>(r) << 16) |
                (static_cast<uint32_t>(g) << 8) |
                static_cast<uint32_t>(b);
        }
    }

    bezel_mask_tex_ = SDL_CreateTexture(renderer,
                                        SDL_PIXELFORMAT_ARGB8888,
                                        SDL_TEXTUREACCESS_STATIC,
                                        kSize, kSize);
    SDL_SetTextureBlendMode(bezel_mask_tex_, SDL_BLENDMODE_BLEND);
    SDL_UpdateTexture(bezel_mask_tex_, nullptr, pixels.data(), kSize * static_cast<int>(sizeof(uint32_t)));
}

void RoundDisplayBridge::RenderToSdl(SDL_Renderer* renderer, bool show_debug_overlay) {
    if (renderer == nullptr || screen_tex_ == nullptr) {
        return;
    }

    if (tex_dirty_) {
        SDL_UpdateTexture(screen_tex_, nullptr, framebuffer_.data(), kRes * static_cast<int>(sizeof(uint16_t)));
        tex_dirty_ = false;
    }

    const SDL_Rect dst{win_x_, win_y_, kRes, kRes};
    SDL_RenderCopy(renderer, screen_tex_, nullptr, &dst);

    if (bezel_mask_tex_ != nullptr) {
        const SDL_Rect bezel_dst{win_x_ - 20, win_y_ - 20, kRes + 40, kRes + 40};
        SDL_RenderCopy(renderer, bezel_mask_tex_, nullptr, &bezel_dst);
    }

    if (show_debug_overlay) {
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer, 46, 232, 154, 150);
        const float cx = static_cast<float>(win_x_) + static_cast<float>(kRes) * 0.5f;
        const float cy = static_cast<float>(win_y_) + static_cast<float>(kRes) * 0.5f;
        for (int deg = 0; deg < 360; deg += 4) {
            const float rad = static_cast<float>(deg) * 3.14159265f / 180.0f;
            const int px = static_cast<int>(cx + std::cos(rad) * 222.0f);
            const int py = static_cast<int>(cy + std::sin(rad) * 222.0f);
            SDL_RenderDrawPoint(renderer, px, py);
        }

        SDL_SetRenderDrawColor(renderer, 255, 196, 0, 210);
        const SDL_Rect dirty_rect{
            win_x_ + stats_.last_x1,
            win_y_ + stats_.last_y1,
            stats_.last_x2 - stats_.last_x1 + 1,
            stats_.last_y2 - stats_.last_y1 + 1
        };
        SDL_RenderDrawRect(renderer, &dirty_rect);
    }
}

void RoundDisplayBridge::UpdatePerSecondStats() {
    stats_.flushes_per_sec = stats_.flushes_in_window;
    stats_.flushes_in_window = 0;
}

} // namespace deskbot_sim
