#pragma once

#include "deskbot_audio_codec.h"
#include "deskbot_music_analyzer.h"
#include "deskbot_music_types.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

namespace deskbot_fw {

// Coordinates NVS music settings ("deskbot_music"), lock-free SPSC 24 kHz PCM capture from
// DeskbotAudioCodec::InputData, and the dedicated Core 1 FreeRTOS DSP analyzer task ("deskbot_music").
class DeskbotMusicManager {
public:
    static constexpr uint32_t kRingSamples = 8192U; // 4096 stereo frames @ 24 kHz (~170 ms)
    static constexpr size_t kDrainChunkSamples = 480U; // 240 stereo frames (10 ms @ 24 kHz)

    DeskbotMusicManager() = default;
    ~DeskbotMusicManager() = default;

    DeskbotMusicManager(const DeskbotMusicManager&) = delete;
    DeskbotMusicManager& operator=(const DeskbotMusicManager&) = delete;

    bool Init(DeskbotAudioCodec* codec);

    void SetSuspended(bool suspended);
    void SetExternalSelfAudio(bool self_audio_active);
    void SetServoActivity(float activity01);

    void ApplyConfig(const deskbot::MusicConfigNvs& cfg, bool persist_nvs = true);
    void RequestRecalibrate();
    deskbot::MusicConfigNvs GetConfig() const;

    deskbot::MusicFrame GetLatestFrame() const;
    deskbot::MusicDebugMetrics GetDebugMetrics() const;
    uint32_t GetStackHighWaterMark() const { return stack_hwm_.load(std::memory_order_acquire); }
    uint32_t GetRingDropCount() const { return ring_drops_.load(std::memory_order_acquire); }
    uint32_t GetRingHighWater() const { return ring_hwm_.load(std::memory_order_acquire); }
    void ResetRingHighWater() { ring_hwm_.store(0U, std::memory_order_release); }
    uint32_t GetDspAvgUs() const { return dsp_avg_us_.load(std::memory_order_acquire); }
    uint32_t TakeDspMaxUs() { return dsp_max_us_.exchange(0U, std::memory_order_acq_rel); }
    float GetLatestMicRms() const { return mic_rms_.load(std::memory_order_acquire); }
    float GetLatestRefRms() const { return ref_rms_.load(std::memory_order_acquire); }
    float GetLatestNoiseFloorRms() const { return noise_floor_rms_.load(std::memory_order_acquire); }
    bool IsPsramBacked() const { return psram_backed_.load(std::memory_order_acquire); }

private:
    static void CodecTapBridge(const int16_t* pcm, size_t samples, uint8_t channels, void* user_data);
    static void TaskEntry(void* arg);
    void PushToRingFromAudioTask(const int16_t* pcm, size_t samples, uint8_t channels);
    void RunTaskLoop();

    static deskbot::MusicConfigNvs LoadConfigFromNvs();
    static void SaveConfigToNvs(const deskbot::MusicConfigNvs& cfg);

    DeskbotAudioCodec* codec_ = nullptr;
    deskbot::MusicAnalyzer analyzer_{};
    deskbot::MusicConfigNvs config_{deskbot::MakeDefaultMusicConfig()};
    deskbot::MusicFrame latest_frame_{};
    deskbot::MusicDebugMetrics latest_dbg_{};

    TaskHandle_t music_task_ = nullptr;
    mutable portMUX_TYPE frame_mux_ = portMUX_INITIALIZER_UNLOCKED;

    // Lock-free SPSC interleaved [MIC, Ref] ring buffer (power-of-2 capacity).
    int16_t ring_buf_[kRingSamples]{};
    int16_t drain_buf_[kDrainChunkSamples]{};
    std::atomic<uint32_t> ring_head_{0};
    std::atomic<uint32_t> ring_tail_{0};
    std::atomic<uint32_t> ring_drops_{0};
    std::atomic<uint32_t> ring_hwm_{0};

    std::atomic<bool> suspended_{false};
    std::atomic<bool> auto_detect_enabled_{true};
    std::atomic<bool> external_self_audio_{false};
    std::atomic<float> servo_activity_{0.0f};
    std::atomic<bool> config_dirty_{false};
    std::atomic<bool> recalibrate_requested_{false};
    std::atomic<uint32_t> stack_hwm_{0};
    std::atomic<uint32_t> dsp_avg_us_{0};
    std::atomic<uint32_t> dsp_max_us_{0};
    std::atomic<float> mic_rms_{0.0f};
    std::atomic<float> ref_rms_{0.0f};
    std::atomic<float> noise_floor_rms_{0.00055f};
    std::atomic<bool> psram_backed_{false};
    std::atomic<bool> initialized_{false};
};

} // namespace deskbot_fw
