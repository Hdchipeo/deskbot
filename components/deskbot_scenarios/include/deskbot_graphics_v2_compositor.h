#pragma once

#include "deskbot_eyes.h"
#include "deskbot_graphics_v2_director.h"
#include "deskbot_nga1_streamer.h"
#include <cstdint>
#include <lvgl.h>
#include <string>

namespace deskbot {

struct DisplayRenderTelemetry {
    float    lvgl_fps = 0.0f;
    float    eye_fps = 0.0f;
    float    tick_avg_ms = 0.0f;
    float    v2_tick_avg_ms = 0.0f;
    float    eyes_tick_avg_ms = 0.0f;
    float    sdf_avg_ms = 0.0f;
    float    sdf_max_ms = 0.0f;
    uint32_t sdf_calls_s = 0U;
    uint32_t sdf_hits = 0U;
    uint32_t sdf_misses = 0U;
    uint32_t eye_inv_px_avg = 0U;
    float    render_avg_ms = 0.0f;
    float    render_p95_ms = 0.0f;
    float    render_p99_ms = 0.0f;
    float    render_max_ms = 0.0f;
    float    flush_wait_avg_ms = 0.0f;
    float    flush_wait_p95_ms = 0.0f;
    float    flushes_per_frame = 0.0f;
    uint32_t inv_px_avg = 0U;
    uint32_t dma_bytes_avg = 0U;
    uint16_t buf_lines = 0U;
    bool     double_buf = false;
    uint32_t ota_defers = 0U;
    uint32_t trace_comp_flush_avg_us = 0U;
    uint32_t trace_comp_flush_p95_us = 0U;
    uint32_t trace_dma_done_avg_us = 0U;
    uint32_t trace_dma_done_p95_us = 0U;
    uint32_t eye_sdf_deferred = 0U;
};

// 4-Layer LVGL 9.5 Compositor (L0 optional bg FX -> L1 live SDF eyes -> L2 prop -> L3 hand/tool/steam).
// Strictly allocates bulk PSRAM streaming pools ONLY when Graphics V2 is enabled.
// Enforces CO5300 2px even alignment, pure #000000 canvas, zero HUD rings, and strict buffer lifetime.
class GraphicsV2Compositor : public IPropLayerAdapter {
public:
    // Guaranteed PSRAM headroom reserved for Wi-Fi/LWIP/TLS/Cloud/Opus/fonts.
    static constexpr size_t kMinPsramReserveBytes = 160U * 1024U;

    GraphicsV2Compositor() = default;
    ~GraphicsV2Compositor() override;

    GraphicsV2Compositor(const GraphicsV2Compositor&) = delete;
    GraphicsV2Compositor& operator=(const GraphicsV2Compositor&) = delete;

    bool Init(DeskbotEyes* eyes, const char* pack_root_dir, void* sd_io_mutex = nullptr);
    void SetPackRoot(const char* pack_root_dir);
    void SetEnabledPools(bool enabled);

    bool BeginScene(const V2SceneTimeline& scene, uint32_t generation, V2SourceMode& out_mode) override;
    void UpdateScene(uint32_t elapsed_ms, uint32_t generation, uint32_t& out_dropped_frames) override;
    void CancelScene(uint32_t generation, bool hard_hide) override;
    void RewindScene(uint32_t generation) override;
    const char* PackRevision() const override { return pack_revision_; }
    const char* PackSlotName() const;
    const char* LastError() const override { return last_err_; }

    const NgaPackManifest& Manifest() const { return manifest_; }
    bool IsPackLoaded() const { return pack_loaded_; }
    bool ManifestHasPairedScene() const;
    StreamerPerfStats GetL2Stats() const { return paired_mode_ ? paired_streamer_.GetStats() : l2_.streamer.GetStats(); }
    StreamerPerfStats GetL3Stats() const { return paired_mode_ ? StreamerPerfStats{} : l3_.streamer.GetStats(); }
    StreamerPerfStats GetPairedStats() const { return paired_streamer_.GetStats(); }
    NgaPairedStreamer::AllocTrace GetPairedAllocTrace() const { return paired_streamer_.GetAllocTrace(); }
    NgaPairedStreamer& PairedStreamerForTests() { return paired_streamer_; }
    NgaPairedStreamer::DiagInfo GetPairedDiagInfo() const { return paired_streamer_.GetDiagInfo(); }
    void ResetPairedDiag() { paired_streamer_.ResetStats(); }
    bool IsL2PoolAllocated() const { return l2_.streamer.IsPoolAllocated(); }
    bool IsL3PoolAllocated() const { return l3_.streamer.IsPoolAllocated(); }
    bool IsPairedPoolAllocated() const { return paired_streamer_.IsPoolAllocated(); }
    bool HasAnyActiveWorker() const {
        return l2_.streamer.HasActiveWorker() ||
               l3_.streamer.HasActiveWorker() ||
               paired_streamer_.HasActiveWorker();
    }
    bool IsPairedMode() const { return paired_mode_; }
    void SetPropFpsCap(uint8_t fps_cap);
    uint8_t GetPropFpsCap() const { return l2_.streamer.GetFpsCap(); }
    void SetWorkerPriority(uint8_t prio);
    uint8_t GetWorkerPriority() const { return l2_.streamer.GetWorkerPriority(); }
    void SetPreferredRingSlots(uint8_t slots);
    uint8_t GetPreferredRingSlots() const { return preferred_ring_slots_; }
    uint8_t GetActiveRingSlots() const { return active_ring_slots_; }
    bool LastUpdatePresentedFrame() const { return last_presented_frame_; }
    uint32_t MsUntilNextFrame(uint32_t elapsed_ms) const;
    void SetSteadyBenchMode(bool steady) { steady_bench_mode_ = steady; }
    bool IsSteadyBenchMode() const { return steady_bench_mode_; }
    void SetDirtyRectEnabled(bool enabled) { dirty_rect_enabled_ = enabled; }
    bool IsDirtyRectEnabled() const { return dirty_rect_enabled_; }
    void SetIoUnbuffered(bool unbuffered);
    bool IsIoUnbuffered() const { return l2_.streamer.GetIoUnbuffered(); }
    void SetSyncPrimeForTests(bool sync_prime) { sync_prime_ = sync_prime; }
    uint32_t GetCompInvPxAvg() const {
        return (comp_inv_count_ > 0U)
                   ? static_cast<uint32_t>(comp_inv_px_total_ / comp_inv_count_)
                   : 0U;
    }
    void ResetCompInvStats() {
        comp_inv_px_total_ = 0U;
        comp_inv_count_ = 0U;
    }

    struct SteadySummary {
        bool     steady_mode = false;
        bool     dual_layer = false;
        uint32_t elapsed_ms = 0;
        uint32_t l2_frames = 0;
        uint32_t l3_frames = 0;
        uint32_t paired_frames = 0;
        uint32_t l2_int_p50_us = 0;
        uint32_t l2_int_p95_us = 0;
        uint32_t l2_int_p99_us = 0;
        uint32_t l2_int_max_us = 0;
        uint32_t l2_stalls_2x = 0;
        uint32_t l3_int_p50_us = 0;
        uint32_t l3_int_p95_us = 0;
        uint32_t l3_int_p99_us = 0;
        uint32_t l3_int_max_us = 0;
        uint32_t l3_stalls_2x = 0;
        uint32_t trace_worker_late_avg_us = 0;
        uint32_t trace_worker_late_p95_us = 0;
        uint32_t trace_tick_slip_avg_us = 0;
        uint32_t trace_tick_slip_p95_us = 0;
        uint32_t trace_late_worker_cnt = 0;
        uint32_t trace_late_slip_cnt = 0;
    };
    SteadySummary GetSteadySummary() const;

private:
    // Fixed 128-bin interval histogram (~272 B, zero malloc) capturing EVERY displayed frame interval.
    struct IntervalHist {
        uint16_t bins[128]{};
        uint32_t count = 0;
        uint32_t max_us = 0;
        uint64_t sum_us = 0;

        void Reset() {
            for (auto& b : bins) b = 0U;
            count = 0U;
            max_us = 0U;
            sum_us = 0U;
        }
        void Record(uint32_t dt_us);
        uint32_t PercentileUs(uint32_t pct) const;
    };

    struct SteadyBenchState {
        bool         active = false;
        bool         started = false;
        bool         dual_layer = false;
        uint64_t     start_us = 0U;
        uint64_t     last_tick_us = 0U;
        uint32_t     l2_frames = 0U;
        uint32_t     l3_frames = 0U;
        uint32_t     paired_frames = 0U;
        uint32_t     l2_stalls_2x = 0U;
        uint32_t     l3_stalls_2x = 0U;
        uint64_t     l2_last_disp_us = 0U;
        uint64_t     l3_last_disp_us = 0U;
        bool         l2_unpaired = false;
        bool         l3_unpaired = false;
        uint64_t     scene_origin_us = 0U;
        uint32_t     trace_late_worker_cnt = 0U;
        uint32_t     trace_late_slip_cnt = 0U;
        IntervalHist l2_hist{};
        IntervalHist l3_hist{};
        IntervalHist worker_late_hist{};
        IntervalHist tick_slip_hist{};
    };

    struct LayerSlot {
        lv_image_dsc_t              dsc{}; // Used only on non-RGB565 fallback layers (e.g. snapshot)
        Nga1ClipStreamer            streamer{};
        Nga1ClipStreamer::FrameView held_view{};
        uint8_t*                    fallback_buf = nullptr;
        size_t                      fallback_cap = 0;
        LvglBinHeaderInfo           fallback_info{};
        uint16_t                    fallback_nz_x1 = 0;
        uint16_t                    fallback_nz_y1 = 0;
        uint16_t                    fallback_nz_x2 = 0;
        uint16_t                    fallback_nz_y2 = 0;
        bool                        fallback_nz_valid = false;
        bool                        using_fallback = false;
        V2LayerTiming               timing{};
        bool                        active = false;
        bool                        visible = false;
        const uint8_t*              draw_data = nullptr;
        const uint32_t*             draw_row_sigs = nullptr;
        uint32_t                    draw_data_len = 0;
        uint16_t                    draw_w = 0;
        uint16_t                    draw_h = 0;
        uint16_t                    draw_stride = 0;
        int32_t                     draw_x = -9999;
        int32_t                     draw_y = -9999;
        uint8_t                     draw_opa = 0;
        uint16_t                    nz_x1 = 0;
        uint16_t                    nz_y1 = 0;
        uint16_t                    nz_x2 = 0;
        uint16_t                    nz_y2 = 0;
        bool                        nz_valid = false;
        lv_area_t                   prev_drawn_rect{};
        bool                        prev_drawn_valid = false;
    };

    static void DrawV2LayersCb(lv_event_t* e);
    void RenderLayersToLvgl(lv_layer_t* layer) const;
    void InvalidateScreenArea(const lv_area_t& area);
    bool CheckScenePsramAdmission(const V2SceneTimeline& scene, char* err, size_t err_sz, uint8_t& out_ngp_slots);
    bool OpenLayer(LayerSlot& slot, const V2LayerTiming& cfg, uint32_t generation, bool& used_fallback);
    void UpdateLayer(LayerSlot& slot, uint32_t elapsed_ms, uint32_t generation, uint32_t& out_dropped,
                     bool& out_displayed, uint32_t* out_due_ms = nullptr, uint64_t* out_ready_us = nullptr);
    void CloseLayer(LayerSlot& slot, uint32_t generation, bool hard_hide);
    bool LoadFallbackBin(LayerSlot& slot, const char* abs_path);
    void ReleaseHeldFrame(LayerSlot& slot);
    void EnsurePackLoaded();

    DeskbotEyes*    eyes_ = nullptr;
    lv_obj_t*       v2_canvas_ = nullptr;
    std::string     pack_root_{};
    NgaPackManifest manifest_{};
    bool            pack_loaded_ = false;
    bool            pools_enabled_ = false;
    bool            sync_prime_ = false;
    bool            steady_bench_mode_ = false;
    bool            dirty_rect_enabled_ = true;
    void*           sd_io_mutex_ = nullptr;
    uint64_t        comp_inv_px_total_ = 0U;
    uint32_t        comp_inv_count_ = 0U;

    LayerSlot                    l2_{};
    LayerSlot                    l3_{};
    NgaPairedStreamer            paired_streamer_{};
    NgaPairedStreamer::PairedFrameView held_pair_{};
    bool                         paired_mode_ = false;
    uint8_t                      preferred_ring_slots_ = 2U;
    uint8_t                      active_ring_slots_ = 2U;
    bool                         last_presented_frame_ = false;
    SteadyBenchState             steady_{};
    char                         pack_revision_[32] = "none";
    char                         last_err_[96]{};
};

// Convenience owner uniting P3 GraphicsV2Director + P4 GraphicsV2Compositor.
// Single LVGL owner: caller calls Tick(now_ms) strictly while holding the display lock.
class GraphicsV2Runtime {
public:
    bool Init(DeskbotEyes* eyes, const char* pack_root_dir, void* sd_io_mutex = nullptr);
    void SetEnabled(bool enabled, uint32_t now_ms);
    bool IsEnabled() const { return director_.IsEnabled(); }
    void SetPackRoot(const char* pack_root_dir);
    void SetPropFpsCap(uint8_t fps_cap);
    uint8_t GetPropFpsCap() const { return compositor_.GetPropFpsCap(); }
    void SetWorkerPriority(uint8_t prio);
    uint8_t GetWorkerPriority() const { return compositor_.GetWorkerPriority(); }
    void SetPreferredRingSlots(uint8_t slots) { compositor_.SetPreferredRingSlots(slots); }
    uint8_t GetPreferredRingSlots() const { return compositor_.GetPreferredRingSlots(); }
    uint8_t GetActiveRingSlots() const { return compositor_.GetActiveRingSlots(); }
    bool LastUpdatePresentedFrame() const { return compositor_.LastUpdatePresentedFrame(); }
    uint32_t MsUntilNextFrame(uint32_t now_ms) const;
    void SetIoUnbuffered(bool unbuffered);
    bool IsIoUnbuffered() const { return compositor_.IsIoUnbuffered(); }
    void SetDirtyRectEnabled(bool enabled) { compositor_.SetDirtyRectEnabled(enabled); }
    bool IsDirtyRectEnabled() const { return compositor_.IsDirtyRectEnabled(); }
    bool IsCrcSelfTestOk() const { return crc_selftest_ok_; }
    void SetSyncPrimeForTests(bool sync_prime) { compositor_.SetSyncPrimeForTests(sync_prime); }
    void SetCueSink(IV2CueSink* sink) { director_.SetCueSink(sink); }

    bool Play(V2SceneId scene, uint32_t now_ms, bool loop = false, bool is_idle_decor = false);
    bool PlaySteady(V2SceneId scene, uint32_t now_ms);
    void Stop(uint32_t now_ms, const char* reason = "stop");
    bool EnqueueEvent(V2EventType type, V2SceneId scene, uint32_t now_ms, bool loop = false);
    void Tick(uint32_t now_ms);

    bool IsActive() const { return director_.IsActive(); }
    const GraphicsV2Status& Status() const { return director_.Status(); }
    GraphicsV2Director& Director() { return director_; }
    GraphicsV2Compositor& Compositor() { return compositor_; }
    std::string StatusJson(uint32_t music_drops = 0U, const DisplayRenderTelemetry* disp_perf = nullptr) const;

private:
    GraphicsV2Compositor compositor_{};
    GraphicsV2Director   director_{};
    bool                 initialized_ = false;
    bool                 crc_selftest_ok_ = false;
};

} // namespace deskbot
