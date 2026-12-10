#include "deskbot_mic_recorder.h"

#include <dirent.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <vector>

namespace deskbot_fw {

namespace {

constexpr const char* kTag = "DeskbotMicRec";
constexpr const char* kRecordingsDir = "recordings";
constexpr uint64_t    kSdHeadroomBytes = 8ULL * 1024ULL * 1024ULL;
constexpr uint32_t    kRecTaskStackBytes = 6144U;

void WriteLe16(uint8_t* dst, uint16_t v) {
    dst[0] = static_cast<uint8_t>(v & 0xFFU);
    dst[1] = static_cast<uint8_t>((v >> 8) & 0xFFU);
}

void WriteLe32(uint8_t* dst, uint32_t v) {
    dst[0] = static_cast<uint8_t>(v & 0xFFU);
    dst[1] = static_cast<uint8_t>((v >> 8) & 0xFFU);
    dst[2] = static_cast<uint8_t>((v >> 16) & 0xFFU);
    dst[3] = static_cast<uint8_t>((v >> 24) & 0xFFU);
}

void BuildWavHeader(uint8_t hdr[44], uint32_t sample_rate, uint16_t channels, uint32_t data_bytes) {
    const uint16_t bits_per_sample = 16U;
    const uint16_t block_align = static_cast<uint16_t>(channels * (bits_per_sample / 8U));
    const uint32_t byte_rate = sample_rate * block_align;
    const uint32_t riff_size = 36U + data_bytes;

    std::memcpy(hdr + 0, "RIFF", 4);
    WriteLe32(hdr + 4, riff_size);
    std::memcpy(hdr + 8, "WAVE", 4);
    std::memcpy(hdr + 12, "fmt ", 4);
    WriteLe32(hdr + 16, 16U); // PCM fmt chunk size
    WriteLe16(hdr + 20, 1U);  // PCM linear
    WriteLe16(hdr + 22, channels);
    WriteLe32(hdr + 24, sample_rate);
    WriteLe32(hdr + 28, byte_rate);
    WriteLe16(hdr + 32, block_align);
    WriteLe16(hdr + 34, bits_per_sample);
    std::memcpy(hdr + 36, "data", 4);
    WriteLe32(hdr + 40, data_bytes);
}

bool EndsWithCaseInsensitive(const char* str, const char* suffix) {
    if (str == nullptr || suffix == nullptr) {
        return false;
    }
    const size_t slen = std::strlen(str);
    const size_t suflen = std::strlen(suffix);
    if (slen < suflen) {
        return false;
    }
    const char* tail = str + (slen - suflen);
    for (size_t i = 0; i < suflen; ++i) {
        if (std::tolower(static_cast<unsigned char>(tail[i])) !=
            std::tolower(static_cast<unsigned char>(suffix[i]))) {
            return false;
        }
    }
    return true;
}

std::string EscapeJsonString(const char* raw) {
    std::string out;
    if (raw == nullptr) {
        return out;
    }
    for (const char* p = raw; *p != '\0'; ++p) {
        const unsigned char c = static_cast<unsigned char>(*p);
        if (c == '"' || c == '\\') {
            out.push_back('\\');
            out.push_back(static_cast<char>(c));
        } else if (c >= 32U) {
            out.push_back(static_cast<char>(c));
        }
    }
    return out;
}

float RmsToDbfs(float rms) {
    const float clamped = std::max(rms, 1e-5f);
    return std::max(-96.0f, 20.0f * std::log10(clamped));
}

bool IsStereoMode(MicRecChannelMode mode) {
    return (mode == MicRecChannelMode::kMicRefStereo) ||
           (mode == MicRecChannelMode::kDualRawStereo);
}

} // namespace

DeskbotMicRecorder::~DeskbotMicRecorder() {
    if (codec_ != nullptr) {
        codec_->SetMicDebugTap(nullptr, nullptr);
    }
    StopRecording(true);
    if (ring_buf_ != nullptr) {
        std::free(ring_buf_);
        ring_buf_ = nullptr;
    }
    if (write_buf_ != nullptr) {
        std::free(write_buf_);
        write_buf_ = nullptr;
    }
    if (api_mutex_ != nullptr) {
        vSemaphoreDelete(api_mutex_);
        api_mutex_ = nullptr;
    }
}

const char* DeskbotMicRecorder::StateToName(MicRecState st) {
    switch (st) {
        case MicRecState::kRecording:  return "recording";
        case MicRecState::kFinalizing: return "finalizing";
        case MicRecState::kIdle:
        default:                       return "idle";
    }
}

const char* DeskbotMicRecorder::ModeToName(MicRecChannelMode mode) {
    switch (mode) {
        case MicRecChannelMode::kMicRefStereo:  return "mic_ref";
        case MicRecChannelMode::kDualRawStereo: return "dual_raw";
        case MicRecChannelMode::kMic1RawMono:   return "mic1";
        case MicRecChannelMode::kMic2RawMono:   return "mic2";
        case MicRecChannelMode::kRefMono:       return "ref";
        case MicRecChannelMode::kMicOutMono:
        default:                                return "mic_out";
    }
}

MicRecChannelMode DeskbotMicRecorder::ModeFromName(const char* name) {
    if (name == nullptr) {
        return MicRecChannelMode::kMicOutMono;
    }
    if (std::strcmp(name, "mic_ref") == 0 || std::strcmp(name, "stereo") == 0) {
        return MicRecChannelMode::kMicRefStereo;
    }
    if (std::strcmp(name, "dual_raw") == 0) {
        return MicRecChannelMode::kDualRawStereo;
    }
    if (std::strcmp(name, "mic1") == 0) {
        return MicRecChannelMode::kMic1RawMono;
    }
    if (std::strcmp(name, "mic2") == 0) {
        return MicRecChannelMode::kMic2RawMono;
    }
    if (std::strcmp(name, "ref") == 0 || std::strcmp(name, "echo_ref") == 0) {
        return MicRecChannelMode::kRefMono;
    }
    return MicRecChannelMode::kMicOutMono;
}

bool DeskbotMicRecorder::Init(DeskbotAudioCodec* codec, DeskbotSdStorage* sd) {
    if (initialized_) {
        return true;
    }
    if (codec == nullptr || sd == nullptr) {
        return false;
    }
    codec_ = codec;
    sd_ = sd;

    api_mutex_ = xSemaphoreCreateMutex();
    if (api_mutex_ == nullptr) {
        ESP_LOGE(kTag, "Failed to create mic recorder mutex");
        return false;
    }

    ring_buf_ = static_cast<int16_t*>(
        heap_caps_malloc(sizeof(int16_t) * kPrimaryRingSamples, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (ring_buf_ != nullptr) {
        ring_cap_ = kPrimaryRingSamples;
    } else {
        ring_buf_ = static_cast<int16_t*>(std::malloc(sizeof(int16_t) * kFallbackRingSamples));
        ring_cap_ = kFallbackRingSamples;
    }
    if (ring_buf_ == nullptr) {
        ESP_LOGE(kTag, "Failed to allocate mic recorder ring buffer");
        return false;
    }
    ring_mask_ = ring_cap_ - 1U;
    std::memset(ring_buf_, 0, sizeof(int16_t) * ring_cap_);

    write_buf_ = static_cast<int16_t*>(
        heap_caps_malloc(sizeof(int16_t) * kPrimaryWriteSamples, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (write_buf_ != nullptr) {
        write_buf_cap_ = kPrimaryWriteSamples;
    } else {
        write_buf_ = static_cast<int16_t*>(std::malloc(sizeof(int16_t) * kFallbackWriteSamples));
        write_buf_cap_ = kFallbackWriteSamples;
    }
    if (write_buf_ == nullptr) {
        ESP_LOGE(kTag, "Failed to allocate mic recorder write chunk buffer");
        return false;
    }

    CleanupStaleTmpFiles();

    const BaseType_t rc = xTaskCreatePinnedToCore(
        TaskEntry, "deskbot_mic_rec", kRecTaskStackBytes, this, 2, &rec_task_, 0);
    if (rc != pdPASS || rec_task_ == nullptr) {
        ESP_LOGE(kTag, "Failed to create deskbot_mic_rec task");
        return false;
    }

    initialized_ = true;
    codec_->SetMicDebugTap(&DeskbotMicRecorder::CodecTapBridge, this);
    ESP_LOGI(kTag, "Mic debug recorder ready (ring=%lu samples, write_chunk=%u samples, sr=%d Hz)",
             static_cast<unsigned long>(ring_cap_),
             static_cast<unsigned>(write_buf_cap_),
             codec_->input_sample_rate());
    return true;
}

void DeskbotMicRecorder::CleanupStaleTmpFiles() {
    if (sd_ == nullptr || !sd_->IsMounted()) {
        return;
    }
    char dir_path[160]{};
    if (!DeskbotSdStorage::BuildSafePath(kRecordingsDir, dir_path, sizeof(dir_path))) {
        return;
    }
    SemaphoreHandle_t mtx = sd_->GetIoMutex();
    if (mtx == nullptr || xSemaphoreTake(mtx, pdMS_TO_TICKS(500)) != pdTRUE) {
        return;
    }
    DIR* dir = opendir(dir_path);
    if (dir != nullptr) {
        struct dirent* ent = nullptr;
        while ((ent = readdir(dir)) != nullptr) {
            if (EndsWithCaseInsensitive(ent->d_name, ".tmp")) {
                char full[224]{};
                if (std::snprintf(full, sizeof(full), "%s/%s", dir_path, ent->d_name) < static_cast<int>(sizeof(full))) {
                    if (std::remove(full) == 0) {
                        ESP_LOGW(kTag, "Removed stale recording temp file: %s", full);
                    }
                }
            }
        }
        closedir(dir);
    }
    xSemaphoreGive(mtx);
}

void DeskbotMicRecorder::CodecTapBridge(const int16_t* pcm,
                                        size_t samples,
                                        uint8_t channels,
                                        void* user_data) {
    auto* self = static_cast<DeskbotMicRecorder*>(user_data);
    if (self != nullptr) {
        self->PushFromAudioTask(pcm, samples, channels);
    }
}

void DeskbotMicRecorder::PushFromAudioTask(const int16_t* pcm, size_t samples, uint8_t channels) {
    if (!initialized_ || pcm == nullptr || samples == 0U) {
        return;
    }
    const uint32_t ch = std::max<uint32_t>(1U, channels);
    const uint32_t in_frames = static_cast<uint32_t>(samples / ch);
    if (in_frames == 0U) {
        return;
    }

    const int64_t now_us = esp_timer_get_time();

    const bool has_quad = (ch >= 4U);

    // 1. Always update lightweight 4-channel metering accumulators (zero allocations, zero blocking)
    for (uint32_t f = 0U; f < in_frames; ++f) {
        const size_t idx = static_cast<size_t>(f) * ch;
        const int32_t m1_s = pcm[idx];
        const int32_t m2_s = has_quad ? pcm[idx + 1U] : 0;
        const int32_t mout_s = has_quad ? pcm[idx + 2U] : pcm[idx];
        const int32_t ref_s = has_quad ? pcm[idx + 3U] : ((ch >= 2U) ? pcm[idx + 1U] : 0);

        const int32_t abs_m1 = (m1_s < 0) ? -m1_s : m1_s;
        if (abs_m1 > win_m1_peak_) win_m1_peak_ = abs_m1;
        win_m1_sum_ += m1_s;
        const double m1_norm = static_cast<double>(m1_s) / 32768.0;
        win_m1_sum_sq_ += m1_norm * m1_norm;

        if (has_quad) {
            const int32_t abs_m2 = (m2_s < 0) ? -m2_s : m2_s;
            if (abs_m2 > win_m2_peak_) win_m2_peak_ = abs_m2;
            win_m2_sum_ += m2_s;
            const double m2_norm = static_cast<double>(m2_s) / 32768.0;
            win_m2_sum_sq_ += m2_norm * m2_norm;
        }

        const int32_t abs_mic = (mout_s < 0) ? -mout_s : mout_s;
        if (abs_mic > win_mic_peak_) win_mic_peak_ = abs_mic;
        if (abs_mic >= kClipThreshold) win_mic_clips_++;
        win_mic_sum_ += mout_s;
        const double mic_norm = static_cast<double>(mout_s) / 32768.0;
        win_mic_sum_sq_ += mic_norm * mic_norm;

        if (has_quad || ch >= 2U) {
            const int32_t abs_ref = (ref_s < 0) ? -ref_s : ref_s;
            if (abs_ref > win_ref_peak_) win_ref_peak_ = abs_ref;
            if (abs_ref >= kClipThreshold) win_ref_clips_++;
            const double ref_norm = static_cast<double>(ref_s) / 32768.0;
            win_ref_sum_sq_ += ref_norm * ref_norm;

            if (abs_ref >= kTtsRefActiveThreshold) {
                if (abs_mic > win_tts_mic_peak_) win_tts_mic_peak_ = abs_mic;
                if (abs_ref > win_tts_ref_peak_) win_tts_ref_peak_ = abs_ref;
                if (abs_mic >= kClipThreshold) win_tts_mic_clips_++;
            }
        }
    }
    win_frames_ += in_frames;

    if (win_frames_ >= kMeterWindowFrames) {
        const float n = static_cast<float>(win_frames_);
        const float m1_rms = static_cast<float>(std::sqrt(win_m1_sum_sq_ / n));
        const float m2_rms = has_quad ? static_cast<float>(std::sqrt(win_m2_sum_sq_ / n)) : 0.0f;
        const float mic_rms = static_cast<float>(std::sqrt(win_mic_sum_sq_ / n));
        const float ref_rms = (has_quad || ch >= 2U) ? static_cast<float>(std::sqrt(win_ref_sum_sq_ / n)) : 0.0f;
        uint32_t meas_sr = 0U;
        if (last_win_end_us_ > 0LL) {
            const int64_t dt_us = now_us - last_win_end_us_;
            if (dt_us > 10000LL && dt_us < 500000LL) {
                meas_sr = static_cast<uint32_t>((static_cast<int64_t>(win_frames_) * 1000000LL) / dt_us);
            }
        }
        last_win_end_us_ = now_us;

        taskENTER_CRITICAL(&meter_mux_);
        live_stats_.mic1_rms = m1_rms;
        live_stats_.mic1_dbfs = RmsToDbfs(m1_rms);
        live_stats_.mic1_dc_offset = static_cast<float>(win_m1_sum_) / n;
        live_stats_.mic1_peak = win_m1_peak_;
        if (win_m1_peak_ > live_stats_.mic1_peak_hold) live_stats_.mic1_peak_hold = win_m1_peak_;

        live_stats_.mic2_rms = m2_rms;
        live_stats_.mic2_dbfs = RmsToDbfs(m2_rms);
        live_stats_.mic2_dc_offset = static_cast<float>(win_m2_sum_) / n;
        live_stats_.mic2_peak = win_m2_peak_;
        if (win_m2_peak_ > live_stats_.mic2_peak_hold) live_stats_.mic2_peak_hold = win_m2_peak_;

        live_stats_.mic_rms = mic_rms;
        live_stats_.mic_dbfs = RmsToDbfs(mic_rms);
        live_stats_.mic_dc_offset = static_cast<float>(win_mic_sum_) / n;
        live_stats_.mic_peak = win_mic_peak_;
        if (win_mic_peak_ > live_stats_.mic_peak_hold) live_stats_.mic_peak_hold = win_mic_peak_;
        live_stats_.mic_clips_window = win_mic_clips_;
        live_stats_.mic_clips_total += win_mic_clips_;

        live_stats_.ref_rms = ref_rms;
        live_stats_.ref_dbfs = RmsToDbfs(ref_rms);
        live_stats_.ref_peak = win_ref_peak_;
        if (win_ref_peak_ > live_stats_.ref_peak_hold) live_stats_.ref_peak_hold = win_ref_peak_;
        live_stats_.ref_clips_window = win_ref_clips_;
        live_stats_.ref_clips_total += win_ref_clips_;
        if (win_ref_clips_ >= kRefClipBurstMinSamples) {
            live_stats_.last_ref_clip_burst_us = now_us;
        }
        if (win_tts_mic_peak_ > live_stats_.tts_mic_peak_hold) live_stats_.tts_mic_peak_hold = win_tts_mic_peak_;
        if (win_tts_ref_peak_ > live_stats_.tts_ref_peak_hold) live_stats_.tts_ref_peak_hold = win_tts_ref_peak_;
        live_stats_.tts_mic_clips += win_tts_mic_clips_;

        if (meas_sr > 0U) {
            live_stats_.measured_sr_hz = meas_sr;
        }
        live_stats_.last_tap_us = now_us;
        taskEXIT_CRITICAL(&meter_mux_);

        win_frames_ = 0U;
        win_m1_sum_sq_ = 0.0;
        win_m1_sum_ = 0LL;
        win_m1_peak_ = 0;
        win_m2_sum_sq_ = 0.0;
        win_m2_sum_ = 0LL;
        win_m2_peak_ = 0;
        win_mic_sum_sq_ = 0.0;
        win_mic_sum_ = 0LL;
        win_mic_peak_ = 0;
        win_mic_clips_ = 0U;
        win_ref_sum_sq_ = 0.0;
        win_ref_peak_ = 0;
        win_ref_clips_ = 0U;
        win_tts_mic_peak_ = 0;
        win_tts_ref_peak_ = 0;
        win_tts_mic_clips_ = 0U;
    } else {
        taskENTER_CRITICAL(&meter_mux_);
        live_stats_.last_tap_us = now_us;
        taskEXIT_CRITICAL(&meter_mux_);
    }

    // 2. If recording is active, push selected channel(s) into lock-free PSRAM ring buffer
    if (!recording_active_.load(std::memory_order_acquire)) {
        return;
    }

    const MicRecChannelMode mode = active_mode_.load(std::memory_order_relaxed);
    const uint32_t out_ch = IsStereoMode(mode) ? 2U : 1U;

    uint32_t head = ring_head_.load(std::memory_order_relaxed);
    const uint32_t tail = ring_tail_.load(std::memory_order_acquire);
    const uint32_t used = head - tail;
    const uint32_t free_samples = (ring_cap_ > used) ? (ring_cap_ - used) : 0U;
    const uint32_t free_frames = free_samples / out_ch;
    const uint32_t frames_to_write = std::min(in_frames, free_frames);

    if (frames_to_write < in_frames) {
        ring_drops_.fetch_add(in_frames - frames_to_write, std::memory_order_relaxed);
    }
    if (frames_to_write == 0U) {
        return;
    }

    for (uint32_t f = 0U; f < frames_to_write; ++f) {
        const size_t src = static_cast<size_t>(f) * ch;
        const int16_t m1 = pcm[src];
        const int16_t m2 = has_quad ? pcm[src + 1U] : 0;
        const int16_t mout = has_quad ? pcm[src + 2U] : m1;
        const int16_t ref = has_quad ? pcm[src + 3U] : ((ch >= 2U) ? pcm[src + 1U] : 0);

        switch (mode) {
            case MicRecChannelMode::kMicRefStereo:
                ring_buf_[head & ring_mask_] = mout;
                head++;
                ring_buf_[head & ring_mask_] = ref;
                head++;
                break;
            case MicRecChannelMode::kDualRawStereo:
                ring_buf_[head & ring_mask_] = m1;
                head++;
                ring_buf_[head & ring_mask_] = m2;
                head++;
                break;
            case MicRecChannelMode::kMic1RawMono:
                ring_buf_[head & ring_mask_] = m1;
                head++;
                break;
            case MicRecChannelMode::kMic2RawMono:
                ring_buf_[head & ring_mask_] = m2;
                head++;
                break;
            case MicRecChannelMode::kRefMono:
                ring_buf_[head & ring_mask_] = ref;
                head++;
                break;
            case MicRecChannelMode::kMicOutMono:
            default:
                ring_buf_[head & ring_mask_] = mout;
                head++;
                break;
        }
    }
    ring_head_.store(head, std::memory_order_release);

    if ((head - tail) >= 2048U && rec_task_ != nullptr) {
        xTaskNotifyGive(rec_task_);
    }
}

bool DeskbotMicRecorder::BuildRecordingPath(const char* custom_name, char* out_rel, size_t out_sz) {
    if (out_rel == nullptr || out_sz < 32U) {
        return false;
    }
    if (custom_name != nullptr && custom_name[0] != '\0') {
        char clean[48]{};
        size_t pos = 0U;
        for (const char* p = custom_name; *p != '\0' && pos < 40U; ++p) {
            const unsigned char c = static_cast<unsigned char>(*p);
            if (std::isalnum(c) || c == '_' || c == '-') {
                clean[pos++] = static_cast<char>(c);
            } else if (c == '.' && pos > 0U) {
                if (EndsWithCaseInsensitive(p, ".wav")) {
                    break;
                }
                clean[pos++] = '_';
            } else if (c == ' ') {
                clean[pos++] = '_';
            }
        }
        clean[pos] = '\0';
        if (pos > 0U) {
            const int n = std::snprintf(out_rel, out_sz, "%s/%s.wav", kRecordingsDir, clean);
            return (n > 0) && (static_cast<size_t>(n) < out_sz);
        }
    }

    const std::time_t now_t = std::time(nullptr);
    if (now_t >= 1704067200) {
        struct tm tm_now{};
        localtime_r(&now_t, &tm_now);
        const int n = std::snprintf(
            out_rel, out_sz, "%s/mic_%04d%02d%02d_%02d%02d%02d.wav",
            kRecordingsDir,
            tm_now.tm_year + 1900, tm_now.tm_mon + 1, tm_now.tm_mday,
            tm_now.tm_hour, tm_now.tm_min, tm_now.tm_sec);
        return (n > 0) && (static_cast<size_t>(n) < out_sz);
    }

    const uint32_t up_s = static_cast<uint32_t>(esp_timer_get_time() / 1000000LL);
    const uint32_t seq = ++seq_counter_;
    const int n = std::snprintf(
        out_rel, out_sz, "%s/mic_%lus_%lu.wav",
        kRecordingsDir,
        static_cast<unsigned long>(up_s),
        static_cast<unsigned long>(seq));
    return (n > 0) && (static_cast<size_t>(n) < out_sz);
}

bool DeskbotMicRecorder::StartRecording(uint32_t max_duration_sec,
                                        MicRecChannelMode mode,
                                        const char* custom_name,
                                        std::string& out_path,
                                        std::string& out_err) {
    out_path.clear();
    out_err.clear();

    if (!initialized_ || api_mutex_ == nullptr || rec_task_ == nullptr || codec_ == nullptr) {
        out_err = "Mic recorder not initialized";
        return false;
    }
    if (sd_ == nullptr || !sd_->IsMounted()) {
        out_err = "microSD is not mounted";
        return false;
    }
    if (state_.load(std::memory_order_acquire) != MicRecState::kIdle) {
        out_err = "Recording already in progress";
        return false;
    }

    const uint32_t dur_sec = std::clamp<uint32_t>(
        (max_duration_sec == 0U) ? 15U : max_duration_sec, 1U, 300U);
    const uint32_t sr = (codec_->input_sample_rate() > 0)
                            ? static_cast<uint32_t>(codec_->input_sample_rate())
                            : 24000U;
    const uint8_t out_ch = IsStereoMode(mode) ? 2U : 1U;
    const uint64_t est_bytes = static_cast<uint64_t>(dur_sec) * sr * out_ch * sizeof(int16_t) + 64ULL;

    sd_->RefreshSpaceInfo();
    const auto sd_info = sd_->GetInfo();
    if (sd_info.free_bytes < est_bytes + kSdHeadroomBytes) {
        out_err = "Insufficient microSD free space (<8MB headroom)";
        return false;
    }

    char rel_path[96]{};
    if (!BuildRecordingPath(custom_name, rel_path, sizeof(rel_path))) {
        out_err = "Failed to build recording file path";
        return false;
    }

    if (xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(300)) != pdTRUE) {
        out_err = "Recorder busy";
        return false;
    }
    if (state_.load(std::memory_order_acquire) != MicRecState::kIdle) {
        xSemaphoreGive(api_mutex_);
        out_err = "Recording already in progress";
        return false;
    }

    ring_head_.store(0U, std::memory_order_relaxed);
    ring_tail_.store(0U, std::memory_order_relaxed);
    ring_drops_.store(0U, std::memory_order_relaxed);

    pending_duration_sec_ = dur_sec;
    pending_sample_rate_ = sr;
    pending_channels_ = out_ch;
    pending_mode_ = mode;
    std::snprintf(active_path_, sizeof(active_path_), "%s", rel_path);
    active_duration_limit_sec_ = dur_sec;
    active_sample_rate_ = sr;
    active_channels_ = out_ch;
    bytes_written_ = 0U;
    elapsed_ms_ = 0U;
    last_error_[0] = '\0';

    stop_requested_.store(false, std::memory_order_release);
    start_failed_.store(false, std::memory_order_release);
    start_requested_.store(true, std::memory_order_release);
    xSemaphoreGive(api_mutex_);

    xTaskNotifyGive(rec_task_);

    const int64_t wait_deadline = esp_timer_get_time() + 1500000LL;
    while (esp_timer_get_time() < wait_deadline) {
        const auto st = state_.load(std::memory_order_acquire);
        if (st == MicRecState::kRecording) {
            out_path = rel_path;
            return true;
        }
        if (start_failed_.load(std::memory_order_acquire)) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(15));
    }

    if (xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(100)) == pdTRUE) {
        out_err = (last_error_[0] != '\0') ? last_error_ : "Timed out starting recording";
        xSemaphoreGive(api_mutex_);
    } else {
        out_err = "Timed out starting recording";
    }
    return false;
}

void DeskbotMicRecorder::StopRecording(bool wait_finalized) {
    if (!initialized_) {
        return;
    }
    recording_active_.store(false, std::memory_order_release);
    stop_requested_.store(true, std::memory_order_release);
    if (rec_task_ != nullptr) {
        xTaskNotifyGive(rec_task_);
    }
    if (wait_finalized) {
        const int64_t deadline = esp_timer_get_time() + 2500000LL;
        while (state_.load(std::memory_order_acquire) != MicRecState::kIdle &&
               esp_timer_get_time() < deadline) {
            vTaskDelay(pdMS_TO_TICKS(20));
        }
    }
}

void DeskbotMicRecorder::ResetPeakAndClips() {
    taskENTER_CRITICAL(&meter_mux_);
    live_stats_.mic1_peak_hold = 0;
    live_stats_.mic2_peak_hold = 0;
    live_stats_.mic_peak_hold = 0;
    live_stats_.ref_peak_hold = 0;
    live_stats_.mic_clips_window = 0U;
    live_stats_.mic_clips_total = 0U;
    live_stats_.ref_clips_window = 0U;
    live_stats_.ref_clips_total = 0U;
    live_stats_.last_ref_clip_burst_us = 0LL;
    live_stats_.tts_mic_peak_hold = 0;
    live_stats_.tts_ref_peak_hold = 0;
    live_stats_.tts_mic_clips = 0U;
    taskEXIT_CRITICAL(&meter_mux_);
}

bool DeskbotMicRecorder::IsActivePath(const char* rel_path) const {
    if (rel_path == nullptr || rel_path[0] == '\0' || !IsRecording()) {
        return false;
    }
    bool match = false;
    if (api_mutex_ != nullptr && xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(50)) == pdTRUE) {
        match = (std::strcmp(active_path_, rel_path) == 0);
        xSemaphoreGive(api_mutex_);
    }
    return match;
}

MicLiveStats DeskbotMicRecorder::GetLiveStats() const {
    MicLiveStats snap{};
    taskENTER_CRITICAL(&meter_mux_);
    snap = live_stats_;
    taskEXIT_CRITICAL(&meter_mux_);
    return snap;
}

std::string DeskbotMicRecorder::GetStatusJson() const {
    const MicLiveStats st = GetLiveStats();
    const int64_t now_us = esp_timer_get_time();
    const bool tap_fresh = (st.last_tap_us > 0LL) && ((now_us - st.last_tap_us) < 600000LL);
    const bool input_active = tap_fresh && (codec_ == nullptr || codec_->input_enabled());
    const int cfg_sr = (codec_ != nullptr) ? codec_->input_sample_rate() : 24000;
    const int cfg_ch = (codec_ != nullptr) ? codec_->input_channels() : 2;
    const int spk_vol = (codec_ != nullptr) ? codec_->output_volume() : 70;
    const MicConfigNvs mcfg = (codec_ != nullptr) ? codec_->GetMicConfig() : MakeDefaultMicConfig();
    const MicRecState rec_state = state_.load(std::memory_order_acquire);
    const uint32_t drops = ring_drops_.load(std::memory_order_acquire);

    char active_path[96]{};
    char last_path[96]{};
    char last_err[128]{};
    uint32_t dur_lim = 15U;
    uint32_t bytes_wr = 0U;
    uint32_t el_ms = 0U;
    uint32_t l_bytes = 0U;
    uint32_t l_dur_ms = 0U;
    uint32_t l_drops = 0U;
    MicRecChannelMode mode = active_mode_.load(std::memory_order_acquire);

    if (api_mutex_ != nullptr && xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(50)) == pdTRUE) {
        std::snprintf(active_path, sizeof(active_path), "%s", active_path_);
        std::snprintf(last_path, sizeof(last_path), "%s", last_path_);
        std::snprintf(last_err, sizeof(last_err), "%s", last_error_);
        dur_lim = active_duration_limit_sec_;
        bytes_wr = bytes_written_;
        el_ms = elapsed_ms_;
        l_bytes = last_bytes_;
        l_dur_ms = last_duration_ms_;
        l_drops = last_drops_;
        xSemaphoreGive(api_mutex_);
    }

    const std::string esc_active = EscapeJsonString(active_path);
    const std::string esc_last = EscapeJsonString(last_path);
    const std::string esc_err = EscapeJsonString(last_err);
    const bool ref_clip_recent = (st.last_ref_clip_burst_us > 0LL) &&
                                 ((now_us - st.last_ref_clip_burst_us) < kRefClipRecentWindowUs);

    std::string out(1408, '\0');
    const int n = std::snprintf(
        out.data(), out.size(),
        "{\"state\":\"%s\",\"recording\":%s,\"sd_mounted\":%s,"
        "\"input_active\":%s,\"sample_rate\":%d,\"measured_sr\":%lu,\"input_channels\":%d,"
        "\"input_gain\":%.1f,\"mic_mode\":\"%s\",\"mic1_gain_db\":%.1f,\"mic2_gain_db\":%.1f,"
        "\"ref_gain_db\":%.1f,\"digital_gain_db\":%.1f,\"hpf_enabled\":%s,\"limiter_enabled\":%s,\"noise_gate_enabled\":%s,\"noise_gate_db\":%d,\"speaker_volume\":%d,"
        "\"mic1_rms\":%.4f,\"mic1_dbfs\":%.1f,\"mic1_peak\":%ld,\"mic1_peak_hold\":%ld,\"mic1_dc\":%.1f,"
        "\"mic2_rms\":%.4f,\"mic2_dbfs\":%.1f,\"mic2_peak\":%ld,\"mic2_peak_hold\":%ld,\"mic2_dc\":%.1f,"
        "\"mic_rms\":%.4f,\"mic_dbfs\":%.1f,\"mic_peak\":%ld,\"mic_peak_hold\":%ld,\"mic_dc\":%.1f,\"mic_clips\":%lu,"
        "\"ref_rms\":%.4f,\"ref_dbfs\":%.1f,\"ref_peak\":%ld,\"ref_peak_hold\":%ld,\"ref_clips\":%lu,\"ref_clips_win\":%lu,\"ref_clip_recent\":%s,"
        "\"tts_mic_peak_hold\":%ld,\"tts_ref_peak_hold\":%ld,\"tts_mic_clips\":%lu,"
        "\"mode\":\"%s\",\"active_path\":\"%s\",\"duration_limit_sec\":%lu,"
        "\"elapsed_ms\":%lu,\"bytes_written\":%lu,\"ring_drops\":%lu,"
        "\"last_path\":\"%s\",\"last_bytes\":%lu,\"last_duration_ms\":%lu,\"last_drops\":%lu,"
        "\"last_error\":\"%s\",\"stack_free\":%lu}",
        StateToName(rec_state),
        (rec_state != MicRecState::kIdle) ? "true" : "false",
        (sd_ != nullptr && sd_->IsMounted()) ? "true" : "false",
        input_active ? "true" : "false",
        cfg_sr,
        static_cast<unsigned long>(st.measured_sr_hz),
        cfg_ch,
        static_cast<double>(mcfg.mic1_gain_db),
        MicModeToName(static_cast<MicInputMode>(mcfg.mic_mode)),
        static_cast<double>(mcfg.mic1_gain_db),
        static_cast<double>(mcfg.mic2_gain_db),
        static_cast<double>(mcfg.ref_gain_db),
        static_cast<double>(mcfg.digital_gain_db),
        (mcfg.hpf_enabled != 0U) ? "true" : "false",
        (mcfg.limiter_enabled != 0U) ? "true" : "false",
        (mcfg.noise_gate_enabled != 0U) ? "true" : "false",
        static_cast<int>(mcfg.noise_gate_db),
        spk_vol,
        static_cast<double>(st.mic1_rms),
        static_cast<double>(st.mic1_dbfs),
        static_cast<long>(st.mic1_peak),
        static_cast<long>(st.mic1_peak_hold),
        static_cast<double>(st.mic1_dc_offset),
        static_cast<double>(st.mic2_rms),
        static_cast<double>(st.mic2_dbfs),
        static_cast<long>(st.mic2_peak),
        static_cast<long>(st.mic2_peak_hold),
        static_cast<double>(st.mic2_dc_offset),
        static_cast<double>(st.mic_rms),
        static_cast<double>(st.mic_dbfs),
        static_cast<long>(st.mic_peak),
        static_cast<long>(st.mic_peak_hold),
        static_cast<double>(st.mic_dc_offset),
        static_cast<unsigned long>(st.mic_clips_total),
        static_cast<double>(st.ref_rms),
        static_cast<double>(st.ref_dbfs),
        static_cast<long>(st.ref_peak),
        static_cast<long>(st.ref_peak_hold),
        static_cast<unsigned long>(st.ref_clips_total),
        static_cast<unsigned long>(st.ref_clips_window),
        ref_clip_recent ? "true" : "false",
        static_cast<long>(st.tts_mic_peak_hold),
        static_cast<long>(st.tts_ref_peak_hold),
        static_cast<unsigned long>(st.tts_mic_clips),
        ModeToName(mode),
        esc_active.c_str(),
        static_cast<unsigned long>(dur_lim),
        static_cast<unsigned long>(el_ms),
        static_cast<unsigned long>(bytes_wr),
        static_cast<unsigned long>(drops),
        esc_last.c_str(),
        static_cast<unsigned long>(l_bytes),
        static_cast<unsigned long>(l_dur_ms),
        static_cast<unsigned long>(l_drops),
        esc_err.c_str(),
        static_cast<unsigned long>(stack_hwm_.load(std::memory_order_acquire)));
    if (n > 0 && static_cast<size_t>(n) < out.size()) {
        out.resize(static_cast<size_t>(n));
    } else {
        out.resize(std::strlen(out.c_str()));
    }
    return out;
}

std::string DeskbotMicRecorder::ListRecordingsJson(size_t max_items) const {
    if (sd_ == nullptr || !sd_->IsMounted()) {
        return "[]";
    }
    char dir_path[160]{};
    if (!DeskbotSdStorage::BuildSafePath(kRecordingsDir, dir_path, sizeof(dir_path))) {
        return "[]";
    }

    struct RecEntry {
        std::string name;
        uint64_t    size = 0ULL;
        int64_t     mtime = 0LL;
    };
    std::vector<RecEntry> entries;

    SemaphoreHandle_t mtx = sd_->GetIoMutex();
    if (mtx == nullptr || xSemaphoreTake(mtx, pdMS_TO_TICKS(400)) != pdTRUE) {
        return "[]";
    }
    DIR* dir = opendir(dir_path);
    if (dir != nullptr) {
        struct dirent* ent = nullptr;
        size_t scanned = 0U;
        while ((ent = readdir(dir)) != nullptr && scanned < 120U) {
            scanned++;
            if (ent->d_name[0] == '.' || !EndsWithCaseInsensitive(ent->d_name, ".wav")) {
                continue;
            }
            char child_full[224]{};
            const int n = std::snprintf(child_full, sizeof(child_full), "%s/%.63s", dir_path, ent->d_name);
            if (n <= 0 || static_cast<size_t>(n) >= sizeof(child_full)) {
                continue;
            }
            struct stat st{};
            if (stat(child_full, &st) == 0 && S_ISREG(st.st_mode)) {
                entries.push_back(RecEntry{
                    std::string(ent->d_name),
                    static_cast<uint64_t>(st.st_size),
                    static_cast<int64_t>(st.st_mtime),
                });
            }
        }
        closedir(dir);
    }
    xSemaphoreGive(mtx);

    std::sort(entries.begin(), entries.end(), [](const RecEntry& a, const RecEntry& b) {
        if (a.mtime != b.mtime) {
            return a.mtime > b.mtime;
        }
        return a.name > b.name;
    });

    const size_t limit = std::min(max_items, entries.size());
    std::string out = "[";
    for (size_t i = 0U; i < limit; ++i) {
        if (i > 0U) {
            out += ",";
        }
        const std::string esc_name = EscapeJsonString(entries[i].name.c_str());
        char item[256]{};
        std::snprintf(item, sizeof(item),
                      "{\"name\":\"%s\",\"path\":\"%s/%s\",\"size\":%llu,\"mtime\":%lld}",
                      esc_name.c_str(),
                      kRecordingsDir,
                      esc_name.c_str(),
                      static_cast<unsigned long long>(entries[i].size),
                      static_cast<long long>(entries[i].mtime));
        out += item;
    }
    out += "]";
    return out;
}

void DeskbotMicRecorder::TaskEntry(void* arg) {
    auto* self = static_cast<DeskbotMicRecorder*>(arg);
    if (self != nullptr) {
        self->RunTaskLoop();
    }
    vTaskDelete(nullptr);
}

void DeskbotMicRecorder::RunTaskLoop() {
    while (true) {
        stack_hwm_.store(static_cast<uint32_t>(uxTaskGetStackHighWaterMark(nullptr)),
                         std::memory_order_release);

        if (!start_requested_.exchange(false, std::memory_order_acq_rel)) {
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(100));
            continue;
        }

        char rel_path[96]{};
        uint32_t dur_sec = 15U;
        uint32_t sr = 24000U;
        uint8_t ch = 1U;
        MicRecChannelMode mode = MicRecChannelMode::kMicOutMono;

        if (xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(200)) == pdTRUE) {
            std::snprintf(rel_path, sizeof(rel_path), "%s", active_path_);
            dur_sec = pending_duration_sec_;
            sr = pending_sample_rate_;
            ch = pending_channels_;
            mode = pending_mode_;
            xSemaphoreGive(api_mutex_);
        }

        char tmp_rel[112]{};
        char full_tmp[160]{};
        char full_dst[160]{};
        std::snprintf(tmp_rel, sizeof(tmp_rel), "%.95s.tmp", rel_path);

        if (!DeskbotSdStorage::BuildSafePath(tmp_rel, full_tmp, sizeof(full_tmp)) ||
            !DeskbotSdStorage::BuildSafePath(rel_path, full_dst, sizeof(full_dst))) {
            if (xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(100)) == pdTRUE) {
                std::snprintf(last_error_, sizeof(last_error_), "%s", "Path buffer overflow");
                xSemaphoreGive(api_mutex_);
            }
            start_failed_.store(true, std::memory_order_release);
            state_.store(MicRecState::kIdle, std::memory_order_release);
            continue;
        }

        char rec_dir_full[160]{};
        if (DeskbotSdStorage::BuildSafePath(kRecordingsDir, rec_dir_full, sizeof(rec_dir_full))) {
            mkdir(rec_dir_full, 0775);
        }

        FILE* fp = nullptr;
        uint8_t hdr[44]{};
        BuildWavHeader(hdr, sr, ch, 0U);
        bool open_ok = false;
        SemaphoreHandle_t sd_mtx = (sd_ != nullptr) ? sd_->GetIoMutex() : nullptr;

        if (sd_mtx != nullptr && xSemaphoreTake(sd_mtx, pdMS_TO_TICKS(500)) == pdTRUE) {
            fp = std::fopen(full_tmp, "wb");
            if (fp != nullptr) {
                open_ok = (std::fwrite(hdr, 1U, sizeof(hdr), fp) == sizeof(hdr));
                if (!open_ok) {
                    std::fclose(fp);
                    fp = nullptr;
                    std::remove(full_tmp);
                }
            }
            xSemaphoreGive(sd_mtx);
        }

        if (!open_ok || fp == nullptr) {
            if (xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(100)) == pdTRUE) {
                std::snprintf(last_error_, sizeof(last_error_), "%s", "Failed to open WAV temp file on SD");
                xSemaphoreGive(api_mutex_);
            }
            start_failed_.store(true, std::memory_order_release);
            state_.store(MicRecState::kIdle, std::memory_order_release);
            continue;
        }

        const uint32_t max_data_bytes = dur_sec * sr * ch * static_cast<uint32_t>(sizeof(int16_t));
        const int64_t start_us = esp_timer_get_time();
        const int64_t deadline_us = start_us + static_cast<int64_t>(dur_sec) * 1000000LL;

        active_mode_.store(mode, std::memory_order_release);
        state_.store(MicRecState::kRecording, std::memory_order_release);
        recording_active_.store(true, std::memory_order_release);

        ESP_LOGI(kTag, "Recording started: %s (mode=%s, sr=%luHz, ch=%u, max=%lus)",
                 rel_path, ModeToName(mode),
                 static_cast<unsigned long>(sr), static_cast<unsigned>(ch),
                 static_cast<unsigned long>(dur_sec));

        uint32_t data_bytes_written = 0U;
        bool io_err = false;
        const uint32_t ch_align = ch;

        auto flush_available = [&](bool drain_all) {
            while (!io_err && data_bytes_written < max_data_bytes) {
                const uint32_t tail = ring_tail_.load(std::memory_order_relaxed);
                const uint32_t head = ring_head_.load(std::memory_order_acquire);
                uint32_t avail = head - tail;
                avail = (avail / ch_align) * ch_align;
                if (avail == 0U) {
                    break;
                }
                if (!drain_all && avail < 1024U && esp_timer_get_time() < deadline_us &&
                    !stop_requested_.load(std::memory_order_acquire)) {
                    break;
                }
                const uint32_t rem_samples = (max_data_bytes - data_bytes_written) / sizeof(int16_t);
                const uint32_t rem_aligned = (rem_samples / ch_align) * ch_align;
                if (rem_aligned == 0U) {
                    break;
                }
                const uint32_t count = std::min<uint32_t>({avail, static_cast<uint32_t>(write_buf_cap_), rem_aligned});
                for (uint32_t i = 0U; i < count; ++i) {
                    write_buf_[i] = ring_buf_[(tail + i) & ring_mask_];
                }
                ring_tail_.store(tail + count, std::memory_order_release);

                const size_t chunk_bytes = static_cast<size_t>(count) * sizeof(int16_t);
                bool chunk_ok = false;
                if (xSemaphoreTake(sd_mtx, pdMS_TO_TICKS(500)) == pdTRUE) {
                    chunk_ok = (std::fwrite(write_buf_, 1U, chunk_bytes, fp) == chunk_bytes);
                    xSemaphoreGive(sd_mtx);
                }
                if (!chunk_ok) {
                    io_err = true;
                    if (sd_ != nullptr) {
                        sd_->ReportIoError();
                    }
                    break;
                }
                data_bytes_written += static_cast<uint32_t>(chunk_bytes);
            }
        };

        while (!stop_requested_.load(std::memory_order_acquire) && !io_err) {
            stack_hwm_.store(static_cast<uint32_t>(uxTaskGetStackHighWaterMark(nullptr)),
                             std::memory_order_release);

            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(40));
            flush_available(false);

            const int64_t now_us = esp_timer_get_time();
            if (xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(10)) == pdTRUE) {
                bytes_written_ = sizeof(hdr) + data_bytes_written;
                elapsed_ms_ = static_cast<uint32_t>(std::max<int64_t>(0LL, (now_us - start_us) / 1000LL));
                xSemaphoreGive(api_mutex_);
            }

            if (data_bytes_written >= max_data_bytes || now_us >= deadline_us) {
                break;
            }
        }

        recording_active_.store(false, std::memory_order_release);
        state_.store(MicRecState::kFinalizing, std::memory_order_release);

        if (!io_err) {
            flush_available(true);
        }

        const uint32_t total_dur_ms = static_cast<uint32_t>(
            std::max<int64_t>(0LL, (esp_timer_get_time() - start_us) / 1000LL));
        const uint32_t drops = ring_drops_.load(std::memory_order_acquire);
        bool saved_ok = false;
        char err_msg[128]{};

        if (data_bytes_written == 0U && !io_err) {
            std::snprintf(err_msg, sizeof(err_msg), "%s",
                          "No microphone input frames received (AudioInputTask inactive)");
            if (xSemaphoreTake(sd_mtx, pdMS_TO_TICKS(500)) == pdTRUE) {
                std::fclose(fp);
                std::remove(full_tmp);
                xSemaphoreGive(sd_mtx);
            } else {
                std::fclose(fp);
            }
        } else if (!io_err) {
            BuildWavHeader(hdr, sr, ch, data_bytes_written);
            if (xSemaphoreTake(sd_mtx, pdMS_TO_TICKS(1000)) == pdTRUE) {
                const bool seek_ok = (std::fseek(fp, 0L, SEEK_SET) == 0);
                const bool hdr_ok = seek_ok && (std::fwrite(hdr, 1U, sizeof(hdr), fp) == sizeof(hdr));
                std::fflush(fp);
                fsync(fileno(fp));
                std::fclose(fp);
                if (hdr_ok) {
                    std::remove(full_dst);
                    if (std::rename(full_tmp, full_dst) == 0) {
                        saved_ok = true;
                        sd_->ResetIoErrors();
                    } else {
                        std::remove(full_tmp);
                        sd_->ReportIoError();
                        std::snprintf(err_msg, sizeof(err_msg), "%s", "Atomic WAV rename failed");
                    }
                } else {
                    std::remove(full_tmp);
                    sd_->ReportIoError();
                    std::snprintf(err_msg, sizeof(err_msg), "%s", "Failed to finalize WAV header");
                }
                xSemaphoreGive(sd_mtx);
            } else {
                std::fclose(fp);
                std::snprintf(err_msg, sizeof(err_msg), "%s", "SD mutex timeout during WAV finalize");
            }
        } else {
            std::snprintf(err_msg, sizeof(err_msg), "%s", "SD write error while recording");
            if (xSemaphoreTake(sd_mtx, pdMS_TO_TICKS(500)) == pdTRUE) {
                std::fclose(fp);
                std::remove(full_tmp);
                xSemaphoreGive(sd_mtx);
            } else {
                std::fclose(fp);
            }
        }

        if (saved_ok && sd_ != nullptr) {
            sd_->RefreshSpaceInfo();
        }

        if (xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(100)) == pdTRUE) {
            if (saved_ok) {
                std::snprintf(last_path_, sizeof(last_path_), "%s", rel_path);
                last_bytes_ = sizeof(hdr) + data_bytes_written;
                last_duration_ms_ = total_dur_ms;
                last_drops_ = drops;
                last_error_[0] = '\0';
            } else {
                std::snprintf(last_error_, sizeof(last_error_), "%s", err_msg);
            }
            bytes_written_ = saved_ok ? (sizeof(hdr) + data_bytes_written) : 0U;
            elapsed_ms_ = total_dur_ms;
            active_path_[0] = '\0';
            xSemaphoreGive(api_mutex_);
        }

        if (saved_ok) {
            ESP_LOGI(kTag, "Recording saved: %s (%lu bytes, %lu ms, drops=%lu)",
                     rel_path,
                     static_cast<unsigned long>(sizeof(hdr) + data_bytes_written),
                     static_cast<unsigned long>(total_dur_ms),
                     static_cast<unsigned long>(drops));
        } else {
            ESP_LOGW(kTag, "Recording aborted (%s): %s", rel_path, err_msg);
        }

        state_.store(MicRecState::kIdle, std::memory_order_release);
    }
}

} // namespace deskbot_fw
