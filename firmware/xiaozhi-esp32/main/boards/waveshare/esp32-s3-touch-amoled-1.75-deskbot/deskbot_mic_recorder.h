#pragma once

#include "deskbot_audio_codec.h"
#include "deskbot_sd_storage.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <string>

namespace deskbot_fw {

enum class MicRecState : uint8_t {
    kIdle = 0,
    kRecording = 1,
    kFinalizing = 2,
};

enum class MicRecChannelMode : uint8_t {
    kMicOutMono = 0,    // Processed MIC_OUT (mono)
    kMicRefStereo = 1,  // Stereo: L=MIC_OUT, R=Echo REF
    kDualRawStereo = 2, // Stereo: L=MIC1 raw, R=MIC2 raw
    kMic1RawMono = 3,   // Raw MIC1 (mono)
    kMic2RawMono = 4,   // Raw MIC2 (mono)
    kRefMono = 5,       // Raw Echo REF (mono)
};

struct MicLiveStats {
    float    mic1_rms = 0.0f;
    float    mic1_dbfs = -96.0f;
    float    mic1_dc_offset = 0.0f;
    int32_t  mic1_peak = 0;
    int32_t  mic1_peak_hold = 0;

    float    mic2_rms = 0.0f;
    float    mic2_dbfs = -96.0f;
    float    mic2_dc_offset = 0.0f;
    int32_t  mic2_peak = 0;
    int32_t  mic2_peak_hold = 0;

    float    mic_rms = 0.0f;      // MIC_OUT
    float    mic_dbfs = -96.0f;
    float    mic_dc_offset = 0.0f;
    int32_t  mic_peak = 0;
    int32_t  mic_peak_hold = 0;
    uint32_t mic_clips_window = 0U;
    uint32_t mic_clips_total = 0U;

    float    ref_rms = 0.0f;      // MIC3 (Echo Reference)
    float    ref_dbfs = -96.0f;
    int32_t  ref_peak = 0;
    int32_t  ref_peak_hold = 0;
    uint32_t ref_clips_window = 0U;
    uint32_t ref_clips_total = 0U;
    int64_t  last_ref_clip_burst_us = 0LL;

    int32_t  tts_mic_peak_hold = 0;
    int32_t  tts_ref_peak_hold = 0;
    uint32_t tts_mic_clips = 0U;

    uint32_t measured_sr_hz = 0U;
    int64_t  last_tap_us = 0LL;
};

// Non-blocking ES7210 4-channel microphone live metering + PSRAM ring-buffered microSD WAV recorder.
// AudioInputTask writes lock-free into PSRAM; a dedicated Core 0 writer task flushes to FATFS
// with atomic .tmp -> fsync -> rename() finalization.
class DeskbotMicRecorder {
public:
    DeskbotMicRecorder() = default;
    ~DeskbotMicRecorder();

    DeskbotMicRecorder(const DeskbotMicRecorder&) = delete;
    DeskbotMicRecorder& operator=(const DeskbotMicRecorder&) = delete;

    bool Init(DeskbotAudioCodec* codec, DeskbotSdStorage* sd);

    bool StartRecording(uint32_t max_duration_sec,
                        MicRecChannelMode mode,
                        const char* custom_name,
                        std::string& out_path,
                        std::string& out_err);
    void StopRecording(bool wait_finalized = false);
    void ResetPeakAndClips();

    bool IsRecording() const {
        return state_.load(std::memory_order_acquire) != MicRecState::kIdle;
    }
    bool IsActivePath(const char* rel_path) const;

    MicLiveStats GetLiveStats() const;
    std::string GetStatusJson() const;
    std::string ListRecordingsJson(size_t max_items = 40U) const;
    uint32_t GetStackHighWaterMark() const {
        return stack_hwm_.load(std::memory_order_acquire);
    }

    static const char* StateToName(MicRecState st);
    static const char* ModeToName(MicRecChannelMode mode);
    static MicRecChannelMode ModeFromName(const char* name);

private:
    static constexpr uint32_t kPrimaryRingSamples = 131072U;  // 256 KB PSRAM
    static constexpr uint32_t kFallbackRingSamples = 32768U;  // 64 KB fallback
    static constexpr size_t   kPrimaryWriteSamples = 8192U;   // 16 KB PSRAM chunk
    static constexpr size_t   kFallbackWriteSamples = 2048U;  // 4 KB fallback
    static constexpr uint32_t kMeterWindowFrames = 2400U;     // ~100 ms @ 24 kHz
    static constexpr int32_t  kClipThreshold = 32700;
    static constexpr int32_t  kTtsRefActiveThreshold = 160;
    static constexpr uint32_t kRefClipBurstMinSamples = 4U;
    static constexpr int64_t  kRefClipRecentWindowUs = 5000000LL;

    static void CodecTapBridge(const int16_t* pcm, size_t samples, uint8_t channels, void* user_data);
    void PushFromAudioTask(const int16_t* pcm, size_t samples, uint8_t channels);

    static void TaskEntry(void* arg);
    void RunTaskLoop();
    void CleanupStaleTmpFiles();
    bool BuildRecordingPath(const char* custom_name, char* out_rel, size_t out_sz);

    DeskbotAudioCodec* codec_ = nullptr;
    DeskbotSdStorage*  sd_ = nullptr;

    int16_t* ring_buf_ = nullptr;
    uint32_t ring_cap_ = 0U;
    uint32_t ring_mask_ = 0U;
    int16_t* write_buf_ = nullptr;
    size_t   write_buf_cap_ = 0U;

    std::atomic<uint32_t> ring_head_{0U};
    std::atomic<uint32_t> ring_tail_{0U};
    std::atomic<uint32_t> ring_drops_{0U};

    std::atomic<MicRecState>       state_{MicRecState::kIdle};
    std::atomic<bool>              recording_active_{false};
    std::atomic<MicRecChannelMode> active_mode_{MicRecChannelMode::kMicOutMono};
    std::atomic<bool>              start_requested_{false};
    std::atomic<bool>              stop_requested_{false};
    std::atomic<bool>              start_failed_{false};
    std::atomic<uint32_t>          stack_hwm_{0U};

    // Pending / active session parameters protected by api_mutex_
    uint32_t pending_duration_sec_ = 15U;
    uint32_t pending_sample_rate_ = 24000U;
    uint8_t  pending_channels_ = 1U;
    MicRecChannelMode pending_mode_ = MicRecChannelMode::kMicOutMono;
    char     active_path_[96]{};
    char     last_path_[96]{};
    char     last_error_[128]{};
    uint32_t active_duration_limit_sec_ = 15U;
    uint32_t active_sample_rate_ = 24000U;
    uint8_t  active_channels_ = 1U;
    uint32_t bytes_written_ = 0U;
    uint32_t elapsed_ms_ = 0U;
    uint32_t last_bytes_ = 0U;
    uint32_t last_duration_ms_ = 0U;
    uint32_t last_drops_ = 0U;
    uint32_t seq_counter_ = 0U;

    // Hot-path meter accumulators (only touched by AudioInputTask)
    uint32_t win_frames_ = 0U;
    int64_t  last_win_end_us_ = 0LL;
    double   win_m1_sum_sq_ = 0.0;
    int64_t  win_m1_sum_ = 0LL;
    int32_t  win_m1_peak_ = 0;
    double   win_m2_sum_sq_ = 0.0;
    int64_t  win_m2_sum_ = 0LL;
    int32_t  win_m2_peak_ = 0;
    double   win_mic_sum_sq_ = 0.0;
    int64_t  win_mic_sum_ = 0LL;
    int32_t  win_mic_peak_ = 0;
    uint32_t win_mic_clips_ = 0U;
    double   win_ref_sum_sq_ = 0.0;
    int32_t  win_ref_peak_ = 0;
    uint32_t win_ref_clips_ = 0U;
    int32_t  win_tts_mic_peak_ = 0;
    int32_t  win_tts_ref_peak_ = 0;
    uint32_t win_tts_mic_clips_ = 0U;

    mutable portMUX_TYPE meter_mux_ = portMUX_INITIALIZER_UNLOCKED;
    MicLiveStats         live_stats_{};

    mutable SemaphoreHandle_t api_mutex_ = nullptr;
    TaskHandle_t              rec_task_ = nullptr;
    bool                      initialized_ = false;
};

} // namespace deskbot_fw
