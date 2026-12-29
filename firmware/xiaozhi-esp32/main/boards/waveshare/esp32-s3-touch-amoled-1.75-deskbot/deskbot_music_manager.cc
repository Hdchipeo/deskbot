#include "deskbot_music_manager.h"

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <nvs.h>

#include <algorithm>
#include <cstring>

namespace deskbot_fw {

namespace {
constexpr const char* kTag = "DeskbotMusicMgr";
constexpr const char* kNvsNs = "deskbot_music";
constexpr const char* kNvsKey = "cfg_v1";
constexpr int64_t kTtsGateUs = 250000LL;
} // namespace

bool DeskbotMusicManager::Init(DeskbotAudioCodec* codec) {
    if (initialized_.load(std::memory_order_acquire)) {
        return true;
    }
    if (codec == nullptr) {
        return false;
    }
    codec_ = codec;
    config_ = LoadConfigFromNvs();
    auto_detect_enabled_.store(config_.auto_detect != 0U, std::memory_order_release);

    const uint32_t sr = (codec_->input_sample_rate() > 0)
                            ? static_cast<uint32_t>(codec_->input_sample_rate())
                            : 24000U;
    analyzer_.Init(sr, config_);
    latest_frame_ = analyzer_.GetFrame();
    latest_dbg_ = analyzer_.GetDebugMetrics();

    ring_head_.store(0U, std::memory_order_relaxed);
    ring_tail_.store(0U, std::memory_order_relaxed);
    ring_drops_.store(0U, std::memory_order_relaxed);

    // Pinned to Core 0 at priority 2 (above mn_detect=1 so music FFT doesn't lag behind, below audio_afe=3 / Wi-Fi).
    // RunTaskLoop() and MusicAnalyzer perform zero NVS/flash calls (NVS I/O runs only on caller threads),
    // and music_task_ is permanent — PSRAM stack frees 5,120 B of internal DMA SRAM without cutting audio buffers.
    BaseType_t rc = pdFAIL;
    bool music_stack_in_psram = false;
#if CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY
    rc = xTaskCreatePinnedToCoreWithCaps(
        TaskEntry, "deskbot_music", 5120, this, 2, &music_task_, 0,
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (rc == pdPASS && music_task_ != nullptr) {
        music_stack_in_psram = true;
    }
#endif
    if (rc != pdPASS || music_task_ == nullptr) {
        rc = xTaskCreatePinnedToCore(
            TaskEntry, "deskbot_music", 5120, this, 2, &music_task_, 0);
    }
    if (rc != pdPASS || music_task_ == nullptr) {
        ESP_LOGE(kTag, "Failed to create deskbot_music task");
        return false;
    }

    initialized_.store(true, std::memory_order_release);
    codec_->SetMusicInputTap(&DeskbotMusicManager::CodecTapBridge, this);

    ESP_LOGI(kTag, "DeskbotMusicManager ready (sr=%lu Hz, enabled=%u, auto=%u, sens=%u%%, amp=%u%%, stack=5120(%s))",
             static_cast<unsigned long>(sr),
             static_cast<unsigned>(config_.enabled),
             static_cast<unsigned>(config_.auto_detect),
             static_cast<unsigned>(config_.sensitivity_pct),
             static_cast<unsigned>(config_.dance_intensity_pct),
             music_stack_in_psram ? "psram" : "sram");
    return true;
}

void DeskbotMusicManager::CodecTapBridge(const int16_t* pcm,
                                         size_t samples,
                                         uint8_t channels,
                                         void* user_data) {
    auto* self = static_cast<DeskbotMusicManager*>(user_data);
    if (self != nullptr) {
        self->PushToRingFromAudioTask(pcm, samples, channels);
    }
}

void DeskbotMusicManager::PushToRingFromAudioTask(const int16_t* pcm,
                                                  size_t samples,
                                                  uint8_t channels) {
    if (!initialized_.load(std::memory_order_acquire) || pcm == nullptr || samples == 0U) {
        return;
    }
    if (suspended_.load(std::memory_order_acquire) ||
        !auto_detect_enabled_.load(std::memory_order_acquire)) {
        return;
    }

    const uint32_t ch = std::max<uint32_t>(1U, channels);
    const uint32_t in_frames = static_cast<uint32_t>(samples / ch);
    if (in_frames == 0U) {
        return;
    }

    // Store normalized stereo [MIC, Ref] pairs so consumer always pops aligned 2-ch blocks.
    uint32_t head = ring_head_.load(std::memory_order_relaxed);
    const uint32_t tail = ring_tail_.load(std::memory_order_acquire);
    const uint32_t used = head - tail;
    uint32_t prev_hwm = ring_hwm_.load(std::memory_order_relaxed);
    while (used > prev_hwm && !ring_hwm_.compare_exchange_weak(prev_hwm, used, std::memory_order_relaxed)) {
    }
    const uint32_t free_samples = (kRingSamples > used) ? (kRingSamples - used) : 0U;
    const uint32_t free_frames = free_samples / 2U;

    const uint32_t frames_to_write = std::min(in_frames, free_frames);
    if (frames_to_write < in_frames) {
        ring_drops_.fetch_add(1U, std::memory_order_relaxed);
    }
    if (frames_to_write == 0U) {
        return;
    }

    constexpr uint32_t kMask = kRingSamples - 1U;
    for (uint32_t f = 0U; f < frames_to_write; ++f) {
        const size_t src = static_cast<size_t>(f) * ch;
        const int16_t mic = pcm[src];
        const int16_t ref = (ch >= 2U) ? pcm[src + 1U] : 0;
        ring_buf_[head & kMask] = mic;
        head++;
        ring_buf_[head & kMask] = ref;
        head++;
    }
    ring_head_.store(head, std::memory_order_release);

    if (music_task_ != nullptr) {
        xTaskNotifyGive(music_task_);
    }
}

void DeskbotMusicManager::SetSuspended(bool suspended) {
    suspended_.store(suspended, std::memory_order_release);
}

void DeskbotMusicManager::SetExternalSelfAudio(bool self_audio_active) {
    external_self_audio_.store(self_audio_active, std::memory_order_release);
}

void DeskbotMusicManager::SetServoActivity(float activity01) {
    const float clamped = std::min(1.0f, std::max(0.0f, activity01));
    servo_activity_.store(clamped, std::memory_order_release);
}

void DeskbotMusicManager::ApplyConfig(const deskbot::MusicConfigNvs& cfg, bool persist_nvs) {
    deskbot::MusicConfigNvs clean = cfg;
    deskbot::FinalizeMusicConfig(clean);
    if (!deskbot::ValidateMusicConfig(clean)) {
        clean = deskbot::MakeDefaultMusicConfig();
    }
    taskENTER_CRITICAL(&frame_mux_);
    config_ = clean;
    taskEXIT_CRITICAL(&frame_mux_);
    auto_detect_enabled_.store(clean.auto_detect != 0U, std::memory_order_release);
    config_dirty_.store(true, std::memory_order_release);

    if (persist_nvs) {
        SaveConfigToNvs(clean);
    }
    if (music_task_ != nullptr) {
        xTaskNotifyGive(music_task_);
    }
}

void DeskbotMusicManager::RequestRecalibrate() {
    recalibrate_requested_.store(true, std::memory_order_release);
    if (music_task_ != nullptr) {
        xTaskNotifyGive(music_task_);
    }
}

deskbot::MusicConfigNvs DeskbotMusicManager::GetConfig() const {
    taskENTER_CRITICAL(&frame_mux_);
    const deskbot::MusicConfigNvs copy = config_;
    taskEXIT_CRITICAL(&frame_mux_);
    return copy;
}

deskbot::MusicFrame DeskbotMusicManager::GetLatestFrame() const {
    taskENTER_CRITICAL(&frame_mux_);
    const deskbot::MusicFrame copy = latest_frame_;
    taskEXIT_CRITICAL(&frame_mux_);
    return copy;
}

deskbot::MusicDebugMetrics DeskbotMusicManager::GetDebugMetrics() const {
    taskENTER_CRITICAL(&frame_mux_);
    const deskbot::MusicDebugMetrics copy = latest_dbg_;
    taskEXIT_CRITICAL(&frame_mux_);
    return copy;
}

void DeskbotMusicManager::TaskEntry(void* arg) {
    auto* self = static_cast<DeskbotMusicManager*>(arg);
    if (self != nullptr) {
        self->RunTaskLoop();
    }
}

void DeskbotMusicManager::RunTaskLoop() {
    constexpr uint32_t kMask = kRingSamples - 1U;
    bool logged_first_fft = false;
    deskbot::MusicDetectState prev_logged_state = deskbot::MusicDetectState::kIdleSilence;
    bool more_pending = false;

    while (true) {
        ulTaskNotifyTake(pdTRUE, more_pending ? pdMS_TO_TICKS(2) : pdMS_TO_TICKS(20));
        more_pending = false;

        if (config_dirty_.exchange(false, std::memory_order_acq_rel)) {
            const deskbot::MusicConfigNvs cfg = GetConfig();
            analyzer_.SetConfig(cfg);
        }
        if (recalibrate_requested_.exchange(false, std::memory_order_acq_rel)) {
            analyzer_.Reset();
            prev_logged_state = analyzer_.GetFrame().state;
            ESP_LOGI(kTag, "Recalibrated MusicAnalyzer after mic config change");
        }

        const bool susp = suspended_.load(std::memory_order_acquire);
        analyzer_.SetSuspended(susp);

        const bool recent_tts = (codec_ != nullptr) && codec_->HasRecentTts(kTtsGateUs);
        analyzer_.SetExternalSelfAudio(recent_tts || external_self_audio_.load(std::memory_order_acquire));
        analyzer_.SetServoActivity(servo_activity_.load(std::memory_order_acquire));

        bool updated = false;
        const uint32_t q_tail = ring_tail_.load(std::memory_order_relaxed);
        const uint32_t q_head = ring_head_.load(std::memory_order_acquire);
        const uint32_t q_avail = (q_head - q_tail) & ~1U;
        if (q_avail > (kDrainChunkSamples * 6U)) {
            const uint32_t keep_samples = kDrainChunkSamples * 4U;
            const uint32_t skip_tail = (q_head - keep_samples) & ~1U;
            ring_tail_.store(skip_tail, std::memory_order_release);
            ring_drops_.fetch_add(1U, std::memory_order_relaxed);
        }

        constexpr uint32_t kMaxChunksPerWake = 4U;
        uint32_t chunks_done = 0U;
        while (chunks_done < kMaxChunksPerWake) {
            const uint32_t tail = ring_tail_.load(std::memory_order_relaxed);
            const uint32_t head = ring_head_.load(std::memory_order_acquire);
            const uint32_t avail = (head - tail) & ~1U; // complete stereo pairs
            if (avail == 0U) {
                break;
            }
            const uint32_t count = std::min<uint32_t>(avail, static_cast<uint32_t>(kDrainChunkSamples));
            for (uint32_t i = 0U; i < count; ++i) {
                drain_buf_[i] = ring_buf_[(tail + i) & kMask];
            }
            ring_tail_.store(tail + count, std::memory_order_release);

            const int64_t t0_us = esp_timer_get_time();
            const bool chunk_updated = analyzer_.PushPcm(drain_buf_, count, 2U);
            const uint32_t elapsed_us = static_cast<uint32_t>(std::max<int64_t>(0, esp_timer_get_time() - t0_us));
            if (chunk_updated) {
                updated = true;
                const uint32_t prev_us = dsp_avg_us_.load(std::memory_order_relaxed);
                const uint32_t next_us = (prev_us == 0U) ? elapsed_us : ((prev_us * 7U + elapsed_us) / 8U);
                dsp_avg_us_.store(next_us, std::memory_order_release);
                uint32_t prev_max = dsp_max_us_.load(std::memory_order_relaxed);
                while (elapsed_us > prev_max &&
                       !dsp_max_us_.compare_exchange_weak(prev_max, elapsed_us, std::memory_order_relaxed)) {
                }
            }
            chunks_done++;
            if (chunks_done == 2U && (head - (tail + count)) >= 2U) {
                vTaskDelay(1);
            }
        }
        more_pending = (((ring_head_.load(std::memory_order_acquire) -
                            ring_tail_.load(std::memory_order_relaxed)) &
                           ~1U) > 0U);

        if (updated || susp) {
            const deskbot::MusicFrame mf = analyzer_.GetFrame();
            const deskbot::MusicDebugMetrics dbg = analyzer_.GetDebugMetrics();
            taskENTER_CRITICAL(&frame_mux_);
            latest_frame_ = mf;
            latest_dbg_ = dbg;
            taskEXIT_CRITICAL(&frame_mux_);
            mic_rms_.store(analyzer_.GetLatestMicRms(), std::memory_order_release);
            ref_rms_.store(analyzer_.GetLatestRefRms(), std::memory_order_release);
            noise_floor_rms_.store(dbg.noise_floor_rms, std::memory_order_release);
            psram_backed_.store(dbg.psram_backed, std::memory_order_release);
            if (mf.state != prev_logged_state) {
                ESP_LOGI(kTag,
                         "State: %s -> %s | bpm=%.1f meter=%s bar=%u/%u sub=%s sc=%.2f per=%.2f cnt=%.2f ton=%.2f bas=%.2f ons=%.2f pen=%.2f mic=%.4f nf=%.5f agc=%.1fx psram=%d vibe=%s",
                         deskbot::MusicDetectStateToName(prev_logged_state),
                         deskbot::MusicDetectStateToName(mf.state),
                         static_cast<double>(mf.bpm),
                         deskbot::TimeSignatureToName(mf.meter),
                         static_cast<unsigned>(mf.bar_beat + 1U),
                         static_cast<unsigned>(mf.beats_per_bar),
                         deskbot::BeatSubdivisionToName(mf.subdivision),
                         static_cast<double>(mf.music_score),
                         static_cast<double>(dbg.periodicity),
                         static_cast<double>(dbg.continuity),
                         static_cast<double>(dbg.tonality),
                         static_cast<double>(dbg.bass),
                         static_cast<double>(dbg.onset),
                         static_cast<double>(dbg.speech_pen),
                         static_cast<double>(dbg.raw_rms),
                         static_cast<double>(dbg.noise_floor_rms),
                         static_cast<double>(dbg.agc_gain),
                         dbg.psram_backed ? 1 : 0,
                         deskbot::MusicVibeToName(mf.vibe));
                prev_logged_state = mf.state;
            }
        }

        const uint32_t hwm_bytes = static_cast<uint32_t>(uxTaskGetStackHighWaterMark(nullptr));
        stack_hwm_.store(hwm_bytes, std::memory_order_release);
        if (updated && !logged_first_fft) {
            logged_first_fft = true;
            ESP_LOGI(kTag, "First music FFT frame processed (MusicStackFree=%lu bytes)",
                     static_cast<unsigned long>(hwm_bytes));
        }
    }
}

deskbot::MusicConfigNvs DeskbotMusicManager::LoadConfigFromNvs() {
    nvs_handle_t handle = 0;
    if (nvs_open(kNvsNs, NVS_READONLY, &handle) != ESP_OK) {
        return deskbot::MakeDefaultMusicConfig();
    }
    deskbot::MusicConfigNvs cfg{};
    size_t len = sizeof(cfg);
    const esp_err_t err = nvs_get_blob(handle, kNvsKey, &cfg, &len);
    nvs_close(handle);
    if (err != ESP_OK || len != sizeof(cfg) || !deskbot::ValidateMusicConfig(cfg)) {
        return deskbot::MakeDefaultMusicConfig();
    }
    return cfg;
}

void DeskbotMusicManager::SaveConfigToNvs(const deskbot::MusicConfigNvs& cfg) {
    if (!deskbot::ValidateMusicConfig(cfg)) {
        return;
    }
    nvs_handle_t handle = 0;
    if (nvs_open(kNvsNs, NVS_READWRITE, &handle) != ESP_OK) {
        return;
    }
    if (nvs_set_blob(handle, kNvsKey, &cfg, sizeof(cfg)) == ESP_OK) {
        nvs_commit(handle);
    }
    nvs_close(handle);
}

} // namespace deskbot_fw
