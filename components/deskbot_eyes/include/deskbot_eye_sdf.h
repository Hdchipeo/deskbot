#pragma once

#include <cstddef>
#include <cstdint>

namespace deskbot {

inline constexpr int32_t kEyeBufW = 124;
inline constexpr int32_t kEyeBufH = 160;
inline constexpr size_t kEyeBufPixels = static_cast<size_t>(kEyeBufW * kEyeBufH);

// Input parameter vector describing one eye shape for Smooth-SDF RGB565 rasterization.
// Zero dynamic allocation; supports independent top/bottom radii (EMO Wayfarer Cool lens)
// and polynomial smooth-max fillet cuts for organic happy/laughing/sad/angry corners.
struct EyeSdfParams {
    float    width_px = 86.0f;
    float    height_px = 122.0f;
    float    r_top_px = 38.0f;
    float    r_bot_px = 38.0f;
    float    upper_lid = 0.0f;
    float    lower_lid = 0.0f;
    float    brow_angle_deg = 0.0f;
    float    upper_fillet_px = 13.0f;
    float    lower_fillet_px = 16.0f;
    uint32_t eye_color_hex = 0x35DCFFU;
    bool     has_pupil = false;
    float    pupil_ox = 0.0f;
    float    pupil_oy = 0.0f;
    float    pupil_radius = 12.0f;
    uint32_t pupil_color_hex = 0x0A101AU;
    bool     cool_sheen = false;
    float    sheen_phase = -2.0f;
    bool     spiral_active = false;
    float    spiral_phase = 0.0f;
    bool     enable_inner_depth = true;
    bool     scanline_fx = false;
    float    roll_deg = 0.0f;
};

// Rasterizes one eye centered inside a kEyeBufW x kEyeBufH RGB565 buffer (black = 0x0000).
// Optional out_vis_y0 / out_vis_h / out_vis_x0 / out_vis_w report the tight visible bounding box
// so blitting only touches non-black pixels inside [vis_x0..vis_x0+vis_w, vis_y0..vis_y0+vis_h].
void RenderEyeSdfRgb565(const EyeSdfParams& params,
                        uint16_t out_rgb565[kEyeBufPixels],
                        int32_t* out_vis_y0 = nullptr,
                        int32_t* out_vis_h = nullptr,
                        int32_t* out_vis_x0 = nullptr,
                        int32_t* out_vis_w = nullptr);

// Mirrors only the visible horizontal band [y0, y0 + h) so symmetric emotions compute SDF only once.
void MirrorEyeRgb565HorizontalRows(const uint16_t src_rgb565[kEyeBufPixels],
                                   uint16_t dst_rgb565[kEyeBufPixels],
                                   int32_t y0,
                                   int32_t h);

// Sub-pixel dirty check to skip redundant CPU rasterization when springs have settled.
bool AreEyeSdfParamsNearEqual(const EyeSdfParams& a, const EyeSdfParams& b);

// True when `right` is an exact horizontal mirror of `left` (symmetric brow angles, no asymmetric features).
bool AreEyeSdfParamsHorizontalMirror(const EyeSdfParams& left, const EyeSdfParams& right);

// Compact bounded PSRAM-only LRU cache storing lossless RLE-16 visible eye SDF rows.
// Zero internal/DMA SRAM usage; gracefully disables when PSRAM headroom is below kMinFreePsramBytes.
class EyeSdfCache {
public:
    static constexpr size_t kMaxEntries = 8U;
    static constexpr size_t kPoolBytes = 24U * 1024U; // 24 KiB hard cap (PSRAM only)
    static constexpr size_t kMinFreePsramBytes = 200U * 1024U;

    EyeSdfCache() = default;
    ~EyeSdfCache();

    EyeSdfCache(const EyeSdfCache&) = delete;
    EyeSdfCache& operator=(const EyeSdfCache&) = delete;

    bool Lookup(const EyeSdfParams& params,
                uint16_t out_rgb565[kEyeBufPixels],
                int32_t& out_vis_y0,
                int32_t& out_vis_h,
                int32_t& out_vis_x0,
                int32_t& out_vis_w);

    bool Store(const EyeSdfParams& params,
               const uint16_t src_rgb565[kEyeBufPixels],
               int32_t vis_y0,
               int32_t vis_h,
               int32_t vis_x0,
               int32_t vis_w);

    void Clear();
    uint32_t Hits() const { return hits_; }
    uint32_t Misses() const { return misses_; }
    size_t PoolUsedBytes() const { return pool_used_; }
    size_t EntryCount() const { return entry_count_; }

private:
    struct Entry {
        bool         valid = false;
        EyeSdfParams params{};
        int16_t      vis_x0 = 0;
        int16_t      vis_w = 0;
        int16_t      vis_y0 = 0;
        int16_t      vis_h = 0;
        uint32_t     lru_tick = 0U;
        uint32_t     offset = 0U; // in uint16_t words
        uint16_t     word_len = 0U;
    };

    bool EnsurePool();
    void Compact();
    void EvictLru();

    uint16_t* pool_ = nullptr;
    size_t    pool_cap_words_ = 0U;
    size_t    pool_used_ = 0U; // bytes
    Entry     entries_[kMaxEntries]{};
    size_t    entry_count_ = 0U;
    uint32_t  tick_ = 0U;
    uint32_t  hits_ = 0U;
    uint32_t  misses_ = 0U;
};

} // namespace deskbot
