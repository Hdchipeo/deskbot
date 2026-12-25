#include "deskbot_graphics_v2_compositor.h"
#include <algorithm>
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

int32_t AlignEven(int32_t v) {
    return v & ~1;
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
    l2_.img_obj = nullptr;
    l3_.img_obj = nullptr;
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
    if (pack_root_dir && pack_root_dir[0] != '\0') {
        pack_root_ = pack_root_dir;
    }
    if (!eyes_ || !eyes_->GetForegroundLayer()) {
        std::snprintf(last_err_, sizeof(last_err_), "%s", "missing_fg_layer");
        return false;
    }

    auto make_img = [this](LayerSlot& slot) {
        if (slot.img_obj) return;
        slot.img_obj = lv_image_create(eyes_->GetForegroundLayer());
        lv_obj_remove_style_all(slot.img_obj);
        lv_obj_clear_flag(slot.img_obj, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_clear_flag(slot.img_obj, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(slot.img_obj, LV_OBJ_FLAG_HIDDEN);
    };
    make_img(l2_);
    make_img(l3_);
    // Note: Streaming PSRAM pools remain UNALLOCATED until SetEnabledPools(true)!
    return true;
}

void GraphicsV2Compositor::SetPackRoot(const char* pack_root_dir) {
    pack_root_ = (pack_root_dir && pack_root_dir[0] != '\0') ? pack_root_dir : "";
    pack_loaded_ = false;
    std::snprintf(pack_revision_, sizeof(pack_revision_), "%s", "none");
}

const char* GraphicsV2Compositor::PackSlotName() const {
    static constexpr const char kLz4Suffix[] = "lz4";
    constexpr size_t kSuffixLen = sizeof(kLz4Suffix) - 1U;
    if (pack_root_.size() >= kSuffixLen &&
        pack_root_.compare(pack_root_.size() - kSuffixLen, kSuffixLen, kLz4Suffix) == 0) {
        return "lz4";
    }
    return "raw";
}

void GraphicsV2Compositor::SetEnabledPools(bool enabled) {
    if (pools_enabled_ == enabled) return;
    pools_enabled_ = enabled;
    if (enabled) {
        EnsurePackLoaded();
    } else {
        CancelScene(0U, true);
        l2_.streamer.FreePool();
        l3_.streamer.FreePool();
    }
}

void GraphicsV2Compositor::SetPropFpsCap(uint8_t fps_cap) {
    l2_.streamer.SetFpsCap(fps_cap);
    l3_.streamer.SetFpsCap(fps_cap);
}

void GraphicsV2Compositor::SetWorkerPriority(uint8_t prio) {
    l2_.streamer.SetWorkerPriority(prio);
    l3_.streamer.SetWorkerPriority(prio);
}

void GraphicsV2Compositor::SetIoUnbuffered(bool unbuffered) {
    l2_.streamer.SetIoUnbuffered(unbuffered);
    l3_.streamer.SetIoUnbuffered(unbuffered);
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
    out.l2_int_max_us = steady_.l2_hist.max_us;
    out.l3_int_p50_us = steady_.l3_hist.PercentileUs(50U);
    out.l3_int_p95_us = steady_.l3_hist.PercentileUs(95U);
    out.l3_int_max_us = steady_.l3_hist.max_us;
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
    if (got != static_cast<size_t>(fsz)) return false;

    char err[64]{};
    if (!ValidateLvglRgb565A8Bin(slot.fallback_buf, got, slot.fallback_info, err, sizeof(err))) {
        std::snprintf(last_err_, sizeof(last_err_), "%s", err);
        return false;
    }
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
    if (JoinSafeRootPath(pack_root_.c_str(), cfg.asset_nga, abs_nga, sizeof(abs_nga))) {
        const size_t needed = (cfg.expected_w > 0 && cfg.expected_h > 0)
                                  ? static_cast<size_t>(cfg.expected_w) * cfg.expected_h * 3U
                                  : kNga1MaxFrameBytes;
        if (slot.streamer.AllocatePool(std::min<size_t>(needed, kNga1MaxFrameBytes)) &&
            slot.streamer.OpenClip(abs_nga, generation, !sync_prime_)) {
            if (sync_prime_) {
                if (!slot.streamer.PrimeFirstFrame(generation)) {
                    slot.streamer.CloseClip(generation);
                } else {
                    slot.using_fallback = false;
                    slot.active = true;
                    return true;
                }
            } else {
                slot.using_fallback = false;
                slot.active = true;
                return true;
            }
        }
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

bool GraphicsV2Compositor::CheckScenePsramAdmission(const V2SceneTimeline& scene, char* err, size_t err_sz) {
    const size_t l2_slot = EstimateLayerSlotBytes(scene.l2);
    const size_t l3_slot = EstimateLayerSlotBytes(scene.l3);
    const size_t need_total = Nga1ClipStreamer::kRingSlots * (l2_slot + l3_slot);
    const size_t max_slot = std::max(l2_slot, l3_slot);

    size_t free_psram = 0U;
    size_t largest_psram = 0U;
    Nga1ClipStreamer::QueryPsramHeadroom(free_psram, largest_psram);

    const bool ok = (free_psram >= need_total + kMinPsramReserveBytes) && (largest_psram >= max_slot);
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
    // Release prior scene slot buffers first (keeping persistent workers alive) so admission
    // checks real headroom and single-layer scenes never hold stale L3 buffers.
    CancelScene(generation, true);
    l2_.streamer.FreeSlotBuffers();
    l3_.streamer.FreeSlotBuffers();

    EnsurePackLoaded();
    if (!pack_loaded_) {
        out_mode = V2SourceMode::kLegacy;
        if (last_err_[0] == '\0') std::snprintf(last_err_, sizeof(last_err_), "%s", "pack_not_loaded");
        return false;
    }

    if (!CheckScenePsramAdmission(scene, last_err_, sizeof(last_err_))) {
        out_mode = V2SourceMode::kLegacy;
        return false;
    }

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
    steady_.l2_last_disp_us = 0U;
    steady_.l3_last_disp_us = 0U;
    steady_.l2_unpaired = false;
    steady_.l3_unpaired = false;
    steady_.l2_hist.Reset();
    steady_.l3_hist.Reset();

    out_mode = (fb2 || fb3) ? V2SourceMode::kSdStaticFallback : V2SourceMode::kSdNga1Stream;
    return true;
}

void GraphicsV2Compositor::UpdateLayer(LayerSlot& slot, uint32_t elapsed_ms, uint32_t generation, uint32_t& out_dropped, bool move_top, bool& out_displayed) {
    out_displayed = false;
    if (!slot.active || !slot.img_obj) return;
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
        if (!lv_obj_has_flag(slot.img_obj, LV_OBJ_FLAG_HIDDEN)) {
            lv_obj_add_flag(slot.img_obj, LV_OBJ_FLAG_HIDDEN);
            lv_obj_invalidate(slot.img_obj);
        }
        return;
    }

    uint16_t w = 0, h = 0, stride = 0;
    const uint8_t* data_ptr = nullptr;
    uint32_t data_len = 0;
    bool src_changed = false;

    if (slot.using_fallback) {
        w = slot.fallback_info.width;
        h = slot.fallback_info.height;
        stride = slot.fallback_info.stride;
        data_ptr = slot.fallback_buf + 12U;
        data_len = slot.fallback_info.payload_bytes;
        src_changed = (slot.dsc.data != data_ptr);
    } else {
        const uint32_t clip_t = steady_bench_mode_
                                    ? elapsed_ms
                                    : ((elapsed_ms > c.clip_start_ms) ? (elapsed_ms - c.clip_start_ms) : 0U);
        Nga1ClipStreamer::FrameView next_view{};
        if (slot.streamer.AcquireFrameForTime(clip_t, generation, next_view, out_dropped)) {
            ReleaseHeldFrame(slot);
            slot.held_view = next_view;
            src_changed = true;
            out_displayed = true;
        }
        if (slot.held_view.data != nullptr) {
            w = slot.held_view.width;
            h = slot.held_view.height;
            stride = slot.held_view.stride;
            data_ptr = slot.held_view.data;
            data_len = slot.held_view.data_len;
        } else {
            return;
        }
    }

    if (src_changed) {
        slot.dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
        slot.dsc.header.cf = LV_COLOR_FORMAT_RGB565A8;
        slot.dsc.header.flags = 0;
        slot.dsc.header.w = w;
        slot.dsc.header.h = h;
        slot.dsc.header.stride = stride;
        slot.dsc.data_size = data_len;
        slot.dsc.data = data_ptr;
#if LV_CACHE_DEF_SIZE > 0
        lv_image_cache_drop(&slot.dsc);
#endif
        lv_image_set_src(slot.img_obj, &slot.dsc);
    }

    const int32_t px = AlignEven(c.anchor_x - static_cast<int32_t>(w / 2U) + xo);
    const int32_t py = AlignEven(c.anchor_y - static_cast<int32_t>(h / 2U) + yo);
    const uint8_t opa_u8 = static_cast<uint8_t>(std::lround(opa * 255.0f));

    if (px != slot.last_x || py != slot.last_y) {
        lv_obj_set_pos(slot.img_obj, px, py);
        slot.last_x = px;
        slot.last_y = py;
    }
    if (opa_u8 != slot.last_opa) {
        lv_obj_set_style_image_opa(slot.img_obj, opa_u8, 0);
        slot.last_opa = opa_u8;
    }
    if (lv_obj_has_flag(slot.img_obj, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_clear_flag(slot.img_obj, LV_OBJ_FLAG_HIDDEN);
    }
    if (move_top) {
        lv_obj_move_foreground(slot.img_obj);
    }
    if (src_changed) {
        lv_obj_invalidate(slot.img_obj);
    }
}

void GraphicsV2Compositor::UpdateScene(uint32_t elapsed_ms, uint32_t generation, uint32_t& out_dropped_frames) {
    uint32_t d2 = 0, d3 = 0;
    bool l2_disp = false, l3_disp = false;
    UpdateLayer(l2_, elapsed_ms, generation, d2, false, l2_disp);
    UpdateLayer(l3_, elapsed_ms, generation, d3, true, l3_disp);
    out_dropped_frames = d2 + d3;

    if (steady_.active) {
        const uint64_t now_us = CompNowUs();
        if (!steady_.started) {
            const bool ready = (l2_.held_view.data != nullptr) &&
                               (!steady_.dual_layer || l3_.held_view.data != nullptr);
            if (ready) {
                // Start steady clock right after initial warm-up frame(s) are live on screen.
                steady_.started = true;
                steady_.start_us = now_us;
                steady_.last_tick_us = now_us;
                steady_.l2_last_disp_us = now_us;
                steady_.l3_last_disp_us = now_us;
                steady_.l2_unpaired = false;
                steady_.l3_unpaired = false;
                l2_.streamer.ResetStats();
                l3_.streamer.ResetStats();
            }
        } else {
            steady_.last_tick_us = now_us;
            const uint8_t fps = std::max<uint8_t>(6U, GetPropFpsCap());
            const uint64_t sync_win_us = static_cast<uint64_t>((1000U / fps) + 1U) * 1000ULL;
            if (l2_disp) {
                const uint32_t dt = static_cast<uint32_t>(now_us - steady_.l2_last_disp_us);
                steady_.l2_last_disp_us = now_us;
                steady_.l2_frames++;
                steady_.l2_hist.Record(dt);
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
    l2_.streamer.RewindClip(generation);
    l3_.streamer.RewindClip(generation);
}

void GraphicsV2Compositor::CloseLayer(LayerSlot& slot, uint32_t generation, bool hard_hide) {
    if (slot.img_obj && hard_hide) {
        lv_obj_add_flag(slot.img_obj, LV_OBJ_FLAG_HIDDEN);
        lv_image_set_src(slot.img_obj, nullptr);
    }
    ReleaseHeldFrame(slot);
    slot.streamer.CloseClip(generation);
    slot.active = false;
    slot.using_fallback = false;
    slot.dsc.data = nullptr;
    slot.last_x = -9999;
    slot.last_y = -9999;
    slot.last_opa = 0;
}

void GraphicsV2Compositor::CancelScene(uint32_t generation, bool hard_hide) {
    // Freeze steady capture without erasing final counters so post-stop StatusJson still reads them.
    steady_.active = false;
    CloseLayer(l2_, generation, hard_hide);
    CloseLayer(l3_, generation, hard_hide);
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

std::string GraphicsV2Runtime::StatusJson(uint32_t music_drops) const {
    const auto& st = director_.Status();
    const auto s2 = compositor_.GetL2Stats();
    const auto s3 = compositor_.GetL3Stats();
    const auto ss = compositor_.GetSteadySummary();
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
    out.reserve(1792);
    std::snprintf(buf, sizeof(buf),
                  "{\"enabled\":%s,\"state\":\"%s\",\"scene\":\"%s\",\"source\":\"%s\","
                  "\"pack_revision\":\"%s\",\"pack_slot\":\"%s\",\"fps_cap\":%lu,\"worker_prio\":%lu,\"ring_slots\":%lu,"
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
                  static_cast<unsigned long>(s2.fps_cap),
                  static_cast<unsigned long>(s2.worker_prio),
                  static_cast<unsigned long>(Nga1ClipStreamer::kRingSlots),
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
                  "\"steady_mode\":%s,\"steady_dual\":%s,\"steady_ms\":%lu,"
                  "\"steady_l2_frames\":%lu,\"steady_l3_frames\":%lu,\"steady_paired_frames\":%lu,"
                  "\"l2_int_p50_us\":%lu,\"l2_int_p95_us\":%lu,\"l2_int_max_us\":%lu,"
                  "\"l3_int_p50_us\":%lu,\"l3_int_p95_us\":%lu,\"l3_int_max_us\":%lu,",
                  ss.steady_mode ? "true" : "false",
                  ss.dual_layer ? "true" : "false",
                  static_cast<unsigned long>(ss.elapsed_ms),
                  static_cast<unsigned long>(ss.l2_frames),
                  static_cast<unsigned long>(ss.l3_frames),
                  static_cast<unsigned long>(ss.paired_frames),
                  static_cast<unsigned long>(ss.l2_int_p50_us),
                  static_cast<unsigned long>(ss.l2_int_p95_us),
                  static_cast<unsigned long>(ss.l2_int_max_us),
                  static_cast<unsigned long>(ss.l3_int_p50_us),
                  static_cast<unsigned long>(ss.l3_int_p95_us),
                  static_cast<unsigned long>(ss.l3_int_max_us));
    out += buf;
    std::snprintf(buf, sizeof(buf),
                  "\"l2_decoded\":%lu,\"l2_displayed\":%lu,\"l2_skipped\":%lu,\"l2_bytes\":%llu,\"l2_decimated\":%lu,"
                  "\"l2_underruns\":%lu,\"l2_p50_us\":%lu,\"l2_p95_us\":%lu,\"l2_max_us\":%lu,"
                  "\"l2_seek_avg_us\":%lu,\"l2_seek_max_us\":%lu,\"l2_read_avg_us\":%lu,\"l2_read_max_us\":%lu,"
                  "\"l2_dec_avg_us\":%lu,\"l2_dec_max_us\":%lu,"
                  "\"l2_crc_avg_us\":%lu,\"l2_crc_max_us\":%lu,\"l2_mtx_wait_avg_us\":%lu,\"l2_mtx_wait_max_us\":%lu,"
                  "\"l2_mtx_hold_avg_us\":%lu,\"l2_mtx_hold_max_us\":%lu,\"l2_worker_starts\":%lu,",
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
                  static_cast<unsigned long>(s2.worker_starts));
    out += buf;
    std::snprintf(buf, sizeof(buf),
                  "\"l3_decoded\":%lu,\"l3_displayed\":%lu,\"l3_skipped\":%lu,\"l3_bytes\":%llu,\"l3_decimated\":%lu,"
                  "\"l3_underruns\":%lu,\"l3_p50_us\":%lu,\"l3_p95_us\":%lu,\"l3_max_us\":%lu,"
                  "\"l3_seek_avg_us\":%lu,\"l3_seek_max_us\":%lu,\"l3_read_avg_us\":%lu,\"l3_read_max_us\":%lu,"
                  "\"l3_dec_avg_us\":%lu,\"l3_dec_max_us\":%lu,"
                  "\"l3_crc_avg_us\":%lu,\"l3_crc_max_us\":%lu,\"l3_mtx_wait_avg_us\":%lu,\"l3_mtx_wait_max_us\":%lu,"
                  "\"l3_mtx_hold_avg_us\":%lu,\"l3_mtx_hold_max_us\":%lu,\"l3_worker_starts\":%lu,\"last_error\":\"%s\"}",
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
                  static_cast<unsigned long>(s3.worker_starts),
                  st.last_error);
    out += buf;
    return out;
}

} // namespace deskbot
