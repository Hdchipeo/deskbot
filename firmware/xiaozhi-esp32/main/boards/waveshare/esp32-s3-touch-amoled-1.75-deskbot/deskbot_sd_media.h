#pragma once

#include "deskbot_sd_storage.h"

#include <cstddef>
#include <cstdint>
#include <lvgl.h>
#include <string>

namespace deskbot_fw {

enum class MediaLayer : uint8_t {
    kBackground = 0, // Placed inside eyes background layer (behind eyes)
    kForeground = 1  // Placed inside eyes foreground layer (in front of eyes)
};

// Renders GIF, PNG, and RGB565 .bin media files directly from microSD (/sdcard/media/)
// across two independent Z-order layers (Background behind eyes & Foreground in front of eyes)
// using LVGL 9.5 FS STDIO ('S:/...') and PSRAM image cache.
// Caller must hold LVGL DisplayLockGuard when calling Init(), Show(), Hide(), or Tick().
class DeskbotSdMediaOverlay {
public:
    static constexpr uint16_t kMaxGifDimPx = 360U;
    static constexpr size_t   kMinPsramForDualGifBytes = 768U * 1024U;

    DeskbotSdMediaOverlay() = default;
    ~DeskbotSdMediaOverlay() = default;

    DeskbotSdMediaOverlay(const DeskbotSdMediaOverlay&) = delete;
    DeskbotSdMediaOverlay& operator=(const DeskbotSdMediaOverlay&) = delete;

    bool Init(lv_obj_t* bg_parent, lv_obj_t* fg_parent, DeskbotSdStorage* sd);
    bool Init(lv_obj_t* parent, DeskbotSdStorage* sd) { return Init(parent, parent, sd); }

    // Shows a relative media asset on the specified layer (e.g. "gifs/meme/wow.gif", "gifs/bg/rain.gif").
    // placement: 0=top, 1=center, 2=bottom. duration_ms == 0 means stay until Hide().
    bool Show(MediaLayer layer,
              const char* rel_path,
              uint8_t placement = 1U,
              uint32_t duration_ms = 0U,
              uint8_t opacity = LV_OPA_COVER);

    // Legacy foreground helper preserved for existing callers.
    bool Show(const char* rel_path, uint8_t placement = 1U, uint32_t duration_ms = 0U) {
        return Show(MediaLayer::kForeground, rel_path, placement, duration_ms, LV_OPA_COVER);
    }

    void Hide(MediaLayer layer);
    void Hide() { Hide(MediaLayer::kForeground); }
    void HideAll();
    void Tick(uint32_t now_ms);

    bool IsVisible(MediaLayer layer) const;
    bool IsVisible() const {
        return bg_.visible || fg_.visible;
    }

    // Thread-safe recursive scan of /sdcard/media/{gifs,sprites,wallpapers,eyes} (does not touch LVGL).
    std::string ListMediaFilesJson(const char* folder_filter = "all", size_t max_items = 64U) const;
    std::string SearchMediaJson(const char* query,
                                const char* folder_filter = "all",
                                size_t max_items = 16U) const;

private:
    struct LayerSlot {
        lv_obj_t* img_obj = nullptr;
        lv_obj_t* gif_obj = nullptr;
        char      active_lv_path[136]{};
        bool      visible = false;
        bool      showing_gif = false;
        bool      has_deadline = false;
        uint32_t  hide_deadline_ms = 0U;
    };

    bool InitLayerSlot(lv_obj_t* parent, LayerSlot& slot);
    void HideLayerSlot(LayerSlot& slot);
    bool ResolveMediaPath(const char* rel_path, char* out_sd_rel, size_t out_sz) const;
    static void ApplyAlignment(lv_obj_t* obj, uint8_t placement);
    void ScanMediaDirRecursive(const char* sd_rel_dir,
                               const char* prefix,
                               const char* query_ci,
                               int depth,
                               std::string& out,
                               size_t& count,
                               size_t cap) const;

    DeskbotSdStorage* sd_ = nullptr;
    LayerSlot bg_{};
    LayerSlot fg_{};
    bool initialized_ = false;
};

} // namespace deskbot_fw
