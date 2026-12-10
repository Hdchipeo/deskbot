#include "deskbot_display.h"

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_lvgl_port.h>
#include <esp_timer.h>
#include <src/misc/cache/lv_cache.h>
#if CONFIG_SPIRAM
#include <esp_psram.h>
#endif

#include <algorithm>
#include <vector>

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
                                     bool mirror_x,
                                     bool mirror_y,
                                     bool swap_xy)
    : LcdDisplay(io_handle, panel_handle, width, height) {
    // Clear AMOLED GRAM to pure black before turning panel on (prevents white boot flash)
    const int strip_lines = 20;
    std::vector<uint16_t> black_strip(static_cast<size_t>(width_) * strip_lines, 0x0000);
    for (int y = 0; y < height_; y += strip_lines) {
        const int y_end = std::min(height_, y + strip_lines);
        esp_lcd_panel_draw_bitmap(panel_, 0, y, width_, y_end, black_strip.data());
    }

    esp_err_t disp_err = esp_lcd_panel_disp_on_off(panel_, true);
    if (disp_err == ESP_ERR_NOT_SUPPORTED) {
        ESP_LOGW(kTag, "Panel does not support disp_on_off; assuming ON");
    } else {
        ESP_ERROR_CHECK(disp_err);
    }

    ESP_LOGI(kTag, "Initialize LVGL library (custom double-buffered pipeline)");
    lv_init();

#if CONFIG_SPIRAM
    size_t psram_size_mb = esp_psram_get_size() / 1024 / 1024;
    if (psram_size_mb >= 8) {
#if CONFIG_LV_USE_BUILTIN_MALLOC
        const size_t extra_total = 2560 * 1024;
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
            ESP_LOGI(kTag, "Added %uKB LVGL pool in PSRAM", static_cast<unsigned>(added / 1024));
        }
#endif
        lv_image_cache_resize(2 * 1024 * 1024, true);
    } else if (psram_size_mb >= 2) {
        lv_image_cache_resize(512 * 1024, true);
    }
#endif

    lvgl_port_cfg_t port_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    port_cfg.task_stack = 9216;   // +2 KB headroom over default 7168 B for LVGL 9.5 GIF LZW & stdio
    port_cfg.task_priority = 1;   // Keep strictly below audio_afe (prio 3) & opus_codec (prio 2) so AFE fetch() is never starved
    port_cfg.timer_period_ms = 2; // 2 ms LVGL tick precision (with CONFIG_FREERTOS_HZ=1000)
#if CONFIG_SOC_CPU_CORES_NUM > 1
    port_cfg.task_affinity = 1; // Keep LVGL + QSPI flush on Core 1 away from Wi-Fi/TCP on Core 0
#endif
    lvgl_port_init(&port_cfg);

    struct BufAttempt {
        uint16_t lines;
        bool dbl;
    };
    constexpr BufAttempt kAttempts[] = {
        {32, true},
        {24, true},
        {20, false},
    };

    uint16_t chosen_lines = 0;
    bool chosen_dbl = false;
    for (const auto& att : kAttempts) {
        const lvgl_port_display_cfg_t display_cfg = {
            .io_handle = panel_io_,
            .panel_handle = panel_,
            .control_handle = nullptr,
            .buffer_size = static_cast<uint32_t>(width_) * att.lines,
            .double_buffer = att.dbl,
            .trans_size = 0,
            .hres = static_cast<uint32_t>(width_),
            .vres = static_cast<uint32_t>(height_),
            .monochrome = false,
            .rotation =
                {
                    .swap_xy = swap_xy,
                    .mirror_x = mirror_x,
                    .mirror_y = mirror_y,
                },
            .color_format = LV_COLOR_FORMAT_RGB565,
            .flags =
                {
                    .buff_dma = 1,
                    .buff_spiram = 0,
                    .sw_rotate = 0,
                    .swap_bytes = 1,
                    .full_refresh = 0,
                    .direct_mode = 0,
                },
        };
        display_ = lvgl_port_add_disp(&display_cfg);
        if (display_ != nullptr) {
            chosen_lines = att.lines;
            chosen_dbl = att.dbl;
            break;
        }
        ESP_LOGW(kTag, "DMA buffer allocation failed for %u lines (double=%d), trying fallback",
                 static_cast<unsigned>(att.lines), att.dbl ? 1 : 0);
    }

    if (display_ == nullptr) {
        ESP_LOGE(kTag, "Failed to add Deskbot LCD display");
        return;
    }

    if (offset_x != 0 || offset_y != 0) {
        lv_display_set_offset(display_, offset_x, offset_y);
    }

    taskENTER_CRITICAL(&perf_mux_);
    perf_stats_.double_buffered = chosen_dbl;
    perf_stats_.buf_lines = chosen_lines;
    taskEXIT_CRITICAL(&perf_mux_);

    ESP_LOGI(kTag, "Display registered: %dx%d RGB565 DMA strips (%u lines, double_buf=%s, mirror=(%d,%d), FreeDMA=%lu)",
             width_, height_, static_cast<unsigned>(chosen_lines), chosen_dbl ? "true" : "false",
             mirror_x ? 1 : 0, mirror_y ? 1 : 0,
             static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_DMA)));
}

DeskbotLcdDisplay::~DeskbotLcdDisplay() {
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
    if (code == LV_EVENT_FLUSH_WAIT_START) {
        self->flush_wait_start_us_ = now_us;
        return;
    }
    if (code == LV_EVENT_FLUSH_WAIT_FINISH) {
        if (self->flush_wait_start_us_ > 0 && now_us >= self->flush_wait_start_us_) {
            self->win_flush_wait_us_ += (now_us - self->flush_wait_start_us_);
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
        }
        self->render_start_us_ = 0;
        self->win_frames_++;

        const int64_t win_us = now_us - self->perf_win_start_us_;
        if (win_us >= 2000000LL) {
            const float win_s = static_cast<float>(win_us) * 1e-6f;
            const float fcnt = static_cast<float>(self->win_frames_);
            const float fps = (win_s > 0.0f) ? (fcnt / win_s) : 0.0f;
            const float avg_ms = (self->win_frames_ > 0U)
                                     ? (static_cast<float>(self->win_render_us_) / (fcnt * 1000.0f))
                                     : 0.0f;
            const float max_ms = static_cast<float>(self->win_render_max_us_) * 0.001f;
            const float wait_ms = (self->win_frames_ > 0U)
                                      ? (static_cast<float>(self->win_flush_wait_us_) / (fcnt * 1000.0f))
                                      : 0.0f;
            const float tick_ms = (self->win_ticks_ > 0U)
                                      ? (static_cast<float>(self->win_tick_us_) /
                                         (static_cast<float>(self->win_ticks_) * 1000.0f))
                                      : 0.0f;

            taskENTER_CRITICAL(&self->perf_mux_);
            self->perf_stats_.fps = fps;
            self->perf_stats_.tick_avg_ms = tick_ms;
            self->perf_stats_.render_avg_ms = avg_ms;
            self->perf_stats_.render_max_ms = max_ms;
            self->perf_stats_.flush_wait_avg_ms = wait_ms;
            self->perf_stats_.frames_in_window = self->win_frames_;
            taskEXIT_CRITICAL(&self->perf_mux_);

            if ((now_us - self->last_perf_log_us_) >= 10000000LL && self->win_frames_ > 0U) {
                self->last_perf_log_us_ = now_us;
                ESP_LOGI(kTag,
                         "Perf | FPS=%.1f TickAvg=%.1fms RenderAvg=%.1fms Max=%.1fms FlushWait=%.1fms DMAFree=%lu",
                         static_cast<double>(fps),
                         static_cast<double>(tick_ms),
                         static_cast<double>(avg_ms),
                         static_cast<double>(max_ms),
                         static_cast<double>(wait_ms),
                         static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_DMA)));
            }

            self->perf_win_start_us_ = now_us;
            self->win_render_us_ = 0;
            self->win_render_max_us_ = 0;
            self->win_flush_wait_us_ = 0;
            self->win_tick_us_ = 0;
            self->win_ticks_ = 0;
            self->win_frames_ = 0;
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

void DeskbotLcdDisplay::SetupUI() {
    LcdDisplay::SetupUI();

    DisplayLockGuard lock(this);
    lv_display_add_event_cb(display_, Co5300RounderEventCb, LV_EVENT_INVALIDATE_AREA, nullptr);
    lv_display_add_event_cb(display_, RenderPerfEventCb, LV_EVENT_RENDER_START, this);
    lv_display_add_event_cb(display_, RenderPerfEventCb, LV_EVENT_RENDER_READY, this);
    lv_display_add_event_cb(display_, RenderPerfEventCb, LV_EVENT_FLUSH_WAIT_START, this);
    lv_display_add_event_cb(display_, RenderPerfEventCb, LV_EVENT_FLUSH_WAIT_FINISH, this);
    // Cap LVGL refresh cadence at 50 ms (~20 Hz) so Core 1 IDLE1 always wakes between AMOLED flushes.
    if (lv_timer_t* refr_timer = lv_display_get_refr_timer(display_); refr_timer != nullptr) {
        lv_timer_set_period(refr_timer, 50);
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
    scenarios_.Init(&eyes_, &DeskbotLcdDisplay::ScenarioMotionBridge, this);
    scenarios_.SetAudioCallback(&DeskbotLcdDisplay::ScenarioAudioBridge, this);
    scenarios_.SetAudioAssetCallback(&DeskbotLcdDisplay::ScenarioAudioAssetBridge, this);
    scenarios_.SetMediaCallback(&DeskbotLcdDisplay::ScenarioMediaBridge, this);
    scenarios_.SetBgMediaCallback(&DeskbotLcdDisplay::ScenarioBgMediaBridge, this);
    idle_director_.SetIntervalRange(20.0f, 45.0f);

    // Dialogue/status/wake text intentionally disabled on AMOLED (clean procedural eyes & scenarios only)

    // Run procedural eye animation at 33 ms (~30 Hz) to leave generous CPU 1 idle margin for task_wdt
    last_eyes_tick_ms_ = lv_tick_get();
    eyes_timer_ = lv_timer_create(EyesTimerCb, 33, this);
    ESP_LOGI(kTag, "DeskbotEyes 466x466 procedural AMOLED UI initialized (33 ms eyes / 50 ms refr, no text, no neon border)");
}

void DeskbotLcdDisplay::EyesTimerCb(lv_timer_t* timer) {
    auto* self = static_cast<DeskbotLcdDisplay*>(lv_timer_get_user_data(timer));
    if (self != nullptr) {
        const int64_t t0_us = esp_timer_get_time();
        const uint32_t now_ms = lv_tick_get();
        uint32_t dt_ms = now_ms - self->last_eyes_tick_ms_;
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
        self->eyes_.SetAudioRms(rms);
        self->scenarios_.SetAudioRms(rms);
        self->scenarios_.SetMusicFrame(mf, show_badge);
        self->eyes_.SetMusicReactive(mf.external_music_active, mf.bass_pulse, mf.beat_phase,
                                     mf.bands[2], mf.energy);
        if (!mf.external_music_active) {
            self->idle_director_.Tick(dt_ms, self->eyes_.GetDeviceState(), self->scenarios_);
        }
        self->scenarios_.Tick(dt_ms, self->eyes_.GetDeviceState());
        self->eyes_.Tick(dt_ms);
        self->sd_media_.Tick(now_ms);
        const int64_t dt_tick_us = esp_timer_get_time() - t0_us;
        if (dt_tick_us > 0) {
            self->win_tick_us_ += dt_tick_us;
            self->win_ticks_++;
        }
    }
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

    const bool pressed = (code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING);
    // Already inside LVGL lock: update eyes directly and signal lock-free PowerSave wake-up
    self->scenarios_.OnUserActivity();
    self->idle_director_.NotifyUserActivity();
    if (pressed && !self->scenarios_.IsActive() && self->sd_media_.IsVisible(MediaLayer::kForeground)) {
        self->sd_media_.Hide(MediaLayer::kForeground);
    }
    self->eyes_.OnTouch(pt.x, pt.y, pressed);
    if (self->touch_audio_cb_) {
        self->touch_audio_cb_(pt.x, pt.y, pressed, self->width_);
    }
    if (pressed) {
        self->touch_wake_requested_.store(true, std::memory_order_release);
    }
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

void DeskbotLcdDisplay::SetChatMessage(const char* /*role*/, const char* /*content*/) {
    // Text subtitles disabled per user request (never display dialogue or wake prompt text on AMOLED)
}

void DeskbotLcdDisplay::SetStatus(const char* /*status*/) {
    // Status banner text disabled per user request
}

void DeskbotLcdDisplay::ShowNotification(const char* /*notification*/, int /*duration_ms*/) {
    // Toast notification text disabled per user request
}

void DeskbotLcdDisplay::ShowNotification(const std::string& /*notification*/, int /*duration_ms*/) {
    // Toast notification text disabled per user request
}

void DeskbotLcdDisplay::UpdateStatusBar(bool /*update_all*/) {
    // Top bar clock/status updates disabled to avoid hidden widget invalidations on AMOLED
}

void DeskbotLcdDisplay::SetDeviceUiState(deskbot::DeviceUiState state) {
    DisplayLockGuard lock(this);
    if (state != deskbot::DeviceUiState::kIdle) {
        idle_director_.NotifyUserActivity();
    }
    if (state == deskbot::DeviceUiState::kListening && !scenarios_.IsActive() &&
        sd_media_.IsVisible(MediaLayer::kForeground)) {
        sd_media_.Hide(MediaLayer::kForeground);
    }
    eyes_.SetDeviceState(state);
}

void DeskbotLcdDisplay::SetGazeLead(float gaze_x, float gaze_y, bool active) {
    DisplayLockGuard lock(this);
    if (scenarios_.IsControllingGaze()) {
        return;
    }
    if (active) {
        eyes_.SetGazeTarget(gaze_x, gaze_y, true);
    } else {
        eyes_.ClearGazeOverride();
    }
}

void DeskbotLcdDisplay::SetAudioRms(float rms) {
    // Lock-free handoff so the 24 kHz audio task never blocks on the LVGL display lock.
    pending_audio_rms_.store(rms, std::memory_order_release);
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

void DeskbotLcdDisplay::ApplyEyeTheme(const deskbot::EyeThemeDef& theme) {
    DisplayLockGuard lock(this);
    eyes_.ApplyEyeTheme(theme);
}

bool DeskbotLcdDisplay::PlayScenario(const char* name, uint32_t duration_ms) {
    const auto sc = deskbot::ScenarioFromName(name);
    if (sc == deskbot::ScenarioId::kNone) {
        return false;
    }
    DisplayLockGuard lock(this);
    idle_director_.NotifyUserActivity();
    return scenarios_.PlayScenario(sc, duration_ms, 25);
}

bool DeskbotLcdDisplay::PlayCustomScenario(const deskbot::ScenarioDef& def,
                                           uint32_t duration_ms,
                                           uint8_t priority) {
    DisplayLockGuard lock(this);
    idle_director_.NotifyUserActivity();
    return scenarios_.PlayCustomScenario(def, priority, duration_ms);
}

void DeskbotLcdDisplay::SetExternalScenarioPicker(
    deskbot::IdleDirector::ExternalScenarioPickerFn picker,
    void* user_data,
    uint8_t external_chance_pct) {
    DisplayLockGuard lock(this);
    idle_director_.SetExternalScenarioPicker(picker, user_data, external_chance_pct);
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

void DeskbotLcdDisplay::SetWeather(deskbot::WeatherCondition cond, int8_t temp_c, bool show_now) {
    DisplayLockGuard lock(this);
    scenarios_.SetWeather(cond, temp_c);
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

} // namespace deskbot_fw
