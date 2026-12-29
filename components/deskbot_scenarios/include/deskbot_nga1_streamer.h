#pragma once

#include "deskbot_nga1_reader.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>

#ifdef ESP_PLATFORM
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#else
#include <condition_variable>
#include <thread>
#endif

namespace deskbot {

// Computes tight bounding box of pixels with alpha > 0 inside an A8 plane.
// Returns true if at least one non-zero pixel exists; false if frame is fully transparent.
bool ComputeAlphaOpaqueBbox(const uint8_t* alpha,
                            uint16_t w,
                            uint16_t h,
                            uint16_t& x1,
                            uint16_t& y1,
                            uint16_t& x2,
                            uint16_t& y2);

struct StreamerPerfStats {
    uint32_t frames_decoded = 0;
    uint32_t frames_displayed = 0;
    uint32_t frames_skipped = 0;
    uint32_t frames_decimated_pre_read = 0;
    uint32_t underruns = 0;
    uint32_t io_errors = 0;
    uint64_t bytes_read = 0;
    uint32_t last_sd_read_us = 0;
    uint32_t sd_read_p50_us = 0;
    uint32_t sd_read_p95_us = 0;
    uint32_t sd_read_max_us = 0;
    uint32_t seek_avg_us = 0;
    uint32_t seek_max_us = 0;
    uint32_t read_avg_us = 0;
    uint32_t read_max_us = 0;
    uint32_t dec_avg_us = 0;
    uint32_t dec_max_us = 0;
    uint32_t crc_avg_us = 0;
    uint32_t crc_max_us = 0;
    uint32_t mtx_wait_avg_us = 0;
    uint32_t mtx_wait_max_us = 0;
    uint32_t mtx_hold_avg_us = 0;
    uint32_t mtx_hold_max_us = 0;
    uint32_t q_wait_avg_us = 0;
    uint32_t q_wait_max_us = 0;
    uint32_t worker_starts = 0;
    uint8_t  fps_cap = 12U;
    uint8_t  worker_prio = 1U;
};

// Bounded 2-slot PSRAM ping-pong prefetch ring for one NGA1 clip layer.
// Zero per-frame malloc/free; zero SD I/O on the LVGL UI thread.
// Allocates strictly from PSRAM on ESP32-S3 (never falls back to internal/DMA SRAM).
// Enforces pre-read timestamp decimation so unneeded frames never touch SD I/O.
class Nga1ClipStreamer {
public:
    static constexpr size_t kRingSlots = 2U;
    static constexpr uint8_t kDefaultFpsCap = 12U;
    static constexpr uint8_t kMinFpsCap = 6U;
    static constexpr uint8_t kMaxFpsCap = 20U;
    // U3.4 v6: default prio 3 on Core 1 (equal round-robin with taskLVGL(3) and deskbot_sfx(3);
    // eliminates Core-1 starvation of audio/UI while keeping 0 FFT drops under FD-AEC).
    static constexpr uint8_t kDefaultWorkerPrio = 3U;
    static constexpr uint8_t kMinWorkerPrio = 1U;
    static constexpr uint8_t kMaxWorkerPrio = 5U;

    // Queries current PSRAM free & largest contiguous block (or host test override).
    static void QueryPsramHeadroom(size_t& out_free, size_t& out_largest);
#ifndef ESP_PLATFORM
    static void SetSimulatedPsramForTests(bool enable, size_t free_bytes, size_t largest_bytes);
#endif

    struct FrameView {
        const uint8_t* data = nullptr;
        uint32_t       data_len = 0;
        uint16_t       width = 0;
        uint16_t       height = 0;
        uint16_t       stride = 0;
        uint16_t       nz_x1 = 0;
        uint16_t       nz_y1 = 0;
        uint16_t       nz_x2 = 0;
        uint16_t       nz_y2 = 0;
        bool           nz_valid = false;
        size_t         frame_idx = 0;
        int            slot_idx = -1;
        uint32_t       generation = 0;
        uint32_t       display_due_ms = 0;
        uint64_t       ready_us = 0;
    };

    Nga1ClipStreamer() = default;
    ~Nga1ClipStreamer();

    Nga1ClipStreamer(const Nga1ClipStreamer&) = delete;
    Nga1ClipStreamer& operator=(const Nga1ClipStreamer&) = delete;

    // Allocates fixed PSRAM slots (only when Graphics V2 is enabled — zero overhead when OFF).
    bool AllocatePool(size_t max_frame_bytes = kNga1MaxFrameBytes);
    // Closes active clip and frees slot buffers WITHOUT destroying the persistent worker task.
    void FreeSlotBuffers();
    // Closes active clip, frees slot buffers, and shuts down the persistent worker task.
    void FreePool();

    // Opens a clip synchronously on the caller's init/background path or starts async prefetch.
    bool OpenClip(const char* abs_path, uint32_t generation, bool start_worker = true);
    void CloseClip(uint32_t cancelled_generation);
    void RewindClip(uint32_t generation);
    void SetContinuousLoop(bool enabled) { continuous_loop_.store(enabled, std::memory_order_release); }
    bool IsContinuousLoop() const { return continuous_loop_.load(std::memory_order_acquire); }
    uint32_t ClipDurationMs() const { return clip_duration_ms_; }

    // Optional synchronous priming of frame 0 for deterministic startup / tests.
    bool PrimeFirstFrame(uint32_t generation);

    // UI-thread non-blocking fetch of the latest ready frame <= elapsed_ms.
    // Caller must hold returned FrameView::slot_idx until ReleaseFrame().
    bool AcquireFrameForTime(uint32_t elapsed_ms, uint32_t generation, FrameView& out, uint32_t& out_dropped);
    void ReleaseFrame(int slot_idx);
    uint32_t MsUntilNextDue(uint32_t elapsed_ms) const;

    const Nga1Header& Header() const { return reader_.Header(); }
    bool IsOpen() const { return open_.load(std::memory_order_acquire); }
    bool IsPoolAllocated() const { return pool_allocated_; }
    bool HasActiveWorker() const {
#ifdef ESP_PLATFORM
        return task_ != nullptr;
#else
        return worker_.joinable();
#endif
    }
    const char* LastError() const { return last_err_; }
    StreamerPerfStats GetStats() const;
    void SetFpsCap(uint8_t fps_cap);
    uint8_t GetFpsCap() const { return fps_cap_.load(std::memory_order_acquire); }
    void SetWorkerPriority(uint8_t prio);
    uint8_t GetWorkerPriority() const { return worker_prio_.load(std::memory_order_acquire); }
    void SetIoUnbuffered(bool unbuffered) { io_unbuffered_.store(unbuffered, std::memory_order_release); }
    bool GetIoUnbuffered() const { return io_unbuffered_.load(std::memory_order_acquire); }
    void ResetStats();

    // Optional external mutex hook for ESP32-S3 shared SDMMC serialization.
    void SetExternalIoMutex(void* mutex_handle) { ext_io_mutex_ = mutex_handle; }

private:
    enum class SlotState : uint8_t {
        kFree = 0,
        kLoading,
        kReady,
        kDisplaying,
    };

    struct Slot {
        uint8_t*   buf = nullptr;
        size_t     cap = 0;
        uint32_t   data_len = 0;
        uint32_t   timestamp_ms = 0;
        uint32_t   display_due_ms = 0;
        uint32_t   display_seq = 0;
        uint64_t   ready_us = 0;
        uint16_t   nz_x1 = 0;
        uint16_t   nz_y1 = 0;
        uint16_t   nz_x2 = 0;
        uint16_t   nz_y2 = 0;
        bool       nz_valid = false;
        size_t     frame_idx = 0;
        uint32_t   generation = 0;
        SlotState  state = SlotState::kFree;
    };

    void WorkerLoop();
    void RecordReadUs(uint32_t us);
    void RecordFrameTimings(const Nga1ReadTimings& rt, uint32_t mtx_wait_us, uint32_t mtx_hold_us);
    void EnsureWorkerStarted();
    void ShutdownWorker();
    void WakeWorker();
    void WaitWorkerIdle();

    std::array<Slot, kRingSlots> slots_{};
    uint8_t* comp_buf_ = nullptr;
    size_t comp_cap_ = 0;
    size_t pool_cap_per_slot_ = 0;
    bool   pool_allocated_ = false;

    Nga1Reader reader_{};
    std::atomic<bool> open_{false};
    std::atomic<bool> shutdown_worker_{false};
    std::atomic<bool> worker_busy_{false};
    std::atomic<bool> worker_exited_{false};
    std::atomic<uint32_t> worker_starts_{0};
    std::atomic<bool> io_unbuffered_{false};
    std::atomic<uint32_t> active_gen_{0};
    std::atomic<uint8_t> fps_cap_{kDefaultFpsCap};
    std::atomic<uint8_t> worker_prio_{kDefaultWorkerPrio};
    std::atomic<bool> continuous_loop_{false};
    std::atomic<uint32_t> pace_seq_{0};
    std::atomic<size_t> next_read_idx_{0};
    std::atomic<uint32_t> next_read_time_ms_{0};
    std::atomic<uint32_t> desired_elapsed_ms_{0};
    uint32_t clip_duration_ms_ = 0U;
    size_t last_acquired_frame_idx_ = SIZE_MAX;
    uint32_t last_displayed_seq_ = UINT32_MAX;
    uint32_t last_underrun_seq_ = UINT32_MAX;
    uint32_t next_expected_display_ms_ = 0;
    void* ext_io_mutex_ = nullptr;

    std::array<uint32_t, 64> read_samples_us_{};
    size_t read_sample_head_ = 0;
    size_t read_sample_count_ = 0;
    uint64_t seek_sum_us_ = 0;
    uint64_t read_sum_us_ = 0;
    uint64_t dec_sum_us_ = 0;
    uint64_t crc_sum_us_ = 0;
    uint64_t mtx_wait_sum_us_ = 0;
    uint64_t mtx_hold_sum_us_ = 0;
    uint64_t q_wait_sum_us_ = 0;
    uint32_t q_wait_count_ = 0;
    uint32_t timing_count_ = 0;
    StreamerPerfStats stats_{};
    char last_err_[96]{};

#ifdef ESP_PLATFORM
    mutable SemaphoreHandle_t lock_ = nullptr;
    TaskHandle_t task_ = nullptr;
    std::atomic<bool> stack_in_psram_{false};
#else
    mutable std::mutex mutex_{};
    std::condition_variable cv_{};
    std::condition_variable idle_cv_{};
    std::thread worker_{};
#endif
};

// ==============================================================================
// Rev.12-C NgaPairedStreamer — single persistent Core-0 worker reading
// contiguous [L2][L3] NGP1 frame pairs in ONE sequential fread per pair.
// Eliminates interleaved seeks and L2-vs-L3 ext_io_mutex_ contention while
// saving 4 KiB PSRAM stack vs two independent streamer workers.
// ==============================================================================
class NgaPairedStreamer {
public:
    static constexpr size_t kRingSlots = 2U;
    static constexpr size_t kMaxRingSlots = 3U;

    struct PairedFrameView {
        const uint8_t* l2_data = nullptr;
        const uint32_t* l2_row_sigs = nullptr;
        uint32_t       l2_len = 0;
        uint16_t       l2_w = 0;
        uint16_t       l2_h = 0;
        uint16_t       l2_nz_x1 = 0, l2_nz_y1 = 0, l2_nz_x2 = 0, l2_nz_y2 = 0;
        bool           l2_nz_valid = false;

        const uint8_t* l3_data = nullptr;
        const uint32_t* l3_row_sigs = nullptr;
        uint32_t       l3_len = 0;
        uint16_t       l3_w = 0;
        uint16_t       l3_h = 0;
        uint16_t       l3_nz_x1 = 0, l3_nz_y1 = 0, l3_nz_x2 = 0, l3_nz_y2 = 0;
        bool           l3_nz_valid = false;
        bool           has_l3 = false;

        size_t         pair_idx = 0;
        int            slot_idx = -1;
        uint32_t       generation = 0;
        uint32_t       display_due_ms = 0;
        uint64_t       ready_us = 0;
    };

    NgaPairedStreamer() = default;
    ~NgaPairedStreamer();

    NgaPairedStreamer(const NgaPairedStreamer&) = delete;
    NgaPairedStreamer& operator=(const NgaPairedStreamer&) = delete;

    struct AllocTrace {
        uint32_t worker_pre_free = 0;
        uint32_t worker_pre_largest = 0;
        uint32_t worker_post_free = 0;
        uint32_t worker_post_largest = 0;
        uint32_t slab_bytes = 0;
        uint32_t slab_pre_free = 0;
        uint32_t slab_pre_largest = 0;
        uint32_t slab_post_free = 0;
        uint32_t slab_post_largest = 0;
        uint32_t reader_post_free = 0;
        uint32_t reader_post_largest = 0;
        uint32_t stop_post_free = 0;
        uint32_t stop_post_largest = 0;
        bool     worker_stack_in_psram = false;
        bool     worker_created_before_slab = false;
        bool     worker_idle_before_free = false;
    };

    bool EnsureWorkerStarted();
    bool AllocatePool(size_t l2_max_bytes, size_t l3_max_bytes, size_t comp_max_bytes = 0U,
                      uint16_t l2_rows = 0U, uint16_t l3_rows = 0U);
    void FreeSlotBuffers();
    void FreePool();

    bool OpenClip(const char* abs_path, uint32_t generation, bool start_worker = true);
    void CloseClip(uint32_t cancelled_generation);
    void RewindClip(uint32_t generation);
    bool PrimeFirstPair(uint32_t generation);

    bool AcquirePairForTime(uint32_t elapsed_ms, uint32_t generation, PairedFrameView& out, uint32_t& out_dropped);
    void ReleasePair(int slot_idx);
    uint32_t MsUntilNextDue(uint32_t elapsed_ms) const;
    void SetActiveRingSlots(size_t slots);
    size_t ActiveRingSlots() const { return active_ring_slots_; }

    void SetContinuousLoop(bool enabled) { continuous_loop_.store(enabled, std::memory_order_release); }
    void SetFpsCap(uint8_t fps_cap);
    uint8_t GetFpsCap() const { return fps_cap_.load(std::memory_order_acquire); }
    void SetWorkerPriority(uint8_t prio);
    uint8_t GetWorkerPriority() const { return worker_prio_.load(std::memory_order_acquire); }
    void SetIoUnbuffered(bool unbuffered) { io_unbuffered_.store(unbuffered, std::memory_order_release); }
    bool GetIoUnbuffered() const { return io_unbuffered_.load(std::memory_order_acquire); }
    void SetExternalIoMutex(void* mutex_handle) { ext_io_mutex_ = mutex_handle; }
    bool IsOpen() const { return open_.load(std::memory_order_acquire); }
    bool IsPoolAllocated() const { return pool_allocated_; }
    bool IsWorkerBusy() const { return worker_busy_.load(std::memory_order_acquire); }
    bool HasActiveWorker() const {
#ifdef ESP_PLATFORM
        return task_ != nullptr;
#else
        return worker_.joinable();
#endif
    }
    bool HasL3() const { return reader_.HasL3(); }
    struct DiagInfo {
        uint32_t samples = 0;
        uint32_t bbox_avg_us = 0;
        uint32_t bbox_max_us = 0;
        uint32_t pair_wall_avg_us = 0;
        uint32_t pair_wall_max_us = 0;
        uint32_t pair_cpu_avg_us = 0;
        uint32_t pair_cpu_max_us = 0;
        uint32_t read_cpu_avg_us = 0;
        uint32_t dec_cpu_avg_us = 0;
        uint32_t crc_cpu_avg_us = 0;
        uint32_t bbox_cpu_avg_us = 0;
        uint32_t stack_addr = 0;
        uint32_t slab_addr = 0;
        uint32_t comp_addr = 0;
        uint32_t l2_0_addr = 0;
        uint32_t l2_1_addr = 0;
        bool     stack_in_psram = false;
        uint8_t  worker_prio = 0;
        uint32_t worker_starts = 0;
    };

    const char* LastError() const { return last_err_; }
    AllocTrace GetAllocTrace() const { return alloc_trace_; }
    StreamerPerfStats GetStats() const;
    DiagInfo GetDiagInfo() const;
    void ResetStats();
#ifndef ESP_PLATFORM
    void SetFailNextWorkerCreateForTests(bool fail) { fail_next_worker_create_ = fail; }
    void SetFailNextSlabAllocForTests(bool fail) { fail_next_slab_alloc_ = fail; }
#endif

private:
    enum class SlotState : uint8_t { kFree = 0, kLoading, kReady, kDisplaying };

    struct Slot {
        uint8_t*  l2_buf = nullptr;
        uint32_t* l2_row_sigs = nullptr;
        uint16_t  l2_row_cap = 0U;
        size_t    l2_cap = 0;
        uint32_t  l2_len = 0;
        uint16_t  l2_nz_x1 = 0, l2_nz_y1 = 0, l2_nz_x2 = 0, l2_nz_y2 = 0;
        bool      l2_nz_valid = false;

        uint8_t*  l3_buf = nullptr;
        uint32_t* l3_row_sigs = nullptr;
        uint16_t  l3_row_cap = 0U;
        size_t    l3_cap = 0;
        uint32_t  l3_len = 0;
        uint16_t  l3_nz_x1 = 0, l3_nz_y1 = 0, l3_nz_x2 = 0, l3_nz_y2 = 0;
        bool      l3_nz_valid = false;

        uint32_t  timestamp_ms = 0;
        uint32_t  display_due_ms = 0;
        uint32_t  display_seq = 0;
        uint64_t  ready_us = 0;
        size_t    pair_idx = 0;
        uint32_t  generation = 0;
        SlotState state = SlotState::kFree;
    };

    void WorkerLoop();
    void ShutdownWorker();
    void WakeWorker();
    void WaitWorkerIdle();
    void RecordReadUs(uint32_t us);
    void RecordTimings(const Nga1ReadTimings& rt, uint32_t mtx_wait_us, uint32_t mtx_hold_us);

    std::array<Slot, kMaxRingSlots> slots_{};
    size_t   active_ring_slots_ = kRingSlots;
    uint8_t* slot_slab_ = nullptr;
    size_t   slot_slab_cap_ = 0;
    uint8_t* pair_comp_buf_ = nullptr;
    size_t   pair_comp_cap_ = 0;
    size_t   l2_slot_cap_ = 0;
    size_t   l3_slot_cap_ = 0;
    uint16_t l2_row_cap_ = 0U;
    uint16_t l3_row_cap_ = 0U;
    bool     pool_allocated_ = false;

    Ngp1Reader reader_{};
    std::atomic<bool> open_{false};
    std::atomic<bool> shutdown_worker_{false};
    std::atomic<bool> worker_busy_{false};
    std::atomic<bool> worker_exited_{false};
    std::atomic<uint32_t> worker_starts_{0};
    std::atomic<bool> io_unbuffered_{false};
    std::atomic<uint32_t> active_gen_{0};
    std::atomic<uint8_t> fps_cap_{Nga1ClipStreamer::kDefaultFpsCap};
    std::atomic<uint8_t> worker_prio_{Nga1ClipStreamer::kDefaultWorkerPrio};
    std::atomic<bool> continuous_loop_{false};
    std::atomic<uint32_t> pace_seq_{0};
    std::atomic<size_t> next_read_idx_{0};
    std::atomic<uint32_t> desired_elapsed_ms_{0};
    uint32_t clip_duration_ms_ = 0U;
    size_t last_acquired_idx_ = SIZE_MAX;
    uint32_t last_displayed_seq_ = UINT32_MAX;
    uint32_t last_underrun_seq_ = UINT32_MAX;
    void* ext_io_mutex_ = nullptr;

    std::array<uint32_t, 64> read_samples_us_{};
    size_t read_sample_head_ = 0;
    size_t read_sample_count_ = 0;
    uint64_t seek_sum_us_ = 0;
    uint64_t read_sum_us_ = 0;
    uint64_t dec_sum_us_ = 0;
    uint64_t crc_sum_us_ = 0;
    uint64_t mtx_wait_sum_us_ = 0;
    uint64_t mtx_hold_sum_us_ = 0;
    uint64_t q_wait_sum_us_ = 0;
    uint32_t q_wait_count_ = 0;
    uint32_t timing_count_ = 0;
    uint64_t bbox_sum_us_ = 0;
    uint32_t bbox_max_us_ = 0;
    uint64_t pair_wall_sum_us_ = 0;
    uint32_t pair_wall_max_us_ = 0;
    uint64_t pair_cpu_sum_us_ = 0;
    uint32_t pair_cpu_max_us_ = 0;
    uint64_t read_cpu_sum_us_ = 0;
    uint64_t dec_cpu_sum_us_ = 0;
    uint64_t crc_cpu_sum_us_ = 0;
    uint64_t bbox_cpu_sum_us_ = 0;
    uint32_t diag_samples_ = 0;
    uint32_t worker_stack_addr_ = 0;
    StreamerPerfStats stats_{};
    AllocTrace alloc_trace_{};
    char last_err_[96]{};
#ifndef ESP_PLATFORM
    bool fail_next_worker_create_ = false;
    bool fail_next_slab_alloc_ = false;
#endif

#ifdef ESP_PLATFORM
    mutable SemaphoreHandle_t lock_ = nullptr;
    TaskHandle_t task_ = nullptr;
    std::atomic<bool> stack_in_psram_{false};
#else
    mutable std::mutex mutex_{};
    std::condition_variable cv_{};
    std::condition_variable idle_cv_{};
    std::thread worker_{};
#endif
};

} // namespace deskbot
