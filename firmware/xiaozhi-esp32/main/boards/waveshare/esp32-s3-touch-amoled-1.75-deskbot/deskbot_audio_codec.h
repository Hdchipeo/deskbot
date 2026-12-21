#pragma once

#include "audio_codec.h"

#include <driver/gpio.h>
#include <esp_codec_dev.h>
#include <esp_codec_dev_defaults.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

namespace deskbot_fw {

enum class MicInputMode : uint8_t {
    kDualSum = 0,   // Coherent 0.707 * (MIC1 + MIC2)
    kMic1Only = 1,  // Isolate physical MIC1 (TDM slot 0)
    kMic2Only = 2,  // Isolate physical MIC2 (TDM slot 2)
};

struct MicConfigNvs {
    uint32_t magic = 0x44424D43U;     // "DBMC"
    uint16_t version = 3U;
    uint8_t  mic_mode = 0U;           // MicInputMode::kDualSum
    uint8_t  hpf_enabled = 1U;        // 80 Hz DC-blocking HPF
    uint8_t  limiter_enabled = 0U;    // Off by default; auto-bypassed during playback for linear AEC
    uint8_t  noise_gate_enabled = 1U; // AEC-safe idle noise expander (-18 dB in silence, bypassed during playback)
    int8_t   noise_gate_db = -48;     // RMS threshold in dBFS (-60 .. -20 dBFS)
    uint8_t  reserved = 0U;
    float    mic1_gain_db = 24.0f;    // ES7210 REG 0x43 (0..37.5 dB)
    float    mic2_gain_db = 24.0f;    // ES7210 REG 0x44 (0..37.5 dB)
    float    ref_gain_db = 24.0f;     // ES7210 REG 0x45 (0..30.0 dB) — Waveshare 1.75 divider compensation
    float    digital_gain_db = 3.0f;  // Software boost (0..18.0 dB)
    uint32_t crc32 = 0U;
};
static_assert(sizeof(MicConfigNvs) == 32U, "MicConfigNvs size must stay 32 bytes for v1/v2->v3 migration");

MicConfigNvs MakeDefaultMicConfig();
void FinalizeMicConfig(MicConfigNvs& cfg);
bool ValidateMicConfig(const MicConfigNvs& cfg);
const char* MicModeToName(MicInputMode mode);
MicInputMode MicModeFromName(const char* name);

// Custom Deskbot-2 codec directly implementing AudioCodec over ES8311 DAC + ES7210 4-slot TDM ADC.
// Captures both front microphones (MIC1 slot 0, MIC2 slot 2) plus analog playback echo reference
// (MIC3 slot 1) with independent per-channel PGA gain, zero-alloc dual-mic DSP, and live tuning.
class DeskbotAudioCodec : public AudioCodec {
public:
    static constexpr size_t kSfxBlockFrames = 480U; // 20 ms @ 24 kHz mono
    static constexpr size_t kMaxFramesPerCall = 2048U;

    DeskbotAudioCodec(void* i2c_master_handle,
                      int input_sample_rate,
                      int output_sample_rate,
                      gpio_num_t mclk,
                      gpio_num_t bclk,
                      gpio_num_t ws,
                      gpio_num_t dout,
                      gpio_num_t din,
                      gpio_num_t pa_pin,
                      uint8_t es8311_addr,
                      uint8_t es7210_addr,
                      bool input_reference,
                      float input_gain = 24.0f,
                      int reference_gain_channel = 2,
                      float reference_gain = 24.0f,
                      float pa_voltage = 5.0f);
    ~DeskbotAudioCodec() override;

    void SetOutputVolume(int volume) override;
    void SetInputGain(float gain) override;
    void EnableInput(bool enable) override;
    void EnableOutput(bool enable) override;

    // Called by Xiaozhi AudioService::AudioOutputTask / PlaySound / AudioInputTask
    void OutputData(std::vector<int16_t>& data) override;
    bool InputData(std::vector<int16_t>& data) override;

    // Runtime NVS-backed dual-mic & AEC reference gain configuration
    bool ApplyMicConfig(const MicConfigNvs& cfg, bool persist_nvs = true);
    MicConfigNvs GetMicConfig() const;
    bool ResetMicConfig(bool persist_nvs = true);

    // Non-blocking tap invoked with processed 2-ch [MIC_OUT, REF] frames for MusicManager.
    using MusicInputTapFn = void (*)(const int16_t* pcm, size_t samples, uint8_t channels, void* user_data);
    void SetMusicInputTap(MusicInputTapFn cb, void* user_data);

    // Independent non-blocking 4-ch tap [MIC1_RAW, MIC2_RAW, MIC_OUT, REF_RAW] for Mic Debug & WAV rec.
    using MicDebugTapFn = void (*)(const int16_t* pcm, size_t samples, uint8_t channels, void* user_data);
    void SetMicDebugTap(MicDebugTapFn cb, void* user_data);

    // Called by DeskbotAudioManager SFX task
    bool WriteSfxBlock(const int16_t* pcm, size_t samples);
    void ReleaseSfxOutputIfIdle();
    void SetSfxActive(bool active) { sfx_active_.store(active, std::memory_order_release); }

    bool HasRecentTts(int64_t window_us = 250000LL) const;
    float GetTtsRms() const;

protected:
    int Read(int16_t* dest, int samples) override;
    int Write(const int16_t* data, int samples) override;

private:
    void PrepareI2sForOpenLocked(bool capture);
    void CreateDuplexChannels(gpio_num_t mclk,
                              gpio_num_t bclk,
                              gpio_num_t ws,
                              gpio_num_t dout,
                              gpio_num_t din);
    void ApplyHardwareGainsInternalLocked();
    void ApplyHardwareGainsLocked();
    void SyncDspAtomicsFromCfgLocked();

    static constexpr uint32_t kHpfPrechargeFrames = 1200U; // 50 ms @ 24 kHz

    static MicConfigNvs LoadConfigFromNvs();
    static bool SaveConfigToNvs(const MicConfigNvs& cfg);

    const audio_codec_data_if_t* data_if_ = nullptr;
    const audio_codec_ctrl_if_t* out_ctrl_if_ = nullptr;
    const audio_codec_if_t*      out_codec_if_ = nullptr;
    const audio_codec_ctrl_if_t* in_ctrl_if_ = nullptr;
    const audio_codec_if_t*      in_codec_if_ = nullptr;
    const audio_codec_gpio_if_t* gpio_if_ = nullptr;

    esp_codec_dev_handle_t output_dev_ = nullptr;
    esp_codec_dev_handle_t input_dev_ = nullptr;

    std::mutex data_if_mutex_{};
    std::mutex output_mutex_{};
    mutable std::mutex cfg_mutex_{};

    MicConfigNvs cfg_{};
    std::atomic<uint8_t> dsp_mode_{0U};
    std::atomic<bool>    dsp_hpf_{true};
    std::atomic<bool>    dsp_limiter_{false};
    std::atomic<float>   dsp_gain_lin_{1.41254f}; // +3 dB
    std::atomic<bool>    dsp_gate_enabled_{true};
    std::atomic<float>   dsp_gate_thresh_sq_{0.00001585f}; // (-48 dBFS)^2

    // 1st-order DC-blocking HPF & AEC-safe noise-gate states (only touched by AudioInputTask)
    float    hpf_x1_ = 0.0f;
    float    hpf_y1_ = 0.0f;
    float    hpf_x2_ = 0.0f;
    float    hpf_y2_ = 0.0f;
    float    gate_env_sq_ = 0.0f;
    float    gate_gain_ = 1.0f;
    float    aec_dig_gain_ = 1.0f;
    uint32_t gate_hold_samples_ = 0U;
    int64_t  last_ref_active_us_ = 0LL;

    std::vector<int16_t> sfx_io_buf_{};
    std::vector<int16_t> tdm_rx_buf_{};
    std::vector<int16_t> debug_quad_buf_{};
    std::vector<int16_t> music_io_buf_{};
    std::atomic<uint32_t> input_warmup_frames_{0U};

    std::atomic<int64_t> last_tts_output_us_{0};
    std::atomic<int64_t> last_sfx_output_us_{0};
    std::atomic<bool>    sfx_active_{false};
    std::atomic<float>   tts_rms_{0.0f};
    std::atomic<MusicInputTapFn> music_tap_cb_{nullptr};
    std::atomic<void*>           music_tap_user_{nullptr};
    std::atomic<MicDebugTapFn>   mic_debug_tap_cb_{nullptr};
    std::atomic<void*>           mic_debug_tap_user_{nullptr};
};

} // namespace deskbot_fw
