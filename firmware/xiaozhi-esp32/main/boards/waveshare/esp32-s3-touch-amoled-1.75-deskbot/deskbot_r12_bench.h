#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <string>

namespace deskbot_fw {

enum class R12BenchState : uint8_t {
    kIdle = 0,
    kRunning = 1,
    kCompleted = 2,
    kCancelled = 3,
    kRecoveryRequired = 4,
};

enum class R12BenchPhase : uint8_t {
    kNone = 0,
    kPauseWait = 1,
    kPreFence = 2,
    kAlloc = 3,
    kSubmit = 4,
    kWaitCb = 5,
    kPostFence = 6,
    kDone = 7,
};

inline const char* R12BenchStateName(R12BenchState st) {
    switch (st) {
        case R12BenchState::kIdle: return "idle";
        case R12BenchState::kRunning: return "running";
        case R12BenchState::kCompleted: return "completed";
        case R12BenchState::kCancelled: return "cancelled";
        case R12BenchState::kRecoveryRequired: return "recovery_required";
    }
    return "unknown";
}

inline const char* R12BenchPhaseName(R12BenchPhase ph) {
    switch (ph) {
        case R12BenchPhase::kNone: return "none";
        case R12BenchPhase::kPauseWait: return "pause_wait";
        case R12BenchPhase::kPreFence: return "pre_fence";
        case R12BenchPhase::kAlloc: return "alloc";
        case R12BenchPhase::kSubmit: return "submit";
        case R12BenchPhase::kWaitCb: return "wait_cb";
        case R12BenchPhase::kPostFence: return "post_fence";
        case R12BenchPhase::kDone: return "done";
    }
    return "unknown";
}

struct R12BenchConfig {
    uint32_t iters_per_geom = 32U;
    int64_t step_timeout_us = 500000LL;
    int64_t total_budget_us = 2500000LL;
    int64_t cancel_grace_us = 500000LL;
    uint32_t settle_delay_ms = 25U;
};

struct R12BenchGeomSpec {
    const char* name;
    int w;
    int h;
};

struct R12BenchGeomResult {
    const char* name = "";
    uint32_t bytes = 0U;
    uint32_t completed = 0U;
    uint32_t avg_us = 0U;
    uint32_t p95_us = 0U;
    double wall_ms = 0.0;
    double mb_per_s = 0.0;
    uint32_t errors = 0U;
    bool skipped = false;
    bool valid = false;
};

struct R12BenchOps {
    int64_t (*now_us)(void* ctx) = nullptr;
    void (*sleep_ms)(void* ctx, uint32_t ms) = nullptr;
    bool (*acquire_panel)(void* ctx) = nullptr;
    void (*release_panel)(void* ctx) = nullptr;
    void* (*alloc_dma_buf)(void* ctx, size_t bytes) = nullptr;
    void (*free_dma_buf)(void* ctx, void* ptr) = nullptr;
    int (*nop_fence)(void* ctx) = nullptr;
    int (*submit_bitmap)(void* ctx, int x1, int y1, int x2, int y2, const void* buf) = nullptr;
    bool (*wait_done_cb)(void* ctx, uint32_t timeout_ms) = nullptr;
    void (*drain_done_cb)(void* ctx) = nullptr;
};

// Async R12-A CO5300 DMA-SRAM tile microbenchmark state machine with external supervisor/deadline.
// Safety invariants:
// - DisplayLockGuard is NEVER held across settle delay, SPI submit, DMA wait, or NOP fence.
// - ESP-IDF v6.0.2 esp_lcd_panel_io_spi.c uses portMAX_DELAY internally in tx_param/tx_color;
//   PollSupervisor() runs on an independent timer/RPC context and detects hangs in ANY phase.
// - On timeout/recovery_required: inflight buffer is RETAINED (never freed), LVGL/backlight stay
//   blocked from touching panel_io_, and an orphaned worker task is NEVER deleted until reboot.
class R12BenchController {
public:
    static constexpr size_t kNumGeoms = 4U;
    static constexpr uint32_t kMaxIters = 64U;
    static constexpr int kX1 = 132;
    static constexpr int kY1 = 132;

    static constexpr std::array<R12BenchGeomSpec, kNumGeoms> kGeoms = {{
        {"16x32", 16, 32},
        {"32x32", 32, 32},
        {"64x16", 64, 16},
        {"192x12", 192, 12},
    }};

    bool StartJob(const R12BenchOps& ops,
                  void* ctx,
                  const R12BenchConfig& cfg,
                  uint32_t& out_job_id,
                  std::string& out_err) {
        out_job_id = 0U;
        out_err.clear();
        const R12BenchState cur = state_.load(std::memory_order_acquire);
        if (cur == R12BenchState::kRecoveryRequired) {
            out_err = "recovery_required_reboot";
            return false;
        }
        if (worker_orphaned_.load(std::memory_order_acquire)) {
            out_err = "worker_orphaned_reboot_required";
            return false;
        }
        if (buffer_retained_.load(std::memory_order_acquire)) {
            out_err = "inflight_buffer_retained_reboot_required";
            return false;
        }
        if (cur == R12BenchState::kRunning) {
            out_err = "bench_already_running";
            return false;
        }
        if (ops.now_us == nullptr || ops.sleep_ms == nullptr || ops.acquire_panel == nullptr ||
            ops.release_panel == nullptr || ops.alloc_dma_buf == nullptr ||
            ops.free_dma_buf == nullptr || ops.nop_fence == nullptr ||
            ops.submit_bitmap == nullptr || ops.wait_done_cb == nullptr ||
            ops.drain_done_cb == nullptr) {
            out_err = "invalid_ops";
            return false;
        }
        if (!ops.acquire_panel(ctx)) {
            out_err = "v2_must_be_off";
            return false;
        }

        ops_ = ops;
        ctx_ = ctx;
        cfg_ = cfg;
        if (cfg_.iters_per_geom == 0U) cfg_.iters_per_geom = 1U;
        if (cfg_.iters_per_geom > kMaxIters) cfg_.iters_per_geom = kMaxIters;
        if (cfg_.step_timeout_us < 1000LL) cfg_.step_timeout_us = 1000LL;
        if (cfg_.total_budget_us < cfg_.step_timeout_us) cfg_.total_budget_us = cfg_.step_timeout_us;
        if (cfg_.cancel_grace_us < 1000LL) cfg_.cancel_grace_us = 1000LL;

        for (auto& r : results_) r = R12BenchGeomResult{};
        const int64_t now = ops_.now_us(ctx_);
        const uint32_t next_id = job_id_.fetch_add(1U, std::memory_order_acq_rel) + 1U;
        job_started_us_.store(now, std::memory_order_release);
        phase_started_us_.store(now, std::memory_order_release);
        cancel_requested_.store(false, std::memory_order_release);
        cancel_requested_us_.store(0LL, std::memory_order_release);
        timed_out_.store(false, std::memory_order_release);
        buffer_retained_.store(false, std::memory_order_release);
        worker_orphaned_.store(false, std::memory_order_release);
        worker_exited_.store(false, std::memory_order_release);
        inflight_buf_.store(nullptr, std::memory_order_release);
        stuck_phase_.store(R12BenchPhase::kNone, std::memory_order_release);
        wall_us_.store(0LL, std::memory_order_release);
        lvgl_panel_blocked_.store(true, std::memory_order_release);
        phase_.store(R12BenchPhase::kPauseWait, std::memory_order_release);
        state_.store(R12BenchState::kRunning, std::memory_order_release);
        out_job_id = next_id;
        return true;
    }

    // Only call if worker task/thread creation failed before RunWorker() ever started.
    void AbortBeforeWorkerStart() {
        R12BenchState expected = R12BenchState::kRunning;
        if (state_.compare_exchange_strong(expected, R12BenchState::kCancelled,
                                            std::memory_order_acq_rel)) {
            phase_.store(R12BenchPhase::kDone, std::memory_order_release);
            lvgl_panel_blocked_.store(false, std::memory_order_release);
            worker_exited_.store(true, std::memory_order_release);
            if (ops_.release_panel != nullptr) {
                ops_.release_panel(ctx_);
            }
        }
    }

    // Must run ONLY on the dedicated worker task/thread (never holding DisplayLockGuard).
    void RunWorker() {
        auto finish_aborted = [this]() {
            worker_exited_.store(true, std::memory_order_release);
        };

        ops_.sleep_ms(ctx_, cfg_.settle_delay_ms);
        if (state_.load(std::memory_order_acquire) != R12BenchState::kRunning) {
            finish_aborted();
            return;
        }

        // Pre-fence SPI driver so any prior LVGL flush completes before allocating/using tile buffers.
        SetPhase(R12BenchPhase::kPreFence);
        const int pre_rc = ops_.nop_fence(ctx_);
        if (state_.load(std::memory_order_acquire) != R12BenchState::kRunning) {
            finish_aborted();
            return;
        }
        if (pre_rc != 0) {
            TriggerRecovery(R12BenchPhase::kPreFence, ops_.now_us(ctx_));
            finish_aborted();
            return;
        }
        ops_.drain_done_cb(ctx_);

        const uint32_t step_timeout_ms =
            static_cast<uint32_t>(std::max<int64_t>(1LL, (cfg_.step_timeout_us + 999LL) / 1000LL));

        for (size_t gi = 0; gi < kNumGeoms; ++gi) {
            if (state_.load(std::memory_order_acquire) != R12BenchState::kRunning) {
                finish_aborted();
                return;
            }
            if (cancel_requested_.load(std::memory_order_acquire)) {
                break;
            }
            const int64_t now_g = ops_.now_us(ctx_);
            if ((now_g - job_started_us_.load(std::memory_order_relaxed)) >= cfg_.total_budget_us) {
                break;
            }

            const auto& g = kGeoms[gi];
            const size_t bytes = static_cast<size_t>(g.w) * static_cast<size_t>(g.h) * sizeof(uint16_t);
            SetPhase(R12BenchPhase::kAlloc);
            uint16_t* tile_buf = static_cast<uint16_t*>(ops_.alloc_dma_buf(ctx_, bytes));
            if (tile_buf == nullptr) {
                R12BenchGeomResult r{};
                r.name = g.name;
                r.bytes = static_cast<uint32_t>(bytes);
                r.skipped = true;
                r.valid = true;
                results_[gi] = r;
                continue;
            }
            for (size_t i = 0; i < bytes / 2U; ++i) {
                tile_buf[i] = static_cast<uint16_t>(((i * 31U) & 0xF800U) | ((i * 7U) & 0x07E0U) | (i & 0x001FU));
            }
            inflight_buf_.store(tile_buf, std::memory_order_release);

            std::array<uint32_t, kMaxIters> samples{};
            uint32_t completed = 0U;
            uint32_t errs = 0U;
            const int64_t t_wall0 = ops_.now_us(ctx_);
            bool fatal_geom = false;

            for (uint32_t it = 0; it < cfg_.iters_per_geom; ++it) {
                if (state_.load(std::memory_order_acquire) != R12BenchState::kRunning) {
                    // Supervisor already tripped recovery_required: retain buffer, do NOT touch panel.
                    finish_aborted();
                    return;
                }
                if (cancel_requested_.load(std::memory_order_acquire)) {
                    break;
                }
                if ((ops_.now_us(ctx_) - job_started_us_.load(std::memory_order_relaxed)) >= cfg_.total_budget_us) {
                    break;
                }

                ops_.drain_done_cb(ctx_);
                const int64_t t0 = ops_.now_us(ctx_);
                SetPhase(R12BenchPhase::kSubmit);
                const int rc = ops_.submit_bitmap(ctx_, kX1, kY1, kX1 + g.w, kY1 + g.h, tile_buf);
                if (state_.load(std::memory_order_acquire) != R12BenchState::kRunning) {
                    finish_aborted();
                    return;
                }
                if (rc != 0) {
                    errs++;
                    fatal_geom = true;
                    break;
                }
                SetPhase(R12BenchPhase::kWaitCb);
                const bool got_cb = ops_.wait_done_cb(ctx_, step_timeout_ms);
                if (state_.load(std::memory_order_acquire) != R12BenchState::kRunning) {
                    finish_aborted();
                    return;
                }
                if (!got_cb) {
                    errs++;
                    TriggerRecovery(R12BenchPhase::kWaitCb, ops_.now_us(ctx_));
                    finish_aborted();
                    return;
                }
                const int64_t dt = std::max<int64_t>(0, ops_.now_us(ctx_) - t0);
                samples[completed++] = static_cast<uint32_t>(dt);
            }
            const int64_t wall_us = std::max<int64_t>(1, ops_.now_us(ctx_) - t_wall0);

            // Explicit post-fence guarantees SPI driver recycled all inflight transactions before free().
            SetPhase(R12BenchPhase::kPostFence);
            const int fence_rc = ops_.nop_fence(ctx_);
            if (state_.load(std::memory_order_acquire) != R12BenchState::kRunning) {
                finish_aborted();
                return;
            }
            if (fence_rc != 0) {
                errs++;
                TriggerRecovery(R12BenchPhase::kPostFence, ops_.now_us(ctx_));
                finish_aborted();
                return;
            }

            inflight_buf_.store(nullptr, std::memory_order_release);
            ops_.free_dma_buf(ctx_, tile_buf);

            if (completed > 0U || fatal_geom) {
                R12BenchGeomResult r{};
                r.name = g.name;
                r.bytes = static_cast<uint32_t>(bytes);
                r.completed = completed;
                r.errors = errs;
                r.wall_ms = static_cast<double>(wall_us) * 0.001;
                if (completed > 0U) {
                    std::sort(samples.begin(), samples.begin() + completed);
                    uint64_t sum_us = 0U;
                    for (uint32_t i = 0U; i < completed; ++i) sum_us += samples[i];
                    r.avg_us = static_cast<uint32_t>(sum_us / completed);
                    r.p95_us = samples[(completed * 95U) / 100U];
                    r.mb_per_s = (static_cast<double>(bytes) * completed / (1024.0 * 1024.0)) /
                                 (static_cast<double>(wall_us) * 1e-6);
                }
                r.valid = true;
                results_[gi] = r;
            }
            if (fatal_geom) {
                break;
            }
        }

        const int64_t end_now = ops_.now_us(ctx_);
        const R12BenchState final_st =
            cancel_requested_.load(std::memory_order_acquire) ? R12BenchState::kCancelled
                                                              : R12BenchState::kCompleted;
        R12BenchState expected = R12BenchState::kRunning;
        if (state_.compare_exchange_strong(expected, final_st, std::memory_order_acq_rel)) {
            phase_.store(R12BenchPhase::kDone, std::memory_order_release);
            wall_us_.store(std::max<int64_t>(0, end_now - job_started_us_.load(std::memory_order_relaxed)),
                           std::memory_order_release);
            lvgl_panel_blocked_.store(false, std::memory_order_release);
            ops_.release_panel(ctx_);
        }
        worker_exited_.store(true, std::memory_order_release);
    }

    // Lock-free supervisor check (safe from esp_timer or Cloud RPC status call).
    // Returns true if this call transitioned kRunning -> kRecoveryRequired.
    bool PollSupervisor(int64_t now_us) {
        if (state_.load(std::memory_order_acquire) != R12BenchState::kRunning) {
            return false;
        }
        const R12BenchPhase ph = phase_.load(std::memory_order_acquire);
        const int64_t ph_age = now_us - phase_started_us_.load(std::memory_order_acquire);
        const int64_t total_age = now_us - job_started_us_.load(std::memory_order_acquire);
        const bool is_spi_wait_phase =
            (ph == R12BenchPhase::kPreFence || ph == R12BenchPhase::kSubmit ||
             ph == R12BenchPhase::kWaitCb || ph == R12BenchPhase::kPostFence);

        if (is_spi_wait_phase && ph_age >= cfg_.step_timeout_us) {
            return TriggerRecovery(ph, now_us);
        }
        const int64_t cancel_at = cancel_requested_us_.load(std::memory_order_acquire);
        if (cancel_requested_.load(std::memory_order_acquire) && cancel_at > 0 &&
            (now_us - cancel_at) >= cfg_.cancel_grace_us) {
            return TriggerRecovery(ph, now_us);
        }
        if (total_age >= (cfg_.total_budget_us + cfg_.step_timeout_us)) {
            return TriggerRecovery(ph, now_us);
        }
        return false;
    }

    void RequestCancel(int64_t now_us) {
        if (state_.load(std::memory_order_acquire) != R12BenchState::kRunning) {
            return;
        }
        cancel_requested_.store(true, std::memory_order_release);
        int64_t expected = 0LL;
        cancel_requested_us_.compare_exchange_strong(expected, now_us, std::memory_order_acq_rel);
        (void)PollSupervisor(now_us);
    }

    std::string StatusJson(int64_t now_us, uint32_t dma_min, uint32_t dma_largest, uint32_t psram_free) {
        (void)PollSupervisor(now_us);
        const R12BenchState st = state_.load(std::memory_order_acquire);
        const R12BenchPhase ph = phase_.load(std::memory_order_acquire);
        const R12BenchPhase stuck = stuck_phase_.load(std::memory_order_acquire);
        const uint32_t jid = job_id_.load(std::memory_order_acquire);
        const bool ok = (st != R12BenchState::kRecoveryRequired);
        const bool timed_out = timed_out_.load(std::memory_order_acquire);
        const bool cancel_req = cancel_requested_.load(std::memory_order_acquire);
        const bool recovery_req = (st == R12BenchState::kRecoveryRequired);
        const bool panel_blk = lvgl_panel_blocked_.load(std::memory_order_acquire);
        const bool buf_ret = buffer_retained_.load(std::memory_order_acquire);
        const bool orphaned = worker_orphaned_.load(std::memory_order_acquire);
        const bool exited = worker_exited_.load(std::memory_order_acquire);
        const int64_t cur_wall_us = (st == R12BenchState::kRunning)
                                        ? std::max<int64_t>(0, now_us - job_started_us_.load(std::memory_order_relaxed))
                                        : wall_us_.load(std::memory_order_acquire);

        std::string out;
        out.reserve(1024);
        char buf[384]{};
        std::snprintf(
            buf, sizeof(buf),
            "{\"ok\":%s,\"job_id\":%lu,\"state\":\"%s\",\"phase\":\"%s\",\"stuck_phase\":\"%s\","
            "\"psram_dma_direct\":false,\"mode\":\"dma_sram\",\"pclk_mhz\":40,\"iters\":%lu,\"results\":[",
            ok ? "true" : "false",
            static_cast<unsigned long>(jid),
            R12BenchStateName(st),
            R12BenchPhaseName(ph),
            R12BenchPhaseName(stuck),
            static_cast<unsigned long>(cfg_.iters_per_geom));
        out += buf;

        if (st != R12BenchState::kRunning) {
            bool first = true;
            for (const auto& r : results_) {
                if (!r.valid) continue;
                if (!first) out += ",";
                first = false;
                if (r.skipped) {
                    std::snprintf(buf, sizeof(buf),
                                  "{\"geom\":\"%s\",\"mode\":\"dma_sram\",\"skipped\":true,\"bytes\":%lu}",
                                  r.name, static_cast<unsigned long>(r.bytes));
                } else {
                    std::snprintf(buf, sizeof(buf),
                                  "{\"geom\":\"%s\",\"mode\":\"dma_sram\",\"bytes\":%lu,\"completed\":%lu,"
                                  "\"avg_us\":%lu,\"p95_us\":%lu,\"wall_ms\":%.2f,\"mb_per_s\":%.2f,\"errors\":%lu}",
                                  r.name, static_cast<unsigned long>(r.bytes),
                                  static_cast<unsigned long>(r.completed),
                                  static_cast<unsigned long>(r.avg_us),
                                  static_cast<unsigned long>(r.p95_us),
                                  r.wall_ms, r.mb_per_s,
                                  static_cast<unsigned long>(r.errors));
                }
                out += buf;
            }
        }

        std::snprintf(
            buf, sizeof(buf),
            "],\"timed_out\":%s,\"cancel_requested\":%s,\"recovery_required\":%s,"
            "\"lvgl_panel_blocked\":%s,\"buffer_retained\":%s,\"worker_orphaned\":%s,"
            "\"worker_exited\":%s,\"wall_ms\":%.2f,\"dma_min\":%lu,\"dma_largest\":%lu,\"psram_free\":%lu}",
            timed_out ? "true" : "false",
            cancel_req ? "true" : "false",
            recovery_req ? "true" : "false",
            panel_blk ? "true" : "false",
            buf_ret ? "true" : "false",
            orphaned ? "true" : "false",
            exited ? "true" : "false",
            static_cast<double>(cur_wall_us) * 0.001,
            static_cast<unsigned long>(dma_min),
            static_cast<unsigned long>(dma_largest),
            static_cast<unsigned long>(psram_free));
        out += buf;
        return out;
    }

    R12BenchState State() const { return state_.load(std::memory_order_acquire); }
    R12BenchPhase Phase() const { return phase_.load(std::memory_order_acquire); }
    R12BenchPhase StuckPhase() const { return stuck_phase_.load(std::memory_order_acquire); }
    bool IsPanelBlocked() const { return lvgl_panel_blocked_.load(std::memory_order_acquire); }
    bool IsBufferRetained() const { return buffer_retained_.load(std::memory_order_acquire); }
    bool IsWorkerOrphaned() const { return worker_orphaned_.load(std::memory_order_acquire); }
    bool IsWorkerExited() const { return worker_exited_.load(std::memory_order_acquire); }
    void* RetainedBufferPtrForTests() const { return inflight_buf_.load(std::memory_order_acquire); }
    uint32_t JobId() const { return job_id_.load(std::memory_order_acquire); }

private:
    void SetPhase(R12BenchPhase ph) {
        phase_started_us_.store(ops_.now_us(ctx_), std::memory_order_release);
        phase_.store(ph, std::memory_order_release);
    }

    bool TriggerRecovery(R12BenchPhase stuck_ph, int64_t now_us) {
        R12BenchState expected = R12BenchState::kRunning;
        if (!state_.compare_exchange_strong(expected, R12BenchState::kRecoveryRequired,
                                            std::memory_order_acq_rel)) {
            return false;
        }
        stuck_phase_.store(stuck_ph, std::memory_order_release);
        timed_out_.store(true, std::memory_order_release);
        buffer_retained_.store(inflight_buf_.load(std::memory_order_acquire) != nullptr,
                               std::memory_order_release);
        worker_orphaned_.store(!worker_exited_.load(std::memory_order_acquire),
                               std::memory_order_release);
        lvgl_panel_blocked_.store(true, std::memory_order_release);
        wall_us_.store(std::max<int64_t>(0, now_us - job_started_us_.load(std::memory_order_relaxed)),
                       std::memory_order_release);
        return true;
    }

    R12BenchOps ops_{};
    void* ctx_ = nullptr;
    R12BenchConfig cfg_{};
    std::array<R12BenchGeomResult, kNumGeoms> results_{};

    std::atomic<uint32_t> job_id_{0U};
    std::atomic<R12BenchState> state_{R12BenchState::kIdle};
    std::atomic<R12BenchPhase> phase_{R12BenchPhase::kNone};
    std::atomic<R12BenchPhase> stuck_phase_{R12BenchPhase::kNone};
    std::atomic<int64_t> job_started_us_{0LL};
    std::atomic<int64_t> phase_started_us_{0LL};
    std::atomic<int64_t> cancel_requested_us_{0LL};
    std::atomic<int64_t> wall_us_{0LL};
    std::atomic<bool> cancel_requested_{false};
    std::atomic<bool> timed_out_{false};
    std::atomic<bool> buffer_retained_{false};
    std::atomic<bool> worker_orphaned_{false};
    std::atomic<bool> worker_exited_{true};
    std::atomic<bool> lvgl_panel_blocked_{false};
    std::atomic<void*> inflight_buf_{nullptr};
};

}  // namespace deskbot_fw
