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

uint32_t FpsToStepMs(uint8_t fps) {
    const uint8_t clamped = std::clamp<uint8_t>(fps, Nga1ClipStreamer::kMinFpsCap, Nga1ClipStreamer::kMaxFpsCap);
    // Floor at 50 ms (20 FPS native NGA1 asset cadence).
    return std::max<uint32_t>(50U, (1000U + static_cast<uint32_t>(clamped) / 2U) / static_cast<uint32_t>(clamped));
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
    FreePool();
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
            FreePool();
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

void Nga1ClipStreamer::FreePool() {
    StopWorker();
    for (auto& s : slots_) {
        FreeBulk(s.buf);
        s.buf = nullptr;
        s.cap = 0;
        s.state = SlotState::kFree;
    }
    pool_cap_per_slot_ = 0;
    pool_allocated_ = false;
}

bool Nga1ClipStreamer::OpenClip(const char* abs_path, uint32_t generation, bool start_worker) {
    CloseClip(generation);
    if (!pool_allocated_) {
        if (!AllocatePool(kNga1MaxFrameBytes)) return false;
    }
    if (!reader_.Open(abs_path, io_unbuffered_.load(std::memory_order_acquire))) {
        std::snprintf(last_err_, sizeof(last_err_), "%s", reader_.LastError());
        stats_.io_errors++;
        return false;
    }
    if (reader_.MaxFrameBytes() > pool_cap_per_slot_) {
        reader_.Close();
        std::snprintf(last_err_, sizeof(last_err_), "%s", "frame_exceeds_pool");
        return false;
    }

    active_gen_.store(generation, std::memory_order_release);
    next_read_idx_.store(0U, std::memory_order_release);
    next_read_time_ms_.store(0U, std::memory_order_release);
    desired_elapsed_ms_.store(0U, std::memory_order_release);
    last_acquired_frame_idx_ = SIZE_MAX;
    next_expected_display_ms_ = 0U;
    for (auto& s : slots_) {
        s.state = SlotState::kFree;
        s.generation = generation;
        s.data_len = 0;
        s.frame_idx = 0;
        s.timestamp_ms = 0;
    }
    last_err_[0] = '\0';
    open_.store(true, std::memory_order_release);
    if (start_worker) {
        StartWorker();
    }
    return true;
}

void Nga1ClipStreamer::CloseClip(uint32_t /*cancelled_generation*/) {
    open_.store(false, std::memory_order_release);
    StopWorker();
    reader_.Close();
    for (auto& s : slots_) {
        if (s.state != SlotState::kDisplaying) {
            s.state = SlotState::kFree;
        }
        s.data_len = 0;
        s.generation = 0;
    }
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

void Nga1ClipStreamer::ResetStats() {
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
#else
    std::lock_guard<std::mutex> g(mutex_);
#endif
    stats_ = StreamerPerfStats{};
    stats_.fps_cap = fps_cap_.load(std::memory_order_acquire);
    read_samples_us_.fill(0U);
    read_sample_head_ = 0U;
    read_sample_count_ = 0U;
    seek_sum_us_ = 0U;
    read_sum_us_ = 0U;
    crc_sum_us_ = 0U;
    mtx_wait_sum_us_ = 0U;
    mtx_hold_sum_us_ = 0U;
    timing_count_ = 0U;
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
#ifdef ESP_PLATFORM
    if (ext_io_mutex_) xSemaphoreTake(static_cast<SemaphoreHandle_t>(ext_io_mutex_), portMAX_DELAY);
    const uint64_t t_hold0 = NowUs();
    mtx_wait_us = static_cast<uint32_t>(t_hold0 - t_wait0);
    ok = reader_.ReadFrameRaw(0U, s.buf, s.cap, got, expected_crc, &rt);
    mtx_hold_us = static_cast<uint32_t>(NowUs() - t_hold0);
    if (ext_io_mutex_) xSemaphoreGive(static_cast<SemaphoreHandle_t>(ext_io_mutex_));
#else
    const uint64_t t_hold0 = NowUs();
    ok = reader_.ReadFrameRaw(0U, s.buf, s.cap, got, expected_crc, &rt);
    mtx_hold_us = static_cast<uint32_t>(NowUs() - t_hold0);
#endif
    // CRC32 verification runs strictly OUTSIDE ext_io_mutex_ while slot is owned (kLoading).
    if (ok) {
        ok = reader_.VerifyFrameCrc(s.buf, got, expected_crc, &rt.crc_us);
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
    s.data_len = got;
    s.frame_idx = 0;
    s.timestamp_ms = reader_.Entry(0U).timestamp_ms;
    s.generation = generation;
    s.state = SlotState::kReady;
    stats_.bytes_read += got;
    stats_.frames_decoded++;
    const uint32_t step_ms = FpsToStepMs(fps_cap_.load(std::memory_order_acquire));
    const size_t fcount = reader_.FrameCount();
    if (fcount <= 1U) {
        next_read_idx_.store(fcount, std::memory_order_release);
    } else {
        size_t next_idx = std::max<size_t>(1U, reader_.FrameIndexAtTime(step_ms));
        if (next_idx > 1U) {
            stats_.frames_decimated_pre_read += static_cast<uint32_t>(next_idx - 1U);
        }
        next_read_time_ms_.store(step_ms, std::memory_order_release);
        next_read_idx_.store(next_idx, std::memory_order_release);
    }
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreGive(lock_);
#endif
    return true;
}

void Nga1ClipStreamer::StartWorker() {
    StopWorker();
    stop_worker_.store(false, std::memory_order_release);
#ifdef ESP_PLATFORM
    stack_in_psram_ = false;
    auto entry = [](void* arg) {
        auto* self = static_cast<Nga1ClipStreamer*>(arg);
        const bool psram_stack = self->stack_in_psram_;
        self->WorkerLoop();
        self->task_ = nullptr;
#if CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY
        if (psram_stack) {
            vTaskDeleteWithCaps(nullptr);
        } else {
            vTaskDelete(nullptr);
        }
#else
        (void)psram_stack;
        vTaskDelete(nullptr);
#endif
    };
    BaseType_t rc = pdFAIL;
#if CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY
    rc = xTaskCreatePinnedToCoreWithCaps(
        entry,
        "nga1_stream",
        4096,
        this,
        3, // Strictly below Audio/LVGL priority so voice & eyes never stall
        &task_,
        0,
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (rc == pdPASS && task_ != nullptr) {
        stack_in_psram_ = true;
    }
#endif
    if (rc != pdPASS || task_ == nullptr) {
        xTaskCreatePinnedToCore(entry, "nga1_stream", 4096, this, 3, &task_, 0);
    }
#else
    worker_ = std::thread([this]() { WorkerLoop(); });
#endif
}

void Nga1ClipStreamer::StopWorker() {
    stop_worker_.store(true, std::memory_order_release);
#ifdef ESP_PLATFORM
    for (int i = 0; i < 60 && task_ != nullptr; ++i) {
        vTaskDelay(pdMS_TO_TICKS(5));
    }
#else
    cv_.notify_all();
    if (worker_.joinable()) {
        worker_.join();
    }
#endif
}

void Nga1ClipStreamer::WorkerLoop() {
    while (!stop_worker_.load(std::memory_order_acquire) && open_.load(std::memory_order_acquire)) {
        const uint32_t gen = active_gen_.load(std::memory_order_acquire);
        const size_t fcount = reader_.FrameCount();
        const uint32_t step_ms = FpsToStepMs(fps_cap_.load(std::memory_order_acquire));
        const uint32_t desired_ms = desired_elapsed_ms_.load(std::memory_order_acquire);
        uint32_t cur_target_t = next_read_time_ms_.load(std::memory_order_acquire);
        size_t idx = next_read_idx_.load(std::memory_order_acquire);

        if (idx < fcount && desired_ms > cur_target_t) {
            const size_t desired_idx = reader_.FrameIndexAtTime(desired_ms);
            if (desired_idx > idx) {
#ifdef ESP_PLATFORM
                if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
#else
                std::lock_guard<std::mutex> g(mutex_);
#endif
                stats_.frames_decimated_pre_read += static_cast<uint32_t>(desired_idx - idx);
#ifdef ESP_PLATFORM
                if (lock_) xSemaphoreGive(lock_);
#endif
                idx = desired_idx;
                next_read_idx_.store(idx, std::memory_order_release);
            }
            cur_target_t = desired_ms;
            next_read_time_ms_.store(cur_target_t, std::memory_order_release);
        }

        int slot_idx = -1;
        {
#ifdef ESP_PLATFORM
            if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
#else
            std::lock_guard<std::mutex> g(mutex_);
#endif
            for (size_t i = 0; i < kRingSlots; ++i) {
                if (slots_[i].state == SlotState::kFree) {
                    slots_[i].state = SlotState::kLoading;
                    slot_idx = static_cast<int>(i);
                    break;
                }
            }
#ifdef ESP_PLATFORM
            if (lock_) xSemaphoreGive(lock_);
#endif
        }

        if (slot_idx < 0 || idx >= fcount) {
#ifdef ESP_PLATFORM
            vTaskDelay(pdMS_TO_TICKS(6));
#else
            std::unique_lock<std::mutex> lk(mutex_);
            cv_.wait_for(lk, std::chrono::milliseconds(5));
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
#ifdef ESP_PLATFORM
        if (ext_io_mutex_) xSemaphoreTake(static_cast<SemaphoreHandle_t>(ext_io_mutex_), portMAX_DELAY);
        const uint64_t t_hold0 = NowUs();
        mtx_wait_us = static_cast<uint32_t>(t_hold0 - t_wait0);
        ok = reader_.ReadFrameRaw(idx, s.buf, s.cap, got, expected_crc, &rt);
        mtx_hold_us = static_cast<uint32_t>(NowUs() - t_hold0);
        if (ext_io_mutex_) xSemaphoreGive(static_cast<SemaphoreHandle_t>(ext_io_mutex_));
#else
        const uint64_t t_hold0 = NowUs();
        ok = reader_.ReadFrameRaw(idx, s.buf, s.cap, got, expected_crc, &rt);
        mtx_hold_us = static_cast<uint32_t>(NowUs() - t_hold0);
#endif
        // Verify CRC32 strictly OUTSIDE ext_io_mutex_ while slot remains exclusively owned (kLoading).
        bool crc_ok = false;
        if (ok) {
            crc_ok = reader_.VerifyFrameCrc(s.buf, got, expected_crc, &rt.crc_us);
        }
        const bool all_ok = ok && crc_ok;
        const uint32_t dt_us = static_cast<uint32_t>(NowUs() - t_wait0);

        const bool still_valid = (!stop_worker_.load(std::memory_order_acquire) &&
                                  open_.load(std::memory_order_acquire) &&
                                  active_gen_.load(std::memory_order_acquire) == gen);
#ifdef ESP_PLATFORM
        if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
#else
        std::lock_guard<std::mutex> g(mutex_);
#endif
        RecordReadUs(dt_us);
        RecordFrameTimings(rt, mtx_wait_us, mtx_hold_us);
        if (all_ok && still_valid) {
            s.data_len = got;
            s.frame_idx = idx;
            s.timestamp_ms = reader_.Entry(idx).timestamp_ms;
            s.generation = gen;
            s.state = SlotState::kReady;
            stats_.bytes_read += got;
            stats_.frames_decoded++;
            if (idx + 1U >= fcount) {
                // Clip complete: final reveal frame guaranteed delivered.
                next_read_idx_.store(fcount, std::memory_order_release);
            } else {
                // Advance using target accumulator (not snapped Entry(idx).timestamp_ms)
                // so 12 FPS (83 ms) reliably skips frames on the 50 ms native grid.
                const uint32_t next_t = cur_target_t + step_ms;
                size_t next_idx = reader_.FrameIndexAtTime(next_t);
                if (next_idx <= idx) next_idx = idx + 1U;
                if (next_idx > idx + 1U) {
                    stats_.frames_decimated_pre_read += static_cast<uint32_t>(next_idx - idx - 1U);
                }
                next_read_time_ms_.store(next_t, std::memory_order_release);
                next_read_idx_.store(next_idx, std::memory_order_release);
            }
        } else {
            s.state = SlotState::kFree;
            if (!all_ok && still_valid) {
                stats_.io_errors++;
                std::snprintf(last_err_, sizeof(last_err_), "%s", reader_.LastError());
            }
        }
#ifdef ESP_PLATFORM
        if (lock_) xSemaphoreGive(lock_);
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
    const size_t target_idx = reader_.FrameIndexAtTime(elapsed_ms);

    int best_slot = -1;
    size_t best_idx = 0;
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
#else
    std::lock_guard<std::mutex> g(mutex_);
#endif
    for (size_t i = 0; i < kRingSlots; ++i) {
        if (slots_[i].state != SlotState::kReady || slots_[i].generation != generation) continue;
        if (slots_[i].frame_idx <= target_idx) {
            if (best_slot < 0 || slots_[i].frame_idx > best_idx) {
                if (best_slot >= 0) {
                    // Older ready frame skipped cleanly
                    slots_[best_slot].state = SlotState::kFree;
                    stats_.frames_skipped++;
                    out_dropped++;
                }
                best_slot = static_cast<int>(i);
                best_idx = slots_[i].frame_idx;
            } else {
                slots_[i].state = SlotState::kFree;
                stats_.frames_skipped++;
                out_dropped++;
            }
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
        out.frame_idx = s.frame_idx;
        out.slot_idx = best_slot;
        out.generation = generation;
        stats_.frames_displayed++;
        last_acquired_frame_idx_ = s.frame_idx;
        next_expected_display_ms_ = std::max(elapsed_ms, s.timestamp_ms) + FpsToStepMs(fps_cap_.load(std::memory_order_acquire));
    } else {
        // Do not count normal hold-ticks between decimated frames as underruns.
        const bool initial_miss = (last_acquired_frame_idx_ == SIZE_MAX);
        const bool late_miss = (elapsed_ms >= next_expected_display_ms_) &&
                               (last_acquired_frame_idx_ + 1U < reader_.FrameCount());
        if (initial_miss || late_miss) {
            stats_.underruns++;
        }
    }
#ifdef ESP_PLATFORM
    if (lock_) xSemaphoreGive(lock_);
    // Wake not needed on FreeRTOS poll
#else
    cv_.notify_one();
#endif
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
#else
    cv_.notify_one();
#endif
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
    crc_sum_us_ += rt.crc_us;
    mtx_wait_sum_us_ += mtx_wait_us;
    mtx_hold_sum_us_ += mtx_hold_us;
    if (rt.seek_us > stats_.seek_max_us) stats_.seek_max_us = rt.seek_us;
    if (rt.read_us > stats_.read_max_us) stats_.read_max_us = rt.read_us;
    if (rt.crc_us > stats_.crc_max_us) stats_.crc_max_us = rt.crc_us;
    if (mtx_wait_us > stats_.mtx_wait_max_us) stats_.mtx_wait_max_us = mtx_wait_us;
    if (mtx_hold_us > stats_.mtx_hold_max_us) stats_.mtx_hold_max_us = mtx_hold_us;
    stats_.seek_avg_us = static_cast<uint32_t>(seek_sum_us_ / timing_count_);
    stats_.read_avg_us = static_cast<uint32_t>(read_sum_us_ / timing_count_);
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
    if (count > 0) {
        std::sort(tmp.begin(), tmp.begin() + static_cast<ptrdiff_t>(count));
        out.sd_read_p50_us = tmp[count / 2U];
        out.sd_read_p95_us = tmp[std::min(count - 1U, (count * 95U) / 100U)];
    }
    return out;
}

} // namespace deskbot
