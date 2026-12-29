#include "deskbot_graphics_v2_compositor.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef ESP_PLATFORM
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#endif

namespace deskbot {

namespace {

#ifdef ESP_PLATFORM
constexpr const char* kGfxV2Tag = "DeskbotGfxV2";
#endif

uint64_t CompNowUs() {
#ifdef ESP_PLATFORM
    return static_cast<uint64_t>(esp_timer_get_time());
#else
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
#endif
}

float SmoothStep01(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

constexpr int32_t kCanvasSize = 466;

bool HasSuffixIgnoreCase(const char* str, const char* suffix) {
    if (!str || !suffix) return false;
    const size_t slen = std::strlen(str);
    const size_t suflen = std::strlen(suffix);
    if (slen < suflen) return false;
    const char* tail = str + (slen - suflen);
    for (size_t i = 0; i < suflen; ++i) {
        if (std::tolower(static_cast<unsigned char>(tail[i])) !=
            std::tolower(static_cast<unsigned char>(suffix[i]))) {
            return false;
        }
    }
    return true;
}

int32_t AlignEven(int32_t v) {
    return v & ~1;
}

lv_area_t UnionArea(const lv_area_t& a, const lv_area_t& b) {
    return lv_area_t{
        std::min(a.x1, b.x1),
        std::min(a.y1, b.y1),
        std::max(a.x2, b.x2),
        std::max(a.y2, b.y2),
    };
}

    // UBSan-safe 4-byte word compare to reduce PSRAM bus transactions vs byte-wise memcmp.
    inline bool BytesEqualFast(const uint8_t* a, const uint8_t* b, size_t n) {
        size_t i = 0U;
        for (; i + 4U <= n; i += 4U) {
            uint32_t va = 0U;
            uint32_t vb = 0U;
            std::memcpy(&va, a + i, 4U);
            std::memcpy(&vb, b + i, 4U);
            if (va != vb) return false;
        }
        for (; i < n; ++i) {
            if (a[i] != b[i]) return false;
        }
        return true;
    }

    // Rev.12.1: compute up to 2 disjoint vertical dirty bands (split when >= 16 clean rows separate changes)
    // so distant prop changes never coalesce into one oversized bbox overlapping the eyes.
    static constexpr int32_t kBandSplitGapRows = 16;
    size_t ComputeRgb565A8DiffBands(const uint8_t* old_data,
                                   const uint8_t* new_data,
                                   uint16_t w,
                                   uint16_t h,
                                   int32_t ux1,
                                   int32_t uy1,
                                   int32_t ux2,
                                   int32_t uy2,
                                   lv_area_t out_bands[2],
                                   const uint32_t* old_row_sigs = nullptr,
                                   const uint32_t* new_row_sigs = nullptr) {
        if (!old_data || !new_data || w == 0U || h == 0U || ux1 > ux2 || uy1 > uy2) {
            return 0U;
        }
        ux1 = std::max<int32_t>(0, ux1);
        uy1 = std::max<int32_t>(0, uy1);
        ux2 = std::min<int32_t>(static_cast<int32_t>(w) - 1, ux2);
        uy2 = std::min<int32_t>(static_cast<int32_t>(h) - 1, uy2);
        if (ux1 > ux2 || uy1 > uy2) return 0U;

        const size_t rgb_plane = static_cast<size_t>(w) * static_cast<size_t>(h) * 2U;
        const auto* old_rgb = reinterpret_cast<const uint16_t*>(old_data);
        const auto* new_rgb = reinterpret_cast<const uint16_t*>(new_data);
        const uint8_t* old_alp = old_data + rgb_plane;
        const uint8_t* new_alp = new_data + rgb_plane;
        const size_t span_px = static_cast<size_t>(ux2 - ux1 + 1);

        int32_t b_min_x[2]{}, b_min_y[2]{}, b_max_x[2]{}, b_max_y[2]{};
        size_t nb = 0U;
        int32_t clean_run = 0;

        for (int32_t y = uy1; y <= uy2; ++y) {
            if (old_row_sigs != nullptr && new_row_sigs != nullptr && old_row_sigs[y] == new_row_sigs[y]) {
                if (nb > 0U) clean_run++;
                continue;
            }
            const size_t off = static_cast<size_t>(y) * w + static_cast<size_t>(ux1);
            const bool alp_same = BytesEqualFast(old_alp + off, new_alp + off, span_px);
            if (alp_same && BytesEqualFast(reinterpret_cast<const uint8_t*>(old_rgb + off),
                                           reinterpret_cast<const uint8_t*>(new_rgb + off),
                                           span_px * 2U)) {
                if (nb > 0U) clean_run++;
                continue;
            }
            const size_t row = static_cast<size_t>(y) * w;
            int32_t row_min = w;
            int32_t row_max = -1;
            if (alp_same) {
                for (int32_t x = ux1; x <= ux2; ++x) {
                    if (new_alp[row + x] != 0U && old_rgb[row + x] != new_rgb[row + x]) {
                        row_min = x;
                        break;
                    }
                }
                if (row_min < w) {
                    for (int32_t x = ux2; x >= row_min; --x) {
                        if (new_alp[row + x] != 0U && old_rgb[row + x] != new_rgb[row + x]) {
                            row_max = x;
                            break;
                        }
                    }
                }
            } else {
                for (int32_t x = ux1; x <= ux2; ++x) {
                    const uint8_t oa = old_alp[row + x];
                    const uint8_t na = new_alp[row + x];
                    if (oa != na || (na != 0U && old_rgb[row + x] != new_rgb[row + x])) {
                        row_min = x;
                        break;
                    }
                }
                if (row_min < w) {
                    for (int32_t x = ux2; x >= row_min; --x) {
                        const uint8_t oa = old_alp[row + x];
                        const uint8_t na = new_alp[row + x];
                        if (oa != na || (na != 0U && old_rgb[row + x] != new_rgb[row + x])) {
                            row_max = x;
                            break;
                        }
                    }
                }
            }
            if (row_max < 0) {
                if (nb > 0U) clean_run++;
                continue;
            }
            if (nb == 0U || (nb == 1U && clean_run >= kBandSplitGapRows)) {
                b_min_x[nb] = row_min;
                b_max_x[nb] = row_max;
                b_min_y[nb] = y;
                b_max_y[nb] = y;
                nb++;
            } else {
                const size_t idx = nb - 1U;
                b_min_x[idx] = std::min(b_min_x[idx], row_min);
                b_max_x[idx] = std::max(b_max_x[idx], row_max);
                b_max_y[idx] = y;
            }
            clean_run = 0;
        }
        for (size_t i = 0U; i < nb; ++i) {
            out_bands[i] = lv_area_t{b_min_x[i], b_min_y[i], b_max_x[i], b_max_y[i]};
        }
        return nb;
    }

// Exact integer match to (v + 127U) / 255U for all v in [0..65025] with zero division instructions.
inline uint32_t Div255Exact(uint32_t v) {
    const uint32_t t = v + 128U;
    return (t + (t >> 8U)) >> 8U;
}

// Direct strip-buffer RGB565A8 alpha blender (zero LVGL task/descriptor overhead).
void BlitRgb565A8ToStrip(uint8_t* dst_base,
                         int32_t dst_stride,
                         int32_t buf_x1,
                         int32_t buf_y1,
                         int32_t clip_x1,
                         int32_t clip_y1,
                         int32_t clip_x2,
                         int32_t clip_y2,
                         const uint8_t* src_data,
                         uint16_t src_w,
                         uint16_t src_h,
                         int32_t draw_x,
                         int32_t draw_y,
                         uint8_t layer_opa,
                         uint16_t nz_x1,
                         uint16_t nz_y1,
                         uint16_t nz_x2,
                         uint16_t nz_y2,
                         bool nz_valid) {
    if (!src_data || src_w == 0U || src_h == 0U || layer_opa == 0U || !nz_valid) {
        return;
    }
    const int32_t sx1 = draw_x + static_cast<int32_t>(nz_x1);
    const int32_t sy1 = draw_y + static_cast<int32_t>(nz_y1);
    const int32_t sx2 = draw_x + static_cast<int32_t>(nz_x2);
    const int32_t sy2 = draw_y + static_cast<int32_t>(nz_y2);

    const int32_t ix1 = std::max(sx1, clip_x1);
    const int32_t iy1 = std::max(sy1, clip_y1);
    const int32_t ix2 = std::min(sx2, clip_x2);
    const int32_t iy2 = std::min(sy2, clip_y2);
    if (ix1 > ix2 || iy1 > iy2) {
        return;
    }

    const size_t rgb_plane = static_cast<size_t>(src_w) * static_cast<size_t>(src_h) * 2U;
    const auto* src_rgb_base = reinterpret_cast<const uint16_t*>(src_data);
    const uint8_t* src_alp_base = src_data + rgb_plane;
    const int32_t count = ix2 - ix1 + 1;
    const int32_t local_x0 = ix1 - draw_x;

    auto blend_px = [](uint16_t sp, uint16_t dp, uint32_t a) -> uint16_t {
        const uint32_t inv = 255U - a;
        const uint32_t rr = Div255Exact(((sp >> 11U) & 0x1FU) * a + ((dp >> 11U) & 0x1FU) * inv);
        const uint32_t rg = Div255Exact(((sp >> 5U) & 0x3FU) * a + ((dp >> 5U) & 0x3FU) * inv);
        const uint32_t rb = Div255Exact((sp & 0x1FU) * a + (dp & 0x1FU) * inv);
        return static_cast<uint16_t>((rr << 11U) | (rg << 5U) | rb);
    };

    for (int32_t y = iy1; y <= iy2; ++y) {
        const size_t src_row_off = static_cast<size_t>(y - draw_y) * src_w + static_cast<size_t>(local_x0);
        const uint16_t* srgb = src_rgb_base + src_row_off;
        const uint8_t* salp = src_alp_base + src_row_off;
        uint16_t* dst = reinterpret_cast<uint16_t*>(dst_base + (y - buf_y1) * dst_stride) + (ix1 - buf_x1);
        int32_t x = 0;
        if (layer_opa == 255U) {
            for (; x + 4 <= count; x += 4) {
                uint32_t a4 = 0U;
                std::memcpy(&a4, salp + x, 4U);
                if (a4 == 0U) continue;
                if (a4 == 0xFFFFFFFFU) {
                    std::memcpy(dst + x, srgb + x, 8U);
                    continue;
                }
                for (int32_t k = 0; k < 4; ++k) {
                    const uint8_t a = salp[x + k];
                    if (a == 0U) continue;
                    if (a == 255U) {
                        dst[x + k] = srgb[x + k];
                    } else {
                        dst[x + k] = blend_px(srgb[x + k], dst[x + k], a);
                    }
                }
            }
            for (; x < count; ++x) {
                const uint8_t a = salp[x];
                if (a == 0U) continue;
                if (a == 255U) {
                    dst[x] = srgb[x];
                } else {
                    dst[x] = blend_px(srgb[x], dst[x], a);
                }
            }
        } else {
            for (; x + 4 <= count; x += 4) {
                uint32_t a4 = 0U;
                std::memcpy(&a4, salp + x, 4U);
                if (a4 == 0U) continue;
                for (int32_t k = 0; k < 4; ++k) {
                    const uint8_t a = salp[x + k];
                    if (a == 0U) continue;
                    const uint32_t ea = Div255Exact(static_cast<uint32_t>(a) * layer_opa);
                    if (ea == 0U) continue;
                    if (ea == 255U) {
                        dst[x + k] = srgb[x + k];
                    } else {
                        dst[x + k] = blend_px(srgb[x + k], dst[x + k], ea);
                    }
                }
            }
            for (; x < count; ++x) {
                const uint8_t a = salp[x];
                if (a == 0U) continue;
                const uint32_t ea = Div255Exact(static_cast<uint32_t>(a) * layer_opa);
                if (ea == 0U) continue;
                if (ea == 255U) {
                    dst[x] = srgb[x];
                } else {
                    dst[x] = blend_px(srgb[x], dst[x], ea);
                }
            }
        }
    }
}

uint8_t* AllocFallbackBuf(size_t bytes) {
#ifdef ESP_PLATFORM
    // Strictly PSRAM-only: never fall back to internal/DMA SRAM.
    return static_cast<uint8_t*>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
#else
    return static_cast<uint8_t*>(std::malloc(bytes));
#endif
}

size_t EstimateLayerSlotBytes(const V2LayerTiming& cfg) {
    if (!cfg.present) return 0U;
    const size_t raw = (cfg.expected_w > 0 && cfg.expected_h > 0)
                           ? static_cast<size_t>(cfg.expected_w) * cfg.expected_h * 3U
                           : kNga1MaxFrameBytes;
    return std::min<size_t>(raw, kNga1MaxFrameBytes);
}

void FreeFallbackBuf(uint8_t* p) {
    if (!p) return;
#ifdef ESP_PLATFORM
    heap_caps_free(p);
#else
    std::free(p);
#endif
}

} // namespace

GraphicsV2Compositor::~GraphicsV2Compositor() {
    // Pass hard_hide=false in destructor: parent LVGL screen may already be destroyed.
    CancelScene(0U, false);
    v2_canvas_ = nullptr;
    FreeFallbackBuf(l2_.fallback_buf);
    FreeFallbackBuf(l3_.fallback_buf);
    l2_.fallback_buf = nullptr;
    l3_.fallback_buf = nullptr;
}

bool GraphicsV2Compositor::Init(DeskbotEyes* eyes, const char* pack_root_dir, void* sd_io_mutex) {
    eyes_ = eyes;
    sd_io_mutex_ = sd_io_mutex;
    l2_.streamer.SetExternalIoMutex(sd_io_mutex_);
    l3_.streamer.SetExternalIoMutex(sd_io_mutex_);
    paired_streamer_.SetExternalIoMutex(sd_io_mutex_);
    if (pack_root_dir && pack_root_dir[0] != '\0') {
        pack_root_ = pack_root_dir;
    }
    if (!eyes_ || !eyes_->GetForegroundLayer()) {
        std::snprintf(last_err_, sizeof(last_err_), "%s", "missing_fg_layer");
        return false;
    }

    if (!v2_canvas_) {
        v2_canvas_ = lv_obj_create(eyes_->GetForegroundLayer());
        lv_obj_remove_style_all(v2_canvas_);
        lv_obj_set_size(v2_canvas_, kCanvasSize, kCanvasSize);
        lv_obj_set_pos(v2_canvas_, 0, 0);
        lv_obj_set_style_bg_opa(v2_canvas_, LV_OPA_TRANSP, 0);
        lv_obj_clear_flag(v2_canvas_, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_clear_flag(v2_canvas_, LV_OBJ_FLAG_SCROLLABLE);
        // Remain hidden while V2 is OFF (zero draw callbacks); toggled only in SetEnabledPools().
        lv_obj_add_flag(v2_canvas_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_event_cb(v2_canvas_, DrawV2LayersCb, LV_EVENT_DRAW_MAIN, this);
    }
    // Note: Streaming PSRAM pools remain UNALLOCATED until SetEnabledPools(true)!
    return true;
}

void GraphicsV2Compositor::DrawV2LayersCb(lv_event_t* e) {
    auto* self = static_cast<GraphicsV2Compositor*>(lv_event_get_user_data(e));
    if (self != nullptr) {
        self->RenderLayersToLvgl(lv_event_get_layer(e));
    }
}

void GraphicsV2Compositor::RenderLayersToLvgl(lv_layer_t* layer) const {
    if (!layer || (!l2_.visible && !l3_.visible)) {
        return;
    }
    if (layer->draw_buf != nullptr && layer->draw_buf->header.cf == LV_COLOR_FORMAT_RGB565) {
        // Flush prior draw tasks (eyes/background) into this strip before direct RGB565A8 blend.
        if (v2_canvas_ != nullptr) {
            if (lv_display_t* disp = lv_obj_get_display(v2_canvas_); disp != nullptr) {
                for (int iter = 0; iter < 512 && layer->draw_task_head != nullptr; ++iter) {
                    if (!lv_draw_dispatch_layer(disp, layer)) {
                        break;
                    }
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

        auto draw_slot = [&](const LayerSlot& s) {
            if (!s.visible || !s.draw_data) return;
            BlitRgb565A8ToStrip(base, stride, bx1, by1, cx1, cy1, cx2, cy2,
                                s.draw_data, s.draw_w, s.draw_h, s.draw_x, s.draw_y,
                                s.draw_opa, s.nz_x1, s.nz_y1, s.nz_x2, s.nz_y2, s.nz_valid);
        };
        draw_slot(l2_);
        draw_slot(l3_);
        return;
    }

    // Fallback for non-RGB565 layers (e.g. simulator snapshots).
    auto draw_fallback = [layer](const LayerSlot& s) {
        if (!s.visible || !s.draw_data || s.draw_opa == 0U) return;
        lv_draw_image_dsc_t dsc;
        lv_draw_image_dsc_init(&dsc);
        dsc.src = &s.dsc;
        dsc.opa = s.draw_opa;
        lv_area_t coords{s.draw_x, s.draw_y,
                         s.draw_x + static_cast<int32_t>(s.draw_w) - 1,
                         s.draw_y + static_cast<int32_t>(s.draw_h) - 1};
        lv_draw_image(layer, &dsc, &coords);
    };
    draw_fallback(l2_);
    draw_fallback(l3_);
}

void GraphicsV2Compositor::InvalidateScreenArea(const lv_area_t& area) {
    if (!v2_canvas_) return;
    int32_t x1 = std::max<int32_t>(0, area.x1);
    int32_t y1 = std::max<int32_t>(0, area.y1);
    int32_t x2 = std::min<int32_t>(kCanvasSize - 1, area.x2);
    int32_t y2 = std::min<int32_t>(kCanvasSize - 1, area.y2);
    if (x1 > x2 || y1 > y2) return;
    // CO5300 even start / odd end rounding.
    x1 = (x1 >> 1) << 1;
    y1 = (y1 >> 1) << 1;
    x2 = std::min<int32_t>(kCanvasSize - 1, ((x2 >> 1) << 1) + 1);
    y2 = std::min<int32_t>(kCanvasSize - 1, ((y2 >> 1) << 1) + 1);
    const uint64_t px = static_cast<uint64_t>(x2 - x1 + 1) * static_cast<uint64_t>(y2 - y1 + 1);
    comp_inv_px_total_ += px;
    comp_inv_count_++;
    lv_area_t clamped{x1, y1, x2, y2};
    lv_obj_invalidate_area(v2_canvas_, &clamped);
}

void GraphicsV2Compositor::SetPackRoot(const char* pack_root_dir) {
    pack_root_ = (pack_root_dir && pack_root_dir[0] != '\0') ? pack_root_dir : "";
    pack_loaded_ = false;
    std::snprintf(pack_revision_, sizeof(pack_revision_), "%s", "none");
}

const char* GraphicsV2Compositor::PackSlotName() const {
    size_t len = pack_root_.size();
    while (len > 0U && pack_root_[len - 1U] == '/') {
        --len;
    }
    if (len >= 9U && pack_root_.compare(len - 9U, 9U, "approved6") == 0) {
        return "approved6";
    }
    if (len >= 4U && pack_root_.compare(len - 4U, 4U, "pair") == 0) {
        return "pair";
    }
    if (len >= 3U && pack_root_.compare(len - 3U, 3U, "lz4") == 0) {
        return "lz4";
    }
    return "raw";
}

bool GraphicsV2Compositor::ManifestHasPairedScene() const {
    if (!pack_loaded_) return false;
    for (size_t i = 0U; i < manifest_.scene_count; ++i) {
        if (manifest_.scenes[i].pair_nga[0] != '\0') {
            return true;
        }
    }
    return false;
}

void GraphicsV2Compositor::SetEnabledPools(bool enabled) {
    if (pools_enabled_ == enabled) return;
    pools_enabled_ = enabled;
    if (enabled) {
        EnsurePackLoaded();
        // U2.3.2: prewarm the single persistent NGP1 worker stack strictly while clip is closed
        // (before Jukebox, reader metadata, or any slab allocation) so it lands at the PSRAM edge.
        if (!sync_prime_ && ManifestHasPairedScene()) {
            if (!paired_streamer_.EnsureWorkerStarted()) {
                std::snprintf(last_err_, sizeof(last_err_), "%s",
                              paired_streamer_.LastError()[0] ? paired_streamer_.LastError() : "ngp1_worker_prewarm_fail");
            }
        }
        if (v2_canvas_) {
            // Keep v2_canvas_ visible (transparent) for the whole V2-enabled session so
            // per-scene close never triggers a full 466x466 LVGL invalidation.
            lv_obj_clear_flag(v2_canvas_, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(v2_canvas_);
        }
    } else {
        CancelScene(0U, true);
        if (v2_canvas_) {
            lv_obj_add_flag(v2_canvas_, LV_OBJ_FLAG_HIDDEN);
        }
        l2_.streamer.FreePool();
        l3_.streamer.FreePool();
        paired_streamer_.FreePool();
        FreeFallbackBuf(l2_.fallback_buf);
        FreeFallbackBuf(l3_.fallback_buf);
        l2_.fallback_buf = nullptr;
        l3_.fallback_buf = nullptr;
        l2_.fallback_cap = 0U;
        l3_.fallback_cap = 0U;
    }
}

void GraphicsV2Compositor::SetPropFpsCap(uint8_t fps_cap) {
    l2_.streamer.SetFpsCap(fps_cap);
    l3_.streamer.SetFpsCap(fps_cap);
    paired_streamer_.SetFpsCap(fps_cap);
}

void GraphicsV2Compositor::SetWorkerPriority(uint8_t prio) {
    l2_.streamer.SetWorkerPriority(prio);
    l3_.streamer.SetWorkerPriority(prio);
    paired_streamer_.SetWorkerPriority(prio);
}

void GraphicsV2Compositor::SetPreferredRingSlots(uint8_t slots) {
    preferred_ring_slots_ = static_cast<uint8_t>(std::clamp<uint8_t>(slots, 2U, static_cast<uint8_t>(NgaPairedStreamer::kMaxRingSlots)));
}

uint32_t GraphicsV2Compositor::MsUntilNextFrame(uint32_t elapsed_ms) const {
    if (paired_mode_) {
        const uint32_t clip_t = steady_bench_mode_
                                    ? elapsed_ms
                                    : ((elapsed_ms > l2_.timing.clip_start_ms) ? (elapsed_ms - l2_.timing.clip_start_ms) : 0U);
        return paired_streamer_.MsUntilNextDue(clip_t);
    }
    uint32_t best = UINT32_MAX;
    if (l2_.active && !l2_.using_fallback) {
        const uint32_t clip_t = steady_bench_mode_
                                    ? elapsed_ms
                                    : ((elapsed_ms > l2_.timing.clip_start_ms) ? (elapsed_ms - l2_.timing.clip_start_ms) : 0U);
        best = std::min(best, l2_.streamer.MsUntilNextDue(clip_t));
    }
    if (l3_.active && !l3_.using_fallback) {
        const uint32_t clip_t = steady_bench_mode_
                                    ? elapsed_ms
                                    : ((elapsed_ms > l3_.timing.clip_start_ms) ? (elapsed_ms - l3_.timing.clip_start_ms) : 0U);
        best = std::min(best, l3_.streamer.MsUntilNextDue(clip_t));
    }
    return best;
}

void GraphicsV2Compositor::SetIoUnbuffered(bool unbuffered) {
    l2_.streamer.SetIoUnbuffered(unbuffered);
    l3_.streamer.SetIoUnbuffered(unbuffered);
    paired_streamer_.SetIoUnbuffered(unbuffered);
}

void GraphicsV2Compositor::IntervalHist::Record(uint32_t dt_us) {
    count++;
    sum_us += dt_us;
    if (dt_us > max_us) max_us = dt_us;
    const uint32_t ms = dt_us / 1000U;
    size_t bin = 0U;
    if (ms < 200U) {
        bin = static_cast<size_t>(ms / 2U); // 0..99: 2 ms resolution
    } else if (ms < 740U) {
        bin = 100U + static_cast<size_t>((ms - 200U) / 20U); // 100..126: 20 ms resolution
    } else {
        bin = 127U; // >= 740 ms
    }
    if (bins[bin] < UINT16_MAX) {
        bins[bin]++;
    }
}

uint32_t GraphicsV2Compositor::IntervalHist::PercentileUs(uint32_t pct) const {
    if (count == 0U) return 0U;
    const uint32_t target = std::max<uint32_t>(1U, (count * pct + 99U) / 100U);
    uint32_t acc = 0U;
    for (size_t i = 0U; i < 128U; ++i) {
        acc += bins[i];
        if (acc >= target) {
            uint32_t upper_us = max_us;
            if (i < 100U) {
                upper_us = static_cast<uint32_t>((i + 1U) * 2000U);
            } else if (i < 127U) {
                upper_us = 200000U + static_cast<uint32_t>((i - 99U) * 20000U);
            }
            return std::min(upper_us, max_us);
        }
    }
    return max_us;
}

GraphicsV2Compositor::SteadySummary GraphicsV2Compositor::GetSteadySummary() const {
    SteadySummary out{};
    out.steady_mode = steady_.started || steady_.active;
    out.dual_layer = steady_.dual_layer;
    if (steady_.started && steady_.last_tick_us >= steady_.start_us) {
        out.elapsed_ms = static_cast<uint32_t>((steady_.last_tick_us - steady_.start_us) / 1000ULL);
    }
    out.l2_frames = steady_.l2_frames;
    out.l3_frames = steady_.l3_frames;
    out.paired_frames = steady_.paired_frames;
    out.l2_int_p50_us = steady_.l2_hist.PercentileUs(50U);
    out.l2_int_p95_us = steady_.l2_hist.PercentileUs(95U);
    out.l2_int_p99_us = steady_.l2_hist.PercentileUs(99U);
    out.l2_int_max_us = steady_.l2_hist.max_us;
    out.l2_stalls_2x = steady_.l2_stalls_2x;
    out.l3_int_p50_us = steady_.l3_hist.PercentileUs(50U);
    out.l3_int_p95_us = steady_.l3_hist.PercentileUs(95U);
    out.l3_int_p99_us = steady_.l3_hist.PercentileUs(99U);
    out.l3_int_max_us = steady_.l3_hist.max_us;
    out.l3_stalls_2x = steady_.l3_stalls_2x;
    out.trace_worker_late_avg_us = (steady_.worker_late_hist.count > 0U)
                                       ? static_cast<uint32_t>(steady_.worker_late_hist.sum_us / steady_.worker_late_hist.count)
                                       : 0U;
    out.trace_worker_late_p95_us = steady_.worker_late_hist.PercentileUs(95U);
    out.trace_tick_slip_avg_us = (steady_.tick_slip_hist.count > 0U)
                                     ? static_cast<uint32_t>(steady_.tick_slip_hist.sum_us / steady_.tick_slip_hist.count)
                                     : 0U;
    out.trace_tick_slip_p95_us = steady_.tick_slip_hist.PercentileUs(95U);
    out.trace_late_worker_cnt = steady_.trace_late_worker_cnt;
    out.trace_late_slip_cnt = steady_.trace_late_slip_cnt;
    return out;
}

void GraphicsV2Compositor::EnsurePackLoaded() {
    if (pack_loaded_ || pack_root_.empty()) return;
    char manifest_path[256]{};
    if (!JoinSafeRootPath(pack_root_.c_str(), "manifest.json", manifest_path, sizeof(manifest_path))) {
        std::snprintf(last_err_, sizeof(last_err_), "%s", "bad_manifest_path");
        return;
    }
    if (!manifest_.LoadFromFile(manifest_path, last_err_, sizeof(last_err_))) {
        return;
    }
    pack_loaded_ = true;
    std::snprintf(pack_revision_, sizeof(pack_revision_), "%s", manifest_.pack_revision);
}

bool GraphicsV2Compositor::LoadFallbackBin(LayerSlot& slot, const char* abs_path) {
    FILE* fp = std::fopen(abs_path, "rb");
    if (!fp) return false;
    if (std::fseek(fp, 0, SEEK_END) != 0) {
        std::fclose(fp);
        return false;
    }
    const long fsz = std::ftell(fp);
    if (fsz <= 12 || static_cast<uint64_t>(fsz) > (12ULL + kNga1MaxFrameBytes)) {
        std::fclose(fp);
        return false;
    }
    std::fseek(fp, 0, SEEK_SET);
    if (!slot.fallback_buf || slot.fallback_cap < static_cast<size_t>(fsz)) {
        FreeFallbackBuf(slot.fallback_buf);
        slot.fallback_buf = AllocFallbackBuf(static_cast<size_t>(fsz));
        if (!slot.fallback_buf) {
            std::fclose(fp);
            return false;
        }
        slot.fallback_cap = static_cast<size_t>(fsz);
    }
    const size_t got = std::fread(slot.fallback_buf, 1, static_cast<size_t>(fsz), fp);
    std::fclose(fp);
    if (got != static_cast<size_t>(fsz)) {
        FreeFallbackBuf(slot.fallback_buf);
        slot.fallback_buf = nullptr;
        slot.fallback_cap = 0U;
        return false;
    }

    char err[64]{};
    if (!ValidateLvglRgb565A8Bin(slot.fallback_buf, got, slot.fallback_info, err, sizeof(err))) {
        std::snprintf(last_err_, sizeof(last_err_), "%s", err);
        FreeFallbackBuf(slot.fallback_buf);
        slot.fallback_buf = nullptr;
        slot.fallback_cap = 0U;
        return false;
    }
    const size_t rgb_bytes = static_cast<size_t>(slot.fallback_info.width) *
                             static_cast<size_t>(slot.fallback_info.height) * 2U;
    slot.fallback_nz_valid = ComputeAlphaOpaqueBbox(
        slot.fallback_buf + 12U + rgb_bytes,
        slot.fallback_info.width,
        slot.fallback_info.height,
        slot.fallback_nz_x1,
        slot.fallback_nz_y1,
        slot.fallback_nz_x2,
        slot.fallback_nz_y2);
    return true;
}

void GraphicsV2Compositor::ReleaseHeldFrame(LayerSlot& slot) {
    if (slot.held_view.slot_idx >= 0) {
        slot.streamer.ReleaseFrame(slot.held_view.slot_idx);
        slot.held_view = Nga1ClipStreamer::FrameView{};
    }
}

bool GraphicsV2Compositor::OpenLayer(LayerSlot& slot, const V2LayerTiming& cfg, uint32_t generation, bool& used_fallback) {
    used_fallback = false;
    CloseLayer(slot, generation, true);
    if (!cfg.present) return true;
    slot.timing = cfg;

    if (pack_root_.empty()) {
        std::snprintf(last_err_, sizeof(last_err_), "%s", "no_pack_root");
        return false;
    }

    char abs_nga[256]{};
    // Never pass a paired .ngp container into the single-layer NGA1 reader.
    if (cfg.asset_nga[0] != '\0' &&
        !HasSuffixIgnoreCase(cfg.asset_nga, ".ngp") &&
        JoinSafeRootPath(pack_root_.c_str(), cfg.asset_nga, abs_nga, sizeof(abs_nga))) {
        const size_t needed = (cfg.expected_w > 0 && cfg.expected_h > 0)
                                  ? static_cast<size_t>(cfg.expected_w) * cfg.expected_h * 3U
                                  : kNga1MaxFrameBytes;
        const size_t alloc_bytes = std::min<size_t>(needed, kNga1MaxFrameBytes);
        bool opened = false;
        if (slot.streamer.AllocatePool(alloc_bytes) &&
            slot.streamer.OpenClip(abs_nga, generation, !sync_prime_)) {
            if (!sync_prime_ || slot.streamer.PrimeFirstFrame(generation)) {
                opened = true;
            }
        }
        if (opened) {
            slot.using_fallback = false;
            slot.active = true;
            return true;
        }
        // Preserve exact failure reason and release reader + worker + PSRAM pool on EVERY error path.
        if (last_err_[0] == '\0' && slot.streamer.LastError()[0] != '\0') {
            std::snprintf(last_err_, sizeof(last_err_), "%s", slot.streamer.LastError());
        }
        slot.streamer.CloseClip(generation);
        slot.streamer.FreePool();
    }

    // Graceful degradation: try validated static RGB565A8 .bin fallback before failing scene.
    char abs_bin[256]{};
    if (JoinSafeRootPath(pack_root_.c_str(), cfg.fallback_bin, abs_bin, sizeof(abs_bin)) &&
        LoadFallbackBin(slot, abs_bin)) {
        slot.using_fallback = true;
        slot.active = true;
        used_fallback = true;
        return true;
    }

    if (last_err_[0] == '\0') {
        std::snprintf(last_err_, sizeof(last_err_), "%s", slot.streamer.LastError()[0] ? slot.streamer.LastError() : "layer_open_failed");
    }
    return false;
}

bool GraphicsV2Compositor::CheckScenePsramAdmission(const V2SceneTimeline& scene, char* err, size_t err_sz, uint8_t& out_ngp_slots) {
    constexpr size_t kPairCompExtraBytes = 48U * 1024U;
    const size_t l2_slot = EstimateLayerSlotBytes(scene.l2);
    const size_t l3_slot = EstimateLayerSlotBytes(scene.l3);
    const size_t pair_slot = l2_slot + l3_slot;
    const size_t max_slot = std::max(l2_slot, l3_slot);
    const bool is_pair = (scene.pair_nga[0] != '\0');

    size_t free_psram = 0U;
    size_t largest_psram = 0U;
    Nga1ClipStreamer::QueryPsramHeadroom(free_psram, largest_psram);

    out_ngp_slots = 2U;
    bool ok = false;
    if (is_pair) {
        if (preferred_ring_slots_ >= 3U &&
            free_psram >= 3U * pair_slot + kPairCompExtraBytes + kMinPsramReserveBytes &&
            largest_psram >= max_slot) {
            out_ngp_slots = 3U;
            ok = true;
        } else if (free_psram >= 2U * pair_slot + kMinPsramReserveBytes &&
                   largest_psram >= max_slot) {
            out_ngp_slots = 2U;
            ok = true;
        }
    } else {
        const size_t need_total = Nga1ClipStreamer::kRingSlots * pair_slot;
        ok = (free_psram >= need_total + kMinPsramReserveBytes) && (largest_psram >= max_slot);
    }

    const size_t need_total = static_cast<size_t>(out_ngp_slots) * pair_slot;
    (void)need_total;
    if (!ok) {
        if (err && err_sz > 0) {
            std::snprintf(err, err_sz, "%s", "psram_admission_denied");
        }
#ifdef ESP_PLATFORM
        ESP_LOGW(kGfxV2Tag,
                 "PSRAM admission denied: scene=%s need=%lu reserve=%lu free=%lu largest=%lu max_slot=%lu",
                 V2SceneToName(scene.id),
                 static_cast<unsigned long>(need_total),
                 static_cast<unsigned long>(kMinPsramReserveBytes),
                 static_cast<unsigned long>(free_psram),
                 static_cast<unsigned long>(largest_psram),
                 static_cast<unsigned long>(max_slot));
#endif
    }
    return ok;
}

bool GraphicsV2Compositor::BeginScene(const V2SceneTimeline& scene, uint32_t generation, V2SourceMode& out_mode) {
    last_err_[0] = '\0';
    last_presented_frame_ = false;
    // Release prior scene slot buffers first (keeping persistent workers alive) so admission
    // checks real headroom and single-layer scenes never hold stale L3 buffers.
    CancelScene(generation, true);
    // Rev.12.1: reset ALL per-run steady/streamer/invalidation metrics BEFORE admission check
    // so failed or consecutive runs never report stale counters from a prior scene.
    steady_ = SteadyBenchState{};
    l2_.streamer.ResetStats();
    l3_.streamer.ResetStats();
    paired_streamer_.ResetStats();
    ResetCompInvStats();
    l2_.streamer.FreeSlotBuffers();
    l3_.streamer.FreeSlotBuffers();
    paired_streamer_.FreeSlotBuffers();
    paired_mode_ = false;
    active_ring_slots_ = 2U;

    EnsurePackLoaded();
    if (!pack_loaded_) {
        out_mode = V2SourceMode::kLegacy;
        if (last_err_[0] == '\0') std::snprintf(last_err_, sizeof(last_err_), "%s", "pack_not_loaded");
        return false;
    }

    uint8_t ngp_slots = 2U;
    if (!CheckScenePsramAdmission(scene, last_err_, sizeof(last_err_), ngp_slots)) {
        out_mode = V2SourceMode::kLegacy;
        return false;
    }

    if (v2_canvas_ && eyes_ && eyes_->GetForegroundLayer()) {
        lv_obj_t* fg = eyes_->GetForegroundLayer();
        const uint32_t cnt = lv_obj_get_child_count(fg);
        if (cnt > 0U && lv_obj_get_child(fg, static_cast<int32_t>(cnt - 1U)) != v2_canvas_) {
            lv_obj_move_foreground(v2_canvas_);
        }
    }

    // Rev.12-C sequential paired NGP1 fast path (single Core-0 worker, 1 burst fread per pair).
    if (scene.pair_nga[0] != '\0') {
        // Reclaim unused dual-layer worker stacks (+8 KiB PSRAM) before starting single paired worker.
        l2_.streamer.FreePool();
        l3_.streamer.FreePool();
        paired_streamer_.SetActiveRingSlots(ngp_slots);
        active_ring_slots_ = ngp_slots;
        char abs_ngp[256]{};
        if (JoinSafeRootPath(pack_root_.c_str(), scene.pair_nga, abs_ngp, sizeof(abs_ngp))) {
            paired_streamer_.SetContinuousLoop(steady_bench_mode_);
            if (paired_streamer_.OpenClip(abs_ngp, generation, !sync_prime_)) {
                const bool primed = (!sync_prime_) || paired_streamer_.PrimeFirstPair(generation);
                if (primed) {
                    paired_mode_ = true;
                    l2_.timing = scene.l2;
                    l2_.active = true;
                    l2_.using_fallback = false;
                    if (scene.l3.present && paired_streamer_.HasL3()) {
                        l3_.timing = scene.l3;
                        l3_.active = true;
                        l3_.using_fallback = false;
                    }
                    steady_.active = steady_bench_mode_;
                    steady_.started = false;
                    steady_.dual_layer = l3_.active;
                    out_mode = V2SourceMode::kSdNga1Stream;
                    return true;
                }
                if (last_err_[0] == '\0' && paired_streamer_.LastError()[0] != '\0') {
                    std::snprintf(last_err_, sizeof(last_err_), "%s", paired_streamer_.LastError());
                }
                paired_streamer_.CloseClip(generation);
            } else if (last_err_[0] == '\0' && paired_streamer_.LastError()[0] != '\0') {
                std::snprintf(last_err_, sizeof(last_err_), "%s", paired_streamer_.LastError());
            }
            paired_streamer_.FreePool();
        }
        active_ring_slots_ = 2U;
    }

    // Reclaim unused paired worker stack (+4 KiB PSRAM) before starting dual-layer NGA1 workers.
    paired_streamer_.FreePool();
    l2_.streamer.SetContinuousLoop(steady_bench_mode_);
    l3_.streamer.SetContinuousLoop(steady_bench_mode_);

    bool fb2 = false, fb3 = false;
    if (!OpenLayer(l2_, scene.l2, generation, fb2)) {
        l2_.streamer.FreeSlotBuffers();
        out_mode = V2SourceMode::kLegacy;
        return false;
    }
    if (scene.l3.present) {
        if (!OpenLayer(l3_, scene.l3, generation, fb3)) {
            // Optional L3 failure degrades cleanly to L2-only instead of aborting the whole scene!
            CloseLayer(l3_, generation, true);
            l3_.streamer.FreeSlotBuffers();
        }
    }
    steady_.active = steady_bench_mode_;
    steady_.started = false;
    steady_.dual_layer = l3_.active;
    steady_.start_us = 0U;
    steady_.last_tick_us = 0U;
    steady_.l2_frames = 0U;
    steady_.l3_frames = 0U;
    steady_.paired_frames = 0U;
    steady_.l2_stalls_2x = 0U;
    steady_.l3_stalls_2x = 0U;
    steady_.l2_last_disp_us = 0U;
    steady_.l3_last_disp_us = 0U;
    steady_.l2_unpaired = false;
    steady_.l3_unpaired = false;
    steady_.l2_hist.Reset();
    steady_.l3_hist.Reset();

    out_mode = (fb2 || fb3) ? V2SourceMode::kSdStaticFallback : V2SourceMode::kSdNga1Stream;
    return true;
}

void GraphicsV2Compositor::UpdateLayer(LayerSlot& slot, uint32_t elapsed_ms, uint32_t generation,
                                      uint32_t& out_dropped, bool& out_displayed,
                                      uint32_t* out_due_ms, uint64_t* out_ready_us) {
    out_displayed = false;
    if (!slot.active || !v2_canvas_) return;
    const auto& c = slot.timing;

    float opa = 0.0f;
    int32_t xo = 0;
    int32_t yo = 0;
    if (steady_bench_mode_) {
        // Bypass enter/exit fades in steady-state benchmark mode so 60s window measures pure playback.
        opa = 1.0f;
    } else if (elapsed_ms >= c.enter_ms && elapsed_ms <= c.exit_end_ms) {
        if (elapsed_ms < c.enter_end_ms) {
            const float u = static_cast<float>(elapsed_ms - c.enter_ms) / std::max<uint32_t>(1U, c.enter_end_ms - c.enter_ms);
            const float s = SmoothStep01(u);
            opa = s;
            xo = static_cast<int32_t>(std::lround((1.0f - s) * c.slide_dx));
            yo = static_cast<int32_t>(std::lround((1.0f - s) * c.slide_dy));
        } else if (elapsed_ms > c.exit_ms) {
            const float u = static_cast<float>(elapsed_ms - c.exit_ms) / std::max<uint32_t>(1U, c.exit_end_ms - c.exit_ms);
            const float s = SmoothStep01(u);
            opa = 1.0f - s;
            xo = static_cast<int32_t>(std::lround(s * c.slide_dx));
            yo = static_cast<int32_t>(std::lround(s * c.slide_dy));
        } else {
            opa = 1.0f;
        }
    }

    if (opa <= 0.01f) {
        if (slot.visible || slot.prev_drawn_valid) {
            slot.visible = false;
            if (slot.prev_drawn_valid) {
                InvalidateScreenArea(slot.prev_drawn_rect);
                slot.prev_drawn_valid = false;
            }
        }
        return;
    }

    uint16_t w = 0, h = 0, stride = 0;
    const uint8_t* data_ptr = nullptr;
    uint32_t data_len = 0;
    uint16_t nz_x1 = 0, nz_y1 = 0, nz_x2 = 0, nz_y2 = 0;
    bool nz_valid = false;
    bool src_changed = false;
    bool acquired_new = false;
    Nga1ClipStreamer::FrameView next_view{};

    if (slot.using_fallback) {
        w = slot.fallback_info.width;
        h = slot.fallback_info.height;
        stride = slot.fallback_info.stride;
        data_ptr = slot.fallback_buf + 12U;
        data_len = slot.fallback_info.payload_bytes;
        nz_x1 = slot.fallback_nz_x1;
        nz_y1 = slot.fallback_nz_y1;
        nz_x2 = slot.fallback_nz_x2;
        nz_y2 = slot.fallback_nz_y2;
        nz_valid = slot.fallback_nz_valid;
        src_changed = (slot.draw_data != data_ptr);
    } else {
        const uint32_t clip_t = steady_bench_mode_
                                    ? elapsed_ms
                                    : ((elapsed_ms > c.clip_start_ms) ? (elapsed_ms - c.clip_start_ms) : 0U);
        if (slot.streamer.AcquireFrameForTime(clip_t, generation, next_view, out_dropped)) {
            acquired_new = true;
            src_changed = true;
            out_displayed = true;
            if (out_due_ms) *out_due_ms = next_view.display_due_ms;
            if (out_ready_us) *out_ready_us = next_view.ready_us;
            w = next_view.width;
            h = next_view.height;
            stride = next_view.stride;
            data_ptr = next_view.data;
            data_len = next_view.data_len;
            nz_x1 = next_view.nz_x1;
            nz_y1 = next_view.nz_y1;
            nz_x2 = next_view.nz_x2;
            nz_y2 = next_view.nz_y2;
            nz_valid = next_view.nz_valid;
        } else if (slot.held_view.data != nullptr) {
            w = slot.held_view.width;
            h = slot.held_view.height;
            stride = slot.held_view.stride;
            data_ptr = slot.held_view.data;
            data_len = slot.held_view.data_len;
            nz_x1 = slot.held_view.nz_x1;
            nz_y1 = slot.held_view.nz_y1;
            nz_x2 = slot.held_view.nz_x2;
            nz_y2 = slot.held_view.nz_y2;
            nz_valid = slot.held_view.nz_valid;
        } else {
            return;
        }
    }

    const int32_t px = AlignEven(c.anchor_x - static_cast<int32_t>(w / 2U) + xo);
    const int32_t py = AlignEven(c.anchor_y - static_cast<int32_t>(h / 2U) + yo);
    const uint8_t opa_u8 = static_cast<uint8_t>(std::lround(opa * 255.0f));
    const bool pos_changed = (px != slot.draw_x || py != slot.draw_y);
    const bool opa_changed = (opa_u8 != slot.draw_opa);
    const bool became_visible = !slot.visible;

    lv_area_t cur_rect{};
    bool cur_rect_valid = false;
    if (dirty_rect_enabled_) {
        if (nz_valid) {
            cur_rect = lv_area_t{
                px + static_cast<int32_t>(nz_x1),
                py + static_cast<int32_t>(nz_y1),
                px + static_cast<int32_t>(nz_x2),
                py + static_cast<int32_t>(nz_y2),
            };
            cur_rect_valid = true;
        }
    } else {
        cur_rect = lv_area_t{
            px,
            py,
            px + static_cast<int32_t>(w) - 1,
            py + static_cast<int32_t>(h) - 1,
        };
        cur_rect_valid = true;
    }

    // Exact frame-diff fast path when steady-state swaps frames at identical position/opacity/size.
    const bool can_diff = dirty_rect_enabled_ &&
                          acquired_new &&
                          slot.visible &&
                          slot.prev_drawn_valid &&
                          !slot.using_fallback &&
                          !pos_changed &&
                          !opa_changed &&
                          w == slot.draw_w &&
                          h == slot.draw_h &&
                          slot.held_view.data != nullptr;

    lv_area_t dirty_bands[2]{};
    size_t dirty_band_count = 0U;

    if (can_diff) {
        if (slot.nz_valid || nz_valid) {
            const int32_t ux1 = (slot.nz_valid && nz_valid) ? std::min<int32_t>(slot.nz_x1, nz_x1)
                                : (slot.nz_valid ? static_cast<int32_t>(slot.nz_x1) : static_cast<int32_t>(nz_x1));
            const int32_t uy1 = (slot.nz_valid && nz_valid) ? std::min<int32_t>(slot.nz_y1, nz_y1)
                                : (slot.nz_valid ? static_cast<int32_t>(slot.nz_y1) : static_cast<int32_t>(nz_y1));
            const int32_t ux2 = (slot.nz_valid && nz_valid) ? std::max<int32_t>(slot.nz_x2, nz_x2)
                                : (slot.nz_valid ? static_cast<int32_t>(slot.nz_x2) : static_cast<int32_t>(nz_x2));
            const int32_t uy2 = (slot.nz_valid && nz_valid) ? std::max<int32_t>(slot.nz_y2, nz_y2)
                                : (slot.nz_valid ? static_cast<int32_t>(slot.nz_y2) : static_cast<int32_t>(nz_y2));
            lv_area_t local_bands[2]{};
            const size_t nb = ComputeRgb565A8DiffBands(slot.held_view.data, next_view.data, w, h,
                                                      ux1, uy1, ux2, uy2, local_bands);
            for (size_t i = 0U; i < nb; ++i) {
                dirty_bands[i] = lv_area_t{px + local_bands[i].x1, py + local_bands[i].y1,
                                           px + local_bands[i].x2, py + local_bands[i].y2};
            }
            dirty_band_count = nb;
        }
    } else if (src_changed || pos_changed || opa_changed || became_visible) {
        if (slot.prev_drawn_valid && cur_rect_valid) {
            dirty_bands[0] = UnionArea(slot.prev_drawn_rect, cur_rect);
            dirty_band_count = 1U;
        } else if (cur_rect_valid) {
            dirty_bands[0] = cur_rect;
            dirty_band_count = 1U;
        } else if (slot.prev_drawn_valid) {
            dirty_bands[0] = slot.prev_drawn_rect;
            dirty_band_count = 1U;
        }
    }

    if (acquired_new) {
        ReleaseHeldFrame(slot);
        slot.held_view = next_view;
    }

    slot.draw_data = data_ptr;
    slot.draw_data_len = data_len;
    slot.draw_w = w;
    slot.draw_h = h;
    slot.draw_stride = stride;
    slot.draw_x = px;
    slot.draw_y = py;
    slot.draw_opa = opa_u8;
    slot.nz_x1 = nz_x1;
    slot.nz_y1 = nz_y1;
    slot.nz_x2 = nz_x2;
    slot.nz_y2 = nz_y2;
    slot.nz_valid = nz_valid;
    slot.visible = true;
    slot.prev_drawn_rect = cur_rect;
    slot.prev_drawn_valid = cur_rect_valid;

    if (src_changed) {
        slot.dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
        slot.dsc.header.cf = LV_COLOR_FORMAT_RGB565A8;
        slot.dsc.header.flags = 0;
        slot.dsc.header.w = w;
        slot.dsc.header.h = h;
        slot.dsc.header.stride = stride;
        slot.dsc.data_size = data_len;
        slot.dsc.data = data_ptr;
    }

    for (size_t i = 0U; i < dirty_band_count; ++i) {
        InvalidateScreenArea(dirty_bands[i]);
    }
}

void GraphicsV2Compositor::UpdateScene(uint32_t elapsed_ms, uint32_t generation, uint32_t& out_dropped_frames) {
    uint32_t d2 = 0, d3 = 0;
    bool l2_disp = false, l3_disp = false;
    uint32_t l2_due_ms = 0U;
    uint64_t l2_ready_us = 0U;
    if (paired_mode_) {
        const auto& c2 = l2_.timing;
        const uint32_t clip_t = steady_bench_mode_
                                    ? elapsed_ms
                                    : ((elapsed_ms > c2.clip_start_ms) ? (elapsed_ms - c2.clip_start_ms) : 0U);
        NgaPairedStreamer::PairedFrameView next_p{};
        const bool got_new = paired_streamer_.AcquirePairForTime(clip_t, generation, next_p, d2);
        if (got_new) {
            l2_due_ms = next_p.display_due_ms;
            l2_ready_us = next_p.ready_us;
            // Update both layer views atomically before releasing the prior pair slot.
            auto apply_pair_layer = [&](LayerSlot& slot, bool has_layer,
                                        const uint8_t* ptr, const uint32_t* row_sigs, uint32_t len, uint16_t w, uint16_t h,
                                        uint16_t nzx1, uint16_t nzy1, uint16_t nzx2, uint16_t nzy2, bool nzv) -> bool {
                if (!slot.active || !has_layer || !ptr) return false;
                const auto& c = slot.timing;
                float opa = 1.0f;
                int32_t xo = 0, yo = 0;
                if (!steady_bench_mode_) {
                    if (elapsed_ms < c.enter_ms || elapsed_ms > c.exit_end_ms) {
                        opa = 0.0f;
                    } else if (elapsed_ms < c.enter_end_ms) {
                        const float s = SmoothStep01(static_cast<float>(elapsed_ms - c.enter_ms) / std::max<uint32_t>(1U, c.enter_end_ms - c.enter_ms));
                        opa = s;
                        xo = static_cast<int32_t>(std::lround((1.0f - s) * c.slide_dx));
                        yo = static_cast<int32_t>(std::lround((1.0f - s) * c.slide_dy));
                    } else if (elapsed_ms > c.exit_ms) {
                        const float s = SmoothStep01(static_cast<float>(elapsed_ms - c.exit_ms) / std::max<uint32_t>(1U, c.exit_end_ms - c.exit_ms));
                        opa = 1.0f - s;
                        xo = static_cast<int32_t>(std::lround(s * c.slide_dx));
                        yo = static_cast<int32_t>(std::lround(s * c.slide_dy));
                    }
                }
                if (opa <= 0.01f) {
                    if (slot.visible || slot.prev_drawn_valid) {
                        slot.visible = false;
                        if (slot.prev_drawn_valid) {
                            InvalidateScreenArea(slot.prev_drawn_rect);
                            slot.prev_drawn_valid = false;
                        }
                    }
                    return false;
                }
                const int32_t px = AlignEven(c.anchor_x - static_cast<int32_t>(w / 2U) + xo);
                const int32_t py = AlignEven(c.anchor_y - static_cast<int32_t>(h / 2U) + yo);
                const uint8_t opa_u8 = static_cast<uint8_t>(std::lround(opa * 255.0f));
                lv_area_t cur_rect{};
                bool cur_valid = false;
                if (dirty_rect_enabled_) {
                    if (nzv) {
                        cur_rect = lv_area_t{px + nzx1, py + nzy1, px + nzx2, py + nzy2};
                        cur_valid = true;
                    }
                } else {
                    cur_rect = lv_area_t{px, py, px + static_cast<int32_t>(w) - 1, py + static_cast<int32_t>(h) - 1};
                    cur_valid = true;
                }
                const bool pos_chg = (px != slot.draw_x || py != slot.draw_y);
                const bool opa_chg = (opa_u8 != slot.draw_opa);
                const bool can_diff = dirty_rect_enabled_ && slot.visible && slot.prev_drawn_valid &&
                                      !pos_chg && !opa_chg && w == slot.draw_w && h == slot.draw_h && slot.draw_data != nullptr;
                lv_area_t inv_bands[2]{};
                size_t inv_band_count = 0U;
                if (can_diff && (slot.nz_valid || nzv)) {
                    const int32_t ux1 = (slot.nz_valid && nzv) ? std::min<int32_t>(slot.nz_x1, nzx1) : (slot.nz_valid ? slot.nz_x1 : nzx1);
                    const int32_t uy1 = (slot.nz_valid && nzv) ? std::min<int32_t>(slot.nz_y1, nzy1) : (slot.nz_valid ? slot.nz_y1 : nzy1);
                    const int32_t ux2 = (slot.nz_valid && nzv) ? std::max<int32_t>(slot.nz_x2, nzx2) : (slot.nz_valid ? slot.nz_x2 : nzx2);
                    const int32_t uy2 = (slot.nz_valid && nzv) ? std::max<int32_t>(slot.nz_y2, nzy2) : (slot.nz_valid ? slot.nz_y2 : nzy2);
                    lv_area_t local_bands[2]{};
                    const size_t nb = ComputeRgb565A8DiffBands(slot.draw_data, ptr, w, h, ux1, uy1, ux2, uy2,
                                                              local_bands, slot.draw_row_sigs, row_sigs);
                    for (size_t i = 0U; i < nb; ++i) {
                        inv_bands[i] = lv_area_t{px + local_bands[i].x1, py + local_bands[i].y1,
                                                 px + local_bands[i].x2, py + local_bands[i].y2};
                    }
                    inv_band_count = nb;
                } else if (slot.prev_drawn_valid && cur_valid) {
                    inv_bands[0] = UnionArea(slot.prev_drawn_rect, cur_rect);
                    inv_band_count = 1U;
                } else if (cur_valid) {
                    inv_bands[0] = cur_rect;
                    inv_band_count = 1U;
                }
                slot.draw_data = ptr;
                slot.draw_row_sigs = row_sigs;
                slot.draw_data_len = len;
                slot.draw_w = w;
                slot.draw_h = h;
                slot.draw_stride = static_cast<uint16_t>(w * 2U);
                slot.draw_x = px;
                slot.draw_y = py;
                slot.draw_opa = opa_u8;
                slot.nz_x1 = nzx1; slot.nz_y1 = nzy1; slot.nz_x2 = nzx2; slot.nz_y2 = nzy2;
                slot.nz_valid = nzv;
                slot.visible = true;
                slot.prev_drawn_rect = cur_rect;
                slot.prev_drawn_valid = cur_valid;
                for (size_t i = 0U; i < inv_band_count; ++i) InvalidateScreenArea(inv_bands[i]);
                return true;
            };
            l2_disp = apply_pair_layer(l2_, true, next_p.l2_data, next_p.l2_row_sigs, next_p.l2_len, next_p.l2_w, next_p.l2_h,
                                       next_p.l2_nz_x1, next_p.l2_nz_y1, next_p.l2_nz_x2, next_p.l2_nz_y2, next_p.l2_nz_valid);
            if (l3_.active && next_p.has_l3) {
                l3_disp = apply_pair_layer(l3_, true, next_p.l3_data, next_p.l3_row_sigs, next_p.l3_len, next_p.l3_w, next_p.l3_h,
                                           next_p.l3_nz_x1, next_p.l3_nz_y1, next_p.l3_nz_x2, next_p.l3_nz_y2, next_p.l3_nz_valid);
            }
            if (held_pair_.slot_idx >= 0) {
                paired_streamer_.ReleasePair(held_pair_.slot_idx);
            }
            held_pair_ = next_p;
        }
        out_dropped_frames = d2;
    } else {
        UpdateLayer(l2_, elapsed_ms, generation, d2, l2_disp, &l2_due_ms, &l2_ready_us);
        UpdateLayer(l3_, elapsed_ms, generation, d3, l3_disp);
        out_dropped_frames = d2 + d3;
    }
    last_presented_frame_ = (l2_disp || l3_disp);

    if (steady_.active) {
        const uint64_t now_us = CompNowUs();
        if (!steady_.started) {
            const bool ready = paired_mode_
                                   ? (held_pair_.l2_data != nullptr)
                                   : ((l2_.held_view.data != nullptr) &&
                                      (!steady_.dual_layer || l3_.held_view.data != nullptr));
            if (ready) {
                // Start steady clock right after initial warm-up frame(s) are live on screen.
                steady_.started = true;
                steady_.start_us = now_us;
                steady_.scene_origin_us = now_us - static_cast<uint64_t>(elapsed_ms) * 1000ULL;
                steady_.last_tick_us = now_us;
                steady_.l2_last_disp_us = now_us;
                steady_.l3_last_disp_us = now_us;
                steady_.l2_unpaired = false;
                steady_.l3_unpaired = false;
                steady_.trace_late_worker_cnt = 0U;
                steady_.trace_late_slip_cnt = 0U;
                steady_.worker_late_hist.Reset();
                steady_.tick_slip_hist.Reset();
                if (paired_mode_) {
                    paired_streamer_.ResetStats();
                } else {
                    l2_.streamer.ResetStats();
                    l3_.streamer.ResetStats();
                }
                ResetCompInvStats();
            }
        } else {
            steady_.last_tick_us = now_us;
            const uint8_t fps = std::max<uint8_t>(6U, GetPropFpsCap());
            const uint64_t sync_win_us = static_cast<uint64_t>((1000U / fps) + 1U) * 1000ULL;
            const uint32_t stall_thresh_us = 2000000U / static_cast<uint32_t>(fps);
            if (l2_disp) {
                const uint32_t dt = static_cast<uint32_t>(now_us - steady_.l2_last_disp_us);
                steady_.l2_last_disp_us = now_us;
                steady_.l2_frames++;
                steady_.l2_hist.Record(dt);
                if (dt > stall_thresh_us) steady_.l2_stalls_2x++;
                // Rev.12.2 5-stage pacing trace: separate worker lateness from main-thread tick slip.
                const uint64_t deadline_us = steady_.scene_origin_us + static_cast<uint64_t>(l2_due_ms) * 1000ULL;
                const uint32_t worker_late_us = (l2_ready_us > deadline_us)
                                                    ? static_cast<uint32_t>(l2_ready_us - deadline_us)
                                                    : 0U;
                const uint64_t avail_us = std::max(deadline_us, l2_ready_us);
                const uint32_t tick_slip_us = (now_us > avail_us)
                                                  ? static_cast<uint32_t>(now_us - avail_us)
                                                  : 0U;
                steady_.worker_late_hist.Record(worker_late_us);
                steady_.tick_slip_hist.Record(tick_slip_us);
                if (now_us > deadline_us + 12000ULL) {
                    if (worker_late_us > 5000U) steady_.trace_late_worker_cnt++;
                    else steady_.trace_late_slip_cnt++;
                }
                if (steady_.dual_layer) {
                    if (steady_.l3_unpaired && (now_us - steady_.l3_last_disp_us) <= sync_win_us) {
                        steady_.paired_frames++;
                        steady_.l3_unpaired = false;
                        steady_.l2_unpaired = false;
                    } else {
                        steady_.l2_unpaired = true;
                    }
                }
            }
            if (l3_disp) {
                const uint32_t dt = static_cast<uint32_t>(now_us - steady_.l3_last_disp_us);
                steady_.l3_last_disp_us = now_us;
                steady_.l3_frames++;
                steady_.l3_hist.Record(dt);
                if (dt > stall_thresh_us) steady_.l3_stalls_2x++;
                if (steady_.dual_layer) {
                    if (steady_.l2_unpaired && (now_us - steady_.l2_last_disp_us) <= sync_win_us) {
                        steady_.paired_frames++;
                        steady_.l2_unpaired = false;
                        steady_.l3_unpaired = false;
                    } else {
                        steady_.l3_unpaired = true;
                    }
                }
            }
        }
    }
}

void GraphicsV2Compositor::RewindScene(uint32_t generation) {
    if (paired_mode_) {
        paired_streamer_.RewindClip(generation);
    } else {
        l2_.streamer.RewindClip(generation);
        l3_.streamer.RewindClip(generation);
    }
}

void GraphicsV2Compositor::CloseLayer(LayerSlot& slot, uint32_t generation, bool hard_hide) {
    slot.visible = false;
    slot.draw_data = nullptr;
    slot.draw_row_sigs = nullptr;
    if (v2_canvas_ && hard_hide && slot.prev_drawn_valid) {
        InvalidateScreenArea(slot.prev_drawn_rect);
    }
    slot.prev_drawn_valid = false;
    ReleaseHeldFrame(slot);
    slot.streamer.CloseClip(generation);
    slot.active = false;
    slot.using_fallback = false;
    slot.dsc.data = nullptr;
    slot.draw_w = 0U;
    slot.draw_h = 0U;
    slot.draw_stride = 0U;
    slot.draw_data_len = 0U;
    slot.draw_x = -9999;
    slot.draw_y = -9999;
    slot.draw_opa = 0U;
    slot.nz_valid = false;
}

void GraphicsV2Compositor::CancelScene(uint32_t generation, bool hard_hide) {
    // Freeze steady capture without erasing final counters so post-stop StatusJson still reads them.
    steady_.active = false;
    if (held_pair_.slot_idx >= 0) {
        paired_streamer_.ReleasePair(held_pair_.slot_idx);
        held_pair_ = NgaPairedStreamer::PairedFrameView{};
    }
    paired_streamer_.CloseClip(generation);
    CloseLayer(l2_, generation, hard_hide);
    CloseLayer(l3_, generation, hard_hide);
    // U2.3.1: reclaim bulk PSRAM slot slabs immediately on stop/idle while keeping persistent
    // worker tasks alive (worker_starts stays 1 across consecutive scenes).
    paired_streamer_.FreeSlotBuffers();
    l2_.streamer.FreeSlotBuffers();
    l3_.streamer.FreeSlotBuffers();
}

// ==============================================================================
// GraphicsV2Runtime
// ==============================================================================
bool GraphicsV2Runtime::Init(DeskbotEyes* eyes, const char* pack_root_dir, void* sd_io_mutex) {
    if (!compositor_.Init(eyes, pack_root_dir, sd_io_mutex)) {
        return false;
    }
    crc_selftest_ok_ = VerifyNga1Crc32SelfTest();
#ifdef ESP_PLATFORM
    ESP_LOGI(kGfxV2Tag, "CRC32 self-test: %s", crc_selftest_ok_ ? "PASS" : "FAIL");
#endif
    director_.Init(eyes, &compositor_);
    director_.RegisterBuiltinPilotTimelines();
    initialized_ = true;
    return true;
}

void GraphicsV2Runtime::SetEnabled(bool enabled, uint32_t now_ms) {
    if (!initialized_) return;
    compositor_.SetEnabledPools(enabled);
    if (enabled && compositor_.IsPackLoaded() && compositor_.Manifest().scene_count > 0U) {
        director_.SetSceneCatalog(compositor_.Manifest().scenes, compositor_.Manifest().scene_count);
    }
    director_.SetEnabled(enabled, now_ms);
}

void GraphicsV2Runtime::SetPackRoot(const char* pack_root_dir) {
    compositor_.SetPackRoot(pack_root_dir);
}

void GraphicsV2Runtime::SetPropFpsCap(uint8_t fps_cap) {
    compositor_.SetPropFpsCap(fps_cap);
}

void GraphicsV2Runtime::SetWorkerPriority(uint8_t prio) {
    compositor_.SetWorkerPriority(prio);
}

void GraphicsV2Runtime::SetIoUnbuffered(bool unbuffered) {
    compositor_.SetIoUnbuffered(unbuffered);
}

bool GraphicsV2Runtime::Play(V2SceneId scene, uint32_t now_ms, bool loop, bool is_idle_decor) {
    if (!initialized_) return false;
    compositor_.SetSteadyBenchMode(false);
    return director_.RequestPlay(scene, now_ms, loop, is_idle_decor, false);
}

bool GraphicsV2Runtime::PlaySteady(V2SceneId scene, uint32_t now_ms) {
    if (!initialized_) return false;
    compositor_.SetSteadyBenchMode(true);
    const bool ok = director_.RequestPlay(scene, now_ms, true, false, true);
    if (!ok) {
        compositor_.SetSteadyBenchMode(false);
    }
    return ok;
}

void GraphicsV2Runtime::Stop(uint32_t now_ms, const char* reason) {
    if (!initialized_) return;
    director_.RequestStop(now_ms, reason);
    compositor_.SetSteadyBenchMode(false);
}

bool GraphicsV2Runtime::EnqueueEvent(V2EventType type, V2SceneId scene, uint32_t now_ms, bool loop) {
    if (!initialized_) return false;
    return director_.EnqueueEvent(type, scene, now_ms, loop);
}

void GraphicsV2Runtime::Tick(uint32_t now_ms) {
    if (!initialized_) return;
    director_.Tick(now_ms);
}

uint32_t GraphicsV2Runtime::MsUntilNextFrame(uint32_t now_ms) const {
    if (!initialized_ || !director_.IsActive()) return UINT32_MAX;
    const uint32_t elapsed_ms = now_ms - director_.SceneStartMs();
    return compositor_.MsUntilNextFrame(elapsed_ms);
}

std::string GraphicsV2Runtime::StatusJson(uint32_t music_drops, const DisplayRenderTelemetry* disp_perf) const {
    const auto& st = director_.Status();
    const auto s2 = compositor_.GetL2Stats();
    const auto s3 = compositor_.GetL3Stats();
    const auto ss = compositor_.GetSteadySummary();
    const DisplayRenderTelemetry dp = disp_perf ? *disp_perf : DisplayRenderTelemetry{};
    size_t psram_free = 0U, psram_largest = 0U;
    Nga1ClipStreamer::QueryPsramHeadroom(psram_free, psram_largest);
    size_t dma_free = 0U, dma_min = 0U, dma_largest = 0U;
#ifdef ESP_PLATFORM
    dma_free = heap_caps_get_free_size(MALLOC_CAP_DMA);
    dma_min = heap_caps_get_minimum_free_size(MALLOC_CAP_DMA);
    dma_largest = heap_caps_get_largest_free_block(MALLOC_CAP_DMA);
#endif
    // Reuse one small buffer so task stack frame stays well under -Werror=frame-larger-than=1536.
    char buf[720]{};
    std::string out;
    out.reserve(3200);
    std::snprintf(buf, sizeof(buf),
                  "{\"enabled\":%s,\"state\":\"%s\",\"scene\":\"%s\",\"source\":\"%s\","
                  "\"pack_revision\":\"%s\",\"pack_slot\":\"%s\",\"paired_mode\":%s,\"fps_cap\":%lu,\"worker_prio\":%lu,\"ring_slots\":%lu,\"ring_slots_cfg\":%lu,"
                  "\"dirty_rect\":%s,\"comp_inv_px_avg\":%lu,\"ota_defers\":%lu,\"eye_sdf_deferred\":%lu,"
                  "\"io_unbuffered\":%s,\"crc_selftest_ok\":%s,\"music_drops\":%lu,"
                  "\"psram_free\":%lu,\"psram_largest\":%lu,"
                  "\"dma_free\":%lu,\"dma_min\":%lu,\"dma_largest\":%lu,"
                  "\"generation\":%lu,\"dropped\":%lu,\"transitions\":%lu,\"preemptions\":%lu,\"stale_ignored\":%lu,",
                  st.enabled ? "true" : "false",
                  V2DirectorStateToName(st.state),
                  V2SceneToName(st.active_scene),
                  V2SourceModeToName(st.source_mode),
                  st.pack_revision,
                  compositor_.PackSlotName(),
                  compositor_.IsPairedMode() ? "true" : "false",
                  static_cast<unsigned long>(s2.fps_cap),
                  static_cast<unsigned long>(s2.worker_prio),
                  static_cast<unsigned long>(compositor_.GetActiveRingSlots()),
                  static_cast<unsigned long>(compositor_.GetPreferredRingSlots()),
                  compositor_.IsDirtyRectEnabled() ? "true" : "false",
                  static_cast<unsigned long>(compositor_.GetCompInvPxAvg()),
                  static_cast<unsigned long>(dp.ota_defers),
                  static_cast<unsigned long>(dp.eye_sdf_deferred),
                  compositor_.IsIoUnbuffered() ? "true" : "false",
                  crc_selftest_ok_ ? "true" : "false",
                  static_cast<unsigned long>(music_drops),
                  static_cast<unsigned long>(psram_free),
                  static_cast<unsigned long>(psram_largest),
                  static_cast<unsigned long>(dma_free),
                  static_cast<unsigned long>(dma_min),
                  static_cast<unsigned long>(dma_largest),
                  static_cast<unsigned long>(st.scene_generation),
                  static_cast<unsigned long>(st.dropped_frames),
                  static_cast<unsigned long>(st.transitions_completed),
                  static_cast<unsigned long>(st.preemptions),
                  static_cast<unsigned long>(st.stale_callbacks_ignored));
    out += buf;
    std::snprintf(buf, sizeof(buf),
                  "\"lvgl_fps\":%.1f,\"eye_fps\":%.1f,\"tick_avg_ms\":%.2f,\"v2_tick_avg_ms\":%.2f,\"eyes_tick_avg_ms\":%.2f,"
                  "\"sdf_avg_ms\":%.2f,\"sdf_max_ms\":%.2f,\"sdf_calls_s\":%lu,"
                  "\"sdf_hits\":%lu,\"sdf_misses\":%lu,\"eye_inv_px_avg\":%lu,"
                  "\"render_avg_ms\":%.2f,\"render_p95_ms\":%.2f,\"render_p99_ms\":%.2f,\"render_max_ms\":%.2f,"
                  "\"flush_wait_avg_ms\":%.2f,\"flush_wait_p95_ms\":%.2f,\"flushes_per_frame\":%.1f,"
                  "\"inv_px_avg\":%lu,\"dma_bytes_avg\":%lu,\"buf_lines\":%u,\"double_buf\":%s,",
                  static_cast<double>(dp.lvgl_fps),
                  static_cast<double>(dp.eye_fps),
                  static_cast<double>(dp.tick_avg_ms),
                  static_cast<double>(dp.v2_tick_avg_ms),
                  static_cast<double>(dp.eyes_tick_avg_ms),
                  static_cast<double>(dp.sdf_avg_ms),
                  static_cast<double>(dp.sdf_max_ms),
                  static_cast<unsigned long>(dp.sdf_calls_s),
                  static_cast<unsigned long>(dp.sdf_hits),
                  static_cast<unsigned long>(dp.sdf_misses),
                  static_cast<unsigned long>(dp.eye_inv_px_avg),
                  static_cast<double>(dp.render_avg_ms),
                  static_cast<double>(dp.render_p95_ms),
                  static_cast<double>(dp.render_p99_ms),
                  static_cast<double>(dp.render_max_ms),
                  static_cast<double>(dp.flush_wait_avg_ms),
                  static_cast<double>(dp.flush_wait_p95_ms),
                  static_cast<double>(dp.flushes_per_frame),
                  static_cast<unsigned long>(dp.inv_px_avg),
                  static_cast<unsigned long>(dp.dma_bytes_avg),
                  static_cast<unsigned>(dp.buf_lines),
                  dp.double_buf ? "true" : "false");
    out += buf;
    std::snprintf(buf, sizeof(buf),
                  "\"steady_mode\":%s,\"steady_dual\":%s,\"steady_ms\":%lu,"
                  "\"steady_l2_frames\":%lu,\"steady_l3_frames\":%lu,\"steady_paired_frames\":%lu,"
                  "\"l2_int_p50_us\":%lu,\"l2_int_p95_us\":%lu,\"l2_int_p99_us\":%lu,\"l2_int_max_us\":%lu,\"l2_stalls_2x\":%lu,"
                  "\"l3_int_p50_us\":%lu,\"l3_int_p95_us\":%lu,\"l3_int_p99_us\":%lu,\"l3_int_max_us\":%lu,\"l3_stalls_2x\":%lu,"
                  "\"trace_worker_late_avg_us\":%lu,\"trace_worker_late_p95_us\":%lu,"
                  "\"trace_tick_slip_avg_us\":%lu,\"trace_tick_slip_p95_us\":%lu,"
                  "\"trace_comp_flush_avg_us\":%lu,\"trace_comp_flush_p95_us\":%lu,"
                  "\"trace_dma_done_avg_us\":%lu,\"trace_dma_done_p95_us\":%lu,"
                  "\"trace_late_worker_cnt\":%lu,\"trace_late_slip_cnt\":%lu,",
                  ss.steady_mode ? "true" : "false",
                  ss.dual_layer ? "true" : "false",
                  static_cast<unsigned long>(ss.elapsed_ms),
                  static_cast<unsigned long>(ss.l2_frames),
                  static_cast<unsigned long>(ss.l3_frames),
                  static_cast<unsigned long>(ss.paired_frames),
                  static_cast<unsigned long>(ss.l2_int_p50_us),
                  static_cast<unsigned long>(ss.l2_int_p95_us),
                  static_cast<unsigned long>(ss.l2_int_p99_us),
                  static_cast<unsigned long>(ss.l2_int_max_us),
                  static_cast<unsigned long>(ss.l2_stalls_2x),
                  static_cast<unsigned long>(ss.l3_int_p50_us),
                  static_cast<unsigned long>(ss.l3_int_p95_us),
                  static_cast<unsigned long>(ss.l3_int_p99_us),
                  static_cast<unsigned long>(ss.l3_int_max_us),
                  static_cast<unsigned long>(ss.l3_stalls_2x),
                  static_cast<unsigned long>(ss.trace_worker_late_avg_us),
                  static_cast<unsigned long>(ss.trace_worker_late_p95_us),
                  static_cast<unsigned long>(ss.trace_tick_slip_avg_us),
                  static_cast<unsigned long>(ss.trace_tick_slip_p95_us),
                  static_cast<unsigned long>(dp.trace_comp_flush_avg_us),
                  static_cast<unsigned long>(dp.trace_comp_flush_p95_us),
                  static_cast<unsigned long>(dp.trace_dma_done_avg_us),
                  static_cast<unsigned long>(dp.trace_dma_done_p95_us),
                  static_cast<unsigned long>(ss.trace_late_worker_cnt),
                  static_cast<unsigned long>(ss.trace_late_slip_cnt));
    out += buf;
    std::snprintf(buf, sizeof(buf),
                  "\"l2_decoded\":%lu,\"l2_displayed\":%lu,\"l2_skipped\":%lu,\"l2_bytes\":%llu,\"l2_decimated\":%lu,"
                  "\"l2_underruns\":%lu,\"l2_p50_us\":%lu,\"l2_p95_us\":%lu,\"l2_max_us\":%lu,"
                  "\"l2_seek_avg_us\":%lu,\"l2_seek_max_us\":%lu,\"l2_read_avg_us\":%lu,\"l2_read_max_us\":%lu,"
                  "\"l2_dec_avg_us\":%lu,\"l2_dec_max_us\":%lu,"
                  "\"l2_crc_avg_us\":%lu,\"l2_crc_max_us\":%lu,\"l2_mtx_wait_avg_us\":%lu,\"l2_mtx_wait_max_us\":%lu,"
                  "\"l2_mtx_hold_avg_us\":%lu,\"l2_mtx_hold_max_us\":%lu,\"l2_q_wait_avg_us\":%lu,\"l2_q_wait_max_us\":%lu,\"l2_worker_starts\":%lu,",
                  static_cast<unsigned long>(s2.frames_decoded),
                  static_cast<unsigned long>(s2.frames_displayed),
                  static_cast<unsigned long>(s2.frames_skipped),
                  static_cast<unsigned long long>(s2.bytes_read),
                  static_cast<unsigned long>(s2.frames_decimated_pre_read),
                  static_cast<unsigned long>(s2.underruns),
                  static_cast<unsigned long>(s2.sd_read_p50_us),
                  static_cast<unsigned long>(s2.sd_read_p95_us),
                  static_cast<unsigned long>(s2.sd_read_max_us),
                  static_cast<unsigned long>(s2.seek_avg_us),
                  static_cast<unsigned long>(s2.seek_max_us),
                  static_cast<unsigned long>(s2.read_avg_us),
                  static_cast<unsigned long>(s2.read_max_us),
                  static_cast<unsigned long>(s2.dec_avg_us),
                  static_cast<unsigned long>(s2.dec_max_us),
                  static_cast<unsigned long>(s2.crc_avg_us),
                  static_cast<unsigned long>(s2.crc_max_us),
                  static_cast<unsigned long>(s2.mtx_wait_avg_us),
                  static_cast<unsigned long>(s2.mtx_wait_max_us),
                  static_cast<unsigned long>(s2.mtx_hold_avg_us),
                  static_cast<unsigned long>(s2.mtx_hold_max_us),
                  static_cast<unsigned long>(s2.q_wait_avg_us),
                  static_cast<unsigned long>(s2.q_wait_max_us),
                  static_cast<unsigned long>(s2.worker_starts));
    out += buf;
    std::snprintf(buf, sizeof(buf),
                  "\"l3_decoded\":%lu,\"l3_displayed\":%lu,\"l3_skipped\":%lu,\"l3_bytes\":%llu,\"l3_decimated\":%lu,"
                  "\"l3_underruns\":%lu,\"l3_p50_us\":%lu,\"l3_p95_us\":%lu,\"l3_max_us\":%lu,"
                  "\"l3_seek_avg_us\":%lu,\"l3_seek_max_us\":%lu,\"l3_read_avg_us\":%lu,\"l3_read_max_us\":%lu,"
                  "\"l3_dec_avg_us\":%lu,\"l3_dec_max_us\":%lu,"
                  "\"l3_crc_avg_us\":%lu,\"l3_crc_max_us\":%lu,\"l3_mtx_wait_avg_us\":%lu,\"l3_mtx_wait_max_us\":%lu,"
                  "\"l3_mtx_hold_avg_us\":%lu,\"l3_mtx_hold_max_us\":%lu,\"l3_q_wait_avg_us\":%lu,\"l3_q_wait_max_us\":%lu,\"l3_worker_starts\":%lu,",
                  static_cast<unsigned long>(s3.frames_decoded),
                  static_cast<unsigned long>(s3.frames_displayed),
                  static_cast<unsigned long>(s3.frames_skipped),
                  static_cast<unsigned long long>(s3.bytes_read),
                  static_cast<unsigned long>(s3.frames_decimated_pre_read),
                  static_cast<unsigned long>(s3.underruns),
                  static_cast<unsigned long>(s3.sd_read_p50_us),
                  static_cast<unsigned long>(s3.sd_read_p95_us),
                  static_cast<unsigned long>(s3.sd_read_max_us),
                  static_cast<unsigned long>(s3.seek_avg_us),
                  static_cast<unsigned long>(s3.seek_max_us),
                  static_cast<unsigned long>(s3.read_avg_us),
                  static_cast<unsigned long>(s3.read_max_us),
                  static_cast<unsigned long>(s3.dec_avg_us),
                  static_cast<unsigned long>(s3.dec_max_us),
                  static_cast<unsigned long>(s3.crc_avg_us),
                  static_cast<unsigned long>(s3.crc_max_us),
                  static_cast<unsigned long>(s3.mtx_wait_avg_us),
                  static_cast<unsigned long>(s3.mtx_wait_max_us),
                  static_cast<unsigned long>(s3.mtx_hold_avg_us),
                  static_cast<unsigned long>(s3.mtx_hold_max_us),
                  static_cast<unsigned long>(s3.q_wait_avg_us),
                  static_cast<unsigned long>(s3.q_wait_max_us),
                  static_cast<unsigned long>(s3.worker_starts));
    out += buf;
    const auto at = compositor_.GetPairedAllocTrace();
    std::snprintf(buf, sizeof(buf),
                  "\"u232_slab_b\":%lu,\"u232_wrk_psram\":%s,\"u232_wrk_before_slab\":%s,\"u232_wrk_idle_free\":%s,"
                  "\"u232_wrk_pre_free\":%lu,\"u232_wrk_pre_lg\":%lu,\"u232_wrk_post_free\":%lu,\"u232_wrk_post_lg\":%lu,"
                  "\"u232_slab_pre_free\":%lu,\"u232_slab_pre_lg\":%lu,\"u232_slab_post_free\":%lu,\"u232_slab_post_lg\":%lu,"
                  "\"u232_rdr_post_free\":%lu,\"u232_rdr_post_lg\":%lu,\"u232_stop_post_free\":%lu,\"u232_stop_post_lg\":%lu,"
                  "\"last_error\":\"%s\"}",
                  static_cast<unsigned long>(at.slab_bytes),
                  at.worker_stack_in_psram ? "true" : "false",
                  at.worker_created_before_slab ? "true" : "false",
                  at.worker_idle_before_free ? "true" : "false",
                  static_cast<unsigned long>(at.worker_pre_free),
                  static_cast<unsigned long>(at.worker_pre_largest),
                  static_cast<unsigned long>(at.worker_post_free),
                  static_cast<unsigned long>(at.worker_post_largest),
                  static_cast<unsigned long>(at.slab_pre_free),
                  static_cast<unsigned long>(at.slab_pre_largest),
                  static_cast<unsigned long>(at.slab_post_free),
                  static_cast<unsigned long>(at.slab_post_largest),
                  static_cast<unsigned long>(at.reader_post_free),
                  static_cast<unsigned long>(at.reader_post_largest),
                  static_cast<unsigned long>(at.stop_post_free),
                  static_cast<unsigned long>(at.stop_post_largest),
                  st.last_error);
    out += buf;
    return out;
}

} // namespace deskbot
