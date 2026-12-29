#include "deskbot_nga1_streamer.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef ESP_PLATFORM
#include <esp_heap_caps.h>
#include <esp_timer.h>
#endif

namespace deskbot {

namespace {

constexpr size_t Align4(size_t n) {
    return (n + 3U) & ~static_cast<size_t>(3U);
}

uint32_t PaceDueMs(uint32_t seq, uint8_t fps) {
    const uint32_t clamped = std::clamp<uint8_t>(fps, Nga1ClipStreamer::kMinFpsCap, Nga1ClipStreamer::kMaxFpsCap);
    return static_cast<uint32_t>((static_cast<uint64_t>(seq) * 1000ULL) / static_cast<uint64_t>(clamped));
}

uint64_t NowUs() {
#ifdef ESP_PLATFORM
    return static_cast<uint64_t>(esp_timer_get_time());
#else
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
#endif
}

#ifdef ESP_PLATFORM
uint32_t TaskSelfRuntimeUs() {
    TaskStatus_t ts{};
    vTaskGetInfo(nullptr, &ts, pdFALSE, eInvalid);
    return static_cast<uint32_t>(ts.ulRunTimeCounter);
}
#endif

#ifndef ESP_PLATFORM
bool g_sim_psram_enabled = false;
size_t g_sim_psram_free = 0;
size_t g_sim_psram_largest = 0;
#endif

uint8_t* AllocBulk(size_t bytes) {
#ifdef ESP_PLATFORM
    // Strictly PSRAM-only: NEVER steal Internal/DMA SRAM from audio, Wi-Fi, or display!
    return static_cast<uint8_t*>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
#else
    return static_cast<uint8_t*>(std::malloc(bytes));
#endif
}

void FreeBulk(uint8_t* p) {
    if (!p) return;
#ifdef ESP_PLATFORM
    heap_caps_free(p);
#else
    std::free(p);
#endif
}

} // namespace

static bool RowHasOpaque(const uint8_t* row, uint16_t w) {
    uint16_t x = 0U;
    while (x + 4U <= w) {
        uint32_t word = 0U;
        std::memcpy(&word, row + x, 4U);
        if (word != 0U) return true;
        x = static_cast<uint16_t>(x + 4U);
    }
    while (x < w) {
        if (row[x] != 0U) return true;
        ++x;
    }
    return false;
}

bool ComputeAlphaOpaqueBbox(const uint8_t* alpha,
                            uint16_t w,
                            uint16_t h,
                            uint16_t& x1,
                            uint16_t& y1,
                            uint16_t& x2,
                            uint16_t& y2) {
    x1 = 0U; y1 = 0U; x2 = 0U; y2 = 0U;
    if (alpha == nullptr || w == 0U || h == 0U) {
        return false;
    }
    // U3.4: Edge-inward scan minimizes PSRAM reads while staying 100% bit-exact.
    uint16_t min_y = 0U;
    bool found = false;
    for (uint16_t y = 0U; y < h; ++y) {
        if (RowHasOpaque(alpha + static_cast<size_t>(y) * w, w)) {
            min_y = y;
            found = true;
            break;
        }
    }
    if (!found) return false;

    uint16_t max_y = min_y;
    for (uint16_t y = h; y > min_y + 1U; --y) {
        if (RowHasOpaque(alpha + static_cast<size_t>(y - 1U) * w, w)) {
            max_y = static_cast<uint16_t>(y - 1U);
            break;
        }
    }

    uint16_t min_x = w;
    uint16_t max_x = 0U;
    bool have_x = false;
    for (uint16_t y = min_y; y <= max_y; ++y) {
        const uint8_t* row = alpha + static_cast<size_t>(y) * w;
        const uint16_t left_lim = have_x ? min_x : w;
        if (left_lim > 0U) {
            uint16_t x = 0U;
            while (x + 4U <= left_lim) {
                uint32_t word = 0U;
                std::memcpy(&word, row + x, 4U);
                if (word != 0U) {
                    for (uint16_t k = 0U; k < 4U; ++k) {
                        if (row[x + k] != 0U) {
                            min_x = static_cast<uint16_t>(x + k);
                            if (!have_x) { max_x = min_x; have_x = true; }
                            goto left_done;
                        }
                    }
                }
                x = static_cast<uint16_t>(x + 4U);
            }
            while (x < left_lim) {
                if (row[x] != 0U) {
                    min_x = x;
                    if (!have_x) { max_x = min_x; have_x = true; }
                    break;
                }
                ++x;
            }
        }
    left_done:
        if (!have_x) continue;
        // Scan right-to-left only down to current max_x + 1.
        uint16_t rx = w;
        const uint16_t right_stop = static_cast<uint16_t>(max_x + 1U);
        while (rx >= right_stop + 4U) {
            const uint16_t base = static_cast<uint16_t>(rx - 4U);
            uint32_t word = 0U;
            std::memcpy(&word, row + base, 4U);
            if (word != 0U) {
                for (int k = 3; k >= 0; --k) {
                    if (row[base + static_cast<uint16_t>(k)] != 0U) {
                        max_x = static_cast<uint16_t>(base + static_cast<uint16_t>(k));
                        goto right_done;
                    }
                }
            }
            rx = base;
        }
        while (rx > right_stop) {
            --rx;
            if (row[rx] != 0U) {
                max_x = rx;
                break;
            }
        }
    right_done:
        if (min_x == 0U && max_x == static_cast<uint16_t>(w - 1U)) {
            break;
        }
    }
    if (!have_x) return false;
    x1 = min_x;
    y1 = min_y;
    x2 = max_x;
    y2 = max_y;
    return true;
}

void Nga1ClipStreamer::QueryPsramHeadroom(size_t& out_free, size_t& out_largest) {
#ifdef ESP_PLATFORM
    out_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    out_largest = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
#else
    if (g_sim_psram_enabled) {
        out_free = g_sim_psram_free;
        out_largest = g_sim_psram_largest;
    } else {
        out_free = 4U * 1024U * 1024U;
        out_largest = 4U * 1024U * 1024U;
    }
#endif
}

#ifndef ESP_PLATFORM
void Nga1ClipStreamer::SetSimulatedPsramForTests(bool enable, size_t free_bytes, size_t largest_bytes) {
    g_sim_psram_enabled = enable;
    g_sim_psram_free = free_bytes;
    g_sim_psram_largest = largest_bytes;
}
#endif

Nga1ClipStreamer::~Nga1ClipStreamer() {
    CloseClip(0U);
    FreePool();
#ifdef ESP_PLATFORM
    if (lock_) {
        vSemaphoreDelete(lock_);
        lock_ = nullptr;
    }
#endif
}

bool Nga1ClipStreamer::AllocatePool(size_t max_frame_bytes) {
    // Reuse pool only if right-sized (avoid keeping oversized scene buffers in tight PSRAM).
    if (pool_allocated_ &&
        pool_cap_per_slot_ >= max_frame_bytes &&
        pool_cap_per_slot_ <= max_frame_bytes + 8192U) {
        return true;
    }
    // Right-size slot buffers without tearing down the persistent worker task.
    FreeSlotBuffers();
    if (max_frame_bytes == 0U || max_frame_bytes > kNga1MaxFrameBytes) {
        std::snprintf(last_err_, sizeof(last_err_), "%s", "pool_bytes_out_of_range");
        return false;
    }
#ifdef ESP_PLATFORM
    if (!lock_) lock_ = xSemaphoreCreateMutex();
    if (!lock_) return false;
#endif
    for (auto& s : slots_) {
        s.buf = AllocBulk(max_frame_bytes);
        if (!s.buf) {
            FreeSlotBuffers();
            std::snprintf(last_err_, sizeof(last_err_), "%s", "pool_oom");
            return false;
        }
        s.cap = max_frame_bytes;
        s.state = SlotState::kFree;
    }
    pool_cap_per_slot_ = max_frame_bytes;
    pool_allocated_ = true;
    return true;
}

void Nga1ClipStreamer::FreeSlotBuffers() {
    CloseClip(0U);
    for (auto& s : slots_) {
        FreeBulk(s.buf);
        s.buf = nullptr;
        s.cap = 0;
        s.state = SlotState::kFree;
    }
    FreeBulk(comp_buf_);
    comp_buf_ = nullptr;
    comp_cap_ = 0;
    pool_cap_per_slot_ = 0;
    pool_allocated_ = false;
}

void Nga1ClipStreamer::FreePool() {
    FreeSlotBuffers();
    ShutdownWorker();
}

bool Nga1ClipStreamer::OpenClip(const char* abs_path, uint32_t generation, bool start_worker) {
    CloseClip(generation);
    if (!pool_allocated_) {
        if (!AllocatePool(kNga1MaxFrameBytes)) return false;
    }
#ifdef ESP_PLATFORM
    if (!lock_) lock_ = xSemaphoreCreateMutex();
    if (!lock_) return false;
    bool open_ok = false;
    if (ext_io_mutex_) xSemaphoreTake(static_cast<SemaphoreHandle_t>(ext_io_mutex_), portMAX_DELAY);
    open_ok = reader_.Open(abs_path, io_unbuffered_.load(std::memory_order_acquire));
    if (ext_io_mutex_) xSemaphoreGive(static_cast<SemaphoreHandle_t>(ext_io_mutex_));
#else
    bool open_ok = reader_.Open(abs_path, io_unbuffered_.load(std::memory_order_acquire));
#endif
    if (!open_ok) {
#ifdef ESP_PLATFORM
        xSemaphoreTake(lock_, portMAX_DELAY);
#else
        std::lock_guard<std::mutex> g(mutex_);
#endif
        std::snprintf(last_err_, sizeof(last_err_), "%s", reader_.LastError());
        stats_.io_errors++;
#ifdef ESP_PLATFORM
        xSemaphoreGive(lock_);
#endif
        return false;
    }
    if (reader_.MaxFrameBytes() > pool_cap_per_slot_) {
#ifdef ESP_PLATFORM
        if (ext_io_mutex_) xSemaphoreTake(static_cast<SemaphoreHandle_t>(ext_io_mutex_), portMAX_DELAY);
        reader_.Close();
        if (ext_io_mutex_) xSemaphoreGive(static_cast<SemaphoreHandle_t>(ext_io_mutex_));
        xSemaphoreTake(lock_, portMAX_DELAY);
#else
        reader_.Close();
        std::lock_guard<std::mutex> g(mutex_);
#endif
        std::snprintf(last_err_, sizeof(last_err_), "%s", "frame_exceeds_pool");
#ifdef ESP_PLATFORM
        xSemaphoreGive(lock_);
#endif
        return false;
    }

    // Allocate reusable PSRAM scratch buffer ONLY when clip contains LZ4 frames (0 B for legacy RAW).
    const uint32_t need_comp = reader_.MaxCompressedBytes();
    if (need_comp > 0U && (!comp_buf_ || comp_cap_ < need_comp)) {
        FreeBulk(comp_buf_);
        comp_buf_ = AllocBulk(need_comp);
        if (!comp_buf_) {
            comp_cap_ = 0U;
#ifdef ESP_PLATFORM
            if (ext_io_mutex_) xSemaphoreTake(static_cast<SemaphoreHandle_t>(ext_io_mutex_), portMAX_DELAY);
            reader_.Close();
            if (ext_io_mutex_) xSemaphoreGive(static_cast<SemaphoreHandle_t>(ext_io_mutex_));
            xSemaphoreTake(lock_, portMAX_DELAY);
#else
            reader_.Close();
            std::lock_guard<std::mutex> g(mutex_);
#endif
            std::snprintf(last_err_, sizeof(last_err_), "%s", "comp_buf_oom");
#ifdef ESP_PLATFORM
            xSemaphoreGive(lock_);
#endif
            return false;
        }
        comp_cap_ = need_comp;
    }

#ifdef ESP_PLATFORM
    xSemaphoreTake(lock_, portMAX_DELAY);
#else
    std::lock_guard<std::mutex> g(mutex_);
#endif
    active_gen_.store(generation, std::memory_order_release);
    pace_seq_.store(0U, std::memory_order_release);
    next_read_idx_.store(0U, std::memory_order_release);
    next_read_time_ms_.store(0U, std::memory_order_release);
    desired_elapsed_ms_.store(0U, std::memory_order_release);
    const size_t fcount = reader_.FrameCount();
    if (fcount > 0U) {
        const auto& last_e = reader_.Entry(fcount - 1U);
        const uint32_t end_ms = last_e.timestamp_ms + last_e.duration_ms;
        clip_duration_ms_ = std::max<uint32_t>(end_ms, static_cast<uint32_t>(fcount) * 50U);
    } else {
        clip_duration_ms_ = 50U;
    }
    last_acquired_frame_idx_ = SIZE_MAX;
    last_displayed_seq_ = UINT32_MAX;
    last_underrun_seq_ = UINT32_MAX;
    next_expected_display_ms_ = 0U;
    for (auto& s : slots_) {
        s.state = SlotState::kFree;
        s.generation = generation;
        s.data_len = 0;
        s.frame_idx = 0;
        s.timestamp_ms = 0;
        s.display_due_ms = 0;
        s.display_seq = 0;
    }
    last_err_[0] = '\0';
    open_.store(true, std::memory_order_release);
#ifdef ESP_PLATFORM
    xSemaphoreGive(lock_);
#endif
    if (start_worker) {
        EnsureWorkerStarted();
    }
    return true;
}

void Nga1ClipStreamer::CloseClip(uint32_t /*cancelled_generation*/) {
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
#else
    {
        std::lock_guard<std::mutex> g(mutex_);
#endif
        open_.store(false, std::memory_order_release);
        active_gen_.store(0U, std::memory_order_release);
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreGive(lock_);
#else
    }
#endif
    WakeWorker();
    WaitWorkerIdle();
#ifdef ESP_PLATFORM
    if (ext_io_mutex_) xSemaphoreTake(static_cast<SemaphoreHandle_t>(ext_io_mutex_), portMAX_DELAY);
    reader_.Close();
    if (ext_io_mutex_) xSemaphoreGive(static_cast<SemaphoreHandle_t>(ext_io_mutex_));
    if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
#else
    reader_.Close();
    std::lock_guard<std::mutex> g(mutex_);
#endif
    for (auto& s : slots_) {
        if (s.state != SlotState::kDisplaying) {
            s.state = SlotState::kFree;
        }
        s.data_len = 0;
        s.generation = 0;
    }
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreGive(lock_);
#endif
}

void Nga1ClipStreamer::RewindClip(uint32_t generation) {
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
#else
    {
        std::lock_guard<std::mutex> g(mutex_);
#endif
        if (open_.load(std::memory_order_acquire) &&
            active_gen_.load(std::memory_order_acquire) == generation) {
            pace_seq_.store(0U, std::memory_order_release);
            next_read_idx_.store(0U, std::memory_order_release);
            next_read_time_ms_.store(0U, std::memory_order_release);
            desired_elapsed_ms_.store(0U, std::memory_order_release);
            last_acquired_frame_idx_ = SIZE_MAX;
            last_displayed_seq_ = UINT32_MAX;
            last_underrun_seq_ = UINT32_MAX;
            next_expected_display_ms_ = 0U;
            for (auto& s : slots_) {
                // Never disturb kDisplaying or kLoading slots; only discard stale kReady frames.
                if (s.state == SlotState::kReady) {
                    s.state = SlotState::kFree;
                    s.data_len = 0;
                    s.frame_idx = 0;
                    s.display_due_ms = 0;
                    s.display_seq = 0;
                }
            }
        }
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreGive(lock_);
#else
    }
#endif
    WakeWorker();
}

void Nga1ClipStreamer::SetFpsCap(uint8_t fps_cap) {
    const uint8_t clamped = std::clamp<uint8_t>(fps_cap, kMinFpsCap, kMaxFpsCap);
    fps_cap_.store(clamped, std::memory_order_release);
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
#else
    std::lock_guard<std::mutex> g(mutex_);
#endif
    stats_.fps_cap = clamped;
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreGive(lock_);
#endif
}

void Nga1ClipStreamer::SetWorkerPriority(uint8_t prio) {
    const uint8_t clamped = std::clamp<uint8_t>(prio, kMinWorkerPrio, kMaxWorkerPrio);
    worker_prio_.store(clamped, std::memory_order_release);
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
    if (task_ != nullptr) {
        vTaskPrioritySet(task_, static_cast<UBaseType_t>(clamped));
    }
    stats_.worker_prio = clamped;
    if (lock_) xSemaphoreGive(lock_);
#else
    std::lock_guard<std::mutex> g(mutex_);
    stats_.worker_prio = clamped;
#endif
}

void Nga1ClipStreamer::ResetStats() {
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
#else
    std::lock_guard<std::mutex> g(mutex_);
#endif
    stats_ = StreamerPerfStats{};
    stats_.fps_cap = fps_cap_.load(std::memory_order_acquire);
    stats_.worker_prio = worker_prio_.load(std::memory_order_acquire);
    read_samples_us_.fill(0U);
    read_sample_head_ = 0U;
    read_sample_count_ = 0U;
    seek_sum_us_ = 0U;
    read_sum_us_ = 0U;
    dec_sum_us_ = 0U;
    crc_sum_us_ = 0U;
    mtx_wait_sum_us_ = 0U;
    mtx_hold_sum_us_ = 0U;
    q_wait_sum_us_ = 0U;
    q_wait_count_ = 0U;
    timing_count_ = 0U;
    last_underrun_seq_ = UINT32_MAX;
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreGive(lock_);
#endif
}

bool Nga1ClipStreamer::PrimeFirstFrame(uint32_t generation) {
    if (!open_.load(std::memory_order_acquire) || active_gen_.load(std::memory_order_acquire) != generation) {
        return false;
    }
    Slot& s = slots_[0];
    if (s.state == SlotState::kDisplaying) return false;
    s.state = SlotState::kLoading;
    const uint64_t t_wait0 = NowUs();
    uint32_t got = 0;
    uint32_t expected_crc = 0;
    Nga1ReadTimings rt{};
    uint32_t mtx_wait_us = 0;
    uint32_t mtx_hold_us = 0;
    bool ok = false;
    const bool is_lz4 = reader_.IsFrameCompressed(0U);
    uint8_t* read_dst = is_lz4 ? comp_buf_ : s.buf;
    size_t read_cap = is_lz4 ? comp_cap_ : s.cap;
#ifdef ESP_PLATFORM
    if (ext_io_mutex_) xSemaphoreTake(static_cast<SemaphoreHandle_t>(ext_io_mutex_), portMAX_DELAY);
    const uint64_t t_hold0 = NowUs();
    mtx_wait_us = static_cast<uint32_t>(t_hold0 - t_wait0);
    ok = reader_.ReadFrameRaw(0U, read_dst, read_cap, got, expected_crc, &rt);
    mtx_hold_us = static_cast<uint32_t>(NowUs() - t_hold0);
    if (ext_io_mutex_) xSemaphoreGive(static_cast<SemaphoreHandle_t>(ext_io_mutex_));
#else
    const uint64_t t_hold0 = NowUs();
    ok = reader_.ReadFrameRaw(0U, read_dst, read_cap, got, expected_crc, &rt);
    mtx_hold_us = static_cast<uint32_t>(NowUs() - t_hold0);
#endif
    // Decompress & verify CRC32 strictly OUTSIDE ext_io_mutex_ while slot is owned (kLoading).
    uint32_t raw_len = got;
    if (ok && is_lz4) {
        ok = reader_.DecodeFrameLz4(0U, comp_buf_, got, s.buf, s.cap, raw_len, &rt.dec_us);
    }
    if (ok) {
        ok = reader_.VerifyFrameCrc(s.buf, raw_len, expected_crc, &rt.crc_us);
    }
    uint16_t nz_x1 = 0U, nz_y1 = 0U, nz_x2 = 0U, nz_y2 = 0U;
    bool nz_valid = false;
    if (ok) {
        const auto& e0 = reader_.Entry(0U);
        const size_t rgb_bytes = static_cast<size_t>(e0.rect_w) * static_cast<size_t>(e0.rect_h) * 2U;
        if (raw_len >= rgb_bytes + static_cast<size_t>(e0.rect_w) * static_cast<size_t>(e0.rect_h)) {
            nz_valid = ComputeAlphaOpaqueBbox(s.buf + rgb_bytes, e0.rect_w, e0.rect_h,
                                              nz_x1, nz_y1, nz_x2, nz_y2);
        }
    }
    const uint32_t dt_us = static_cast<uint32_t>(NowUs() - t_wait0);
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
#else
    std::lock_guard<std::mutex> g(mutex_);
#endif
    RecordReadUs(dt_us);
    RecordFrameTimings(rt, mtx_wait_us, mtx_hold_us);
    if (!ok) {
        s.state = SlotState::kFree;
        stats_.io_errors++;
        std::snprintf(last_err_, sizeof(last_err_), "%s", reader_.LastError());
#ifdef ESP_PLATFORM
        if (lock_) xSemaphoreGive(lock_);
#endif
        return false;
    }
    s.data_len = raw_len;
    s.frame_idx = 0;
    s.timestamp_ms = reader_.Entry(0U).timestamp_ms;
    s.display_due_ms = 0U;
    s.display_seq = 0U;
    s.ready_us = NowUs();
    s.nz_x1 = nz_x1;
    s.nz_y1 = nz_y1;
    s.nz_x2 = nz_x2;
    s.nz_y2 = nz_y2;
    s.nz_valid = nz_valid;
    s.generation = generation;
    s.state = SlotState::kReady;
    stats_.bytes_read += got;
    stats_.frames_decoded++;
    const uint8_t fps = fps_cap_.load(std::memory_order_acquire);
    const size_t fcount = reader_.FrameCount();
    if (fcount <= 1U && !continuous_loop_.load(std::memory_order_acquire)) {
        next_read_idx_.store(fcount, std::memory_order_release);
    } else {
        const uint32_t next_due = PaceDueMs(1U, fps);
        size_t next_idx = std::max<size_t>(1U, reader_.FrameIndexAtTime(next_due));
        if (next_idx > 1U) {
            stats_.frames_decimated_pre_read += static_cast<uint32_t>(next_idx - 1U);
        }
        pace_seq_.store(1U, std::memory_order_release);
        next_read_time_ms_.store(next_due, std::memory_order_release);
        next_read_idx_.store(continuous_loop_.load(std::memory_order_acquire) ? 0U : next_idx, std::memory_order_release);
    }
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreGive(lock_);
#endif
    return true;
}

void Nga1ClipStreamer::WakeWorker() {
#ifdef ESP_PLATFORM
    if (task_ != nullptr) {
        xTaskNotifyGive(task_);
    }
#else
    cv_.notify_all();
#endif
}

void Nga1ClipStreamer::WaitWorkerIdle() {
#ifdef ESP_PLATFORM
    for (int i = 0; i < 1000 && worker_busy_.load(std::memory_order_acquire); ++i) {
        vTaskDelay(pdMS_TO_TICKS(2));
    }
#else
    std::unique_lock<std::mutex> lk(mutex_);
    idle_cv_.wait(lk, [this]() { return !worker_busy_.load(std::memory_order_acquire); });
#endif
}

void Nga1ClipStreamer::EnsureWorkerStarted() {
#ifdef ESP_PLATFORM
    if (!lock_) lock_ = xSemaphoreCreateMutex();
    if (!lock_) return;
    if (task_ != nullptr) {
        WakeWorker();
        return;
    }
    shutdown_worker_.store(false, std::memory_order_release);
    worker_exited_.store(false, std::memory_order_release);
    auto entry = [](void* arg) {
        auto* self = static_cast<Nga1ClipStreamer*>(arg);
        self->WorkerLoop();
        // Never self-delete WithCaps task (spawns prvTaskDeleteWithCapsTask in internal SRAM).
        // Caller-side ShutdownWorker() waits for eSuspended and calls vTaskDeleteWithCaps(handle).
        self->worker_exited_.store(true, std::memory_order_release);
        vTaskSuspend(nullptr);
    };
    BaseType_t rc = pdFAIL;
    const UBaseType_t prio = static_cast<UBaseType_t>(worker_prio_.load(std::memory_order_acquire));
#if CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY
    // Set flag BEFORE task creation so no cross-core ordering race is ever possible.
    stack_in_psram_.store(true, std::memory_order_release);
    rc = xTaskCreatePinnedToCoreWithCaps(
        entry,
        "nga1_stream",
        4096,
        this,
        prio, // Runtime-tunable (1..5, default 2) on Core 1 away from Core-0 FD-AEC
        &task_,
        1,
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (rc != pdPASS || task_ == nullptr) {
        stack_in_psram_.store(false, std::memory_order_release);
    }
#endif
    if (rc != pdPASS || task_ == nullptr) {
        stack_in_psram_.store(false, std::memory_order_release);
        rc = xTaskCreatePinnedToCore(entry, "nga1_stream", 4096, this, prio, &task_, 1);
    }
    if (rc == pdPASS && task_ != nullptr) {
        worker_starts_.fetch_add(1U, std::memory_order_relaxed);
    } else {
        task_ = nullptr;
    }
#else
    if (worker_.joinable()) {
        WakeWorker();
        return;
    }
    shutdown_worker_.store(false, std::memory_order_release);
    worker_exited_.store(false, std::memory_order_release);
    worker_ = std::thread([this]() {
        WorkerLoop();
        worker_exited_.store(true, std::memory_order_release);
    });
    worker_starts_.fetch_add(1U, std::memory_order_relaxed);
#endif
}

void Nga1ClipStreamer::ShutdownWorker() {
    CloseClip(0U);
#ifdef ESP_PLATFORM
    shutdown_worker_.store(true, std::memory_order_release);
    WakeWorker();
    if (task_ != nullptr) {
        TaskHandle_t handle = task_;
        for (int i = 0; i < 1000; ++i) {
            if (worker_exited_.load(std::memory_order_acquire) && eTaskGetState(handle) == eSuspended) {
                break;
            }
            if (!worker_exited_.load(std::memory_order_acquire)) {
                xTaskNotifyGive(handle);
            }
            vTaskDelay(pdMS_TO_TICKS(2));
        }
        task_ = nullptr;
#if CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY
        if (stack_in_psram_.load(std::memory_order_acquire)) {
            vTaskDeleteWithCaps(handle);
        } else {
            vTaskDelete(handle);
        }
#else
        vTaskDelete(handle);
#endif
        stack_in_psram_.store(false, std::memory_order_release);
    }
#else
    {
        std::lock_guard<std::mutex> g(mutex_);
        shutdown_worker_.store(true, std::memory_order_release);
    }
    cv_.notify_all();
    if (worker_.joinable()) {
        worker_.join();
    }
#endif
}

void Nga1ClipStreamer::WorkerLoop() {
    while (!shutdown_worker_.load(std::memory_order_acquire)) {
        if (!open_.load(std::memory_order_acquire)) {
#ifdef ESP_PLATFORM
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(20));
#else
            std::unique_lock<std::mutex> lk(mutex_);
            cv_.wait_for(lk, std::chrono::milliseconds(20), [this]() {
                return shutdown_worker_.load(std::memory_order_acquire) ||
                       open_.load(std::memory_order_acquire);
            });
#endif
            continue;
        }

        uint32_t gen = 0;
        size_t fcount = 0;
        uint8_t fps = kDefaultFpsCap;
        bool cont_loop = false;
        uint32_t cur_seq = 0;
        uint32_t cur_due = 0;
        size_t idx = 0;
        int slot_idx = -1;
        {
#ifdef ESP_PLATFORM
            if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
#else
            std::lock_guard<std::mutex> g(mutex_);
#endif
            if (!shutdown_worker_.load(std::memory_order_acquire) &&
                open_.load(std::memory_order_acquire)) {
                gen = active_gen_.load(std::memory_order_acquire);
                fcount = reader_.FrameCount();
                fps = std::clamp<uint8_t>(fps_cap_.load(std::memory_order_acquire), kMinFpsCap, kMaxFpsCap);
                cont_loop = continuous_loop_.load(std::memory_order_acquire);
                const uint32_t desired_ms = desired_elapsed_ms_.load(std::memory_order_acquire);
                cur_seq = pace_seq_.load(std::memory_order_acquire);
                cur_due = PaceDueMs(cur_seq, fps);
                idx = next_read_idx_.load(std::memory_order_acquire);

                if (fcount > 0U && (cont_loop || idx < fcount)) {
                    if (cont_loop) {
                        if (desired_ms >= PaceDueMs(cur_seq + 1U, fps)) {
                            const uint32_t catch_seq = static_cast<uint32_t>(
                                (static_cast<uint64_t>(desired_ms) * static_cast<uint64_t>(fps)) / 1000ULL);
                            if (catch_seq > cur_seq) {
                                stats_.frames_decimated_pre_read += (catch_seq - cur_seq);
                                cur_seq = catch_seq;
                                cur_due = PaceDueMs(cur_seq, fps);
                            }
                        }
                        const uint32_t clip_t = (clip_duration_ms_ > 0U) ? (cur_due % clip_duration_ms_) : 0U;
                        idx = reader_.FrameIndexAtTime(clip_t);
                    } else if (desired_ms >= PaceDueMs(cur_seq + 1U, fps)) {
                        const uint32_t catch_seq = static_cast<uint32_t>(
                            (static_cast<uint64_t>(desired_ms) * static_cast<uint64_t>(fps)) / 1000ULL);
                        const uint32_t catch_due = PaceDueMs(catch_seq, fps);
                        const size_t catch_idx = reader_.FrameIndexAtTime(catch_due);
                        if (catch_idx > idx) {
                            stats_.frames_decimated_pre_read += static_cast<uint32_t>(catch_idx - idx);
                            idx = catch_idx;
                        }
                        cur_seq = catch_seq;
                        cur_due = catch_due;
                        pace_seq_.store(cur_seq, std::memory_order_release);
                        next_read_idx_.store(idx, std::memory_order_release);
                        next_read_time_ms_.store(cur_due, std::memory_order_release);
                    }

                    for (size_t i = 0; i < kRingSlots; ++i) {
                        if (slots_[i].state == SlotState::kFree) {
                            slots_[i].state = SlotState::kLoading;
                            slot_idx = static_cast<int>(i);
                            worker_busy_.store(true, std::memory_order_release);
                            break;
                        }
                    }
                }
            }
#ifdef ESP_PLATFORM
            if (lock_) xSemaphoreGive(lock_);
#endif
        }

        if (slot_idx < 0 || idx >= fcount) {
            const uint64_t qw0 = NowUs();
#ifdef ESP_PLATFORM
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(6));
            if (open_.load(std::memory_order_acquire) && idx < fcount) {
                const uint32_t qw_us = static_cast<uint32_t>(NowUs() - qw0);
                if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
                q_wait_sum_us_ += qw_us;
                q_wait_count_++;
                if (qw_us > stats_.q_wait_max_us) stats_.q_wait_max_us = qw_us;
                stats_.q_wait_avg_us = static_cast<uint32_t>(q_wait_sum_us_ / q_wait_count_);
                if (lock_) xSemaphoreGive(lock_);
            }
#else
            std::unique_lock<std::mutex> lk(mutex_);
            cv_.wait_for(lk, std::chrono::milliseconds(5));
            if (open_.load(std::memory_order_acquire) && idx < fcount) {
                const uint32_t qw_us = static_cast<uint32_t>(NowUs() - qw0);
                q_wait_sum_us_ += qw_us;
                q_wait_count_++;
                if (qw_us > stats_.q_wait_max_us) stats_.q_wait_max_us = qw_us;
                stats_.q_wait_avg_us = static_cast<uint32_t>(q_wait_sum_us_ / q_wait_count_);
            }
#endif
            continue;
        }

        Slot& s = slots_[slot_idx];
        const uint64_t t_wait0 = NowUs();
        uint32_t got = 0;
        uint32_t expected_crc = 0;
        Nga1ReadTimings rt{};
        uint32_t mtx_wait_us = 0;
        uint32_t mtx_hold_us = 0;
        bool ok = false;
        const bool is_lz4 = reader_.IsFrameCompressed(idx);
        uint8_t* read_dst = is_lz4 ? comp_buf_ : s.buf;
        size_t read_cap = is_lz4 ? comp_cap_ : s.cap;
#ifdef ESP_PLATFORM
        if (ext_io_mutex_) xSemaphoreTake(static_cast<SemaphoreHandle_t>(ext_io_mutex_), portMAX_DELAY);
        const uint64_t t_hold0 = NowUs();
        mtx_wait_us = static_cast<uint32_t>(t_hold0 - t_wait0);
        ok = reader_.ReadFrameRaw(idx, read_dst, read_cap, got, expected_crc, &rt);
        mtx_hold_us = static_cast<uint32_t>(NowUs() - t_hold0);
        if (ext_io_mutex_) xSemaphoreGive(static_cast<SemaphoreHandle_t>(ext_io_mutex_));
#else
        const uint64_t t_hold0 = NowUs();
        ok = reader_.ReadFrameRaw(idx, read_dst, read_cap, got, expected_crc, &rt);
        mtx_hold_us = static_cast<uint32_t>(NowUs() - t_hold0);
#endif
        // Decompress & verify CRC32 strictly OUTSIDE ext_io_mutex_ while slot remains exclusively owned (kLoading).
        uint32_t raw_len = got;
        if (ok && is_lz4) {
            ok = reader_.DecodeFrameLz4(idx, comp_buf_, got, s.buf, s.cap, raw_len, &rt.dec_us);
        }
        bool crc_ok = false;
        if (ok) {
            crc_ok = reader_.VerifyFrameCrc(s.buf, raw_len, expected_crc, &rt.crc_us);
        }
        const bool all_ok = ok && crc_ok;
        uint16_t nz_x1 = 0U, nz_y1 = 0U, nz_x2 = 0U, nz_y2 = 0U;
        bool nz_valid = false;
        if (all_ok) {
            const auto& ew = reader_.Entry(idx);
            const size_t rgb_bytes = static_cast<size_t>(ew.rect_w) * static_cast<size_t>(ew.rect_h) * 2U;
            if (raw_len >= rgb_bytes + static_cast<size_t>(ew.rect_w) * static_cast<size_t>(ew.rect_h)) {
                nz_valid = ComputeAlphaOpaqueBbox(s.buf + rgb_bytes, ew.rect_w, ew.rect_h,
                                                  nz_x1, nz_y1, nz_x2, nz_y2);
            }
        }
        const uint32_t dt_us = static_cast<uint32_t>(NowUs() - t_wait0);

#ifdef ESP_PLATFORM
        if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
#else
        {
            std::lock_guard<std::mutex> g(mutex_);
#endif
            const bool still_valid = (!shutdown_worker_.load(std::memory_order_acquire) &&
                                      open_.load(std::memory_order_acquire) &&
                                      active_gen_.load(std::memory_order_acquire) == gen);
            RecordReadUs(dt_us);
            RecordFrameTimings(rt, mtx_wait_us, mtx_hold_us);
            if (all_ok && still_valid) {
                s.data_len = raw_len;
                s.frame_idx = idx;
                s.timestamp_ms = reader_.Entry(idx).timestamp_ms;
                s.display_due_ms = cur_due;
                s.display_seq = cur_seq;
                s.ready_us = NowUs();
                s.nz_x1 = nz_x1;
                s.nz_y1 = nz_y1;
                s.nz_x2 = nz_x2;
                s.nz_y2 = nz_y2;
                s.nz_valid = nz_valid;
                s.generation = gen;
                s.state = SlotState::kReady;
                stats_.bytes_read += got;
                stats_.frames_decoded++;
                if (cont_loop) {
                    const uint32_t next_seq = cur_seq + 1U;
                    pace_seq_.store(next_seq, std::memory_order_release);
                    next_read_time_ms_.store(PaceDueMs(next_seq, fps), std::memory_order_release);
                    next_read_idx_.store(0U, std::memory_order_release);
                } else if (idx + 1U >= fcount) {
                    // Clip complete: final reveal frame guaranteed delivered.
                    next_read_idx_.store(fcount, std::memory_order_release);
                } else {
                    // Uniform rational pacing avoids 50ms-grid drift and false underruns.
                    const uint32_t next_seq = cur_seq + 1U;
                    const uint32_t next_due = PaceDueMs(next_seq, fps);
                    size_t next_idx = reader_.FrameIndexAtTime(next_due);
                    if (next_idx <= idx) next_idx = idx + 1U;
                    if (next_idx > idx + 1U) {
                        stats_.frames_decimated_pre_read += static_cast<uint32_t>(next_idx - idx - 1U);
                    }
                    pace_seq_.store(next_seq, std::memory_order_release);
                    next_read_time_ms_.store(next_due, std::memory_order_release);
                    next_read_idx_.store(next_idx, std::memory_order_release);
                }
            } else {
                s.state = SlotState::kFree;
                if (!all_ok && still_valid) {
                    stats_.io_errors++;
                    std::snprintf(last_err_, sizeof(last_err_), "%s", reader_.LastError());
                }
            }
            worker_busy_.store(false, std::memory_order_release);
#ifdef ESP_PLATFORM
        if (lock_) xSemaphoreGive(lock_);
#else
        }
        idle_cv_.notify_all();
#endif
    }
}

bool Nga1ClipStreamer::AcquireFrameForTime(uint32_t elapsed_ms, uint32_t generation, FrameView& out, uint32_t& out_dropped) {
    out = FrameView{};
    out_dropped = 0;
    if (!open_.load(std::memory_order_acquire) || active_gen_.load(std::memory_order_acquire) != generation) {
        return false;
    }
    desired_elapsed_ms_.store(elapsed_ms, std::memory_order_release);
    const uint8_t fps = std::clamp<uint8_t>(fps_cap_.load(std::memory_order_acquire), kMinFpsCap, kMaxFpsCap);
    const bool cont_loop = continuous_loop_.load(std::memory_order_acquire);

    int best_slot = -1;
    uint32_t best_seq = 0U;
    bool has_future_ready = false;
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
#else
    std::lock_guard<std::mutex> g(mutex_);
#endif
    const size_t fcount = reader_.FrameCount();
    for (size_t i = 0; i < kRingSlots; ++i) {
        if (slots_[i].state != SlotState::kReady || slots_[i].generation != generation) continue;
        const bool is_final_nonloop = (!cont_loop && fcount > 0U && slots_[i].frame_idx + 1U == fcount &&
                                       elapsed_ms >= reader_.Entry(slots_[i].frame_idx).timestamp_ms);
        if (slots_[i].display_due_ms <= elapsed_ms || is_final_nonloop) {
            if (best_slot < 0 || slots_[i].display_seq >= best_seq) {
                if (best_slot >= 0) {
                    // Older ready frame skipped cleanly
                    slots_[best_slot].state = SlotState::kFree;
                    stats_.frames_skipped++;
                    out_dropped++;
                }
                best_slot = static_cast<int>(i);
                best_seq = slots_[i].display_seq;
            } else {
                slots_[i].state = SlotState::kFree;
                stats_.frames_skipped++;
                out_dropped++;
            }
        } else {
            has_future_ready = true;
        }
    }
    if (best_slot >= 0) {
        Slot& s = slots_[best_slot];
        s.state = SlotState::kDisplaying;
        const auto& e = reader_.Entry(s.frame_idx);
        out.data = s.buf;
        out.data_len = s.data_len;
        out.width = e.rect_w;
        out.height = e.rect_h;
        out.stride = static_cast<uint16_t>(e.stride);
        out.nz_x1 = s.nz_x1;
        out.nz_y1 = s.nz_y1;
        out.nz_x2 = s.nz_x2;
        out.nz_y2 = s.nz_y2;
        out.nz_valid = s.nz_valid;
        out.frame_idx = s.frame_idx;
        out.slot_idx = best_slot;
        out.generation = generation;
        out.display_due_ms = s.display_due_ms;
        out.ready_us = s.ready_us;
        stats_.frames_displayed++;
        last_acquired_frame_idx_ = s.frame_idx;
        last_displayed_seq_ = s.display_seq;
        next_expected_display_ms_ = PaceDueMs(s.display_seq + 1U, fps);
    } else {
        // Never count normal hold ticks or ready-ahead frames as underruns.
        // Deduplicate per missed sequence so fast 4 ms polling never inflates underrun counts.
        const bool initial_miss = (last_displayed_seq_ == UINT32_MAX);
        const bool more_frames = cont_loop || (last_acquired_frame_idx_ + 1U < fcount);
        const bool late_miss = (!has_future_ready) && more_frames && (elapsed_ms >= next_expected_display_ms_);
        const uint32_t next_seq = (last_displayed_seq_ == UINT32_MAX) ? 0U : (last_displayed_seq_ + 1U);
        if (!has_future_ready && (initial_miss || late_miss) && next_seq != last_underrun_seq_) {
            stats_.underruns++;
            last_underrun_seq_ = next_seq;
        }
    }
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreGive(lock_);
#endif
    WakeWorker();
    return best_slot >= 0;
}

void Nga1ClipStreamer::ReleaseFrame(int slot_idx) {
    if (slot_idx < 0 || static_cast<size_t>(slot_idx) >= kRingSlots) return;
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
#else
    std::lock_guard<std::mutex> g(mutex_);
#endif
    if (slots_[slot_idx].state == SlotState::kDisplaying) {
        slots_[slot_idx].state = SlotState::kFree;
    }
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreGive(lock_);
#endif
    WakeWorker();
}

uint32_t Nga1ClipStreamer::MsUntilNextDue(uint32_t elapsed_ms) const {
    if (!open_.load(std::memory_order_acquire)) return UINT32_MAX;
    const uint8_t fps = std::clamp<uint8_t>(fps_cap_.load(std::memory_order_acquire), kMinFpsCap, kMaxFpsCap);
    uint32_t next_seq = 0U;
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
#else
    std::lock_guard<std::mutex> g(mutex_);
#endif
    next_seq = (last_displayed_seq_ == UINT32_MAX) ? 0U : (last_displayed_seq_ + 1U);
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreGive(lock_);
#endif
    const uint32_t due_ms = PaceDueMs(next_seq, fps);
    return (elapsed_ms >= due_ms) ? 0U : (due_ms - elapsed_ms);
}

void Nga1ClipStreamer::RecordReadUs(uint32_t us) {
    // Caller must hold lock_/mutex_.
    stats_.last_sd_read_us = us;
    if (us > stats_.sd_read_max_us) {
        stats_.sd_read_max_us = us;
    }
    read_samples_us_[read_sample_head_] = us;
    read_sample_head_ = (read_sample_head_ + 1U) % read_samples_us_.size();
    if (read_sample_count_ < read_samples_us_.size()) {
        read_sample_count_++;
    }
}

void Nga1ClipStreamer::RecordFrameTimings(const Nga1ReadTimings& rt, uint32_t mtx_wait_us, uint32_t mtx_hold_us) {
    // Caller must hold lock_/mutex_.
    timing_count_++;
    seek_sum_us_ += rt.seek_us;
    read_sum_us_ += rt.read_us;
    dec_sum_us_ += rt.dec_us;
    crc_sum_us_ += rt.crc_us;
    mtx_wait_sum_us_ += mtx_wait_us;
    mtx_hold_sum_us_ += mtx_hold_us;
    if (rt.seek_us > stats_.seek_max_us) stats_.seek_max_us = rt.seek_us;
    if (rt.read_us > stats_.read_max_us) stats_.read_max_us = rt.read_us;
    if (rt.dec_us > stats_.dec_max_us) stats_.dec_max_us = rt.dec_us;
    if (rt.crc_us > stats_.crc_max_us) stats_.crc_max_us = rt.crc_us;
    if (mtx_wait_us > stats_.mtx_wait_max_us) stats_.mtx_wait_max_us = mtx_wait_us;
    if (mtx_hold_us > stats_.mtx_hold_max_us) stats_.mtx_hold_max_us = mtx_hold_us;
    stats_.seek_avg_us = static_cast<uint32_t>(seek_sum_us_ / timing_count_);
    stats_.read_avg_us = static_cast<uint32_t>(read_sum_us_ / timing_count_);
    stats_.dec_avg_us = static_cast<uint32_t>(dec_sum_us_ / timing_count_);
    stats_.crc_avg_us = static_cast<uint32_t>(crc_sum_us_ / timing_count_);
    stats_.mtx_wait_avg_us = static_cast<uint32_t>(mtx_wait_sum_us_ / timing_count_);
    stats_.mtx_hold_avg_us = static_cast<uint32_t>(mtx_hold_sum_us_ / timing_count_);
}

StreamerPerfStats Nga1ClipStreamer::GetStats() const {
    StreamerPerfStats out{};
    std::array<uint32_t, 64> tmp{};
    size_t count = 0;
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
#else
    std::lock_guard<std::mutex> g(mutex_);
#endif
    out = stats_;
    count = read_sample_count_;
    for (size_t i = 0; i < count; ++i) tmp[i] = read_samples_us_[i];
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreGive(lock_);
#endif
    out.fps_cap = fps_cap_.load(std::memory_order_acquire);
    out.worker_prio = worker_prio_.load(std::memory_order_acquire);
    out.worker_starts = worker_starts_.load(std::memory_order_acquire);
    if (count > 0) {
        std::sort(tmp.begin(), tmp.begin() + static_cast<ptrdiff_t>(count));
        out.sd_read_p50_us = tmp[count / 2U];
        out.sd_read_p95_us = tmp[std::min(count - 1U, (count * 95U) / 100U)];
    }
    return out;
}

// ==============================================================================
// Rev.12-C NgaPairedStreamer Implementation
// ==============================================================================
NgaPairedStreamer::~NgaPairedStreamer() {
    CloseClip(0U);
    FreePool();
#ifdef ESP_PLATFORM
    if (lock_) {
        vSemaphoreDelete(lock_);
        lock_ = nullptr;
    }
#endif
}

void NgaPairedStreamer::SetActiveRingSlots(size_t slots) {
    const size_t clamped = std::clamp<size_t>(slots, kRingSlots, kMaxRingSlots);
    if (clamped == active_ring_slots_) return;
    if (pool_allocated_) {
        FreeSlotBuffers();
    }
    active_ring_slots_ = clamped;
}

bool NgaPairedStreamer::AllocatePool(size_t l2_max_bytes, size_t l3_max_bytes, size_t comp_max_bytes,
                                     uint16_t l2_rows, uint16_t l3_rows) {
    const bool comp_ok = (comp_max_bytes == 0U) ||
                         (pair_comp_buf_ != nullptr && pair_comp_cap_ >= comp_max_bytes &&
                          pair_comp_cap_ <= comp_max_bytes + 8192U);
    if (pool_allocated_ &&
        l2_slot_cap_ >= l2_max_bytes && l2_slot_cap_ <= l2_max_bytes + 8192U &&
        l3_slot_cap_ >= l3_max_bytes && l3_slot_cap_ <= l3_max_bytes + 8192U &&
        l2_row_cap_ >= l2_rows && l3_row_cap_ >= l3_rows &&
        comp_ok) {
        bool all_ok = (slot_slab_ != nullptr);
        for (size_t i = 0; all_ok && i < active_ring_slots_; ++i) {
            if (!slots_[i].l2_buf || (l3_max_bytes > 0U && !slots_[i].l3_buf)) {
                all_ok = false;
            }
        }
        if (all_ok) return true;
    }
    FreeSlotBuffers();
    if (l2_max_bytes == 0U || l2_max_bytes > kNga1MaxFrameBytes || l3_max_bytes > kNga1MaxFrameBytes ||
        comp_max_bytes > kNga1MaxFrameBytes * 2U) {
        std::snprintf(last_err_, sizeof(last_err_), "%s", "ngp1_pool_bytes_oob");
        return false;
    }
#ifdef ESP_PLATFORM
    if (!lock_) lock_ = xSemaphoreCreateMutex();
    if (!lock_) return false;
#endif
    const size_t l2_aligned = Align4(l2_max_bytes);
    const size_t l3_aligned = (l3_max_bytes > 0U) ? Align4(l3_max_bytes) : 0U;
    const size_t l2_sig_bytes = (l2_rows > 0U) ? Align4(static_cast<size_t>(l2_rows) * sizeof(uint32_t)) : 0U;
    const size_t l3_sig_bytes = (l3_max_bytes > 0U && l3_rows > 0U)
                                    ? Align4(static_cast<size_t>(l3_rows) * sizeof(uint32_t))
                                    : 0U;
    const size_t comp_aligned = (comp_max_bytes > 0U) ? Align4(comp_max_bytes) : 0U;
    const size_t per_slot = l2_aligned + l3_aligned + l2_sig_bytes + l3_sig_bytes;
    const size_t total_bytes = active_ring_slots_ * per_slot + comp_aligned;

    // Single contiguous PSRAM slab eliminates 4-6 separate TLSF headers & inter-block fragmentation.
    {
        size_t pre_free = 0U, pre_lg = 0U;
        Nga1ClipStreamer::QueryPsramHeadroom(pre_free, pre_lg);
        alloc_trace_.slab_pre_free = static_cast<uint32_t>(pre_free);
        alloc_trace_.slab_pre_largest = static_cast<uint32_t>(pre_lg);
    }
#ifndef ESP_PLATFORM
    if (fail_next_slab_alloc_) {
        fail_next_slab_alloc_ = false;
        std::snprintf(last_err_, sizeof(last_err_), "%s", "ngp1_slab_oom");
        return false;
    }
#endif
    slot_slab_ = AllocBulk(total_bytes);
    if (!slot_slab_) {
        std::snprintf(last_err_, sizeof(last_err_), "%s", "ngp1_slab_oom");
        return false;
    }
    slot_slab_cap_ = total_bytes;
    {
        size_t post_free = 0U, post_lg = 0U;
        Nga1ClipStreamer::QueryPsramHeadroom(post_free, post_lg);
        alloc_trace_.slab_bytes = static_cast<uint32_t>(total_bytes);
        alloc_trace_.slab_post_free = static_cast<uint32_t>(post_free);
        alloc_trace_.slab_post_largest = static_cast<uint32_t>(post_lg);
    }
    size_t off = 0U;
    for (size_t i = 0; i < active_ring_slots_; ++i) {
        Slot& s = slots_[i];
        s.l2_buf = slot_slab_ + off;
        s.l2_cap = l2_max_bytes;
        off += l2_aligned;
        if (l2_sig_bytes > 0U) {
            s.l2_row_sigs = reinterpret_cast<uint32_t*>(slot_slab_ + off);
            s.l2_row_cap = l2_rows;
            off += l2_sig_bytes;
        } else {
            s.l2_row_sigs = nullptr;
            s.l2_row_cap = 0U;
        }
        if (l3_max_bytes > 0U) {
            s.l3_buf = slot_slab_ + off;
            s.l3_cap = l3_max_bytes;
            off += l3_aligned;
            if (l3_sig_bytes > 0U) {
                s.l3_row_sigs = reinterpret_cast<uint32_t*>(slot_slab_ + off);
                s.l3_row_cap = l3_rows;
                off += l3_sig_bytes;
            } else {
                s.l3_row_sigs = nullptr;
                s.l3_row_cap = 0U;
            }
        } else {
            s.l3_buf = nullptr;
            s.l3_cap = 0U;
            s.l3_row_sigs = nullptr;
            s.l3_row_cap = 0U;
        }
        s.state = SlotState::kFree;
    }
    for (size_t i = active_ring_slots_; i < kMaxRingSlots; ++i) {
        slots_[i].l2_buf = nullptr;
        slots_[i].l3_buf = nullptr;
        slots_[i].l2_row_sigs = nullptr;
        slots_[i].l3_row_sigs = nullptr;
        slots_[i].l2_row_cap = 0U;
        slots_[i].l3_row_cap = 0U;
        slots_[i].l2_cap = 0U;
        slots_[i].l3_cap = 0U;
        slots_[i].state = SlotState::kFree;
    }
    if (comp_max_bytes > 0U) {
        pair_comp_buf_ = slot_slab_ + off;
        pair_comp_cap_ = comp_max_bytes;
    } else {
        pair_comp_buf_ = nullptr;
        pair_comp_cap_ = 0U;
    }
    l2_slot_cap_ = l2_max_bytes;
    l3_slot_cap_ = l3_max_bytes;
    l2_row_cap_ = (l2_sig_bytes > 0U) ? l2_rows : 0U;
    l3_row_cap_ = (l3_sig_bytes > 0U) ? l3_rows : 0U;
    pool_allocated_ = true;
    return true;
}

void NgaPairedStreamer::FreeSlotBuffers() {
    CloseClip(0U);
    alloc_trace_.worker_idle_before_free = !worker_busy_.load(std::memory_order_acquire);
    for (auto& s : slots_) {
        s.l2_buf = nullptr;
        s.l3_buf = nullptr;
        s.l2_row_sigs = nullptr;
        s.l3_row_sigs = nullptr;
        s.l2_row_cap = 0U;
        s.l3_row_cap = 0U;
        s.l2_cap = 0U;
        s.l3_cap = 0U;
        s.state = SlotState::kFree;
    }
    if (pair_comp_buf_ != nullptr) {
        const bool in_slab = (slot_slab_ != nullptr) &&
                             (pair_comp_buf_ >= slot_slab_) &&
                             (pair_comp_buf_ < slot_slab_ + slot_slab_cap_);
        if (!in_slab) {
            FreeBulk(pair_comp_buf_);
        }
        pair_comp_buf_ = nullptr;
        pair_comp_cap_ = 0U;
    }
    if (slot_slab_ != nullptr) {
        FreeBulk(slot_slab_);
        slot_slab_ = nullptr;
        slot_slab_cap_ = 0U;
    }
    l2_slot_cap_ = 0U;
    l3_slot_cap_ = 0U;
    l2_row_cap_ = 0U;
    l3_row_cap_ = 0U;
    pool_allocated_ = false;
    {
        size_t stop_free = 0U, stop_lg = 0U;
        Nga1ClipStreamer::QueryPsramHeadroom(stop_free, stop_lg);
        alloc_trace_.stop_post_free = static_cast<uint32_t>(stop_free);
        alloc_trace_.stop_post_largest = static_cast<uint32_t>(stop_lg);
    }
}

void NgaPairedStreamer::FreePool() {
    FreeSlotBuffers();
    ShutdownWorker();
}

void NgaPairedStreamer::SetFpsCap(uint8_t fps_cap) {
    fps_cap_.store(std::clamp<uint8_t>(fps_cap, Nga1ClipStreamer::kMinFpsCap, Nga1ClipStreamer::kMaxFpsCap),
                   std::memory_order_release);
}

void NgaPairedStreamer::SetWorkerPriority(uint8_t prio) {
    const uint8_t clamped = std::clamp<uint8_t>(prio, Nga1ClipStreamer::kMinWorkerPrio, Nga1ClipStreamer::kMaxWorkerPrio);
    worker_prio_.store(clamped, std::memory_order_release);
#ifdef ESP_PLATFORM
    if (task_ != nullptr) {
        vTaskPrioritySet(task_, static_cast<UBaseType_t>(clamped));
    }
#endif
}

void NgaPairedStreamer::ResetStats() {
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
#else
    std::lock_guard<std::mutex> g(mutex_);
#endif
    stats_ = StreamerPerfStats{};
    read_samples_us_.fill(0U);
    read_sample_head_ = 0U;
    read_sample_count_ = 0U;
    seek_sum_us_ = 0U;
    read_sum_us_ = 0U;
    dec_sum_us_ = 0U;
    crc_sum_us_ = 0U;
    mtx_wait_sum_us_ = 0U;
    mtx_hold_sum_us_ = 0U;
    q_wait_sum_us_ = 0U;
    q_wait_count_ = 0U;
    timing_count_ = 0U;
    bbox_sum_us_ = 0U;
    bbox_max_us_ = 0U;
    pair_wall_sum_us_ = 0U;
    pair_wall_max_us_ = 0U;
    pair_cpu_sum_us_ = 0U;
    pair_cpu_max_us_ = 0U;
    read_cpu_sum_us_ = 0U;
    dec_cpu_sum_us_ = 0U;
    crc_cpu_sum_us_ = 0U;
    bbox_cpu_sum_us_ = 0U;
    diag_samples_ = 0U;
    last_underrun_seq_ = UINT32_MAX;
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreGive(lock_);
#endif
}

void NgaPairedStreamer::WakeWorker() {
#ifdef ESP_PLATFORM
    if (task_ != nullptr) {
        xTaskNotifyGive(task_);
    }
#else
    cv_.notify_all();
#endif
}

void NgaPairedStreamer::WaitWorkerIdle() {
#ifdef ESP_PLATFORM
    for (int i = 0; i < 1500 && worker_busy_.load(std::memory_order_acquire); ++i) {
        vTaskDelay(pdMS_TO_TICKS(1));
    }
#else
    std::unique_lock<std::mutex> lk(mutex_);
    idle_cv_.wait(lk, [this]() { return !worker_busy_.load(std::memory_order_acquire); });
#endif
}

bool NgaPairedStreamer::OpenClip(const char* abs_path, uint32_t generation, bool start_worker) {
    CloseClip(generation);
    // U2.3.2: start the persistent PSRAM worker task BEFORE opening reader metadata or
    // allocating the contiguous slab so the 4 KiB stack lands at the heap edge instead
    // of splitting the contiguous PSRAM region after the first scene's slab.
    if (start_worker && !EnsureWorkerStarted()) {
        return false;
    }
#ifdef ESP_PLATFORM
    if (!lock_) lock_ = xSemaphoreCreateMutex();
    if (!lock_) {
        std::snprintf(last_err_, sizeof(last_err_), "%s", "ngp1_lock_oom");
        return false;
    }
    bool open_ok = false;
    if (ext_io_mutex_) xSemaphoreTake(static_cast<SemaphoreHandle_t>(ext_io_mutex_), portMAX_DELAY);
    open_ok = reader_.Open(abs_path, io_unbuffered_.load(std::memory_order_acquire));
    if (ext_io_mutex_) xSemaphoreGive(static_cast<SemaphoreHandle_t>(ext_io_mutex_));
#else
    bool open_ok = reader_.Open(abs_path, io_unbuffered_.load(std::memory_order_acquire));
#endif
    if (!open_ok) {
        std::snprintf(last_err_, sizeof(last_err_), "%s", reader_.LastError());
        return false;
    }
    const auto& hdr = reader_.Header();
    const uint32_t need_l2 = hdr.l2_max_raw_bytes;
    const uint32_t need_l3 = hdr.l3_max_raw_bytes;
    const uint32_t need_comp = reader_.MaxPairBytes();
    const uint16_t need_l2_rows = hdr.l2_h;
    const uint16_t need_l3_rows = hdr.l3_h;
    if (!pool_allocated_ || l2_slot_cap_ < need_l2 || l3_slot_cap_ < need_l3 || pair_comp_cap_ < need_comp ||
        l2_row_cap_ < need_l2_rows || (need_l3 > 0U && l3_row_cap_ < need_l3_rows)) {
        // Close reader BEFORE allocating the single contiguous slab so entries_/FILE* buffers
        // never create a fragmentation hole below the slab in PSRAM.
#ifdef ESP_PLATFORM
        if (ext_io_mutex_) xSemaphoreTake(static_cast<SemaphoreHandle_t>(ext_io_mutex_), portMAX_DELAY);
        reader_.Close();
        if (ext_io_mutex_) xSemaphoreGive(static_cast<SemaphoreHandle_t>(ext_io_mutex_));
#else
        reader_.Close();
#endif
        if (!AllocatePool(need_l2, need_l3, need_comp, need_l2_rows, need_l3_rows)) {
            FreeSlotBuffers();
            return false;
        }
#ifdef ESP_PLATFORM
        if (ext_io_mutex_) xSemaphoreTake(static_cast<SemaphoreHandle_t>(ext_io_mutex_), portMAX_DELAY);
        open_ok = reader_.Open(abs_path, io_unbuffered_.load(std::memory_order_acquire));
        if (ext_io_mutex_) xSemaphoreGive(static_cast<SemaphoreHandle_t>(ext_io_mutex_));
#else
        open_ok = reader_.Open(abs_path, io_unbuffered_.load(std::memory_order_acquire));
#endif
        if (!open_ok) {
            std::snprintf(last_err_, sizeof(last_err_), "%s", reader_.LastError());
            FreeSlotBuffers();
            return false;
        }
    }
    {
        size_t rdr_free = 0U, rdr_lg = 0U;
        Nga1ClipStreamer::QueryPsramHeadroom(rdr_free, rdr_lg);
        alloc_trace_.reader_post_free = static_cast<uint32_t>(rdr_free);
        alloc_trace_.reader_post_largest = static_cast<uint32_t>(rdr_lg);
    }
#ifdef ESP_PLATFORM
    xSemaphoreTake(lock_, portMAX_DELAY);
#else
    std::lock_guard<std::mutex> g(mutex_);
#endif
    active_gen_.store(generation, std::memory_order_release);
    pace_seq_.store(0U, std::memory_order_release);
    next_read_idx_.store(0U, std::memory_order_release);
    desired_elapsed_ms_.store(0U, std::memory_order_release);
    const uint32_t hdr_dur_ms = reader_.Header().duration_ms;
    const uint32_t min_dur_ms = static_cast<uint32_t>(reader_.PairCount()) * 50U;
    clip_duration_ms_ = (hdr_dur_ms > min_dur_ms) ? hdr_dur_ms : min_dur_ms;
    last_acquired_idx_ = SIZE_MAX;
    last_displayed_seq_ = UINT32_MAX;
    last_underrun_seq_ = UINT32_MAX;
    for (auto& s : slots_) {
        s.state = SlotState::kFree;
        s.generation = generation;
        s.l2_len = 0U;
        s.l3_len = 0U;
    }
    last_err_[0] = '\0';
    open_.store(true, std::memory_order_release);
#ifdef ESP_PLATFORM
    xSemaphoreGive(lock_);
#endif
    if (start_worker) {
        WakeWorker();
    }
    return true;
}

void NgaPairedStreamer::CloseClip(uint32_t /*cancelled_generation*/) {
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
#else
    {
        std::lock_guard<std::mutex> g(mutex_);
#endif
        open_.store(false, std::memory_order_release);
        active_gen_.fetch_add(1U, std::memory_order_acq_rel);
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreGive(lock_);
#else
    }
#endif
    WakeWorker();
    WaitWorkerIdle();
#ifdef ESP_PLATFORM
    if (ext_io_mutex_) xSemaphoreTake(static_cast<SemaphoreHandle_t>(ext_io_mutex_), portMAX_DELAY);
    reader_.Close();
    if (ext_io_mutex_) xSemaphoreGive(static_cast<SemaphoreHandle_t>(ext_io_mutex_));
    if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
#else
    reader_.Close();
    std::lock_guard<std::mutex> g(mutex_);
#endif
    for (auto& s : slots_) {
        s.state = SlotState::kFree;
        s.l2_len = 0U;
        s.l3_len = 0U;
    }
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreGive(lock_);
#endif
}

void NgaPairedStreamer::RewindClip(uint32_t generation) {
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
#else
    std::lock_guard<std::mutex> g(mutex_);
#endif
    if (open_.load(std::memory_order_acquire) && active_gen_.load(std::memory_order_acquire) == generation) {
        pace_seq_.store(0U, std::memory_order_release);
        next_read_idx_.store(0U, std::memory_order_release);
        desired_elapsed_ms_.store(0U, std::memory_order_release);
        last_acquired_idx_ = SIZE_MAX;
        last_displayed_seq_ = UINT32_MAX;
        last_underrun_seq_ = UINT32_MAX;
        for (auto& s : slots_) {
            if (s.state == SlotState::kReady) s.state = SlotState::kFree;
        }
    }
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreGive(lock_);
#endif
    WakeWorker();
}

bool NgaPairedStreamer::PrimeFirstPair(uint32_t generation) {
    if (!open_.load(std::memory_order_acquire) || reader_.PairCount() == 0U) return false;
    uint32_t l2_len = 0U, l3_len = 0U, l2_crc = 0U, l3_crc = 0U;
    Nga1ReadTimings rt{};
    if (!reader_.ReadPairRaw(0U, pair_comp_buf_, pair_comp_cap_, l2_len, l3_len, l2_crc, l3_crc, &rt)) {
        return false;
    }
    uint32_t l2_raw = 0U, l3_raw = 0U;
    uint32_t d2 = 0U, d3 = 0U, c2 = 0U, c3 = 0U;
    const auto& e0 = reader_.Entry(0U);
    if (!reader_.DecodeLayer(false, 0U, pair_comp_buf_, l2_len, slots_[0].l2_buf, slots_[0].l2_cap, l2_raw, &d2) ||
        !reader_.VerifyLayerCrcAndMeta(slots_[0].l2_buf, e0.l2_w, e0.l2_h, l2_crc,
                                       (slots_[0].l2_row_cap >= e0.l2_h) ? slots_[0].l2_row_sigs : nullptr,
                                       slots_[0].l2_nz_x1, slots_[0].l2_nz_y1, slots_[0].l2_nz_x2, slots_[0].l2_nz_y2,
                                       slots_[0].l2_nz_valid, &c2)) {
        return false;
    }
    if (reader_.HasL3()) {
        if (!reader_.DecodeLayer(true, 0U, pair_comp_buf_ + l2_len, l3_len, slots_[0].l3_buf, slots_[0].l3_cap, l3_raw, &d3) ||
            !reader_.VerifyLayerCrcAndMeta(slots_[0].l3_buf, e0.l3_w, e0.l3_h, l3_crc,
                                           (slots_[0].l3_row_cap >= e0.l3_h) ? slots_[0].l3_row_sigs : nullptr,
                                           slots_[0].l3_nz_x1, slots_[0].l3_nz_y1, slots_[0].l3_nz_x2, slots_[0].l3_nz_y2,
                                           slots_[0].l3_nz_valid, &c3)) {
            return false;
        }
    }
    rt.dec_us = d2 + d3;
    rt.crc_us = c2 + c3;
    slots_[0].l2_len = l2_raw;
    slots_[0].l3_len = l3_raw;
    slots_[0].pair_idx = 0U;
    slots_[0].timestamp_ms = e0.timestamp_ms;
    slots_[0].display_due_ms = 0U;
    slots_[0].display_seq = 0U;
    slots_[0].ready_us = NowUs();
    slots_[0].generation = generation;
    slots_[0].state = SlotState::kReady;
    stats_.frames_decoded = 1U;
    stats_.bytes_read += static_cast<uint64_t>(l2_len + l3_len);
    pace_seq_.store(1U, std::memory_order_release);
    next_read_idx_.store(1U, std::memory_order_release);
    return true;
}

bool NgaPairedStreamer::EnsureWorkerStarted() {
#ifdef ESP_PLATFORM
    if (task_ != nullptr) {
        return true;
    }
    if (!lock_) {
        lock_ = xSemaphoreCreateMutex();
    }
    if (!lock_) {
        std::snprintf(last_err_, sizeof(last_err_), "%s", "ngp1_lock_oom");
        return false;
    }
    size_t pre_free = 0U, pre_lg = 0U;
    Nga1ClipStreamer::QueryPsramHeadroom(pre_free, pre_lg);
    alloc_trace_.worker_pre_free = static_cast<uint32_t>(pre_free);
    alloc_trace_.worker_pre_largest = static_cast<uint32_t>(pre_lg);
    const bool created_before_slab = (!open_.load(std::memory_order_acquire) && !pool_allocated_ && slot_slab_ == nullptr);

    shutdown_worker_.store(false, std::memory_order_release);
    worker_exited_.store(false, std::memory_order_release);
    auto entry = [](void* arg) {
        auto* self = static_cast<NgaPairedStreamer*>(arg);
        self->WorkerLoop();
        self->worker_exited_.store(true, std::memory_order_release);
        vTaskSuspend(nullptr);
    };
    BaseType_t rc = pdFAIL;
    const UBaseType_t prio = static_cast<UBaseType_t>(worker_prio_.load(std::memory_order_acquire));
#if CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY
    // U2.3.2/U3.4 v4: keep worker stack strictly in PSRAM and pin strictly to Core 1 so NGP1
    // decode/CRC never gets preempted by Core-0 audio_input(p8, 69.8% FD-AEC) or contends with
    // deskbot_music(C0p2) FFT and mn_detect(C0p1) wake-word barge-in.
    stack_in_psram_.store(true, std::memory_order_release);
    rc = xTaskCreatePinnedToCoreWithCaps(entry, "ngp1_stream", 4096, this, prio, &task_, 1,
                                         MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (rc != pdPASS || task_ == nullptr) {
        task_ = nullptr;
        stack_in_psram_.store(false, std::memory_order_release);
        std::snprintf(last_err_, sizeof(last_err_), "%s", "ngp1_worker_psram_oom");
        return false;
    }
#else
    stack_in_psram_.store(false, std::memory_order_release);
    rc = xTaskCreatePinnedToCore(entry, "ngp1_stream", 4096, this, prio, &task_, 1);
    if (rc != pdPASS || task_ == nullptr) {
        task_ = nullptr;
        std::snprintf(last_err_, sizeof(last_err_), "%s", "ngp1_worker_create_fail");
        return false;
    }
#endif
    worker_starts_.fetch_add(1U, std::memory_order_relaxed);
    size_t post_free = 0U, post_lg = 0U;
    Nga1ClipStreamer::QueryPsramHeadroom(post_free, post_lg);
    alloc_trace_.worker_post_free = static_cast<uint32_t>(post_free);
    alloc_trace_.worker_post_largest = static_cast<uint32_t>(post_lg);
    alloc_trace_.worker_stack_in_psram = stack_in_psram_.load(std::memory_order_acquire);
    alloc_trace_.worker_created_before_slab = created_before_slab;
    return true;
#else
    if (worker_.joinable()) {
        return true;
    }
    if (fail_next_worker_create_) {
        fail_next_worker_create_ = false;
        std::snprintf(last_err_, sizeof(last_err_), "%s", "ngp1_worker_create_fail");
        return false;
    }
    size_t pre_free = 0U, pre_lg = 0U;
    Nga1ClipStreamer::QueryPsramHeadroom(pre_free, pre_lg);
    alloc_trace_.worker_pre_free = static_cast<uint32_t>(pre_free);
    alloc_trace_.worker_pre_largest = static_cast<uint32_t>(pre_lg);
    const bool created_before_slab = (!open_.load(std::memory_order_acquire) && !pool_allocated_ && slot_slab_ == nullptr);

    shutdown_worker_.store(false, std::memory_order_release);
    worker_exited_.store(false, std::memory_order_release);
    try {
        worker_ = std::thread([this]() {
            WorkerLoop();
            worker_exited_.store(true, std::memory_order_release);
        });
    } catch (...) {
        std::snprintf(last_err_, sizeof(last_err_), "%s", "ngp1_worker_create_fail");
        return false;
    }
    worker_starts_.fetch_add(1U, std::memory_order_relaxed);
    size_t post_free = 0U, post_lg = 0U;
    Nga1ClipStreamer::QueryPsramHeadroom(post_free, post_lg);
    alloc_trace_.worker_post_free = static_cast<uint32_t>(post_free);
    alloc_trace_.worker_post_largest = static_cast<uint32_t>(post_lg);
    alloc_trace_.worker_stack_in_psram = false;
    alloc_trace_.worker_created_before_slab = created_before_slab;
    return true;
#endif
}

void NgaPairedStreamer::ShutdownWorker() {
    CloseClip(0U);
#ifdef ESP_PLATFORM
    shutdown_worker_.store(true, std::memory_order_release);
    WakeWorker();
    if (task_ != nullptr) {
        TaskHandle_t handle = task_;
        for (int i = 0; i < 1000; ++i) {
            if (worker_exited_.load(std::memory_order_acquire) && eTaskGetState(handle) == eSuspended) break;
            if (!worker_exited_.load(std::memory_order_acquire)) xTaskNotifyGive(handle);
            vTaskDelay(pdMS_TO_TICKS(2));
        }
        task_ = nullptr;
#if CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY
        if (stack_in_psram_.load(std::memory_order_acquire)) vTaskDeleteWithCaps(handle);
        else vTaskDelete(handle);
#else
        vTaskDelete(handle);
#endif
        stack_in_psram_.store(false, std::memory_order_release);
    }
#else
    {
        std::lock_guard<std::mutex> g(mutex_);
        shutdown_worker_.store(true, std::memory_order_release);
    }
    cv_.notify_all();
    if (worker_.joinable()) worker_.join();
#endif
}

void NgaPairedStreamer::WorkerLoop() {
#ifdef ESP_PLATFORM
    {
        uint8_t stack_probe = 0U;
        worker_stack_addr_ = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&stack_probe));
    }
#endif
    while (!shutdown_worker_.load(std::memory_order_acquire)) {
        if (!open_.load(std::memory_order_acquire)) {
#ifdef ESP_PLATFORM
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(20));
#else
            std::unique_lock<std::mutex> lk(mutex_);
            cv_.wait_for(lk, std::chrono::milliseconds(20), [this]() {
                return shutdown_worker_.load(std::memory_order_acquire) || open_.load(std::memory_order_acquire);
            });
#endif
            continue;
        }

        uint32_t gen = 0, cur_seq = 0, cur_due = 0;
        size_t fcount = 0, idx = 0;
        uint8_t fps = Nga1ClipStreamer::kDefaultFpsCap;
        bool cont_loop = false;
        int slot_idx = -1;
        {
#ifdef ESP_PLATFORM
            if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
#else
            std::lock_guard<std::mutex> g(mutex_);
#endif
            if (!shutdown_worker_.load(std::memory_order_acquire) &&
                open_.load(std::memory_order_acquire) &&
                pool_allocated_ && slot_slab_ != nullptr && pair_comp_buf_ != nullptr) {
                gen = active_gen_.load(std::memory_order_acquire);
                fcount = reader_.PairCount();
                fps = std::clamp<uint8_t>(fps_cap_.load(std::memory_order_acquire),
                                          Nga1ClipStreamer::kMinFpsCap, Nga1ClipStreamer::kMaxFpsCap);
                cont_loop = continuous_loop_.load(std::memory_order_acquire);
                const uint32_t desired_ms = desired_elapsed_ms_.load(std::memory_order_acquire);
                cur_seq = pace_seq_.load(std::memory_order_acquire);
                cur_due = PaceDueMs(cur_seq, fps);
                idx = next_read_idx_.load(std::memory_order_acquire);

                if (fcount > 0U && (cont_loop || idx < fcount)) {
                    if (cont_loop) {
                        if (desired_ms >= PaceDueMs(cur_seq + 1U, fps)) {
                            const uint32_t catch_seq = static_cast<uint32_t>(
                                (static_cast<uint64_t>(desired_ms) * static_cast<uint64_t>(fps)) / 1000ULL);
                            if (catch_seq > cur_seq) {
                                stats_.frames_decimated_pre_read += (catch_seq - cur_seq);
                                cur_seq = catch_seq;
                                cur_due = PaceDueMs(cur_seq, fps);
                            }
                        }
                        const uint32_t clip_t = (clip_duration_ms_ > 0U) ? (cur_due % clip_duration_ms_) : 0U;
                        idx = reader_.PairIndexAtTime(clip_t);
                    } else if (desired_ms >= PaceDueMs(cur_seq + 1U, fps)) {
                        const uint32_t catch_seq = static_cast<uint32_t>(
                            (static_cast<uint64_t>(desired_ms) * static_cast<uint64_t>(fps)) / 1000ULL);
                        const uint32_t catch_due = PaceDueMs(catch_seq, fps);
                        const size_t catch_idx = reader_.PairIndexAtTime(catch_due);
                        if (catch_idx > idx) {
                            stats_.frames_decimated_pre_read += static_cast<uint32_t>(catch_idx - idx);
                            idx = catch_idx;
                        }
                        cur_seq = catch_seq;
                        cur_due = catch_due;
                        pace_seq_.store(cur_seq, std::memory_order_release);
                        next_read_idx_.store(idx, std::memory_order_release);
                    }
                    for (size_t i = 0; i < active_ring_slots_; ++i) {
                        if (slots_[i].state == SlotState::kFree &&
                            slots_[i].l2_buf != nullptr &&
                            (!reader_.HasL3() || slots_[i].l3_buf != nullptr)) {
                            slots_[i].state = SlotState::kLoading;
                            slot_idx = static_cast<int>(i);
                            worker_busy_.store(true, std::memory_order_release);
                            break;
                        }
                    }
                }
            }
#ifdef ESP_PLATFORM
            if (lock_) xSemaphoreGive(lock_);
#endif
        }

        if (slot_idx < 0 || idx >= fcount) {
            const uint64_t qw0 = NowUs();
#ifdef ESP_PLATFORM
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(6));
            if (open_.load(std::memory_order_acquire) && idx < fcount) {
                const uint32_t qw_us = static_cast<uint32_t>(NowUs() - qw0);
                if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
                q_wait_sum_us_ += qw_us;
                q_wait_count_++;
                if (qw_us > stats_.q_wait_max_us) stats_.q_wait_max_us = qw_us;
                stats_.q_wait_avg_us = static_cast<uint32_t>(q_wait_sum_us_ / q_wait_count_);
                if (lock_) xSemaphoreGive(lock_);
            }
#else
            std::unique_lock<std::mutex> lk(mutex_);
            cv_.wait_for(lk, std::chrono::milliseconds(5));
            if (open_.load(std::memory_order_acquire) && idx < fcount) {
                const uint32_t qw_us = static_cast<uint32_t>(NowUs() - qw0);
                q_wait_sum_us_ += qw_us;
                q_wait_count_++;
                if (qw_us > stats_.q_wait_max_us) stats_.q_wait_max_us = qw_us;
                stats_.q_wait_avg_us = static_cast<uint32_t>(q_wait_sum_us_ / q_wait_count_);
            }
#endif
            continue;
        }

        Slot& s = slots_[slot_idx];
        const uint64_t t_wait0 = NowUs();
#ifdef ESP_PLATFORM
        const uint32_t cpu_t0 = TaskSelfRuntimeUs();
#endif
        uint32_t l2_len = 0U, l3_len = 0U, l2_crc = 0U, l3_crc = 0U;
        uint32_t mtx_wait_us = 0U, mtx_hold_us = 0U;
        Nga1ReadTimings rt{};
        bool ok = false;
        uint32_t cpu_read_us = 0U, cpu_dec_us = 0U, cpu_crc_us = 0U, cpu_bbox_us = 0U;
#ifdef ESP_PLATFORM
        if (ext_io_mutex_) xSemaphoreTake(static_cast<SemaphoreHandle_t>(ext_io_mutex_), portMAX_DELAY);
        const uint64_t t_hold0 = NowUs();
        const uint32_t cpu_r0 = TaskSelfRuntimeUs();
        mtx_wait_us = static_cast<uint32_t>(t_hold0 - t_wait0);
        ok = reader_.ReadPairRaw(idx, pair_comp_buf_, pair_comp_cap_, l2_len, l3_len, l2_crc, l3_crc, &rt);
        cpu_read_us = TaskSelfRuntimeUs() - cpu_r0;
        mtx_hold_us = static_cast<uint32_t>(NowUs() - t_hold0);
        if (ext_io_mutex_) xSemaphoreGive(static_cast<SemaphoreHandle_t>(ext_io_mutex_));
#else
        const uint64_t t_hold0 = NowUs();
        ok = reader_.ReadPairRaw(idx, pair_comp_buf_, pair_comp_cap_, l2_len, l3_len, l2_crc, l3_crc, &rt);
        mtx_hold_us = static_cast<uint32_t>(NowUs() - t_hold0);
#endif
        uint32_t l2_raw = 0U, l3_raw = 0U, d2 = 0U, d3 = 0U, c2 = 0U, c3 = 0U;
        const bool has_l3 = reader_.HasL3();
        uint16_t nz2_x1 = 0, nz2_y1 = 0, nz2_x2 = 0, nz2_y2 = 0, nz3_x1 = 0, nz3_y1 = 0, nz3_x2 = 0, nz3_y2 = 0;
        bool nz2_v = false, nz3_v = false;
        const auto& ew = reader_.Entry(idx);
        if (ok) {
#ifdef ESP_PLATFORM
            const uint32_t cd0 = TaskSelfRuntimeUs();
#endif
            ok = reader_.DecodeLayer(false, idx, pair_comp_buf_, l2_len, s.l2_buf, s.l2_cap, l2_raw, &d2);
#ifdef ESP_PLATFORM
            cpu_dec_us += TaskSelfRuntimeUs() - cd0;
            const uint32_t cc0 = TaskSelfRuntimeUs();
#endif
            if (ok) {
                ok = reader_.VerifyLayerCrcAndMeta(s.l2_buf, ew.l2_w, ew.l2_h, l2_crc,
                                                   (s.l2_row_cap >= ew.l2_h) ? s.l2_row_sigs : nullptr,
                                                   nz2_x1, nz2_y1, nz2_x2, nz2_y2, nz2_v, &c2);
            }
#ifdef ESP_PLATFORM
            cpu_crc_us += TaskSelfRuntimeUs() - cc0;
#endif
        }
        if (ok && has_l3) {
#ifdef ESP_PLATFORM
            const uint32_t cd1 = TaskSelfRuntimeUs();
#endif
            ok = reader_.DecodeLayer(true, idx, pair_comp_buf_ + l2_len, l3_len, s.l3_buf, s.l3_cap, l3_raw, &d3);
#ifdef ESP_PLATFORM
            cpu_dec_us += TaskSelfRuntimeUs() - cd1;
            const uint32_t cc1 = TaskSelfRuntimeUs();
#endif
            if (ok) {
                ok = reader_.VerifyLayerCrcAndMeta(s.l3_buf, ew.l3_w, ew.l3_h, l3_crc,
                                                   (s.l3_row_cap >= ew.l3_h) ? s.l3_row_sigs : nullptr,
                                                   nz3_x1, nz3_y1, nz3_x2, nz3_y2, nz3_v, &c3);
            }
#ifdef ESP_PLATFORM
            cpu_crc_us += TaskSelfRuntimeUs() - cc1;
#endif
        }
        rt.dec_us = d2 + d3;
        rt.crc_us = c2 + c3;
        // U3.4 v7: bbox scan is fused into the L1-hot row-wise CRC pass above.
        const uint32_t bbox_us = 0U;
        cpu_bbox_us = 0U;
        const uint32_t dt_us = static_cast<uint32_t>(NowUs() - t_wait0);
#ifdef ESP_PLATFORM
        const uint32_t cpu_pair_us = TaskSelfRuntimeUs() - cpu_t0;
#else
        const uint32_t cpu_pair_us = 0U;
#endif
#ifdef ESP_PLATFORM
        if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
#else
        {
            std::lock_guard<std::mutex> g(mutex_);
#endif
            const bool still_valid = (!shutdown_worker_.load(std::memory_order_acquire) &&
                                      open_.load(std::memory_order_acquire) &&
                                      active_gen_.load(std::memory_order_acquire) == gen);
            RecordReadUs(dt_us);
            RecordTimings(rt, mtx_wait_us, mtx_hold_us);
            diag_samples_++;
            bbox_sum_us_ += bbox_us;
            if (bbox_us > bbox_max_us_) bbox_max_us_ = bbox_us;
            pair_wall_sum_us_ += dt_us;
            if (dt_us > pair_wall_max_us_) pair_wall_max_us_ = dt_us;
            pair_cpu_sum_us_ += cpu_pair_us;
            if (cpu_pair_us > pair_cpu_max_us_) pair_cpu_max_us_ = cpu_pair_us;
            read_cpu_sum_us_ += cpu_read_us;
            dec_cpu_sum_us_ += cpu_dec_us;
            crc_cpu_sum_us_ += cpu_crc_us;
            bbox_cpu_sum_us_ += cpu_bbox_us;
            if (ok && still_valid) {
                s.l2_len = l2_raw;
                s.l3_len = l3_raw;
                s.l2_nz_x1 = nz2_x1; s.l2_nz_y1 = nz2_y1; s.l2_nz_x2 = nz2_x2; s.l2_nz_y2 = nz2_y2; s.l2_nz_valid = nz2_v;
                s.l3_nz_x1 = nz3_x1; s.l3_nz_y1 = nz3_y1; s.l3_nz_x2 = nz3_x2; s.l3_nz_y2 = nz3_y2; s.l3_nz_valid = nz3_v;
                s.pair_idx = idx;
                s.timestamp_ms = reader_.Entry(idx).timestamp_ms;
                s.display_due_ms = cur_due;
                s.display_seq = cur_seq;
                s.ready_us = NowUs();
                s.generation = gen;
                s.state = SlotState::kReady;
                stats_.frames_decoded++;
                stats_.bytes_read += static_cast<uint64_t>(l2_len + l3_len);
                const uint32_t next_seq = cur_seq + 1U;
                const uint32_t next_due = PaceDueMs(next_seq, fps);
                pace_seq_.store(next_seq, std::memory_order_release);
                const uint32_t next_t = (cont_loop && clip_duration_ms_ > 0U) ? (next_due % clip_duration_ms_) : next_due;
                const size_t next_idx = (!cont_loop && next_due >= clip_duration_ms_) ? fcount : reader_.PairIndexAtTime(next_t);
                next_read_idx_.store(next_idx, std::memory_order_release);
            } else {
                s.state = SlotState::kFree;
                if (!ok && still_valid) {
                    stats_.io_errors++;
                    std::snprintf(last_err_, sizeof(last_err_), "%s", reader_.LastError());
                    if (cont_loop) {
                        const uint32_t next_seq = cur_seq + 1U;
                        pace_seq_.store(next_seq, std::memory_order_release);
                        next_read_idx_.store(reader_.PairIndexAtTime(PaceDueMs(next_seq, fps) % std::max<uint32_t>(1U, clip_duration_ms_)),
                                             std::memory_order_release);
                    } else {
                        next_read_idx_.store(idx + 1U, std::memory_order_release);
                    }
                }
            }
            worker_busy_.store(false, std::memory_order_release);
#ifdef ESP_PLATFORM
            if (lock_) xSemaphoreGive(lock_);
#else
        }
        idle_cv_.notify_all();
#endif
    }
}

bool NgaPairedStreamer::AcquirePairForTime(uint32_t elapsed_ms, uint32_t generation, PairedFrameView& out, uint32_t& out_dropped) {
    out = PairedFrameView{};
    out_dropped = 0U;
    if (!open_.load(std::memory_order_acquire)) return false;
    desired_elapsed_ms_.store(elapsed_ms, std::memory_order_release);

    int best_slot = -1;
    uint32_t best_seq = 0U;
    bool wake = false;
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
#else
    std::lock_guard<std::mutex> g(mutex_);
#endif
    if (open_.load(std::memory_order_acquire) && active_gen_.load(std::memory_order_acquire) == generation) {
        const bool cont_loop = continuous_loop_.load(std::memory_order_acquire);
        for (size_t i = 0; i < active_ring_slots_; ++i) {
            if (slots_[i].state != SlotState::kReady || slots_[i].generation != generation) continue;
            if (slots_[i].display_due_ms <= elapsed_ms) {
                if (best_slot < 0 || slots_[i].display_seq >= best_seq) {
                    if (best_slot >= 0) {
                        slots_[best_slot].state = SlotState::kFree;
                        stats_.frames_skipped++;
                        out_dropped++;
                        wake = true;
                    }
                    best_slot = static_cast<int>(i);
                    best_seq = slots_[i].display_seq;
                } else {
                    slots_[i].state = SlotState::kFree;
                    stats_.frames_skipped++;
                    out_dropped++;
                    wake = true;
                }
            }
        }
        if (best_slot >= 0) {
            Slot& s = slots_[best_slot];
            const auto& e = reader_.Entry(s.pair_idx);
            s.state = SlotState::kDisplaying;
            out.l2_data = s.l2_buf;
            out.l2_row_sigs = (s.l2_row_cap >= e.l2_h) ? s.l2_row_sigs : nullptr;
            out.l2_len = s.l2_len;
            out.l2_w = e.l2_w;
            out.l2_h = e.l2_h;
            out.l2_nz_x1 = s.l2_nz_x1; out.l2_nz_y1 = s.l2_nz_y1; out.l2_nz_x2 = s.l2_nz_x2; out.l2_nz_y2 = s.l2_nz_y2;
            out.l2_nz_valid = s.l2_nz_valid;
            out.has_l3 = reader_.HasL3();
            if (out.has_l3) {
                out.l3_data = s.l3_buf;
                out.l3_row_sigs = (s.l3_row_cap >= e.l3_h) ? s.l3_row_sigs : nullptr;
                out.l3_len = s.l3_len;
                out.l3_w = e.l3_w;
                out.l3_h = e.l3_h;
                out.l3_nz_x1 = s.l3_nz_x1; out.l3_nz_y1 = s.l3_nz_y1; out.l3_nz_x2 = s.l3_nz_x2; out.l3_nz_y2 = s.l3_nz_y2;
                out.l3_nz_valid = s.l3_nz_valid;
            }
            out.pair_idx = s.pair_idx;
            out.slot_idx = best_slot;
            out.generation = generation;
            out.display_due_ms = s.display_due_ms;
            out.ready_us = s.ready_us;
            stats_.frames_displayed++;
            last_acquired_idx_ = s.pair_idx;
            last_displayed_seq_ = s.display_seq;
        } else {
            const uint8_t fps = std::clamp<uint8_t>(fps_cap_.load(std::memory_order_acquire),
                                                    Nga1ClipStreamer::kMinFpsCap, Nga1ClipStreamer::kMaxFpsCap);
            const uint32_t next_seq = (last_displayed_seq_ == UINT32_MAX) ? 0U : (last_displayed_seq_ + 1U);
            if ((cont_loop || next_read_idx_.load(std::memory_order_acquire) < reader_.PairCount()) &&
                elapsed_ms >= PaceDueMs(next_seq, fps) + 25U) {
                if (next_seq != last_underrun_seq_) {
                    stats_.underruns++;
                    last_underrun_seq_ = next_seq;
                }
                wake = true;
            }
        }
    }
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreGive(lock_);
#endif
    if (wake) WakeWorker();
    return best_slot >= 0;
}

void NgaPairedStreamer::ReleasePair(int slot_idx) {
    if (slot_idx < 0 || static_cast<size_t>(slot_idx) >= active_ring_slots_) return;
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
#else
    std::lock_guard<std::mutex> g(mutex_);
#endif
    if (slots_[slot_idx].state == SlotState::kDisplaying) {
        slots_[slot_idx].state = SlotState::kFree;
    }
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreGive(lock_);
#endif
    WakeWorker();
}

uint32_t NgaPairedStreamer::MsUntilNextDue(uint32_t elapsed_ms) const {
    if (!open_.load(std::memory_order_acquire)) return UINT32_MAX;
    const uint8_t fps = std::clamp<uint8_t>(fps_cap_.load(std::memory_order_acquire),
                                            Nga1ClipStreamer::kMinFpsCap, Nga1ClipStreamer::kMaxFpsCap);
    uint32_t next_seq = 0U;
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
#else
    std::lock_guard<std::mutex> g(mutex_);
#endif
    next_seq = (last_displayed_seq_ == UINT32_MAX) ? 0U : (last_displayed_seq_ + 1U);
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreGive(lock_);
#endif
    const uint32_t due_ms = PaceDueMs(next_seq, fps);
    return (elapsed_ms >= due_ms) ? 0U : (due_ms - elapsed_ms);
}

void NgaPairedStreamer::RecordReadUs(uint32_t us) {
    stats_.last_sd_read_us = us;
    if (us > stats_.sd_read_max_us) stats_.sd_read_max_us = us;
    read_samples_us_[read_sample_head_] = us;
    read_sample_head_ = (read_sample_head_ + 1U) % read_samples_us_.size();
    if (read_sample_count_ < read_samples_us_.size()) read_sample_count_++;
}

void NgaPairedStreamer::RecordTimings(const Nga1ReadTimings& rt, uint32_t mtx_wait_us, uint32_t mtx_hold_us) {
    timing_count_++;
    seek_sum_us_ += rt.seek_us;
    read_sum_us_ += rt.read_us;
    dec_sum_us_ += rt.dec_us;
    crc_sum_us_ += rt.crc_us;
    mtx_wait_sum_us_ += mtx_wait_us;
    mtx_hold_sum_us_ += mtx_hold_us;
    if (rt.seek_us > stats_.seek_max_us) stats_.seek_max_us = rt.seek_us;
    if (rt.read_us > stats_.read_max_us) stats_.read_max_us = rt.read_us;
    if (rt.dec_us > stats_.dec_max_us) stats_.dec_max_us = rt.dec_us;
    if (rt.crc_us > stats_.crc_max_us) stats_.crc_max_us = rt.crc_us;
    if (mtx_wait_us > stats_.mtx_wait_max_us) stats_.mtx_wait_max_us = mtx_wait_us;
    if (mtx_hold_us > stats_.mtx_hold_max_us) stats_.mtx_hold_max_us = mtx_hold_us;
    stats_.seek_avg_us = static_cast<uint32_t>(seek_sum_us_ / timing_count_);
    stats_.read_avg_us = static_cast<uint32_t>(read_sum_us_ / timing_count_);
    stats_.dec_avg_us = static_cast<uint32_t>(dec_sum_us_ / timing_count_);
    stats_.crc_avg_us = static_cast<uint32_t>(crc_sum_us_ / timing_count_);
    stats_.mtx_wait_avg_us = static_cast<uint32_t>(mtx_wait_sum_us_ / timing_count_);
    stats_.mtx_hold_avg_us = static_cast<uint32_t>(mtx_hold_sum_us_ / timing_count_);
}

StreamerPerfStats NgaPairedStreamer::GetStats() const {
    StreamerPerfStats out{};
    std::array<uint32_t, 64> tmp{};
    size_t count = 0;
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
#else
    std::lock_guard<std::mutex> g(mutex_);
#endif
    out = stats_;
    count = read_sample_count_;
    for (size_t i = 0; i < count; ++i) tmp[i] = read_samples_us_[i];
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreGive(lock_);
#endif
    out.fps_cap = fps_cap_.load(std::memory_order_acquire);
    out.worker_prio = worker_prio_.load(std::memory_order_acquire);
    out.worker_starts = worker_starts_.load(std::memory_order_acquire);
    if (count > 0) {
        std::sort(tmp.begin(), tmp.begin() + static_cast<ptrdiff_t>(count));
        out.sd_read_p50_us = tmp[count / 2U];
        out.sd_read_p95_us = tmp[std::min(count - 1U, (count * 95U) / 100U)];
    }
    return out;
}

NgaPairedStreamer::DiagInfo NgaPairedStreamer::GetDiagInfo() const {
    DiagInfo d{};
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
#else
    std::lock_guard<std::mutex> g(mutex_);
#endif
    d.samples = diag_samples_;
    if (diag_samples_ > 0U) {
        d.bbox_avg_us = static_cast<uint32_t>(bbox_sum_us_ / diag_samples_);
        d.pair_wall_avg_us = static_cast<uint32_t>(pair_wall_sum_us_ / diag_samples_);
        d.pair_cpu_avg_us = static_cast<uint32_t>(pair_cpu_sum_us_ / diag_samples_);
        d.read_cpu_avg_us = static_cast<uint32_t>(read_cpu_sum_us_ / diag_samples_);
        d.dec_cpu_avg_us = static_cast<uint32_t>(dec_cpu_sum_us_ / diag_samples_);
        d.crc_cpu_avg_us = static_cast<uint32_t>(crc_cpu_sum_us_ / diag_samples_);
        d.bbox_cpu_avg_us = static_cast<uint32_t>(bbox_cpu_sum_us_ / diag_samples_);
    }
    d.bbox_max_us = bbox_max_us_;
    d.pair_wall_max_us = pair_wall_max_us_;
    d.pair_cpu_max_us = pair_cpu_max_us_;
    d.stack_addr = worker_stack_addr_;
    d.slab_addr = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(slot_slab_));
    d.comp_addr = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(pair_comp_buf_));
    d.l2_0_addr = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(slots_[0].l2_buf));
    d.l2_1_addr = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(slots_[1].l2_buf));
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreGive(lock_);
    d.stack_in_psram = stack_in_psram_.load(std::memory_order_acquire);
#endif
    d.worker_prio = worker_prio_.load(std::memory_order_acquire);
    d.worker_starts = worker_starts_.load(std::memory_order_acquire);
    return d;
}

} // namespace deskbot
