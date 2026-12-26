#pragma once

#include <SDL.h>
#include <lvgl.h>
#include <cstdint>
#include <vector>

namespace deskbot_sim {

struct FlushStats {
    uint32_t flushes_in_window = 0;
    uint32_t flushes_per_sec = 0;
    int32_t  last_x1 = 0;
    int32_t  last_y1 = 0;
    int32_t  last_x2 = 0;
    int32_t  last_y2 = 0;
    bool     all_aligned_2px = true;
};

// Emulates the Waveshare 1.75" CO5300 Round AMOLED (466x466, RGB565, 2px even alignment)
// inside an SDL2 renderer with a circular bezel mask and event-driven CST9217 touch routing.
class RoundDisplayBridge {
public:
    static constexpr int32_t kRes = 466;

    RoundDisplayBridge() = default;
    ~RoundDisplayBridge();

    RoundDisplayBridge(const RoundDisplayBridge&) = delete;
    RoundDisplayBridge& operator=(const RoundDisplayBridge&) = delete;

    bool Init(SDL_Renderer* renderer, int32_t window_x, int32_t window_y);

    lv_display_t* GetDisplay() const { return disp_; }
    lv_obj_t* GetScreen() const { return disp_ ? lv_display_get_screen_active(disp_) : nullptr; }

    bool HitTestCircle(int32_t win_x, int32_t win_y, int32_t& out_x, int32_t& out_y) const;
    void SetTouchState(int32_t disp_x, int32_t disp_y, bool pressed);

    void RenderToSdl(SDL_Renderer* renderer, bool show_debug_overlay);

    void UpdatePerSecondStats();
    const FlushStats& GetStats() const { return stats_; }
    const std::vector<uint16_t>& Framebuffer() const { return framebuffer_; }

    static void Co5300RounderCb(lv_event_t* e);

private:
    static void FlushCb(lv_display_t* disp, const lv_area_t* area, uint8_t* px_map);
    static void TouchReadCb(lv_indev_t* indev, lv_indev_data_t* data);

    void BuildBezelOverlayTexture(SDL_Renderer* renderer);

    lv_display_t* disp_ = nullptr;
    lv_indev_t* indev_ = nullptr;

    std::vector<uint16_t> lvgl_draw_buf_;
    std::vector<uint16_t> framebuffer_;

    SDL_Texture* screen_tex_ = nullptr;
    SDL_Texture* bezel_mask_tex_ = nullptr;

    int32_t win_x_ = 0;
    int32_t win_y_ = 0;
    bool tex_dirty_ = true;

    int32_t touch_x_ = kRes / 2;
    int32_t touch_y_ = kRes / 2;
    bool touch_pressed_ = false;

    FlushStats stats_{};
};

} // namespace deskbot_sim
