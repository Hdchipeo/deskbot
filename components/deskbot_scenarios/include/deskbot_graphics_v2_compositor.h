#pragma once

#include "deskbot_eyes.h"
#include "deskbot_graphics_v2_director.h"
#include "deskbot_nga1_streamer.h"
#include <cstdint>
#include <lvgl.h>
#include <string>

namespace deskbot {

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
    StreamerPerfStats GetL2Stats() const { return l2_.streamer.GetStats(); }
    StreamerPerfStats GetL3Stats() const { return l3_.streamer.GetStats(); }
    void SetPropFpsCap(uint8_t fps_cap);
    uint8_t GetPropFpsCap() const { return l2_.streamer.GetFpsCap(); }
    void SetWorkerPriority(uint8_t prio);
    uint8_t GetWorkerPriority() const { return l2_.streamer.GetWorkerPriority(); }
    void SetSteadyBenchMode(bool steady) { steady_bench_mode_ = steady; }
    bool IsSteadyBenchMode() const { return steady_bench_mode_; }
    void SetIoUnbuffered(bool unbuffered);
    bool IsIoUnbuffered() const { return l2_.streamer.GetIoUnbuffered(); }
    void SetSyncPrimeForTests(bool sync_prime) { sync_prime_ = sync_prime; }

    struct SteadySummary {
        bool     steady_mode = false;
        bool     dual_layer = false;
        uint32_t elapsed_ms = 0;
        uint32_t l2_frames = 0;
        uint32_t l3_frames = 0;
        uint32_t paired_frames = 0;
        uint32_t l2_int_p50_us = 0;
        uint32_t l2_int_p95_us = 0;
        uint32_t l2_int_max_us = 0;
        uint32_t l3_int_p50_us = 0;
        uint32_t l3_int_p95_us = 0;
        uint32_t l3_int_max_us = 0;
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
        uint64_t     l2_last_disp_us = 0U;
        uint64_t     l3_last_disp_us = 0U;
        bool         l2_unpaired = false;
        bool         l3_unpaired = false;
        IntervalHist l2_hist{};
        IntervalHist l3_hist{};
    };

    struct LayerSlot {
        lv_obj_t*         img_obj = nullptr;
        lv_image_dsc_t    dsc{};
        Nga1ClipStreamer  streamer{};
        Nga1ClipStreamer::FrameView held_view{};
        uint8_t*          fallback_buf = nullptr;
        size_t            fallback_cap = 0;
        LvglBinHeaderInfo fallback_info{};
        bool              using_fallback = false;
        V2LayerTiming     timing{};
        bool              active = false;
        int32_t           last_x = -9999;
        int32_t           last_y = -9999;
        uint8_t           last_opa = 0;
    };

    bool CheckScenePsramAdmission(const V2SceneTimeline& scene, char* err, size_t err_sz);
    bool OpenLayer(LayerSlot& slot, const V2LayerTiming& cfg, uint32_t generation, bool& used_fallback);
    void UpdateLayer(LayerSlot& slot, uint32_t elapsed_ms, uint32_t generation, uint32_t& out_dropped, bool move_top, bool& out_displayed);
    void CloseLayer(LayerSlot& slot, uint32_t generation, bool hard_hide);
    bool LoadFallbackBin(LayerSlot& slot, const char* abs_path);
    void ReleaseHeldFrame(LayerSlot& slot);
    void EnsurePackLoaded();

    DeskbotEyes*    eyes_ = nullptr;
    std::string     pack_root_{};
    NgaPackManifest manifest_{};
    bool            pack_loaded_ = false;
    bool            pools_enabled_ = false;
    bool            sync_prime_ = false;
    bool            steady_bench_mode_ = false;
    void*           sd_io_mutex_ = nullptr;

    LayerSlot        l2_{};
    LayerSlot        l3_{};
    SteadyBenchState steady_{};
    char             pack_revision_[32] = "none";
    char             last_err_[96]{};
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
    void SetIoUnbuffered(bool unbuffered);
    bool IsIoUnbuffered() const { return compositor_.IsIoUnbuffered(); }
    bool IsCrcSelfTestOk() const { return crc_selftest_ok_; }
    void SetSyncPrimeForTests(bool sync_prime) { compositor_.SetSyncPrimeForTests(sync_prime); }

    bool Play(V2SceneId scene, uint32_t now_ms, bool loop = false, bool is_idle_decor = false);
    bool PlaySteady(V2SceneId scene, uint32_t now_ms);
    void Stop(uint32_t now_ms, const char* reason = "stop");
    bool EnqueueEvent(V2EventType type, V2SceneId scene, uint32_t now_ms, bool loop = false);
    void Tick(uint32_t now_ms);

    bool IsActive() const { return director_.IsActive(); }
    const GraphicsV2Status& Status() const { return director_.Status(); }
    GraphicsV2Director& Director() { return director_; }
    GraphicsV2Compositor& Compositor() { return compositor_; }
    std::string StatusJson(uint32_t music_drops = 0U) const;

private:
    GraphicsV2Compositor compositor_{};
    GraphicsV2Director   director_{};
    bool                 initialized_ = false;
    bool                 crc_selftest_ok_ = false;
};

} // namespace deskbot
