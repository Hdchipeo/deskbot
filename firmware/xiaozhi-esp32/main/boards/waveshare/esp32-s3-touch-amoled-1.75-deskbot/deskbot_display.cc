#include "deskbot_nemo_ui.h"
#include "assets.h"
#include "deskbot_display.h"
#include "settings.h"
#include "deskbot_rig_registry.h"
#include "display/lvgl_display/lvgl_theme.h"

#include <cbin_font.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_lvgl_port.h>
#include <esp_timer.h>
#include <src/misc/cache/lv_cache.h>
#include <sys/stat.h>
#if CONFIG_SPIRAM
#include <esp_psram.h>
#endif

#include <algorithm>
#include <cstring>


namespace deskbot_fw {

namespace {
constexpr const char* kTag = "DeskbotDisplay";
} // namespace

DeskbotLcdDisplay::DeskbotLcdDisplay(esp_lcd_panel_io_handle_t io_handle,
                                     esp_lcd_panel_handle_t panel_handle,
                                     int width,
                                     int height,
                                     int offset_x,
                                     int offset_y,
                                     uint16_t display_deg)
    : LcdDisplay(io_handle, panel_handle, width, height) {
    ESP_LOGI(kTag, "Initialize LVGL with software rotation");
    lv_init();

#if CONFIG_SPIRAM
    size_t psram_size_mb = esp_psram_get_size() / 1024 / 1024;
    if (psram_size_mb >= 8) {
#if CONFIG_LV_USE_BUILTIN_MALLOC
#if CONFIG_USE_CUSTOM_WAKE_WORD
        // MultiNet6 (mn6_en) decompresses ~4.1MB weights into Octal PSRAM; keep LVGL at 2MB (1MB base + 1MB extra)
        const size_t extra_total = 1024 * 1024;
#else
        const size_t extra_total = 2560 * 1024;
#endif
        const size_t chunk_size = LV_MEM_SIZE;
        size_t added = 0;
        while (added < extra_total) {
            size_t this_chunk = extra_total - added;
            if (this_chunk > chunk_size) {
                this_chunk = chunk_size;
            }
            void* pool = heap_caps_malloc(this_chunk, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (pool == nullptr || lv_mem_add_pool(pool, this_chunk) == nullptr) {
                if (pool != nullptr) {
                    heap_caps_free(pool);
                }
                ESP_LOGE(kTag, "Failed to add %uKB LVGL PSRAM pool (added %uKB)",
                         static_cast<unsigned>(this_chunk / 1024), static_cast<unsigned>(added / 1024));
                break;
            }
            added += this_chunk;
        }
        if (added == extra_total) {
            ESP_LOGI(kTag, "Added %uKB LVGL pool in PSRAM (free PSRAM: %uKB)",
                     static_cast<unsigned>(added / 1024),
                     static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
        }
#endif
#if CONFIG_USE_CUSTOM_WAKE_WORD
        lv_image_cache_resize(512 * 1024, true);
#else
        lv_image_cache_resize(2 * 1024 * 1024, true);
#endif
    } else if (psram_size_mb >= 2) {
        lv_image_cache_resize(512 * 1024, true);
    }
#endif

    lvgl_port_cfg_t port_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    port_cfg.task_stack = 9216;   // +2 KB headroom over default 7168 B for LVGL 9.5 GIF LZW & stdio
    // U3.4 v10: Rate-Monotonic Core-1 hierarchy: deskbot_motion(4) > deskbot_sfx(3) = ngp1_stream(3) > taskLVGL(2)
    // combined with nibble-cache CRC (-1.81 ms/frame), row-sig diff skip, phase-locked lv_timer_ready, and immediate ReleasePair.
    port_cfg.task_priority = 2;
    port_cfg.timer_period_ms = 2; // 2 ms LVGL tick precision (with CONFIG_FREERTOS_HZ=1000)
#if CONFIG_SOC_CPU_CORES_NUM > 1
    port_cfg.task_affinity = 1; // Keep LVGL + QSPI flush on Core 1 away from Wi-Fi/TCP on Core 0
#endif
    lvgl_port_init(&port_cfg);

    // One render strip + one software rotation strip. Same DMA budget as
    // two ordinary strips. No additional buffers when the user rotates.
    constexpr uint16_t attempts[] = {
#if CONFIG_BT_ENABLED && CONFIG_BT_NIMBLE_ENABLED
        12, 8, 6,
#else
        32, 24, 10,
#endif
    };
    uint16_t chosen_lines = 0;
    for (const auto lines : attempts) {
        // The port allocates its rotation strip after registering the display.
        // Check that both allocations fit before registration.
        const size_t bytes = width_ * lines * sizeof(uint16_t);
        void* probe = heap_caps_malloc(bytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
        if (!probe) continue;
        const bool fits = heap_caps_get_largest_free_block(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL) >= bytes;
        heap_caps_free(probe);
        if (!fits) continue;
        const lvgl_port_display_cfg_t display_cfg = {
            .io_handle = panel_io_,
            .panel_handle = panel_,
            .control_handle = nullptr,
            .buffer_size = static_cast<uint32_t>(width_) * lines,
            .double_buffer = false,
            .trans_size = 0,
            .hres = static_cast<uint32_t>(width_),
            .vres = static_cast<uint32_t>(height_),
            .monochrome = false,
            .rotation = {},
            .color_format = LV_COLOR_FORMAT_RGB565,
            .flags =
                {
                    .buff_dma = 1,
                    .buff_spiram = 0,
                    .sw_rotate = 1,
                    .swap_bytes = 1,
                    .full_refresh = 0,
                    .direct_mode = 0,
                },
        };
        display_ = lvgl_port_add_disp(&display_cfg);
        if (display_ != nullptr) {
            chosen_lines = lines;
            break;
        }
        ESP_LOGW(kTag, "DMA buffer allocation failed for %u lines, trying fallback",
                 static_cast<unsigned>(lines));
    }

    if (display_ == nullptr) {
        ESP_LOGE(kTag, "Failed to add Deskbot LCD display");
        return;
    }

    lvgl_port_lock(0);
    SetRotationLocked(display_deg);
    if (offset_x != 0 || offset_y != 0) {
        lv_display_set_offset(display_, offset_x, offset_y);
    }
    r12_done_sem_ = xSemaphoreCreateBinaryStatic(&r12_done_sem_buf_);
    if (panel_io_ != nullptr) {
        const esp_lcd_panel_io_callbacks_t io_cbs = {
            .on_color_trans_done = &DeskbotLcdDisplay::PanelIoColorTransDoneCb,
        };
        esp_lcd_panel_io_register_event_callbacks(panel_io_, &io_cbs, this);
    }

    lvgl_port_unlock();
    taskENTER_CRITICAL(&perf_mux_);
    perf_stats_.double_buffered = false;
    perf_stats_.buf_lines = chosen_lines;
    taskEXIT_CRITICAL(&perf_mux_);

    ESP_LOGI(kTag, "Display registered: %dx%d RGB565, %u lines, rotation=%u, FreeDMA=%lu",
             width_, height_, chosen_lines, display_deg,
             static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_DMA)));
}

void DeskbotLcdDisplay::SetRotationLocked(uint16_t display_deg) {
    // LVGL names the logical coordinate transform. Its 270 flush maps
    // (x,y) to (465-y,x), i.e. a clockwise quarter turn on the glass.
    lv_display_rotation_t rot = LV_DISPLAY_ROTATION_0;
    switch (display_deg) {
        case 90: rot = LV_DISPLAY_ROTATION_270; break;
        case 180: rot = LV_DISPLAY_ROTATION_180; break;
        case 270: rot = LV_DISPLAY_ROTATION_90; break;
    }
    lv_display_set_rotation(display_, rot);
}

DeskbotLcdDisplay::~DeskbotLcdDisplay() {
    quick_drawer_.Close();
    wifi_ui_.Close();
    imu_monitor_.Close();
    imu_monitor_open_.store(false, std::memory_order_release);
    FreeUiFonts();
    if (v2_timer_ != nullptr) {
        lv_timer_delete(v2_timer_);
        v2_timer_ = nullptr;
    }
    if (eyes_timer_ != nullptr) {
        lv_timer_delete(eyes_timer_);
        eyes_timer_ = nullptr;
    }
}

void DeskbotLcdDisplay::Co5300RounderEventCb(lv_event_t* e) {
    auto* area = static_cast<lv_area_t*>(lv_event_get_param(e));
    if (area == nullptr) {
        return;
    }
    // CO5300 QSPI hardware requires even start (2M) and odd end (2N+1) coordinates
    area->x1 = (area->x1 >> 1) << 1;
    area->y1 = (area->y1 >> 1) << 1;
    area->x2 = ((area->x2 >> 1) << 1) + 1;
    area->y2 = ((area->y2 >> 1) << 1) + 1;
    if (auto* self = static_cast<DeskbotLcdDisplay*>(lv_event_get_user_data(e)); self != nullptr) {
        const int32_t x1 = std::max<int32_t>(0, area->x1);
        const int32_t y1 = std::max<int32_t>(0, area->y1);
        const int32_t x2 = std::min<int32_t>(self->width_ - 1, area->x2);
        const int32_t y2 = std::min<int32_t>(self->height_ - 1, area->y2);
        if (x1 <= x2 && y1 <= y2) {
            self->win_inv_px_ += static_cast<uint64_t>(x2 - x1 + 1) * static_cast<uint64_t>(y2 - y1 + 1);
        }
    }
}

void DeskbotLcdDisplay::RenderPerfEventCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotLcdDisplay*>(lv_event_get_user_data(e));
    if (self == nullptr) {
        return;
    }
    const lv_event_code_t code = lv_event_get_code(e);
    const int64_t now_us = esp_timer_get_time();

    if (code == LV_EVENT_RENDER_START) {
        self->render_start_us_ = now_us;
        return;
    }
    if (code == LV_EVENT_FLUSH_START) {
        self->win_flushes_++;
        if (self->v2_pending_acq_us_ > 0 && self->v2_pending_flush_start_us_ == 0 &&
            now_us >= self->v2_pending_acq_us_) {
            const int64_t cf_us = now_us - self->v2_pending_acq_us_;
            self->win_v2_cf_us_ += static_cast<uint64_t>(cf_us);
            self->win_v2_cf_cnt_++;
            self->v2_cf_samples_us_[self->v2_cf_head_] = static_cast<uint32_t>(std::min<int64_t>(cf_us, UINT32_MAX));
            self->v2_cf_head_ = static_cast<uint8_t>((self->v2_cf_head_ + 1U) & 63U);
            if (self->v2_cf_cnt_ < 64U) self->v2_cf_cnt_++;
            self->v2_pending_flush_start_us_ = now_us;
        }
        return;
    }
    if (code == LV_EVENT_FLUSH_WAIT_START) {
        self->flush_wait_start_us_ = now_us;
        return;
    }
    if (code == LV_EVENT_FLUSH_WAIT_FINISH) {
        if (self->flush_wait_start_us_ > 0 && now_us >= self->flush_wait_start_us_) {
            const int64_t fw_us = now_us - self->flush_wait_start_us_;
            self->win_flush_wait_us_ += fw_us;
            self->flush_samples_us_[self->flush_sample_head_] = static_cast<uint32_t>(std::min<int64_t>(fw_us, UINT32_MAX));
            self->flush_sample_head_ = static_cast<uint8_t>((self->flush_sample_head_ + 1U) & 63U);
            if (self->flush_sample_count_ < 64U) self->flush_sample_count_++;
        }
        self->flush_wait_start_us_ = 0;
        return;
    }
    if (code == LV_EVENT_RENDER_READY) {
        if (self->perf_win_start_us_ == 0) {
            self->perf_win_start_us_ = now_us;
        }
        if (self->render_start_us_ > 0 && now_us >= self->render_start_us_) {
            const int64_t dt_us = now_us - self->render_start_us_;
            self->win_render_us_ += dt_us;
            if (dt_us > self->win_render_max_us_) {
                self->win_render_max_us_ = dt_us;
            }
            self->render_samples_us_[self->render_sample_head_] = static_cast<uint32_t>(std::min<int64_t>(dt_us, UINT32_MAX));
            self->render_sample_head_ = static_cast<uint8_t>((self->render_sample_head_ + 1U) & 63U);
            if (self->render_sample_count_ < 64U) self->render_sample_count_++;
        }
        self->render_start_us_ = 0;
        self->win_frames_++;
        if (self->v2_pending_acq_us_ > 0) {
            const int64_t dma_us = (self->v2_pending_flush_start_us_ > 0 && now_us >= self->v2_pending_flush_start_us_)
                                       ? (now_us - self->v2_pending_flush_start_us_)
                                       : 0;
            self->win_v2_dma_us_ += static_cast<uint64_t>(dma_us);
            self->win_v2_dma_cnt_++;
            self->v2_dma_samples_us_[self->v2_dma_head_] = static_cast<uint32_t>(std::min<int64_t>(dma_us, UINT32_MAX));
            self->v2_dma_head_ = static_cast<uint8_t>((self->v2_dma_head_ + 1U) & 63U);
            if (self->v2_dma_cnt_ < 64U) self->v2_dma_cnt_++;
            self->v2_pending_acq_us_ = 0;
            self->v2_pending_flush_start_us_ = 0;
        }

        const int64_t win_us = now_us - self->perf_win_start_us_;
        if (win_us >= 2000000LL) {
            auto calc_pct_ms = [](const uint32_t* arr, uint8_t cnt, uint32_t pct) -> float {
                if (cnt == 0U) return 0.0f;
                uint32_t tmp[64];
                for (uint8_t i = 0U; i < cnt; ++i) tmp[i] = arr[i];
                std::sort(tmp, tmp + cnt);
                const uint8_t idx = static_cast<uint8_t>(std::min<uint32_t>(cnt - 1U, (static_cast<uint32_t>(cnt) * pct) / 100U));
                return static_cast<float>(tmp[idx]) * 0.001f;
            };
            const float win_s = static_cast<float>(win_us) * 1e-6f;
            const float fcnt = static_cast<float>(self->win_frames_);
            const float fps = (win_s > 0.0f) ? (fcnt / win_s) : 0.0f;
            const float avg_ms = (self->win_frames_ > 0U)
                                     ? (static_cast<float>(self->win_render_us_) / (fcnt * 1000.0f))
                                     : 0.0f;
            const float p95_ms = calc_pct_ms(self->render_samples_us_, self->render_sample_count_, 95U);
            const float p99_ms = calc_pct_ms(self->render_samples_us_, self->render_sample_count_, 99U);
            const float max_ms = static_cast<float>(self->win_render_max_us_) * 0.001f;
            const float wait_ms = (self->win_frames_ > 0U)
                                      ? (static_cast<float>(self->win_flush_wait_us_) / (fcnt * 1000.0f))
                                      : 0.0f;
            const float wait_p95_ms = calc_pct_ms(self->flush_samples_us_, self->flush_sample_count_, 95U);
            const float flushes_pf = (self->win_frames_ > 0U)
                                         ? (static_cast<float>(self->win_flushes_) / fcnt)
                                         : 0.0f;
            const float tick_ms = (self->win_ticks_ > 0U)
                                      ? (static_cast<float>(self->win_tick_us_) /
                                         (static_cast<float>(self->win_ticks_) * 1000.0f))
                                      : 0.0f;
            const float v2_tick_ms = (self->win_ticks_ > 0U)
                                         ? (static_cast<float>(self->win_v2_tick_us_) /
                                            (static_cast<float>(self->win_ticks_) * 1000.0f))
                                         : 0.0f;
            const float eyes_tick_ms = (self->win_ticks_ > 0U)
                                           ? (static_cast<float>(self->win_eyes_tick_us_) /
                                              (static_cast<float>(self->win_ticks_) * 1000.0f))
                                           : 0.0f;
            const float sdf_avg_ms = (self->win_sdf_calls_ > 0U)
                                         ? (static_cast<float>(self->win_sdf_us_) /
                                            (static_cast<float>(self->win_sdf_calls_) * 1000.0f))
                                         : 0.0f;
            const float sdf_max_ms = static_cast<float>(self->win_sdf_max_us_) * 0.001f;
            const uint32_t sdf_calls_s = (win_s > 0.0f)
                                             ? static_cast<uint32_t>(static_cast<float>(self->win_sdf_calls_) / win_s)
                                             : 0U;
            const float eye_fps = (win_s > 0.0f) ? (static_cast<float>(self->win_eye_ticks_) / win_s) : 0.0f;
            const uint32_t eye_inv_avg = (self->win_eye_inv_cnt_ > 0U)
                                             ? (self->win_eye_inv_px_ / self->win_eye_inv_cnt_)
                                             : 0U;
            const uint32_t inv_px_avg = (self->win_frames_ > 0U)
                                            ? static_cast<uint32_t>(self->win_inv_px_ / self->win_frames_)
                                            : 0U;
            const uint32_t dma_b_avg = inv_px_avg * 2U;
            const uint32_t cf_avg_us = (self->win_v2_cf_cnt_ > 0U)
                                           ? static_cast<uint32_t>(self->win_v2_cf_us_ / self->win_v2_cf_cnt_)
                                           : 0U;
            const uint32_t cf_p95_us = static_cast<uint32_t>(
                calc_pct_ms(self->v2_cf_samples_us_, self->v2_cf_cnt_, 95U) * 1000.0f);
            const uint32_t dma_avg_us = (self->win_v2_dma_cnt_ > 0U)
                                            ? static_cast<uint32_t>(self->win_v2_dma_us_ / self->win_v2_dma_cnt_)
                                            : 0U;
            const uint32_t dma_p95_us = static_cast<uint32_t>(
                calc_pct_ms(self->v2_dma_samples_us_, self->v2_dma_cnt_, 95U) * 1000.0f);

            taskENTER_CRITICAL(&self->perf_mux_);
            self->perf_stats_.fps = fps;
            self->perf_stats_.eye_fps = eye_fps;
            self->perf_stats_.tick_avg_ms = tick_ms;
            self->perf_stats_.v2_tick_avg_ms = v2_tick_ms;
            self->perf_stats_.eyes_tick_avg_ms = eyes_tick_ms;
            self->perf_stats_.sdf_avg_ms = sdf_avg_ms;
            self->perf_stats_.sdf_max_ms = sdf_max_ms;
            self->perf_stats_.sdf_calls_per_s = sdf_calls_s;
            self->perf_stats_.sdf_hits = self->win_sdf_hits_;
            self->perf_stats_.sdf_misses = self->win_sdf_misses_;
            self->perf_stats_.eye_inv_px_avg = eye_inv_avg;
            self->perf_stats_.render_avg_ms = avg_ms;
            self->perf_stats_.render_p95_ms = p95_ms;
            self->perf_stats_.render_p99_ms = p99_ms;
            self->perf_stats_.render_max_ms = max_ms;
            self->perf_stats_.flush_wait_avg_ms = wait_ms;
            self->perf_stats_.flush_wait_p95_ms = wait_p95_ms;
            self->perf_stats_.flushes_per_frame = flushes_pf;
            self->perf_stats_.inv_px_per_frame = inv_px_avg;
            self->perf_stats_.dma_bytes_per_frame = dma_b_avg;
            self->perf_stats_.frames_in_window = self->win_frames_;
            self->perf_stats_.trace_comp_flush_avg_us = cf_avg_us;
            self->perf_stats_.trace_comp_flush_p95_us = cf_p95_us;
            self->perf_stats_.trace_dma_done_avg_us = dma_avg_us;
            self->perf_stats_.trace_dma_done_p95_us = dma_p95_us;
            self->perf_stats_.eye_sdf_deferred = self->win_eye_sdf_deferred_;
            taskEXIT_CRITICAL(&self->perf_mux_);

            if ((now_us - self->last_perf_log_us_) >= 10000000LL && self->win_frames_ > 0U) {
                self->last_perf_log_us_ = now_us;
                ESP_LOGI(kTag,
                         "Perf | FPS=%.1f TAvg=%.1fms(V2=%.2f,Ey=%.2f,Sdf=%.2f/%lu) RAvg=%.1fms RP95=%.1fms Max=%.1fms FWait=%.1fms(P95=%.1f) InvPx=%lu DMAFree=%lu",
                         static_cast<double>(fps),
                         static_cast<double>(tick_ms),
                         static_cast<double>(v2_tick_ms),
                         static_cast<double>(eyes_tick_ms),
                         static_cast<double>(sdf_avg_ms),
                         static_cast<unsigned long>(sdf_calls_s),
                         static_cast<double>(avg_ms),
                         static_cast<double>(p95_ms),
                         static_cast<double>(max_ms),
                         static_cast<double>(wait_ms),
                         static_cast<double>(wait_p95_ms),
                         static_cast<unsigned long>(inv_px_avg),
                         static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_DMA)));
            }

            self->perf_win_start_us_ = now_us;
            self->win_render_us_ = 0;
            self->win_render_max_us_ = 0;
            self->win_flush_wait_us_ = 0;
            self->win_tick_us_ = 0;
            self->win_v2_tick_us_ = 0;
            self->win_eyes_tick_us_ = 0;
            self->win_sdf_calls_ = 0;
            self->win_sdf_us_ = 0;
            self->win_sdf_max_us_ = 0;
            self->win_sdf_hits_ = 0;
            self->win_sdf_misses_ = 0;
            self->win_eye_inv_px_ = 0;
            self->win_eye_inv_cnt_ = 0;
            self->win_eye_ticks_ = 0;
            self->win_inv_px_ = 0;
            self->render_sample_head_ = 0U;
            self->render_sample_count_ = 0U;
            self->flush_sample_head_ = 0U;
            self->flush_sample_count_ = 0U;
            self->win_ticks_ = 0;
            self->win_frames_ = 0;
            self->win_flushes_ = 0;
            self->win_v2_cf_us_ = 0;
            self->win_v2_cf_cnt_ = 0;
            self->win_v2_dma_us_ = 0;
            self->win_v2_dma_cnt_ = 0;
            self->v2_cf_head_ = 0U;
            self->v2_cf_cnt_ = 0U;
            self->v2_dma_head_ = 0U;
            self->v2_dma_cnt_ = 0U;
        }
    }
}

DisplayPerfStats DeskbotLcdDisplay::GetPerfStats() const {
    DisplayPerfStats out{};
    taskENTER_CRITICAL(&perf_mux_);
    out = perf_stats_;
    taskEXIT_CRITICAL(&perf_mux_);
    return out;
}

void DeskbotLcdDisplay::ResetPerfWindowLocked() {
    const uint16_t buf_lines = perf_stats_.buf_lines;
    const bool double_buf = perf_stats_.double_buffered;
    perf_win_start_us_ = 0;
    render_start_us_ = 0;
    flush_wait_start_us_ = 0;
    win_render_us_ = 0;
    win_render_max_us_ = 0;
    win_flush_wait_us_ = 0;
    win_tick_us_ = 0;
    win_v2_tick_us_ = 0;
    win_eyes_tick_us_ = 0;
    win_sdf_calls_ = 0;
    win_sdf_us_ = 0;
    win_sdf_max_us_ = 0;
    win_sdf_hits_ = 0;
    win_sdf_misses_ = 0;
    win_eye_inv_px_ = 0;
    win_eye_inv_cnt_ = 0;
    win_eye_ticks_ = 0;
    win_inv_px_ = 0;
    render_sample_head_ = 0U;
    render_sample_count_ = 0U;
    flush_sample_head_ = 0U;
    flush_sample_count_ = 0U;
    win_ticks_ = 0;
    win_frames_ = 0;
    win_flushes_ = 0;
    v2_pending_acq_us_ = 0;
    v2_pending_flush_start_us_ = 0;
    v2_last_present_ms_ = 0U;
    win_v2_cf_us_ = 0;
    win_v2_cf_cnt_ = 0;
    win_v2_dma_us_ = 0;
    win_v2_dma_cnt_ = 0;
    v2_cf_head_ = 0U;
    v2_cf_cnt_ = 0U;
    v2_dma_head_ = 0U;
    v2_dma_cnt_ = 0U;
    win_eye_sdf_deferred_ = 0U;
    taskENTER_CRITICAL(&perf_mux_);
    perf_stats_ = DisplayPerfStats{};
    perf_stats_.buf_lines = buf_lines;
    perf_stats_.double_buffered = double_buf;
    taskEXIT_CRITICAL(&perf_mux_);
}

std::string DeskbotLcdDisplay::GetGraphicsV2LastError() {
    DisplayLockGuard lock(this);
    const char* err = graphics_v2_.Status().last_error;
    return (err && err[0] != '\0') ? std::string(err) : std::string();
}

void DeskbotLcdDisplay::SetupUI() {
    LcdDisplay::SetupUI();

    DisplayLockGuard lock(this);
    lv_display_add_event_cb(display_, Co5300RounderEventCb, LV_EVENT_INVALIDATE_AREA, this);
    lv_display_add_event_cb(display_, RenderPerfEventCb, LV_EVENT_RENDER_START, this);
    lv_display_add_event_cb(display_, RenderPerfEventCb, LV_EVENT_RENDER_READY, this);
    lv_display_add_event_cb(display_, RenderPerfEventCb, LV_EVENT_FLUSH_START, this);
    lv_display_add_event_cb(display_, RenderPerfEventCb, LV_EVENT_FLUSH_WAIT_START, this);
    lv_display_add_event_cb(display_, RenderPerfEventCb, LV_EVENT_FLUSH_WAIT_FINISH, this);
    // Target 16 ms (~60 Hz) LVGL refresh cadence with partial dirty-rect flushing.
    if (lv_timer_t* refr_timer = lv_display_get_refr_timer(display_); refr_timer != nullptr) {
        lv_timer_set_period(refr_timer, 16);
    }

    // Hide default Xiaozhi static emoji/bars and clear any scrolling status/notification labels
    lv_obj_t* screen = lv_display_get_screen_active(display_);
    if (status_label_ != nullptr) {
        lv_label_set_text(status_label_, "");
    }
    if (notification_label_ != nullptr) {
        lv_label_set_text(notification_label_, "");
    }
    if (container_ != nullptr) {
        lv_obj_add_flag(container_, LV_OBJ_FLAG_HIDDEN);
    }

    eyes_layer_ = lv_obj_create(screen);
    lv_obj_remove_style_all(eyes_layer_);
    lv_obj_clear_flag(eyes_layer_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(eyes_layer_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(eyes_layer_, width_, height_);
    lv_obj_set_pos(eyes_layer_, 0, 0);
    lv_obj_set_style_bg_color(eyes_layer_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(eyes_layer_, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(eyes_layer_, TouchEventCb, LV_EVENT_PRESSED, this);
    lv_obj_add_event_cb(eyes_layer_, TouchEventCb, LV_EVENT_PRESSING, this);
    lv_obj_add_event_cb(eyes_layer_, TouchEventCb, LV_EVENT_RELEASED, this);
    lv_obj_add_event_cb(eyes_layer_, TouchEventCb, LV_EVENT_PRESS_LOST, this);

    deskbot::EyesConfig cfg{};
    cfg.screen_size_px = width_;
    cfg.safe_radius_px = 222;
    cfg.enable_auto_blink = true;
    cfg.enable_idle_saccade = true;
    cfg.enable_neon_glow = false;
    cfg.enable_soft_shadow = false;
    eyes_.Init(eyes_layer_, cfg);
    eyes_.SetBlinkCallback(&DeskbotLcdDisplay::BlinkBridge, this);
    sd_media_.Init(eyes_.GetBackgroundLayer(), eyes_.GetForegroundLayer(), sd_storage_);
    const lv_font_t* fallback_font = nullptr;
    if (auto* lv_theme = static_cast<LvglTheme*>(GetTheme()); lv_theme != nullptr && lv_theme->text_font()) {
        fallback_font = lv_theme->text_font()->font();
    }
    ui_fallback_font_ = fallback_font;
    subtitle_.Init(eyes_layer_, sd_storage_, fallback_font);
    EnsureUiFontsLoaded();
    const lv_font_t* p_title = ui_font_20_ ? ui_font_20_ : fallback_font;
    const lv_font_t* p_body = ui_font_16_ ? ui_font_16_ : fallback_font;
    // Original handwritten greeting, rendered as small static vector strokes.
    boot_greeting_ = lv_obj_create(eyes_layer_);
    lv_obj_remove_style_all(boot_greeting_);
    lv_obj_set_size(boot_greeting_, width_, height_);
    lv_obj_set_style_bg_color(boot_greeting_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(boot_greeting_, LV_OPA_COVER, 0);
    lv_obj_remove_flag(boot_greeting_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(boot_greeting_, LV_OBJ_FLAG_CLICKABLE);
    // Baseline and rounded caps give the lettering a handwritten look.
    static const lv_point_precise_t h[] = {{77,201},{66,220},{59,247},{58,256},{71,226},{86,210},{95,205},{91,231},{89,250},{93,255},{105,245}};
    static const lv_point_precise_t hbar[] = {{57,232},{69,229},{82,227},{97,227}};
    static const lv_point_precise_t i[] = {{105,229},{101,241},{100,250},{105,254},{113,250}};
    static const lv_point_precise_t idot[] = {{109,216},{110,214}};
    static const lv_point_precise_t n[] = {{144,253},{155,224},{164,202},{174,207},{182,229},{191,250},{199,245},{210,212},{217,199}};
    static const lv_point_precise_t e[] = {{214,245},{228,239},{232,232},{228,227},{221,227},{214,234},{210,243},{213,251},{222,254},{237,244}};
    static const lv_point_precise_t m[] = {{237,230},{229,253},{242,234},{250,229},{255,233},{250,251},{263,235},{271,230},{277,234},{273,248},{278,253},{289,245}};
    static const lv_point_precise_t o[] = {{298,229},{290,233},{285,242},{287,250},{296,254},{305,250},{313,241},{312,232},{305,228},{298,229},{311,241},{322,242},{337,233}};
    auto stroke = [this](const lv_point_precise_t* points, size_t count) {
        auto* line = lv_line_create(boot_greeting_);
        lv_line_set_points(line,points,count);
        lv_obj_set_pos(line,36,0);
        lv_obj_set_style_line_color(line,lv_color_hex(0xf4f5f8),0);
        lv_obj_set_style_line_width(line,5,0);
        lv_obj_set_style_line_rounded(line,true,0);
        lv_obj_remove_flag(line,LV_OBJ_FLAG_CLICKABLE);
    };
    stroke(h,std::size(h)); stroke(hbar,std::size(hbar)); stroke(i,std::size(i));
    stroke(idot,std::size(idot)); stroke(n,std::size(n)); stroke(e,std::size(e));
    stroke(m,std::size(m)); stroke(o,std::size(o));
    phone_ui_.Init(
        eyes_layer_, p_title, p_body,
        [this](const char* action) {
            if (phone_media_cb_) {
                phone_media_cb_(action);
            }
        },
        lv_display_get_screen_active(display_),
        [this]() { SyncOverlayActiveLocked(); });
    LoadUiCbinFont("noto_sans_30.bin", lyrics_font_, lyrics_font_buf_);
    phone_ui_.ConfigureLyrics(lyrics_font_, Settings("deskbot_cfg").GetBool("lyrics", false),
                              [this](bool on) { pending_lyrics_.store(on ? 1 : 0); });
    phone_ui_.SetDrawerCallback([this]() {
        if (top_swipe_cb_) top_swipe_cb_();
    });
    // Keep eyes and scenario props at natural center position even when Dynamic Island is active.
    scenarios_.Init(&eyes_, &DeskbotLcdDisplay::ScenarioMotionBridge, this);
    scenarios_.SetServoCallbacks(&DeskbotLcdDisplay::SceneReferenceBridge,&DeskbotLcdDisplay::ScenePoseBridge,this);
    scenarios_.SetAudioCallback(&DeskbotLcdDisplay::ScenarioAudioBridge, this);
    scenarios_.SetAudioAssetCallback(&DeskbotLcdDisplay::ScenarioAudioAssetBridge, this);
    scenarios_.SetVoiceCallback(&DeskbotLcdDisplay::ScenarioVoiceBridge, this);
    scenarios_.SetMediaCallback(&DeskbotLcdDisplay::ScenarioMediaBridge, this);
    scenarios_.SetBgMediaCallback(&DeskbotLcdDisplay::ScenarioBgMediaBridge, this);
    idle_director_.Attach(scenarios_);
    idle_director_.SetIntervalRange(20.0f, 45.0f);

    // Initialize Graphics V2 runtime strictly OFF by default (zero PSRAM ring alloc when OFF).
    const bool gfx_v2_default =
#ifdef DESKBOT_GRAPHICS_V2_DEFAULT_ON
        (DESKBOT_GRAPHICS_V2_DEFAULT_ON != 0);
#else
        false;
#endif
    const bool gfx_v2_en = Settings("deskbot_cfg").GetBool("gfx_v2_en", gfx_v2_default);
    graphics_v2_.Init(&eyes_, "/sdcard/media/v2_pilot",
                      sd_storage_ ? static_cast<void*>(sd_storage_->GetIoMutex()) : nullptr);
    graphics_v2_.SetEnabled(gfx_v2_en, lv_tick_get());

    // Dialogue/status/wake text intentionally disabled on AMOLED (clean procedural eyes & scenarios only)

    // Run procedural eye animation at 16 ms (~60 Hz target) with single dirty-rect scenario rasterizer.
    last_eyes_tick_ms_ = lv_tick_get();
    eyes_timer_ = lv_timer_create(EyesTimerCb, 16, this);
    v2_timer_ = lv_timer_create(V2TimerCb, 4, this);
    ESP_LOGI(kTag, "DeskbotEyes 466x466 procedural AMOLED UI initialized (16 ms eyes / 4 ms V2 pacing / 16 ms refr)");
}

void DeskbotLcdDisplay::V2TimerCb(lv_timer_t* timer) {
    auto* self = static_cast<DeskbotLcdDisplay*>(lv_timer_get_user_data(timer));
    if (self == nullptr || !self->graphics_v2_.IsEnabled()) {
        return;
    }
    const uint32_t now_ms = lv_tick_get();
    const int64_t tv0 = esp_timer_get_time();
    self->graphics_v2_.Tick(now_ms);
    const int64_t tv1 = esp_timer_get_time();
    if (tv1 > tv0) self->win_v2_tick_us_ += (tv1 - tv0);
    self->v2_scene_active_.store(self->graphics_v2_.IsActive(), std::memory_order_release);
    if (self->graphics_v2_.LastUpdatePresentedFrame()) {
        self->v2_last_present_ms_ = now_ms;
        self->v2_pending_acq_us_ = tv1;
        self->v2_pending_flush_start_us_ = 0;
        if (lv_timer_t* refr_timer = lv_display_get_refr_timer(self->display_); refr_timer != nullptr) {
            lv_timer_ready(refr_timer);
        }
    }
}

void DeskbotLcdDisplay::EyesTimerCb(lv_timer_t* timer) {
    auto* self = static_cast<DeskbotLcdDisplay*>(lv_timer_get_user_data(timer));
    if (self != nullptr) {
        const int64_t t0_us = esp_timer_get_time();
        const uint32_t now_ms = lv_tick_get();
        const uint32_t wall_dt_ms = now_ms - self->last_eyes_tick_ms_;
        uint32_t dt_ms = wall_dt_ms;
        self->last_eyes_tick_ms_ = now_ms;
        if (dt_ms < 1U) {
            dt_ms = 1U;
        } else if (dt_ms > 50U) {
            dt_ms = 50U;
        }
        deskbot::MusicFrame mf{};
        bool show_badge = true;
        taskENTER_CRITICAL(&self->music_mux_);
        mf = self->pending_music_frame_;
        show_badge = self->pending_music_show_badge_;
        taskEXIT_CRITICAL(&self->music_mux_);

        const float rms = self->pending_audio_rms_.load(std::memory_order_acquire);
        self->eyes_.SetSceneVoiceActive(self->pending_scene_voice_active_.load());
        self->eyes_.SetAudioRms(rms);
        if (self->imu_grav_valid_.load(std::memory_order_acquire)) {
            self->eyes_.SetImuGravity(self->imu_grav_ax_.load(std::memory_order_relaxed),
                                      self->imu_grav_ay_.load(std::memory_order_relaxed),
                                      self->imu_grav_az_.load(std::memory_order_relaxed),
                                      self->imu_grav_falling_.load(std::memory_order_relaxed));
        }

        // Consume non-blocking IMU visual/emotion/subtitle requests posted by MotionTask
        ImuDisplayReaction imu_req{};
        bool has_imu_req = false;
        taskENTER_CRITICAL(&self->imu_display_mux_);
        if (self->pending_imu_display_valid_) {
            imu_req = self->pending_imu_display_;
            self->pending_imu_display_valid_ = false;
            has_imu_req = true;
        }
        taskEXIT_CRITICAL(&self->imu_display_mux_);
        if (has_imu_req && !self->IsOverlayActive()) {
            if (imu_req.stop_scenario) {
                self->scenarios_.StopScenario(false);
                self->idle_director_.NotifyUserActivity();
            }
            if (imu_req.emotion_name != nullptr) {
                self->scenarios_.OnUserActivity();
                self->idle_director_.NotifyUserActivity();
                self->eyes_.SetEmotion(deskbot::EmotionFromName(imu_req.emotion_name));
            }
            if (imu_req.eye_effect != deskbot::ImuEyeEffect::kNone) {
                self->eyes_.TriggerImuEyeEffect(imu_req.eye_effect, imu_req.eye_effect_ms);
            }
            if (imu_req.subtitle[0] != '\0' && self->subtitle_.GetConfig().enabled != 0U) {
                self->subtitle_.ShowText(imu_req.subtitle, now_ms, imu_req.subtitle_ms);
            }
        }

        // Consume non-blocking gaze lead updates posted by MotionTask
        bool has_gaze_req = false;
        bool gaze_active = false;
        float gaze_x = 0.0f;
        float gaze_y = 0.0f;
        taskENTER_CRITICAL(&self->motion_cmd_mux_);
        if (self->pending_gaze_dirty_) {
            has_gaze_req = true;
            gaze_active = self->pending_gaze_active_;
            gaze_x = self->pending_gaze_x_;
            gaze_y = self->pending_gaze_y_;
            self->pending_gaze_dirty_ = false;
        }
        taskEXIT_CRITICAL(&self->motion_cmd_mux_);
        if (has_gaze_req && !self->scenarios_.IsControllingGaze()) {
            if (gaze_active) {
                self->eyes_.SetGazeTarget(gaze_x, gaze_y, true);
            } else {
                self->eyes_.ClearGazeOverride();
            }
        }

        self->scenarios_.SetAudioRms(rms);
        self->scenarios_.SetMusicFrame(mf, show_badge);
        self->eyes_.SetMusicReactive(mf.external_music_active, mf.bass_pulse, mf.beat_phase,
                                     mf.bands[2], mf.energy);
        // Rev.12.1: pause autonomous legacy idle scenarios while Graphics V2 owns the stage.
        if (self->graphics_v2_.IsActive()) {
            self->idle_director_.NotifyUserActivity();
        } else {
            self->idle_director_.Tick(wall_dt_ms, self->eyes_.GetDeviceState(), self->scenarios_);
        }
        const auto gesture_ev = self->touch_gesture_.Tick(now_ms);
        if (gesture_ev.type != deskbot::TouchGestureType::kNone) {
            self->HandleTouchGestureLocked(gesture_ev);
        }
        self->scenarios_.Tick(dt_ms, self->eyes_.GetDeviceState());
        if (!self->graphics_v2_.IsEnabled()) {
            self->v2_scene_active_.store(false, std::memory_order_release);
        }
        const bool v2_active = self->graphics_v2_.IsActive();
        const uint32_t want_refr = v2_active ? 95U : 16U;
        if (want_refr != self->v2_refr_period_ms_) {
            if (lv_timer_t* refr_timer = lv_display_get_refr_timer(self->display_); refr_timer != nullptr) {
                lv_timer_set_period(refr_timer, want_refr);
            }
            if (self->eyes_timer_ != nullptr) {
                lv_timer_set_period(self->eyes_timer_, v2_active ? 40U : 16U);
            }
            if (self->v2_timer_ != nullptr) {
                lv_timer_set_period(self->v2_timer_, v2_active ? 4U : 16U);
            }
            self->v2_refr_period_ms_ = want_refr;
        }
        const uint32_t eyes_dt_ms = std::clamp<uint32_t>(wall_dt_ms, 1U, 1000U);
        self->eyes_.SetV2SceneActive(v2_active);
        self->eyes_.SetCovered(self->phone_ui_.IsMediaVisible());
        self->eyes_accum_dt_ms_ += eyes_dt_ms;
        // Rev.12.2: defer heavy eye SDF rasterization when a V2 prop deadline or flush is imminent.
        bool defer_sdf = false;
        if (v2_active) {
            const uint32_t ms_to_next = self->graphics_v2_.MsUntilNextFrame(now_ms);
            const bool prop_imminent = (ms_to_next <= 22U);
            const bool prop_flushing = (self->v2_pending_acq_us_ != 0) ||
                                       ((now_ms - self->v2_last_present_ms_) < 12U);
            if ((prop_imminent || prop_flushing) && self->eyes_accum_dt_ms_ < 120U) {
                defer_sdf = true;
                self->win_eye_sdf_deferred_++;
            }
        }
        // Rev.12.1: default v2_eye_fps_cap_ = 60 Hz (tunable 25|30|60) avoids dirty-rect coalescing spikes.
        const uint32_t eye_period_ms = (v2_active && self->v2_eye_fps_cap_ > 0U && self->v2_eye_fps_cap_ < 60U)
                                           ? (1000U / static_cast<uint32_t>(self->v2_eye_fps_cap_))
                                           : 0U;
        if (!defer_sdf && (eye_period_ms == 0U || self->eyes_accum_dt_ms_ >= eye_period_ms)) {
            const uint32_t step_ms = std::clamp<uint32_t>(self->eyes_accum_dt_ms_, 1U, 1000U);
            self->eyes_accum_dt_ms_ = 0U;
            const int64_t te0 = esp_timer_get_time();
            self->eyes_.Tick(step_ms);
            const int64_t te1 = esp_timer_get_time();
            if (te1 > te0) self->win_eyes_tick_us_ += (te1 - te0);
            self->win_eye_ticks_++;
            uint32_t sdf_calls = 0U, sdf_max_us = 0U, sdf_hits = 0U, sdf_misses = 0U;
            uint32_t eye_inv_px = 0U, eye_inv_cnt = 0U;
            uint64_t sdf_total_us = 0U;
            self->eyes_.ConsumeSdfPerf(sdf_calls, sdf_total_us, sdf_max_us,
                                       sdf_hits, sdf_misses, eye_inv_px, eye_inv_cnt);
            self->win_sdf_calls_ += sdf_calls;
            self->win_sdf_us_ += sdf_total_us;
            self->win_sdf_hits_ += sdf_hits;
            self->win_sdf_misses_ += sdf_misses;
            self->win_eye_inv_px_ += eye_inv_px;
            self->win_eye_inv_cnt_ += eye_inv_cnt;
            if (sdf_max_us > self->win_sdf_max_us_) self->win_sdf_max_us_ = sdf_max_us;
        }
        self->sd_media_.Tick(now_ms);
        self->subtitle_.Tick(now_ms, self->eyes_.GetDeviceState());
        self->phone_ui_.SetVoiceMicActive(self->pending_voice_mic_active_.load(std::memory_order_acquire));
        const auto ota = self->pending_ota_ui_.load(std::memory_order_acquire);
        self->phone_ui_.SetOtaProgress(static_cast<OtaUiPhase>(ota >> 8),static_cast<uint8_t>(ota));
        self->phone_ui_.SetActivationCode(self->pending_activation_code_.load(std::memory_order_acquire));
        self->phone_ui_.Tick(now_ms);
        const int64_t dt_tick_us = esp_timer_get_time() - t0_us;
        if (dt_tick_us > 0) {
            self->win_tick_us_ += dt_tick_us;
            self->win_ticks_++;
        }
    }
}

void DeskbotLcdDisplay::SceneReferenceBridge(const deskbot::SceneServoReference& ref,void* user) {
    auto* self=static_cast<DeskbotLcdDisplay*>(user);
    taskENTER_CRITICAL(&self->motion_cmd_mux_);
    self->pending_scene_ref_=ref;self->pending_scene_valid_=true;self->pending_motion_valid_=false;
    taskEXIT_CRITICAL(&self->motion_cmd_mux_);
}
void DeskbotLcdDisplay::ScenePoseBridge(float& pan,float& tilt,float& pan_velocity,float& tilt_velocity,void* user) {
    auto* self=static_cast<DeskbotLcdDisplay*>(user);
    taskENTER_CRITICAL(&self->motion_cmd_mux_);
    pan=self->servo_pose_pan_;tilt=self->servo_pose_tilt_;pan_velocity=self->servo_pose_pan_vel_;tilt_velocity=self->servo_pose_tilt_vel_;
    taskEXIT_CRITICAL(&self->motion_cmd_mux_);
}
void DeskbotLcdDisplay::UpdateServoPose(float pan,float tilt,float pan_velocity,float tilt_velocity) {
    taskENTER_CRITICAL(&motion_cmd_mux_);servo_pose_pan_=pan;servo_pose_tilt_=tilt;servo_pose_pan_vel_=pan_velocity;servo_pose_tilt_vel_=tilt_velocity;taskEXIT_CRITICAL(&motion_cmd_mux_);
}
std::string DeskbotLcdDisplay::ActiveScenarioName() {
    DisplayLockGuard lock(this);
    return scenarios_.GetActiveScenarioName();
}
std::string DeskbotLcdDisplay::ScenarioPlaybackJson() {
    DisplayLockGuard lock(this);
    const auto authored=scenarios_.GetAuthoredDurationMs(),budget=scenarios_.GetPlaybackBudgetMs();
    const auto duration=budget ? std::min(authored,budget) : authored;
    char data[192]{};
    std::snprintf(data,sizeof(data),"{\"ok\":true,\"duration_ms\":%lu,\"authored_duration_ms\":%lu,\"loop\":%s,\"prepare_ms\":%lu}",
        static_cast<unsigned long>(duration),static_cast<unsigned long>(authored),scenarios_.IsLooping()?"true":"false",
        static_cast<unsigned long>(scenarios_.GetServoPrepareMs()));
    return data;
}
bool DeskbotLcdDisplay::ConsumeSceneReference(deskbot::SceneServoReference& ref) {
    taskENTER_CRITICAL(&motion_cmd_mux_);
    const bool valid=pending_scene_valid_;
    if(valid){ref=pending_scene_ref_;pending_scene_valid_=false;}
    taskEXIT_CRITICAL(&motion_cmd_mux_);return valid;
}

void DeskbotLcdDisplay::ScenarioMotionBridge(float pan_deg, float tilt_deg, float duration_ms,
                                             deskbot::EaseType ease, void* user_data) {
    auto* self = static_cast<DeskbotLcdDisplay*>(user_data);
    if (self == nullptr) {
        return;
    }
    taskENTER_CRITICAL(&self->motion_cmd_mux_);
    self->pending_pan_deg_ = pan_deg;
    self->pending_tilt_deg_ = tilt_deg;
    self->pending_duration_ms_ = duration_ms;
    self->pending_ease_ = ease;
    self->pending_motion_valid_ = true;
    taskEXIT_CRITICAL(&self->motion_cmd_mux_);
}

bool DeskbotLcdDisplay::ScenarioVoiceBridge(const deskbot::VoiceCommand& command, void* user) {
    auto* self = static_cast<DeskbotLcdDisplay*>(user);
    return self && self->scenario_voice_cb_ && self->scenario_voice_cb_(command);
}

void DeskbotLcdDisplay::ScenarioAudioBridge(deskbot::SoundCueId cue,
                                            uint8_t volume_pct,
                                            int8_t pitch_semitones,
                                            bool is_idle_scenario,
                                            void* user_data) {
    auto* self = static_cast<DeskbotLcdDisplay*>(user_data);
    if (self != nullptr && self->scenario_audio_cb_) {
        self->scenario_audio_cb_(cue, volume_pct, pitch_semitones, is_idle_scenario);
    }
}

void DeskbotLcdDisplay::ScenarioAudioAssetBridge(deskbot::SoundCueId fallback_cue,
                                                 const char* asset_path,
                                                 uint8_t volume_pct,
                                                 int8_t pitch_semitones,
                                                 bool is_idle_scenario,
                                                 void* user_data) {
    auto* self = static_cast<DeskbotLcdDisplay*>(user_data);
    if (self == nullptr) {
        return;
    }
    if (self->scenario_audio_asset_cb_) {
        self->scenario_audio_asset_cb_(fallback_cue, asset_path, volume_pct, pitch_semitones, is_idle_scenario);
    } else if (self->scenario_audio_cb_) {
        self->scenario_audio_cb_(fallback_cue, volume_pct, pitch_semitones, is_idle_scenario);
    }
}

void DeskbotLcdDisplay::ScenarioMediaBridge(const char* media_asset,
                                            uint8_t placement,
                                            bool active,
                                            void* user_data) {
    auto* self = static_cast<DeskbotLcdDisplay*>(user_data);
    if (self == nullptr) {
        return;
    }
    if (active && media_asset != nullptr && media_asset[0] != '\0') {
        self->sd_media_.Show(MediaLayer::kForeground, media_asset, placement, 0U, LV_OPA_COVER);
    } else {
        self->sd_media_.Hide(MediaLayer::kForeground);
    }
}

void DeskbotLcdDisplay::ScenarioBgMediaBridge(const char* bg_media_asset,
                                              uint8_t opacity,
                                              bool active,
                                              void* user_data) {
    auto* self = static_cast<DeskbotLcdDisplay*>(user_data);
    if (self == nullptr) {
        return;
    }
    if (active && bg_media_asset != nullptr && bg_media_asset[0] != '\0') {
        self->sd_media_.Show(MediaLayer::kBackground, bg_media_asset, 1U, 0U, opacity);
    } else {
        self->sd_media_.Hide(MediaLayer::kBackground);
    }
}

void DeskbotLcdDisplay::BlinkBridge(deskbot::BlinkKind kind, void* user_data) {
    auto* self = static_cast<DeskbotLcdDisplay*>(user_data);
    if (self != nullptr && self->blink_audio_cb_) {
        self->blink_audio_cb_(kind);
    }
}

void DeskbotLcdDisplay::SetTheme(Theme* theme) {
    LcdDisplay::SetTheme(theme);
    {
        DisplayLockGuard lock(this);
        if (auto* lv_theme = static_cast<LvglTheme*>(theme); lv_theme != nullptr && lv_theme->text_font()) {
            ui_fallback_font_ = lv_theme->text_font()->font();
            subtitle_.SetFallbackFont(ui_fallback_font_);
        }
    }
    if (assets_applied_cb_) {
        assets_applied_cb_();
    }
}

void DeskbotLcdDisplay::TouchEventCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotLcdDisplay*>(lv_event_get_user_data(e));
    if (self == nullptr) {
        return;
    }
    const lv_event_code_t code = lv_event_get_code(e);
    lv_indev_t* indev = lv_indev_active();
    lv_point_t pt{self->width_ / 2, self->height_ / 2};
    if (indev != nullptr) {
        lv_indev_get_point(indev, &pt);
    }

    if (self->quick_drawer_.IsOpen() || self->wifi_ui_.IsOpen() ||
        self->imu_monitor_.IsOpen() || self->phone_ui_.IsPairingVisible() ||
        self->phone_ui_.IsAlertDetailVisible() || self->phone_ui_.IsMediaVisible()) {
        self->top_swipe_armed_ = false;
        self->touch_gesture_.Reset();
        return;
    }

    if (code == LV_EVENT_PRESSED) {
        if (pt.y <= 64 && self->top_swipe_cb_) {
            self->top_swipe_armed_ = true;
            self->top_swipe_start_x_ = pt.x;
            self->top_swipe_start_y_ = pt.y;
        } else {
            self->top_swipe_armed_ = false;
        }
        self->touch_wake_requested_.store(true, std::memory_order_release);
    } else if (code == LV_EVENT_PRESSING) {
        if (self->top_swipe_armed_) {
            const int32_t dy = pt.y - self->top_swipe_start_y_;
            if (nemo_ui::Vertical(pt.x - self->top_swipe_start_x_, dy, 64)) {
                self->top_swipe_armed_ = false;
                self->touch_gesture_.Reset();
                if (self->top_swipe_cb_) {
                    self->top_swipe_cb_();
                }
                return;
            }
            if (nemo_ui::Vertical(pt.x - self->top_swipe_start_x_, dy, 14)) {
                return;
            }
        }
    } else if (code == LV_EVENT_RELEASED) {
        if (self->top_swipe_armed_) {
            const int32_t dy = pt.y - self->top_swipe_start_y_;
            self->top_swipe_armed_ = false;
            if (nemo_ui::Vertical(pt.x - self->top_swipe_start_x_, dy, 48) && self->top_swipe_cb_) {
                self->touch_gesture_.Reset();
                self->top_swipe_cb_();
                return;
            }
        }
    } else if (code == LV_EVENT_PRESS_LOST) {
        self->top_swipe_armed_ = false;
        self->touch_gesture_.Reset();
        return;
    }

    const bool pressed = (code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING);
    // Already inside LVGL lock: update eyes micro-reaction directly & classify high-level gesture
    self->scenarios_.OnUserActivity();
    self->idle_director_.NotifyUserActivity();
    if (pressed && !self->scenarios_.IsActive() && self->sd_media_.IsVisible(MediaLayer::kForeground)) {
        self->sd_media_.Hide(MediaLayer::kForeground);
    }
    self->eyes_.OnTouch(pt.x, pt.y, pressed);
    if (!self->touch_gesture_cb_ && self->touch_audio_cb_) {
        self->touch_audio_cb_(pt.x, pt.y, pressed, self->width_);
    }
    if (pressed) {
        self->touch_wake_requested_.store(true, std::memory_order_release);
    }

    const auto ev = self->touch_gesture_.OnTouch(pt.x, pt.y, pressed, lv_tick_get());
    if (ev.type != deskbot::TouchGestureType::kNone) {
        self->HandleTouchGestureLocked(ev);
    }
}

void DeskbotLcdDisplay::CycleEyeThemeLocked() {
    const auto cur = eyes_.GetEyeTheme();
    const size_t total = deskbot::GetBuiltinEyeThemeCount();
    size_t cur_idx = 0U;
    for (size_t i = 0U; i < total; ++i) {
        if (std::strcmp(deskbot::GetBuiltinEyeThemeByIndex(i).name, cur.name) == 0) {
            cur_idx = i;
            break;
        }
    }
    auto next_theme = deskbot::GetBuiltinEyeThemeByIndex((cur_idx + 1U) % total);
    next_theme.blink_sound = cur.blink_sound;
    next_theme.blink_vol_pct = cur.blink_vol_pct;
    eyes_.ApplyEyeTheme(next_theme);
    CacheEyeThemeName(next_theme.name);
    eyes_.TriggerBlink(deskbot::BlinkKind::kNormal);
    if (eye_theme_changed_cb_) {
        eye_theme_changed_cb_(next_theme);
    }
}

void DeskbotLcdDisplay::HandleTouchGestureLocked(const deskbot::TouchGestureEvent& ev) {
    const auto st = eyes_.GetDeviceState();
    const bool calm_state = (st == deskbot::DeviceUiState::kIdle || st == deskbot::DeviceUiState::kSleepy);
    const bool jukebox_playing = jukebox_active_query_ ? jukebox_active_query_() : false;

    switch (ev.type) {
        case deskbot::TouchGestureType::kSingleTap:
            if (calm_state) {
                if (ev.tap_combo >= 4U) {
                    eyes_.SetEmotion((ev.tap_combo % 2U == 0U) ? deskbot::EmotionId::kAngry
                                                               : deskbot::EmotionId::kConfused);
                } else if (ev.zone == deskbot::TouchZone::kEyeLeft) {
                    eyes_.TriggerBlink(deskbot::BlinkKind::kWinkLeft);
                    eyes_.SetEmotion(deskbot::EmotionId::kSurprised);
                } else if (ev.zone == deskbot::TouchZone::kEyeRight) {
                    eyes_.TriggerBlink(deskbot::BlinkKind::kWinkRight);
                    eyes_.SetEmotion(deskbot::EmotionId::kSurprised);
                } else {
                    eyes_.SetEmotion(deskbot::EmotionId::kHappy);
                }
            }
            break;

        case deskbot::TouchGestureType::kDoubleTap:
            if (st == deskbot::DeviceUiState::kIdle || st == deskbot::DeviceUiState::kSleepy) {
                eyes_.TriggerBlink(deskbot::BlinkKind::kNormal);
            }
            break;

        case deskbot::TouchGestureType::kSwipeLeft:
            if (st == deskbot::DeviceUiState::kIdle) {
                eyes_.SetGazeTarget(-0.9f, 0.0f, true);
                eyes_.TriggerBlink(deskbot::BlinkKind::kNormal);
                if (!jukebox_playing) {
                    idle_director_.TriggerNext(scenarios_);
                }
            }
            break;

        case deskbot::TouchGestureType::kSwipeRight:
            if (st == deskbot::DeviceUiState::kIdle) {
                eyes_.SetGazeTarget(0.9f, 0.0f, true);
                eyes_.TriggerBlink(deskbot::BlinkKind::kNormal);
                if (!jukebox_playing) {
                    if (scenarios_.IsActive()) {
                        scenarios_.StopScenario(true);
                        eyes_.SetEmotion(deskbot::EmotionId::kNeutral);
                    } else {
                        CycleEyeThemeLocked();
                    }
                }
            }
            break;

        case deskbot::TouchGestureType::kPettingStart:
        case deskbot::TouchGestureType::kPettingMove:
            if (calm_state) {
                eyes_.SetEmotion(deskbot::EmotionId::kLoving);
            }
            break;

        default:
            break;
    }

    if (touch_gesture_cb_) {
        touch_gesture_cb_(ev);
    }
}

bool DeskbotLcdDisplay::StopActiveScenarioOrMedia() {
    DisplayLockGuard lock(this);
    const bool v2_active = graphics_v2_.IsActive();
    if (v2_active) {
        graphics_v2_.Stop(lv_tick_get(), "stop");
    }
    const bool was_active = v2_active || scenarios_.IsActive() || sd_media_.IsVisible(MediaLayer::kForeground);
    if (was_active) {
        scenarios_.StopScenario(true);
        sd_media_.HideAll();
        idle_director_.NotifyUserActivity();
        eyes_.SetEmotion(deskbot::EmotionId::kNeutral);
    }
    return was_active;
}

bool DeskbotLcdDisplay::SetEmotion(const char* emotion) {
    const auto emo_id = deskbot::EmotionFromName(emotion);
    {
        DisplayLockGuard lock(this);
        scenarios_.OnUserActivity();
        idle_director_.NotifyUserActivity();
        eyes_.SetEmotion(emo_id);
    }
    if (emotion_cb_) {
        emotion_cb_(emo_id);
    }
    return true;
}

void DeskbotLcdDisplay::SetEmotionVisualOnly(const char* emotion) {
    if (emotion == nullptr) {
        return;
    }
    const auto emo_id = deskbot::EmotionFromName(emotion);
    DisplayLockGuard lock(this);
    scenarios_.OnUserActivity();
    idle_director_.NotifyUserActivity();
    eyes_.SetEmotion(emo_id);
}

deskbot::EmotionId DeskbotLcdDisplay::TriggerWakeExpression() {
    DisplayLockGuard lock(this);
    scenarios_.OnUserActivity();
    idle_director_.NotifyUserActivity();
    return eyes_.TriggerWakeExpression();
}

static bool IsToolSubtitle(const char* text) {
    if (!text) return false;
    const char* first = text + std::strspn(text, " \r\n\t");
    return *first == '%' || std::strstr(first, "nemo_memory_") ||
           std::strstr(first, "self.deskbot.") || std::strstr(first, "tool_calls");
}

void DeskbotLcdDisplay::SetChatMessage(const char* role, const char* content) {
    if (role != nullptr && content != nullptr && content[0] != '\0' &&
        !IsToolSubtitle(content) && transcript_cb_ &&
        (std::strcmp(role, "user") == 0 || std::strcmp(role, "assistant") == 0)) {
        transcript_cb_(role, content);
    }
    // Only display Deskbot ("assistant") subtitles; strictly ignore "user" and "system".
    if (role == nullptr || std::strcmp(role, "assistant") != 0) {
        return;
    }
    if (IsToolSubtitle(content)) return;
    bool need_translate = false;
    uint32_t req_id = 0U;
    std::string text_copy;
    {
        DisplayLockGuard lock(this);
        const auto& cfg = subtitle_.GetConfig();
        if (cfg.enabled == 0U) {
            subtitle_.Hide();
            return;
        }
        if (content == nullptr || content[0] == '\0') {
            subtitle_.MarkSpeechEnded(lv_tick_get());
            return;
        }
        req_id = subtitle_req_id_.fetch_add(1U, std::memory_order_acq_rel) + 1U;
        const bool should_translate =
            (cfg.translate_to_vi != 0U && translate_req_cb_ &&
             !DeskbotSubtitleOverlay::IsLikelyVietnameseUtf8(content));
        if (should_translate) {
            subtitle_.Hide();
            need_translate = true;
            text_copy = content;
        } else {
            subtitle_.ShowText(content, lv_tick_get());
        }
    }
    if (need_translate) {
        translate_req_cb_(req_id, text_copy);
    }
}

bool DeskbotLcdDisplay::ApplySubtitleConfig(const SubtitleConfigNvs& cfg, bool persist_nvs) {
    DisplayLockGuard lock(this);
    return subtitle_.ApplyConfig(cfg, persist_nvs);
}

bool DeskbotLcdDisplay::ResetSubtitleConfig(bool persist_nvs) {
    DisplayLockGuard lock(this);
    return subtitle_.ResetConfig(persist_nvs);
}

SubtitleConfigNvs DeskbotLcdDisplay::GetSubtitleConfig() {
    DisplayLockGuard lock(this);
    return subtitle_.GetConfig();
}

void DeskbotLcdDisplay::SetSubtitleEnabledLocked(bool enabled) {
    auto cfg = subtitle_.GetConfig();
    cfg.enabled = enabled ? 1U : 0U;
    subtitle_.ApplyConfig(cfg, false);
}

std::string DeskbotLcdDisplay::BuildSubtitleConfigJson(const std::string& sd_fonts_json) {
    DisplayLockGuard lock(this);
    return subtitle_.BuildConfigJson(sd_fonts_json);
}

void DeskbotLcdDisplay::PreviewSubtitle(const char* text, uint32_t duration_ms) {
    DisplayLockGuard lock(this);
    const char* sample = (text != nullptr && text[0] != '\0')
                             ? text
                             : "Xin chào! Mình là Deskbot Nemo.";
    if (subtitle_.GetConfig().enabled == 0U) {
        subtitle_.Hide();
        return;
    }
    subtitle_.ShowText(sample, lv_tick_get(), duration_ms);
}

void DeskbotLcdDisplay::ApplyTranslatedSubtitle(uint32_t req_id, const std::string& translated) {
    if (translated.empty() || IsToolSubtitle(translated.c_str()) || req_id != subtitle_req_id_.load(std::memory_order_acquire)) {
        return;
    }
    DisplayLockGuard lock(this);
    if (req_id != subtitle_req_id_.load(std::memory_order_acquire)) {
        return;
    }
    if (subtitle_.GetConfig().enabled != 0U) {
        subtitle_.ShowText(translated.c_str(), lv_tick_get());
    }
}

void DeskbotLcdDisplay::SetActivationCode(const char* code) {
    // Store the six decimal digits plus one, reserving zero for the hidden state.
    uint32_t value = 0;
    if (code != nullptr && std::strlen(code) == 6) {
        for (size_t i = 0; i < 6; ++i) {
            if (code[i] < '0' || code[i] > '9') {
                pending_activation_code_.store(0, std::memory_order_release);
                return;
            }
            value = value * 10U + static_cast<uint32_t>(code[i] - '0');
        }
        ++value;
    }
    pending_activation_code_.store(value, std::memory_order_release);
}

void DeskbotLcdDisplay::SetStatus(const char* /*status*/) {
    // Status banner text disabled per user request
}

void DeskbotLcdDisplay::FinishBootGreeting() {
    DisplayLockGuard lock(this);
    if (boot_greeting_) {
        lv_obj_delete(boot_greeting_);
        boot_greeting_ = nullptr;
    }
}

void DeskbotLcdDisplay::ShowSystemNotice(const char* title, const char* body, int duration_ms) {
    if (!body || !*body) return;
    DisplayLockGuard lock(this);
    deskbot_fw::PhoneNotificationMsg msg{};
    std::snprintf(msg.sender,sizeof(msg.sender),"%s",title);
    std::snprintf(msg.body,sizeof(msg.body),"%s",body);
    msg.duration_ms = std::clamp(duration_ms,1800,5000);
    msg.chime = false;
    phone_ui_.EnqueueNotification(msg);
}

void DeskbotLcdDisplay::ShowNotification(const char* notification, int duration_ms) {
    ShowSystemNotice("Hệ thống",notification,duration_ms);
}

void DeskbotLcdDisplay::ShowNotification(const std::string& notification, int duration_ms) {
    ShowNotification(notification.c_str(),duration_ms);
}

void DeskbotLcdDisplay::UpdateStatusBar(bool /*update_all*/) {
    // Top bar clock/status updates disabled to avoid hidden widget invalidations on AMOLED
}

void DeskbotLcdDisplay::SetDeviceUiState(deskbot::DeviceUiState state) {
    DisplayLockGuard lock(this);
    if (state != deskbot::DeviceUiState::kIdle) {
        idle_director_.NotifyUserActivity();
        if (graphics_v2_.IsActive()) {
            const auto ev = (state == deskbot::DeviceUiState::kListening) ? deskbot::V2EventType::kListening
                          : (state == deskbot::DeviceUiState::kSpeaking)  ? deskbot::V2EventType::kSpeaking
                          : (state == deskbot::DeviceUiState::kThinking)  ? deskbot::V2EventType::kThinking
                          : (state == deskbot::DeviceUiState::kSleepy)    ? deskbot::V2EventType::kSleep
                                                                          : deskbot::V2EventType::kError;
            graphics_v2_.EnqueueEvent(ev, deskbot::V2SceneId::kNone, lv_tick_get());
        }
    }
    if (state == deskbot::DeviceUiState::kListening && !scenarios_.IsActive() &&
        sd_media_.IsVisible(MediaLayer::kForeground)) {
        sd_media_.Hide(MediaLayer::kForeground);
    }
    eyes_.SetDeviceState(state);
}

void DeskbotLcdDisplay::SetGazeLead(float gaze_x, float gaze_y, bool active) {
    // Lock-free handoff so the 50 Hz MotionTask never blocks on the LVGL display mutex.
    taskENTER_CRITICAL(&motion_cmd_mux_);
    pending_gaze_x_ = gaze_x;
    pending_gaze_y_ = gaze_y;
    pending_gaze_active_ = active;
    pending_gaze_dirty_ = true;
    taskEXIT_CRITICAL(&motion_cmd_mux_);
}

void DeskbotLcdDisplay::PostImuReactionDisplay(const ImuDisplayReaction& req) {
    taskENTER_CRITICAL(&imu_display_mux_);
    pending_imu_display_ = req;
    pending_imu_display_valid_ = true;
    taskEXIT_CRITICAL(&imu_display_mux_);
}

void DeskbotLcdDisplay::SetAudioRms(float rms) {
    // Lock-free handoff so the 24 kHz audio task never blocks on the LVGL display lock.
    pending_audio_rms_.store(rms, std::memory_order_release);
}

void DeskbotLcdDisplay::SetImuGravity(float ax_g, float ay_g, float az_g, bool falling) {
    imu_grav_ax_.store(ax_g, std::memory_order_relaxed);
    imu_grav_ay_.store(ay_g, std::memory_order_relaxed);
    imu_grav_az_.store(az_g, std::memory_order_relaxed);
    imu_grav_falling_.store(falling, std::memory_order_relaxed);
    imu_grav_valid_.store(true, std::memory_order_release);
}

void DeskbotLcdDisplay::TriggerImuEyeEffect(deskbot::ImuEyeEffect fx, uint32_t duration_ms) {
    DisplayLockGuard lock(this);
    eyes_.TriggerImuEyeEffect(fx, duration_ms);
}

void DeskbotLcdDisplay::SetMusicFrame(const deskbot::MusicFrame& frame, bool show_bpm_badge) {
    taskENTER_CRITICAL(&music_mux_);
    pending_music_frame_ = frame;
    pending_music_show_badge_ = show_bpm_badge;
    taskEXIT_CRITICAL(&music_mux_);
}

void DeskbotLcdDisplay::OnTouchInput(int32_t x, int32_t y, bool pressed) {
    {
        DisplayLockGuard lock(this);
        if (pressed && graphics_v2_.IsActive()) {
            graphics_v2_.EnqueueEvent(deskbot::V2EventType::kTouch, deskbot::V2SceneId::kNone, lv_tick_get());
        }
        scenarios_.OnUserActivity();
        idle_director_.NotifyUserActivity();
        eyes_.OnTouch(x, y, pressed);
    }
    if (touch_audio_cb_) {
        touch_audio_cb_(x, y, pressed, width_);
    }
}

void DeskbotLcdDisplay::TriggerBlink(deskbot::BlinkKind kind) {
    DisplayLockGuard lock(this);
    eyes_.TriggerBlink(kind);
}

void DeskbotLcdDisplay::CacheEyeThemeName(const char* name) {
    const char* safe_name = (name != nullptr && name[0] != '\0') ? name : "emo_classic";
    char tmp[sizeof(cached_eye_theme_name_)]{};
    std::snprintf(tmp, sizeof(tmp), "%s", safe_name);
    taskENTER_CRITICAL(&perf_mux_);
    std::memcpy(cached_eye_theme_name_, tmp, sizeof(cached_eye_theme_name_));
    taskEXIT_CRITICAL(&perf_mux_);
}

std::string DeskbotLcdDisplay::GetEyeThemeName() const {
    char out[sizeof(cached_eye_theme_name_)]{};
    taskENTER_CRITICAL(&perf_mux_);
    std::memcpy(out, cached_eye_theme_name_, sizeof(out));
    taskEXIT_CRITICAL(&perf_mux_);
    out[sizeof(out) - 1] = '\0';
    return std::string(out);
}

void DeskbotLcdDisplay::ApplyEyeTheme(const deskbot::EyeThemeDef& theme) {
    DisplayLockGuard lock(this);
    eyes_.ApplyEyeTheme(theme);
    CacheEyeThemeName(theme.name);
}

deskbot::EyeThemeDef DeskbotLcdDisplay::GetEyeTheme() {
    DisplayLockGuard lock(this);
    return eyes_.GetEyeTheme();
}

bool DeskbotLcdDisplay::PlayEyeMotion(const char* name) {
    DisplayLockGuard lock(this);
    if (scenarios_.IsActive() || scenarios_.IsExternalMusicMode() || sd_media_.IsVisible(MediaLayer::kForeground)) {
        return false;
    }
    if (!eyes_.PlayEyeMotion(name)) return false;
    idle_director_.NotifyUserActivity();
    return true;
}

bool DeskbotLcdDisplay::PlayScenario(const char* name, uint32_t duration_ms) {
    DisplayLockGuard lock(this);
    if (graphics_v2_.IsActive()) {
        graphics_v2_.EnqueueEvent(deskbot::V2EventType::kLegacyScenario, deskbot::V2SceneId::kNone, lv_tick_get());
    }
    idle_director_.NotifyUserActivity();
    const auto id = deskbot::ScenarioFromName(name);
    if (id != deskbot::ScenarioId::kNone)
        return scenarios_.PlayScenario(id, duration_ms, 25);
    if (!deskbot::LoadLibraryScenario(name, library_load_tmp_))
        return false;
    return scenarios_.PlayCustomScenario(library_load_tmp_, 25, duration_ms);
}

bool DeskbotLcdDisplay::PlayCustomScenario(const deskbot::ScenarioDef& def,
                                           uint32_t duration_ms,
                                           uint8_t priority) {
    DisplayLockGuard lock(this);
    if (graphics_v2_.IsActive()) {
        graphics_v2_.EnqueueEvent(deskbot::V2EventType::kLegacyScenario, deskbot::V2SceneId::kNone, lv_tick_get());
    }
    idle_director_.NotifyUserActivity();
    return scenarios_.PlayCustomScenario(def, priority, duration_ms);
}

void DeskbotLcdDisplay::SetGraphicsV2Enabled(bool enabled, bool persist) {
    DisplayLockGuard lock(this);
    graphics_v2_.SetEnabled(enabled, lv_tick_get());
    v2_scene_active_.store(graphics_v2_.IsActive(), std::memory_order_release);
    if (persist) {
        Settings cfg("deskbot_cfg", true);
        cfg.SetBool("gfx_v2_en", enabled);
    }
}

bool DeskbotLcdDisplay::IsGraphicsV2Enabled() {
    DisplayLockGuard lock(this);
    return graphics_v2_.IsEnabled();
}

void DeskbotLcdDisplay::SetGraphicsV2FpsCap(uint8_t fps_cap) {
    DisplayLockGuard lock(this);
    graphics_v2_.SetPropFpsCap(fps_cap);
}

void DeskbotLcdDisplay::SetGraphicsV2WorkerPriority(uint8_t prio) {
    DisplayLockGuard lock(this);
    graphics_v2_.SetWorkerPriority(prio);
}

void DeskbotLcdDisplay::SetGraphicsV2RingSlots(uint8_t slots) {
    DisplayLockGuard lock(this);
    graphics_v2_.SetPreferredRingSlots(slots);
}

void DeskbotLcdDisplay::SetGraphicsV2DirtyRect(bool enabled) {
    DisplayLockGuard lock(this);
    graphics_v2_.SetDirtyRectEnabled(enabled);
}

void DeskbotLcdDisplay::SetGraphicsV2EyeFpsCap(uint8_t fps_cap) {
    DisplayLockGuard lock(this);
    if (fps_cap == 12U || fps_cap == 16U || fps_cap == 20U || fps_cap == 25U || fps_cap == 30U || fps_cap == 60U) {
        v2_eye_fps_cap_ = fps_cap;
        eyes_accum_dt_ms_ = 0U;
    }
}

void DeskbotLcdDisplay::SetGraphicsV2IoUnbuffered(bool unbuffered) {
    DisplayLockGuard lock(this);
    graphics_v2_.SetIoUnbuffered(unbuffered);
}

uint8_t DeskbotLcdDisplay::GetGraphicsV2FpsCap() {
    DisplayLockGuard lock(this);
    return graphics_v2_.GetPropFpsCap();
}

bool DeskbotLcdDisplay::PlayGraphicsV2Scene(const char* scene_name, bool loop) {
    const auto sid = deskbot::V2SceneFromName(scene_name);
    if (sid == deskbot::V2SceneId::kNone) return false;
    DisplayLockGuard lock(this);
    if (!graphics_v2_.IsEnabled()) return false;
    if (scenarios_.IsActive()) scenarios_.StopScenario(false);
    idle_director_.NotifyUserActivity();
    const bool ok = graphics_v2_.Play(sid, lv_tick_get(), loop, false);
    v2_scene_active_.store(graphics_v2_.IsActive(), std::memory_order_release);
    return ok;
}

bool DeskbotLcdDisplay::PlayGraphicsV2SceneSteady(const char* scene_name) {
    const auto sid = deskbot::V2SceneFromName(scene_name);
    if (sid == deskbot::V2SceneId::kNone) return false;
    DisplayLockGuard lock(this);
    if (!graphics_v2_.IsEnabled()) return false;
    if (scenarios_.IsActive()) scenarios_.StopScenario(false);
    idle_director_.NotifyUserActivity();
    ResetPerfWindowLocked();
    const bool ok = graphics_v2_.PlaySteady(sid, lv_tick_get());
    v2_scene_active_.store(graphics_v2_.IsActive(), std::memory_order_release);
    return ok;
}

void DeskbotLcdDisplay::StopGraphicsV2Scene(const char* reason) {
    DisplayLockGuard lock(this);
    graphics_v2_.Stop(lv_tick_get(), reason ? reason : "stop");
    v2_scene_active_.store(graphics_v2_.IsActive(), std::memory_order_release);
}

void DeskbotLcdDisplay::ReloadGraphicsV2Pack() {
    DisplayLockGuard lock(this);
    graphics_v2_.SetPackRoot("/sdcard/media/v2_pilot");
}

void DeskbotLcdDisplay::SetGraphicsV2PackRoot(const char* abs_root) {
    if (!abs_root || abs_root[0] == '\0') return;
    DisplayLockGuard lock(this);
    if (graphics_v2_.IsEnabled()) {
        graphics_v2_.SetEnabled(false, lv_tick_get());
    }
    v2_scene_active_.store(false, std::memory_order_release);
    graphics_v2_.SetPackRoot(abs_root);
}

void DeskbotLcdDisplay::SetGraphicsV2CueSink(deskbot::IV2CueSink* sink) {
    DisplayLockGuard lock(this);
    graphics_v2_.SetCueSink(sink);
}

std::string DeskbotLcdDisplay::GraphicsV2StatusJson(uint32_t music_drops, uint32_t ota_defers) {
    const DisplayPerfStats ps = GetPerfStats();
    deskbot::DisplayRenderTelemetry dp{};
    dp.lvgl_fps = ps.fps;
    dp.eye_fps = ps.eye_fps;
    dp.tick_avg_ms = ps.tick_avg_ms;
    dp.v2_tick_avg_ms = ps.v2_tick_avg_ms;
    dp.eyes_tick_avg_ms = ps.eyes_tick_avg_ms;
    dp.sdf_avg_ms = ps.sdf_avg_ms;
    dp.sdf_max_ms = ps.sdf_max_ms;
    dp.sdf_calls_s = ps.sdf_calls_per_s;
    dp.sdf_hits = ps.sdf_hits;
    dp.sdf_misses = ps.sdf_misses;
    dp.eye_inv_px_avg = ps.eye_inv_px_avg;
    dp.render_avg_ms = ps.render_avg_ms;
    dp.render_p95_ms = ps.render_p95_ms;
    dp.render_p99_ms = ps.render_p99_ms;
    dp.render_max_ms = ps.render_max_ms;
    dp.flush_wait_avg_ms = ps.flush_wait_avg_ms;
    dp.flush_wait_p95_ms = ps.flush_wait_p95_ms;
    dp.flushes_per_frame = ps.flushes_per_frame;
    dp.inv_px_avg = ps.inv_px_per_frame;
    dp.dma_bytes_avg = ps.dma_bytes_per_frame;
    dp.buf_lines = ps.buf_lines;
    dp.double_buf = ps.double_buffered;
    dp.ota_defers = ota_defers;
    dp.trace_comp_flush_avg_us = ps.trace_comp_flush_avg_us;
    dp.trace_comp_flush_p95_us = ps.trace_comp_flush_p95_us;
    dp.trace_dma_done_avg_us = ps.trace_dma_done_avg_us;
    dp.trace_dma_done_p95_us = ps.trace_dma_done_p95_us;
    dp.eye_sdf_deferred = ps.eye_sdf_deferred;
    DisplayLockGuard lock(this);
    return graphics_v2_.StatusJson(music_drops, &dp);
}

deskbot::NgaPairedStreamer::DiagInfo DeskbotLcdDisplay::GetGraphicsV2DiagInfo() {
    DisplayLockGuard lock(this);
    return graphics_v2_.Compositor().GetPairedDiagInfo();
}

deskbot::GraphicsV2Compositor::SteadySummary DeskbotLcdDisplay::GetGraphicsV2SteadySummary() {
    DisplayLockGuard lock(this);
    return graphics_v2_.Compositor().GetSteadySummary();
}

deskbot::StreamerPerfStats DeskbotLcdDisplay::GetGraphicsV2L2Stats() {
    DisplayLockGuard lock(this);
    return graphics_v2_.Compositor().GetL2Stats();
}

void DeskbotLcdDisplay::ResetGraphicsV2Diag() {
    DisplayLockGuard lock(this);
    graphics_v2_.Compositor().ResetPairedDiag();
}

bool DeskbotLcdDisplay::PanelIoColorTransDoneCb(esp_lcd_panel_io_handle_t io,
                                                esp_lcd_panel_io_event_data_t* edata,
                                                void* user_ctx) {
    (void)io;
    (void)edata;
    auto* self = static_cast<DeskbotLcdDisplay*>(user_ctx);
    if (self == nullptr) {
        return false;
    }
    if (self->r12_bench_active_.load(std::memory_order_acquire)) {
        self->r12_trans_done_seq_.fetch_add(1U, std::memory_order_relaxed);
        BaseType_t hp_woken = pdFALSE;
        if (self->r12_done_sem_ != nullptr) {
            xSemaphoreGiveFromISR(self->r12_done_sem_, &hp_woken);
        }
        return hp_woken == pdTRUE;
    }
    if (self->display_ != nullptr) {
        lv_display_flush_ready(self->display_);
    }
    return false;
}

void DeskbotLcdDisplay::ReapFinishedR12WorkerIfSafe() {
    if (r12_worker_task_ == nullptr) {
        return;
    }
    // NEVER delete a task that may still be blocked inside SPI driver (portMAX_DELAY).
    if (!r12_ctrl_.IsWorkerExited() || r12_ctrl_.IsWorkerOrphaned()) {
        return;
    }
    if (eTaskGetState(r12_worker_task_) != eSuspended) {
        return;
    }
    TaskHandle_t h = r12_worker_task_;
    const bool in_psram = r12_worker_stack_psram_;
    r12_worker_task_ = nullptr;
    r12_worker_stack_psram_ = false;
#if CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY
    if (in_psram) {
        vTaskDeleteWithCaps(h);
    } else {
        vTaskDelete(h);
    }
#else
    (void)in_psram;
    vTaskDelete(h);
#endif
}

void DeskbotLcdDisplay::R12SupervisorTimerCb(void* arg) {
    auto* self = static_cast<DeskbotLcdDisplay*>(arg);
    if (self == nullptr) {
        return;
    }
    const bool tripped = self->r12_ctrl_.PollSupervisor(esp_timer_get_time());
    if (tripped) {
        ESP_LOGE(kTag,
                 "R12-A supervisor tripped RECOVERY_REQUIRED (job=%lu, stuck_phase=%s, buf_retained=%d, orphaned=%d)",
                 static_cast<unsigned long>(self->r12_ctrl_.JobId()),
                 R12BenchPhaseName(self->r12_ctrl_.StuckPhase()),
                 self->r12_ctrl_.IsBufferRetained() ? 1 : 0,
                 self->r12_ctrl_.IsWorkerOrphaned() ? 1 : 0);
        if (self->r12_sup_timer_ != nullptr) {
            (void)esp_timer_stop(self->r12_sup_timer_);
        }
    } else if (self->r12_ctrl_.State() != R12BenchState::kRunning && self->r12_sup_timer_ != nullptr) {
        (void)esp_timer_stop(self->r12_sup_timer_);
    }
}

void DeskbotLcdDisplay::R12WorkerTaskEntry(void* arg) {
    auto* self = static_cast<DeskbotLcdDisplay*>(arg);
    if (self != nullptr) {
        self->r12_ctrl_.RunWorker();
        if (self->r12_ctrl_.State() != R12BenchState::kRunning && self->r12_sup_timer_ != nullptr) {
            (void)esp_timer_stop(self->r12_sup_timer_);
        }
    }
    // Never self-delete WithCaps task; caller reaps only after eSuspended && !orphaned.
    vTaskSuspend(nullptr);
}

std::string DeskbotLcdDisplay::StartR12TileDmaMicrobench() {
    ReapFinishedR12WorkerIfSafe();
    if (r12_worker_task_ != nullptr) {
        if (r12_ctrl_.IsWorkerOrphaned() || r12_ctrl_.State() == R12BenchState::kRecoveryRequired) {
            return r12_ctrl_.StatusJson(
                esp_timer_get_time(),
                static_cast<uint32_t>(heap_caps_get_minimum_free_size(MALLOC_CAP_DMA)),
                static_cast<uint32_t>(heap_caps_get_largest_free_block(MALLOC_CAP_DMA)),
                static_cast<uint32_t>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
        }
        return "{\"ok\":false,\"error\":\"previous_worker_still_active\"}";
    }

    static constexpr int kCo5300NopCmd = static_cast<int>(0x02ULL << 24);
    const R12BenchOps ops = {
        .now_us = [](void*) -> int64_t { return esp_timer_get_time(); },
        .sleep_ms = [](void*, uint32_t ms) { vTaskDelay(pdMS_TO_TICKS(ms)); },
        .acquire_panel = [](void* ctx) -> bool {
            auto* self = static_cast<DeskbotLcdDisplay*>(ctx);
            DisplayLockGuard lock(self);
            if (self->graphics_v2_.IsEnabled() || self->graphics_v2_.IsActive() ||
                self->panel_ == nullptr || self->panel_io_ == nullptr ||
                self->display_ == nullptr || self->r12_done_sem_ == nullptr) {
                return false;
            }
            self->r12_paused_refr_timer_ = lv_display_get_refr_timer(self->display_);
            if (self->r12_paused_refr_timer_ != nullptr) lv_timer_pause(self->r12_paused_refr_timer_);
            if (self->eyes_timer_ != nullptr) lv_timer_pause(self->eyes_timer_);
            if (self->v2_timer_ != nullptr) lv_timer_pause(self->v2_timer_);
            self->r12_bench_active_.store(true, std::memory_order_release);
            return true;
        },
        .release_panel = [](void* ctx) {
            auto* self = static_cast<DeskbotLcdDisplay*>(ctx);
            self->r12_bench_active_.store(false, std::memory_order_release);
            DisplayLockGuard lock(self);
            if (self->r12_paused_refr_timer_ != nullptr) {
                lv_timer_resume(self->r12_paused_refr_timer_);
                self->r12_paused_refr_timer_ = nullptr;
            }
            if (self->eyes_timer_ != nullptr) lv_timer_resume(self->eyes_timer_);
            if (self->v2_timer_ != nullptr) lv_timer_resume(self->v2_timer_);
            if (self->display_ != nullptr) lv_obj_invalidate(lv_display_get_screen_active(self->display_));
        },
        .alloc_dma_buf = [](void*, size_t bytes) -> void* {
            if (heap_caps_get_largest_free_block(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL) < bytes + 8192U) {
                return nullptr;
            }
            return heap_caps_malloc(bytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
        },
        .free_dma_buf = [](void*, void* ptr) { heap_caps_free(ptr); },
        .nop_fence = [](void* ctx) -> int {
            auto* self = static_cast<DeskbotLcdDisplay*>(ctx);
            return static_cast<int>(esp_lcd_panel_io_tx_param(self->panel_io_, kCo5300NopCmd, nullptr, 0));
        },
        .submit_bitmap = [](void* ctx, int x1, int y1, int x2, int y2, const void* buf) -> int {
            auto* self = static_cast<DeskbotLcdDisplay*>(ctx);
            return static_cast<int>(esp_lcd_panel_draw_bitmap(self->panel_, x1, y1, x2, y2, buf));
        },
        .wait_done_cb = [](void* ctx, uint32_t timeout_ms) -> bool {
            auto* self = static_cast<DeskbotLcdDisplay*>(ctx);
            return xSemaphoreTake(self->r12_done_sem_, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
        },
        .drain_done_cb = [](void* ctx) {
            auto* self = static_cast<DeskbotLcdDisplay*>(ctx);
            (void)xSemaphoreTake(self->r12_done_sem_, 0);
        },
    };

    uint32_t job_id = 0U;
    std::string err;
    R12BenchConfig cfg{};
    if (!r12_ctrl_.StartJob(ops, this, cfg, job_id, err)) {
        char ebuf[192]{};
        std::snprintf(ebuf, sizeof(ebuf),
                      "{\"ok\":false,\"error\":\"%.47s\",\"state\":\"%s\",\"recovery_required\":%s}",
                      err.c_str(),
                      R12BenchStateName(r12_ctrl_.State()),
                      (r12_ctrl_.State() == R12BenchState::kRecoveryRequired) ? "true" : "false");
        return std::string(ebuf);
    }

    if (r12_sup_timer_ == nullptr) {
        const esp_timer_create_args_t args = {
            .callback = &DeskbotLcdDisplay::R12SupervisorTimerCb,
            .arg = this,
            .dispatch_method = ESP_TIMER_TASK,
            .name = "r12_sup",
            .skip_unhandled_events = true,
        };
        if (esp_timer_create(&args, &r12_sup_timer_) != ESP_OK) {
            r12_bench_active_.store(false, std::memory_order_release);
            r12_ctrl_.AbortBeforeWorkerStart();
            return "{\"ok\":false,\"error\":\"supervisor_timer_failed\"}";
        }
    }

    BaseType_t rc = pdFAIL;
#if CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY
    r12_worker_stack_psram_ = true;
    rc = xTaskCreatePinnedToCoreWithCaps(
        &DeskbotLcdDisplay::R12WorkerTaskEntry,
        "r12_bench",
        4096,
        this,
        2,
        &r12_worker_task_,
        0,
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (rc != pdPASS || r12_worker_task_ == nullptr) {
        r12_worker_stack_psram_ = false;
    }
#endif
    if (rc != pdPASS || r12_worker_task_ == nullptr) {
        r12_worker_stack_psram_ = false;
        rc = xTaskCreatePinnedToCore(
            &DeskbotLcdDisplay::R12WorkerTaskEntry, "r12_bench", 4096, this, 2, &r12_worker_task_, 0);
    }
    if (rc != pdPASS || r12_worker_task_ == nullptr) {
        r12_worker_task_ = nullptr;
        r12_bench_active_.store(false, std::memory_order_release);
        r12_ctrl_.AbortBeforeWorkerStart();
        return "{\"ok\":false,\"error\":\"worker_create_failed\"}";
    }

    (void)esp_timer_start_periodic(r12_sup_timer_, 100000);  // 100 ms independent supervisor
    ESP_LOGI(kTag, "R12-A async job started (job_id=%lu, mode=dma_sram, psram_dma_direct=0)",
             static_cast<unsigned long>(job_id));
    return GetR12TileDmaMicrobenchStatus();
}

std::string DeskbotLcdDisplay::GetR12TileDmaMicrobenchStatus() {
    std::string out = r12_ctrl_.StatusJson(
        esp_timer_get_time(),
        static_cast<uint32_t>(heap_caps_get_minimum_free_size(MALLOC_CAP_DMA)),
        static_cast<uint32_t>(heap_caps_get_largest_free_block(MALLOC_CAP_DMA)),
        static_cast<uint32_t>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
    ReapFinishedR12WorkerIfSafe();
    return out;
}

std::string DeskbotLcdDisplay::CancelR12TileDmaMicrobench() {
    r12_ctrl_.RequestCancel(esp_timer_get_time());
    return GetR12TileDmaMicrobenchStatus();
}

void DeskbotLcdDisplay::SetAutoplaySeed(uint32_t seed) {
    DisplayLockGuard lock(this);
    idle_director_.SetSeed(seed);
}

void DeskbotLcdDisplay::UpdateAutoplayEnvironment(int8_t local_hour, bool charging) {
    DisplayLockGuard lock(this);
    idle_director_.Scheduler().UpdateEnvironment(local_hour, charging);
}

std::string DeskbotLcdDisplay::AutoplayStatusJson() {
    DisplayLockGuard lock(this);
    const auto& scheduler = idle_director_.Scheduler();
    const auto& context = scheduler.GetContext();
    char row[384]{};
    std::snprintf(row, sizeof(row), "{\"policy_version\":1,\"enabled\":%s,\"hour\":%d,\"charging\":%s,\"focus\":%s,\"quiet\":%s,\"events\":[",
                  idle_director_.IsEnabled() ? "true" : "false", context.local_hour,
                  context.charging ? "true" : "false", context.focus ? "true" : "false", context.quiet ? "true" : "false");
    std::string result(row);
    for (size_t i = 0; i < scheduler.EventCount(); ++i) {
        const auto& e = scheduler.EventAt(i);
        std::snprintf(row, sizeof(row), "%s{\"at_ms\":%llu,\"scene\":\"%s\",\"group\":\"%s\",\"trigger\":\"%s\",\"event\":\"%s\",\"reason\":\"%s\"}",
                      i ? "," : "", static_cast<unsigned long long>(e.at_ms),
                      e.scene < deskbot::kLibrarySceneCount ? deskbot::RigRecipeAt(e.scene).name : "none",
                      deskbot::AutoplayScheduler::GroupName(e.group), deskbot::AutoplayScheduler::TriggerName(e.trigger),
                      deskbot::AutoplayScheduler::EventName(e.kind), deskbot::AutoplayScheduler::EventReason(e));
        result += row;
    }
    result += "]}";
    return result;
}

void DeskbotLcdDisplay::StopScenario(bool smooth_return) {
    DisplayLockGuard lock(this);
    scenarios_.StopScenario(smooth_return);
    idle_director_.NotifyUserActivity();
}

bool DeskbotLcdDisplay::ShowSdMedia(const char* rel_path, uint8_t placement, uint32_t duration_ms) {
    return ShowSdMedia(rel_path, MediaLayer::kForeground, placement, duration_ms, LV_OPA_COVER);
}

bool DeskbotLcdDisplay::ShowSdMedia(const char* rel_path,
                                    MediaLayer layer,
                                    uint8_t placement,
                                    uint32_t duration_ms,
                                    uint8_t opacity) {
    DisplayLockGuard lock(this);
    idle_director_.NotifyUserActivity();
    return sd_media_.Show(layer, rel_path, placement, duration_ms, opacity);
}

void DeskbotLcdDisplay::HideSdMedia() {
    HideSdMedia(MediaLayer::kForeground);
}

void DeskbotLcdDisplay::HideSdMedia(MediaLayer layer) {
    DisplayLockGuard lock(this);
    sd_media_.Hide(layer);
}

void DeskbotLcdDisplay::HideAllSdMedia() {
    DisplayLockGuard lock(this);
    sd_media_.HideAll();
}

void DeskbotLcdDisplay::SetWeather(deskbot::WeatherCondition cond, int8_t temp_c, bool show_now, bool fresh) {
    DisplayLockGuard lock(this);
    scenarios_.SetWeather(cond, temp_c);
    if (fresh) idle_director_.Scheduler().UpdateWeather(cond);
    if (show_now) {
        const auto wid = deskbot::ScenarioIdForWeather(cond, temp_c);
        if (wid != deskbot::ScenarioId::kNone) {
            scenarios_.PlayScenario(wid, 0, 22);
        }
    }
}

void DeskbotLcdDisplay::SetIdleAutoPlay(bool enabled) {
    DisplayLockGuard lock(this);
    idle_director_.SetEnabled(enabled);
}

bool DeskbotLcdDisplay::ConsumePendingMotion(float& pan_deg, float& tilt_deg,
                                             float& duration_ms, deskbot::EaseType& ease) {
    bool valid = false;
    taskENTER_CRITICAL(&motion_cmd_mux_);
    if (pending_motion_valid_) {
        pan_deg = pending_pan_deg_;
        tilt_deg = pending_tilt_deg_;
        duration_ms = pending_duration_ms_;
        ease = pending_ease_;
        pending_motion_valid_ = false;
        valid = true;
    }
    taskEXIT_CRITICAL(&motion_cmd_mux_);
    return valid;
}

bool DeskbotLcdDisplay::LoadUiCbinFont(const char* asset_name,
                                       lv_font_t*& out_font,
                                       uint8_t*& out_buf) const {
    out_font = nullptr;
    out_buf = nullptr;
    if (asset_name == nullptr) {
        return false;
    }

    uint8_t* buf = nullptr;
    size_t sz = 0U;

    auto& assets = Assets::GetInstance();
    if (assets.partition_valid()) {
        void* ptr = nullptr;
        if (assets.GetAssetData(asset_name, ptr, sz) && ptr != nullptr &&
            sz >= sizeof(lv_font_t) + sizeof(lv_font_fmt_txt_dsc_t) &&
            sz <= DeskbotSubtitleOverlay::kMaxFontBytes) {
            buf = static_cast<uint8_t*>(heap_caps_malloc(sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
            if (buf != nullptr) {
                std::memcpy(buf, ptr, sz);
            }
        }
    }

    if (buf == nullptr && sd_storage_ != nullptr && sd_storage_->IsMounted()) {
        char rel_path[80]{};
        char full_path[160]{};
        std::snprintf(rel_path, sizeof(rel_path), "fonts/%s", asset_name);
        if (DeskbotSdStorage::BuildSafePath(rel_path, full_path, sizeof(full_path))) {
            SemaphoreHandle_t mtx = sd_storage_->GetIoMutex();
            if (mtx != nullptr && xSemaphoreTake(mtx, pdMS_TO_TICKS(500)) == pdTRUE) {
                struct stat st{};
                if (stat(full_path, &st) == 0 && S_ISREG(st.st_mode) &&
                    st.st_size >= static_cast<off_t>(sizeof(lv_font_t) + sizeof(lv_font_fmt_txt_dsc_t)) &&
                    static_cast<size_t>(st.st_size) <= DeskbotSubtitleOverlay::kMaxFontBytes) {
                    sz = static_cast<size_t>(st.st_size);
                    buf = static_cast<uint8_t*>(heap_caps_malloc(sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
                    if (buf != nullptr) {
                        FILE* f = std::fopen(full_path, "rb");
                        if (f == nullptr || std::fread(buf, 1U, sz, f) != sz) {
                            heap_caps_free(buf);
                            buf = nullptr;
                        }
                        if (f != nullptr) {
                            std::fclose(f);
                        }
                    }
                }
                xSemaphoreGive(mtx);
            }
        }
    }

    if (buf == nullptr) {
        return false;
    }

    const auto* raw_font = reinterpret_cast<const lv_font_t*>(buf);
    const uintptr_t dsc_ofs = reinterpret_cast<uintptr_t>(raw_font->dsc);
    if (dsc_ofs < sizeof(lv_font_t) || dsc_ofs + sizeof(lv_font_fmt_txt_dsc_t) > sz) {
        heap_caps_free(buf);
        return false;
    }

    lv_font_t* font = cbin_font_create(buf);
    if (font == nullptr) {
        heap_caps_free(buf);
        return false;
    }
    font->fallback = &lv_font_montserrat_16;
    out_font = font;
    out_buf = buf;
    return true;
}

void DeskbotLcdDisplay::EnsureUiFontsLoaded() {
    if (ui_font_16_ == nullptr) {
        if (!LoadUiCbinFont("noto_sans_16.bin", ui_font_16_, ui_font_16_buf_)) {
            ESP_LOGW(kTag, "UI Vietnamese font noto_sans_16.bin unavailable; using fallback");
        }
    }
    if (ui_font_20_ == nullptr) {
        if (!LoadUiCbinFont("noto_sans_20.bin", ui_font_20_, ui_font_20_buf_)) {
            ESP_LOGW(kTag, "UI Vietnamese font noto_sans_20.bin unavailable; using fallback");
        }
    }
}

void DeskbotLcdDisplay::FreeUiFonts() {
    if (lyrics_font_) cbin_font_delete(lyrics_font_);
    if (lyrics_font_buf_) heap_caps_free(lyrics_font_buf_);
    lyrics_font_ = nullptr;
    lyrics_font_buf_ = nullptr;
    if (ui_font_16_ != nullptr) {
        cbin_font_delete(ui_font_16_);
        ui_font_16_ = nullptr;
    }
    if (ui_font_16_buf_ != nullptr) {
        heap_caps_free(ui_font_16_buf_);
        ui_font_16_buf_ = nullptr;
    }
    if (ui_font_20_ != nullptr) {
        cbin_font_delete(ui_font_20_);
        ui_font_20_ = nullptr;
    }
    if (ui_font_20_buf_ != nullptr) {
        heap_caps_free(ui_font_20_buf_);
        ui_font_20_buf_ = nullptr;
    }
}

void DeskbotLcdDisplay::SyncOverlayActiveLocked() {
    imu_monitor_open_.store(imu_monitor_.IsOpen(), std::memory_order_release);
    const bool active = quick_drawer_.IsOpen() || wifi_ui_.IsOpen() ||
                        imu_monitor_.IsOpen() || phone_ui_.IsPairingVisible() ||
                        phone_ui_.IsAlertDetailVisible();
    const bool prev = overlay_active_.exchange(active, std::memory_order_acq_rel);
    if (active == prev) {
        return;
    }
    if (active) {
        subtitle_.Hide();
        if (eyes_layer_ != nullptr) {
            lv_obj_add_flag(eyes_layer_, LV_OBJ_FLAG_HIDDEN);
        }
        if (eyes_timer_ != nullptr) {
            lv_timer_pause(eyes_timer_);
        }
        if (v2_timer_ != nullptr) {
            lv_timer_pause(v2_timer_);
        }
    } else {
        if (eyes_layer_ != nullptr) {
            lv_obj_clear_flag(eyes_layer_, LV_OBJ_FLAG_HIDDEN);
        }
        last_eyes_tick_ms_ = lv_tick_get();
        if (eyes_timer_ != nullptr) {
            lv_timer_resume(eyes_timer_);
        }
        if (v2_timer_ != nullptr) {
            lv_timer_resume(v2_timer_);
        }
    }
    if (overlay_state_cb_) {
        overlay_state_cb_(active);
    }
}

void DeskbotLcdDisplay::OpenQuickDrawer(const deskbot::QuickDrawerState& state,
                                        const deskbot::IQuickDrawerCallbacks& callbacks,
                                        bool already_locked) {
    auto do_open = [&]() {
        if (display_ == nullptr || wifi_ui_.IsOpen() || imu_monitor_.IsOpen()) {
            return;
        }
        if (boot_greeting_) { lv_obj_delete(boot_greeting_); boot_greeting_ = nullptr; }
        EnsureUiFontsLoaded();
        const lv_font_t* f16 = ui_font_16_ ? ui_font_16_ : (ui_fallback_font_ ? ui_fallback_font_ : &lv_font_montserrat_16);
        const lv_font_t* f20 = ui_font_20_ ? ui_font_20_ : f16;
        const deskbot::DeskbotUiFonts fonts{f16, f20, &lv_font_montserrat_16};

        deskbot::IQuickDrawerCallbacks wrapped = callbacks;
        auto user_open_wifi = callbacks.on_open_wifi_config;
        auto user_open_imu = callbacks.on_open_imu_monitor;
        auto user_open_pair = callbacks.on_open_app_pairing;
        auto user_closed = callbacks.on_closed;
        wrapped.on_open_wifi_config = [this, user_open_wifi]() {
            transitioning_overlay_ = true;
            if (user_open_wifi) {
                user_open_wifi();
            }
            transitioning_overlay_ = false;
            SyncOverlayActiveLocked();
        };
        if (user_open_imu) {
            wrapped.on_open_imu_monitor = [this, user_open_imu]() {
                transitioning_overlay_ = true;
                user_open_imu();
                transitioning_overlay_ = false;
                SyncOverlayActiveLocked();
            };
        }
        if (user_open_pair) {
            wrapped.on_open_app_pairing = [this, user_open_pair]() {
                transitioning_overlay_ = true;
                user_open_pair();
                transitioning_overlay_ = false;
                SyncOverlayActiveLocked();
            };
        }
        wrapped.on_closed = [this, user_closed]() {
            if (!transitioning_overlay_) {
                SyncOverlayActiveLocked();
            }
            if (user_closed) {
                user_closed();
            }
        };

        quick_drawer_.Open(lv_display_get_screen_active(display_), state, fonts, wrapped);
        SyncOverlayActiveLocked();
    };

    if (already_locked) {
        do_open();
    } else {
        DisplayLockGuard lock(this);
        do_open();
    }
}

void DeskbotLcdDisplay::CloseQuickDrawer(bool already_locked) {
    auto do_close = [&]() {
        quick_drawer_.Close();
        SyncOverlayActiveLocked();
    };
    if (already_locked) {
        do_close();
    } else {
        DisplayLockGuard lock(this);
        do_close();
    }
}

bool DeskbotLcdDisplay::IsQuickDrawerOpen() const {
    return quick_drawer_.IsOpen();
}

void DeskbotLcdDisplay::OpenWifiConfigUi(deskbot::IWifiConfigBackend* backend,
                                         deskbot::DeskbotWifiUi::ClosedCallback on_closed,
                                         bool already_locked) {
    auto do_open = [&]() {
        if (display_ == nullptr || backend == nullptr) {
            return;
        }
        if (boot_greeting_) { lv_obj_delete(boot_greeting_); boot_greeting_ = nullptr; }
        if (quick_drawer_.IsOpen()) {
            transitioning_overlay_ = true;
            quick_drawer_.Close();
            transitioning_overlay_ = false;
        }
        EnsureUiFontsLoaded();
        const lv_font_t* f16 = ui_font_16_ ? ui_font_16_ : (ui_fallback_font_ ? ui_fallback_font_ : &lv_font_montserrat_16);
        const lv_font_t* f20 = ui_font_20_ ? ui_font_20_ : f16;
        const deskbot::DeskbotUiFonts fonts{f16, f20, &lv_font_montserrat_16};

        wifi_ui_.Open(lv_display_get_screen_active(display_), backend, fonts,
                      [this, cb = std::move(on_closed)](bool connected) {
                          SyncOverlayActiveLocked();
                          if (cb) {
                              cb(connected);
                          }
                      });
        SyncOverlayActiveLocked();
    };

    if (already_locked) {
        do_open();
    } else {
        DisplayLockGuard lock(this);
        do_open();
    }
}

void DeskbotLcdDisplay::CloseWifiConfigUi(bool already_locked) {
    auto do_close = [&]() {
        wifi_ui_.Close();
        SyncOverlayActiveLocked();
    };
    if (already_locked) {
        do_close();
    } else {
        DisplayLockGuard lock(this);
        do_close();
    }
}

bool DeskbotLcdDisplay::IsWifiConfigUiOpen() const {
    return wifi_ui_.IsOpen();
}

void DeskbotLcdDisplay::OpenImuMonitorUi(const deskbot::IImuMonitorCallbacks& callbacks,
                                         bool already_locked) {
    auto do_open = [&]() {
        if (display_ == nullptr || wifi_ui_.IsOpen()) {
            return;
        }
        if (quick_drawer_.IsOpen()) {
            transitioning_overlay_ = true;
            quick_drawer_.Close();
            transitioning_overlay_ = false;
        }
        EnsureUiFontsLoaded();
        const lv_font_t* f16 = ui_font_16_ ? ui_font_16_ : (ui_fallback_font_ ? ui_fallback_font_ : &lv_font_montserrat_16);
        const lv_font_t* f20 = ui_font_20_ ? ui_font_20_ : f16;
        const deskbot::DeskbotUiFonts fonts{f16, f20, &lv_font_montserrat_16};

        deskbot::IImuMonitorCallbacks wrapped = callbacks;
        auto user_closed = callbacks.on_closed;
        wrapped.on_closed = [this, user_closed]() {
            SyncOverlayActiveLocked();
            if (user_closed) {
                user_closed();
            }
        };

        imu_monitor_.Open(lv_display_get_screen_active(display_), fonts, wrapped);
        SyncOverlayActiveLocked();
    };

    if (already_locked) {
        do_open();
    } else {
        DisplayLockGuard lock(this);
        do_open();
    }
}

void DeskbotLcdDisplay::CloseImuMonitorUi(bool already_locked) {
    auto do_close = [&]() {
        imu_monitor_.Close();
        SyncOverlayActiveLocked();
    };
    if (already_locked) {
        do_close();
    } else {
        DisplayLockGuard lock(this);
        do_close();
    }
}

void DeskbotLcdDisplay::PushPhoneNotification(const PhoneNotificationMsg& msg) {
    DisplayLockGuard lock(this);
    phone_ui_.EnqueueNotification(msg);
}

PhoneMediaState DeskbotLcdDisplay::ReadMusic(bool& enabled, uint32_t& generation, unsigned* missing) {
    DisplayLockGuard lock(this);
    enabled = phone_ui_.LyricsEnabled();
    generation = phone_ui_.Generation();
    if (missing) {
        *missing = (enabled && !phone_ui_.HasLyrics() ? 1U : 0U) |
                   (!phone_ui_.HasCover() ? 2U : 0U);
    }
    return phone_ui_.CurrentTrack();
}

void DeskbotLcdDisplay::SetLyricsEnabled(bool enabled) {
    DisplayLockGuard lock(this);
    phone_ui_.SetLyricsEnabled(enabled);
    pending_lyrics_.store(enabled ? 1 : 0);
}

bool DeskbotLcdDisplay::UpdateLyrics(uint32_t generation, Lyrics* data, uint16_t* pixels, bool automatic) {
    DisplayLockGuard lock(this);
    if (!phone_ui_.CurrentTrack().active || generation != phone_ui_.Generation()) return false;
    if (automatic && ((data && (!phone_ui_.LyricsEnabled() || phone_ui_.HasLyrics())) ||
                      (pixels && phone_ui_.HasCover()))) return false;
    if (data) phone_ui_.ReplaceLyrics(data);
    if (pixels) phone_ui_.ReplaceCover(pixels);
    return true;
}

void DeskbotLcdDisplay::UpdatePhoneMedia(const PhoneMediaState& state, uint16_t* cover) {
    DisplayLockGuard lock(this);
    phone_ui_.UpdateMedia(state);
    if (cover) phone_ui_.ReplaceCover(cover);
}

void DeskbotLcdDisplay::HideLocalPhoneMedia() {
    DisplayLockGuard lock(this);
    if (phone_ui_.IsLocalMedia()) {
        phone_ui_.HideMedia();
    }
}

void DeskbotLcdDisplay::ShowAlertIsland(const IslandAlertState& state) {
    DisplayLockGuard lock(this);
    phone_ui_.ShowAlertIsland(state);
}

void DeskbotLcdDisplay::UpdateAlertIslandTime(const char* time_text, const char* pill_text) {
    DisplayLockGuard lock(this);
    phone_ui_.UpdateAlertTimeText(time_text, pill_text);
}

void DeskbotLcdDisplay::ClearAlertIsland() {
    DisplayLockGuard lock(this);
    phone_ui_.ClearAlertIsland();
}

void DeskbotLcdDisplay::SetAlertActionCallback(DeskbotPhoneUi::AlertActionCallback cb) {
    DisplayLockGuard lock(this);
    alert_action_cb_ = std::move(cb);
    phone_ui_.SetAlertActionCallback([this](const char* action) {
        if (alert_action_cb_) {
            alert_action_cb_(action);
        }
    });
}

void DeskbotLcdDisplay::SetPhoneMediaControlCallback(DeskbotPhoneUi::MediaControlCallback cb) {
    DisplayLockGuard lock(this);
    phone_media_cb_ = std::move(cb);
}

DynamicIslandConfig DeskbotLcdDisplay::GetIslandConfig() {
    DisplayLockGuard lock(this);
    return phone_ui_.GetIslandConfig();
}

bool DeskbotLcdDisplay::ApplyIslandConfig(const DynamicIslandConfig& cfg, bool save_nvs) {
    const auto clean = DeskbotPhoneUi::SanitizeIslandConfig(cfg);
    if (save_nvs && !DeskbotPhoneUi::SaveIslandConfigNvs(clean)) {
        return false;
    }
    DisplayLockGuard lock(this);
    phone_ui_.ApplyIslandConfig(clean);
    return true;
}

std::string DeskbotLcdDisplay::BuildIslandConfigJson() {
    const auto cfg = GetIslandConfig();
    const char* style_str = (cfg.style == 1U) ? "gray" : ((cfg.style == 2U) ? "dark" : "white");
    const char* size_str = (cfg.size == 0U) ? "compact" : ((cfg.size == 2U) ? "large" : "normal");
    char buf[160]{};
    std::snprintf(buf, sizeof(buf),
                  "{\"enabled\":%s,\"style\":\"%s\",\"size\":\"%s\",\"music_island\":%s,\"duration_ms\":%u}",
                  cfg.enabled ? "true" : "false",
                  style_str,
                  size_str,
                  cfg.music_island ? "true" : "false",
                  static_cast<unsigned>(cfg.duration_ms));
    return std::string(buf);
}

void DeskbotLcdDisplay::ShowPairingLoading(const char* device_id,
                                           DeskbotPhoneUi::PairingActionCallback refresh_cb,
                                           DeskbotPhoneUi::PairingActionCallback close_cb,
                                           bool already_locked) {
    auto do_show = [&]() {
        if (quick_drawer_.IsOpen()) {
            transitioning_overlay_ = true;
            quick_drawer_.Close();
            transitioning_overlay_ = false;
        }
        phone_ui_.ShowPairingLoading(device_id, std::move(refresh_cb), std::move(close_cb));
    };
    if (already_locked) {
        do_show();
    } else {
        DisplayLockGuard lock(this);
        do_show();
    }
}

void DeskbotLcdDisplay::ShowPairingCode(const char* code,
                                        const char* device_id,
                                        DeskbotPhoneUi::PairingActionCallback refresh_cb,
                                        DeskbotPhoneUi::PairingActionCallback close_cb,
                                        bool already_locked) {
    auto do_show = [&]() {
        if (quick_drawer_.IsOpen()) {
            transitioning_overlay_ = true;
            quick_drawer_.Close();
            transitioning_overlay_ = false;
        }
        phone_ui_.ShowPairingCode(code, device_id, std::move(refresh_cb), std::move(close_cb));
    };
    if (already_locked) {
        do_show();
    } else {
        DisplayLockGuard lock(this);
        do_show();
    }
}

void DeskbotLcdDisplay::ShowPairingError(const char* err_msg, bool already_locked) {
    if (already_locked) {
        phone_ui_.ShowPairingError(err_msg);
    } else {
        DisplayLockGuard lock(this);
        phone_ui_.ShowPairingError(err_msg);
    }
}

void DeskbotLcdDisplay::HidePairing(bool already_locked) {
    if (already_locked) {
        phone_ui_.HidePairing();
    } else {
        DisplayLockGuard lock(this);
        phone_ui_.HidePairing();
    }
}

bool DeskbotLcdDisplay::IsPairingVisible() const {
    return phone_ui_.IsPairingVisible();
}

} // namespace deskbot_fw
