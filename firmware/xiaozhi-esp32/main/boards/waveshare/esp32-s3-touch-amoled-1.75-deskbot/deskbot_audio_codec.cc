#include "deskbot_nvs.h"
#include "deskbot_audio_codec.h"
#include "deskbot_scenario_types.h"

#include <driver/i2s_tdm.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <nvs.h>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstring>

namespace deskbot_fw {

namespace {

constexpr const char* kTag = "DeskbotCodec";
constexpr const char* kNvsNs = "deskbot_mic";
constexpr const char* kNvsKey = "cfg_v1";

// 1st-order DC-blocking HPF: alpha = exp(-2 * pi * 80 / 24000) ≈ 0.9793
constexpr float kHpfAlpha = 0.9793f;
constexpr float kDualSumScale = 0.70710678f; // 1 / sqrt(2)

// Valid discrete ES7210 gain steps (avoids upstream es7210.c 33 dB -> 30 dB quirk)
constexpr float kEs7210GainSteps[] = {
    0.0f, 3.0f, 6.0f, 9.0f, 12.0f, 15.0f, 18.0f, 21.0f, 24.0f, 27.0f, 30.0f, 34.5f, 36.0f, 37.5f
};

float SnapEs7210Gain(float raw_db, float max_db) {
    if (!std::isfinite(raw_db)) {
        raw_db = 0.0f;
    }
    const float clamped = std::clamp(raw_db, 0.0f, max_db);
    float best = 0.0f;
    float best_diff = 1e6f;
    for (float step : kEs7210GainSteps) {
        if (step > max_db + 0.01f) {
            break;
        }
        const float d = std::fabs(clamped - step);
        if (d < best_diff) {
            best_diff = d;
            best = step;
        }
    }
    return best;
}

inline float ComputeBlockRms01(const std::vector<int16_t>& data) {
    if (data.empty()) {
        return 0.0f;
    }
    constexpr size_t kStride = 4U;
    double sum_sq = 0.0;
    size_t count = 0U;
    for (size_t i = 0; i < data.size(); i += kStride) {
        const double norm = static_cast<double>(data[i]) / 32768.0;
        sum_sq += norm * norm;
        count++;
    }
    if (count == 0U) {
        return 0.0f;
    }
    const float rms = static_cast<float>(std::sqrt(sum_sq / static_cast<double>(count)));
    return std::min(1.0f, std::max(0.0f, rms * 3.0f));
}

} // namespace

MicConfigNvs MakeDefaultMicConfig() {
    MicConfigNvs cfg{};
    cfg.magic = 0x44424D43U;
    cfg.version = 3U;
    cfg.mic_mode = static_cast<uint8_t>(MicInputMode::kDualSum);
    cfg.hpf_enabled = 1U;
    cfg.limiter_enabled = 0U;
    cfg.noise_gate_enabled = 1U;
    cfg.noise_gate_db = -48;
    cfg.reserved = 0U;
    cfg.mic1_gain_db = 24.0f;
    cfg.mic2_gain_db = 24.0f;
    cfg.ref_gain_db = 24.0f;
    cfg.digital_gain_db = 3.0f;
    FinalizeMicConfig(cfg);
    return cfg;
}

void FinalizeMicConfig(MicConfigNvs& cfg) {
    cfg.magic = 0x44424D43U;
    cfg.version = 3U;
    if (cfg.mic_mode > static_cast<uint8_t>(MicInputMode::kMic2Only)) {
        cfg.mic_mode = static_cast<uint8_t>(MicInputMode::kDualSum);
    }
    cfg.hpf_enabled = (cfg.hpf_enabled != 0U) ? 1U : 0U;
    cfg.limiter_enabled = (cfg.limiter_enabled != 0U) ? 1U : 0U;
    cfg.noise_gate_enabled = (cfg.noise_gate_enabled != 0U) ? 1U : 0U;
    cfg.noise_gate_db = std::clamp<int8_t>(cfg.noise_gate_db, -60, -20);
    cfg.reserved = 0U;
    cfg.mic1_gain_db = SnapEs7210Gain(cfg.mic1_gain_db, 37.5f);
    cfg.mic2_gain_db = SnapEs7210Gain(cfg.mic2_gain_db, 37.5f);
    cfg.ref_gain_db = SnapEs7210Gain(cfg.ref_gain_db, 30.0f);
    if (!std::isfinite(cfg.digital_gain_db)) {
        cfg.digital_gain_db = 3.0f;
    }
    cfg.digital_gain_db = std::clamp(cfg.digital_gain_db, 0.0f, 18.0f);
    cfg.crc32 = deskbot::ComputeScenarioCrc32(
        reinterpret_cast<const uint8_t*>(&cfg), offsetof(MicConfigNvs, crc32));
}

bool ValidateMicConfig(const MicConfigNvs& cfg) {
    if (cfg.magic != 0x44424D43U || cfg.version != 3U) {
        return false;
    }
    if (cfg.mic_mode > static_cast<uint8_t>(MicInputMode::kMic2Only) ||
        cfg.hpf_enabled > 1U || cfg.limiter_enabled > 1U ||
        cfg.noise_gate_enabled > 1U ||
        cfg.noise_gate_db < -60 || cfg.noise_gate_db > -20) {
        return false;
    }
    if (!std::isfinite(cfg.mic1_gain_db) || cfg.mic1_gain_db < 0.0f || cfg.mic1_gain_db > 37.5f ||
        !std::isfinite(cfg.mic2_gain_db) || cfg.mic2_gain_db < 0.0f || cfg.mic2_gain_db > 37.5f ||
        !std::isfinite(cfg.ref_gain_db) || cfg.ref_gain_db < 0.0f || cfg.ref_gain_db > 30.0f ||
        !std::isfinite(cfg.digital_gain_db) || cfg.digital_gain_db < 0.0f || cfg.digital_gain_db > 18.0f) {
        return false;
    }
    const uint32_t expected = deskbot::ComputeScenarioCrc32(
        reinterpret_cast<const uint8_t*>(&cfg), offsetof(MicConfigNvs, crc32));
    return expected == cfg.crc32;
}

const char* MicModeToName(MicInputMode mode) {
    switch (mode) {
        case MicInputMode::kMic1Only: return "mic1";
        case MicInputMode::kMic2Only: return "mic2";
        case MicInputMode::kDualSum:
        default:                      return "dual_sum";
    }
}

MicInputMode MicModeFromName(const char* name) {
    if (name == nullptr) {
        return MicInputMode::kDualSum;
    }
    if (std::strcmp(name, "mic1") == 0) {
        return MicInputMode::kMic1Only;
    }
    if (std::strcmp(name, "mic2") == 0) {
        return MicInputMode::kMic2Only;
    }
    return MicInputMode::kDualSum;
}

MicConfigNvs DeskbotAudioCodec::LoadConfigFromNvs() {
    nvs_handle_t handle = 0;
    if (nvs_open(kNvsNs, NVS_READONLY, &handle) != ESP_OK) {
        return MakeDefaultMicConfig();
    }
    MicConfigNvs cfg{};
    size_t len = sizeof(cfg);
    const esp_err_t err = nvs_get_blob(handle, kNvsKey, &cfg, &len);
    nvs_close(handle);
    if (err == ESP_OK && len == sizeof(cfg) && cfg.magic == 0x44424D43U &&
        (cfg.version == 1U || cfg.version == 2U)) {
        ESP_LOGW(kTag, "Migrating MicConfigNvs v%u -> v3 (AEC-calibrated 24/24/24/+3dB + Gate -48dBFS)",
                 static_cast<unsigned>(cfg.version));
        const MicConfigNvs v3 = MakeDefaultMicConfig();
        SaveConfigToNvs(v3);
        return v3;
    }
    if (err != ESP_OK || len != sizeof(cfg) || !ValidateMicConfig(cfg)) {
        return MakeDefaultMicConfig();
    }
    return cfg;
}

bool DeskbotAudioCodec::SaveConfigToNvs(const MicConfigNvs& cfg) {
    return ValidateMicConfig(cfg) && SaveVerifiedNvsBlob(kNvsNs, kNvsKey, cfg);
}

DeskbotAudioCodec::DeskbotAudioCodec(void* i2c_master_handle,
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
                                     float input_gain,
                                     int reference_gain_channel,
                                     float reference_gain,
                                     float pa_voltage) {
    (void)input_gain;
    (void)reference_gain_channel;
    (void)reference_gain;

    duplex_ = true;
    input_reference_ = input_reference;
    input_channels_ = input_reference_ ? 2 : 1;
    input_sample_rate_ = input_sample_rate;
    output_sample_rate_ = output_sample_rate;

    cfg_ = LoadConfigFromNvs();
    input_gain_ = cfg_.mic1_gain_db;
    SyncDspAtomicsFromCfgLocked();

    // Pre-allocate scratch buffers once at startup so hot-path InputData() never allocates.
    sfx_io_buf_.assign(kSfxBlockFrames, 0);
    tdm_rx_buf_.assign(kMaxFramesPerCall * 4U, 0);
    debug_quad_buf_.assign(kMaxFramesPerCall * 4U, 0);
    music_io_buf_.assign(kMaxFramesPerCall * 2U, 0);

    CreateDuplexChannels(mclk, bclk, ws, dout, din);

    audio_codec_i2s_cfg_t i2s_cfg = {
        .port = XIAOZHI_I2S_PORT(0),
        .rx_handle = rx_handle_,
        .tx_handle = tx_handle_,
    };
    data_if_ = audio_codec_new_i2s_data(&i2s_cfg);
    assert(data_if_ != nullptr);

    // Output (ES8311 DAC + PA)
    audio_codec_i2c_cfg_t i2c_cfg = {
        .port = 1,
        .addr = es8311_addr,
        .bus_handle = i2c_master_handle,
    };
    out_ctrl_if_ = audio_codec_new_i2c_ctrl(&i2c_cfg);
    assert(out_ctrl_if_ != nullptr);

    gpio_if_ = audio_codec_new_gpio();
    assert(gpio_if_ != nullptr);

    es8311_codec_cfg_t es8311_cfg = {};
    es8311_cfg.ctrl_if = out_ctrl_if_;
    es8311_cfg.gpio_if = gpio_if_;
    es8311_cfg.codec_mode = ESP_CODEC_DEV_WORK_MODE_DAC;
    es8311_cfg.pa_pin = pa_pin;
    es8311_cfg.use_mclk = true;
    es8311_cfg.hw_gain.pa_voltage = pa_voltage;
    es8311_cfg.hw_gain.codec_dac_voltage = 3.3f;
    out_codec_if_ = es8311_codec_new(&es8311_cfg);
    assert(out_codec_if_ != nullptr);

    esp_codec_dev_cfg_t dev_cfg = {
        .dev_type = ESP_CODEC_DEV_TYPE_OUT,
        .codec_if = out_codec_if_,
        .data_if = data_if_,
    };
    output_dev_ = esp_codec_dev_new(&dev_cfg);
    assert(output_dev_ != nullptr);

    // Input (ES7210 4-slot TDM ADC: MIC1, MIC2 front mics + MIC3 playback echo ref)
    i2c_cfg.addr = es7210_addr;
    in_ctrl_if_ = audio_codec_new_i2c_ctrl(&i2c_cfg);
    assert(in_ctrl_if_ != nullptr);

    es7210_codec_cfg_t es7210_cfg = {};
    es7210_cfg.ctrl_if = in_ctrl_if_;
    es7210_cfg.mic_selected = ES7210_SEL_MIC1 | ES7210_SEL_MIC2 | ES7210_SEL_MIC3 | ES7210_SEL_MIC4;
    in_codec_if_ = es7210_codec_new(&es7210_cfg);
    assert(in_codec_if_ != nullptr);

    dev_cfg.dev_type = ESP_CODEC_DEV_TYPE_IN;
    dev_cfg.codec_if = in_codec_if_;
    input_dev_ = esp_codec_dev_new(&dev_cfg);
    assert(input_dev_ != nullptr);

    ESP_LOGI(kTag,
             "DeskbotAudioCodec ready (mode=%s, mic1=%.1fdB, mic2=%.1fdB, ref=%.1fdB, dig=+%.1fdB, hpf=%u, lim=%u, gate=%u(%ddBFS))",
             MicModeToName(static_cast<MicInputMode>(cfg_.mic_mode)),
             static_cast<double>(cfg_.mic1_gain_db),
             static_cast<double>(cfg_.mic2_gain_db),
             static_cast<double>(cfg_.ref_gain_db),
             static_cast<double>(cfg_.digital_gain_db),
             static_cast<unsigned>(cfg_.hpf_enabled),
             static_cast<unsigned>(cfg_.limiter_enabled),
             static_cast<unsigned>(cfg_.noise_gate_enabled),
             static_cast<int>(cfg_.noise_gate_db));
}

DeskbotAudioCodec::~DeskbotAudioCodec() {
    if (output_dev_ != nullptr) {
        esp_codec_dev_close(output_dev_);
        esp_codec_dev_delete(output_dev_);
        output_dev_ = nullptr;
    }
    if (input_dev_ != nullptr) {
        esp_codec_dev_close(input_dev_);
        esp_codec_dev_delete(input_dev_);
        input_dev_ = nullptr;
    }
    if (in_codec_if_ != nullptr) audio_codec_delete_codec_if(in_codec_if_);
    if (in_ctrl_if_ != nullptr) audio_codec_delete_ctrl_if(in_ctrl_if_);
    if (out_codec_if_ != nullptr) audio_codec_delete_codec_if(out_codec_if_);
    if (out_ctrl_if_ != nullptr) audio_codec_delete_ctrl_if(out_ctrl_if_);
    if (gpio_if_ != nullptr) audio_codec_delete_gpio_if(gpio_if_);
    if (data_if_ != nullptr) audio_codec_delete_data_if(data_if_);
}

void DeskbotAudioCodec::CreateDuplexChannels(gpio_num_t mclk,
                                             gpio_num_t bclk,
                                             gpio_num_t ws,
                                             gpio_num_t dout,
                                             gpio_num_t din) {
    assert(input_sample_rate_ == output_sample_rate_);

    i2s_chan_config_t chan_cfg = {
        .id = XIAOZHI_I2S_PORT(0),
        .role = I2S_ROLE_MASTER,
        .dma_desc_num = AUDIO_CODEC_DMA_DESC_NUM,
        .dma_frame_num = AUDIO_CODEC_DMA_FRAME_NUM,
        .auto_clear_after_cb = true,
        .auto_clear_before_cb = false,
        .intr_priority = 0,
    };
    ESP_ERROR_CHECK(i2s_new_channel(&chan_cfg, &tx_handle_, &rx_handle_));

    i2s_std_config_t std_cfg = {
        .clk_cfg = {
            .sample_rate_hz = static_cast<uint32_t>(output_sample_rate_),
            .clk_src = I2S_CLK_SRC_DEFAULT,
            .ext_clk_freq_hz = 0,
            .mclk_multiple = I2S_MCLK_MULTIPLE_256
        },
        .slot_cfg = {
            .data_bit_width = I2S_DATA_BIT_WIDTH_16BIT,
            .slot_bit_width = I2S_SLOT_BIT_WIDTH_AUTO,
            .slot_mode = I2S_SLOT_MODE_STEREO,
            .slot_mask = I2S_STD_SLOT_BOTH,
            .ws_width = I2S_DATA_BIT_WIDTH_16BIT,
            .ws_pol = false,
            .bit_shift = true,
            .left_align = true,
            .big_endian = false,
            .bit_order_lsb = false
        },
        .gpio_cfg = {
            .mclk = mclk,
            .bclk = bclk,
            .ws = ws,
            .dout = dout,
            .din = I2S_GPIO_UNUSED,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv = false
            }
        }
    };

    i2s_tdm_config_t tdm_cfg = {
        .clk_cfg = {
            .sample_rate_hz = static_cast<uint32_t>(input_sample_rate_),
            .clk_src = I2S_CLK_SRC_DEFAULT,
            .ext_clk_freq_hz = 0,
            .mclk_multiple = I2S_MCLK_MULTIPLE_256,
            .bclk_div = 8,
        },
        .slot_cfg = {
            .data_bit_width = I2S_DATA_BIT_WIDTH_16BIT,
            .slot_bit_width = I2S_SLOT_BIT_WIDTH_AUTO,
            .slot_mode = I2S_SLOT_MODE_STEREO,
            .slot_mask = static_cast<i2s_tdm_slot_mask_t>(
                I2S_TDM_SLOT0 | I2S_TDM_SLOT1 | I2S_TDM_SLOT2 | I2S_TDM_SLOT3),
            .ws_width = I2S_TDM_AUTO_WS_WIDTH,
            .ws_pol = false,
            .bit_shift = true,
            .left_align = false,
            .big_endian = false,
            .bit_order_lsb = false,
            .skip_mask = false,
            .total_slot = I2S_TDM_AUTO_SLOT_NUM
        },
        .gpio_cfg = {
            .mclk = mclk,
            .bclk = bclk,
            .ws = ws,
            .dout = I2S_GPIO_UNUSED,
            .din = din,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv = false
            }
        }
    };

    ESP_ERROR_CHECK(i2s_channel_init_std_mode(tx_handle_, &std_cfg));
    ESP_ERROR_CHECK(i2s_channel_init_tdm_mode(rx_handle_, &tdm_cfg));
    ESP_ERROR_CHECK(i2s_channel_enable(tx_handle_));
    ESP_ERROR_CHECK(i2s_channel_enable(rx_handle_));
}

void DeskbotAudioCodec::SyncDspAtomicsFromCfgLocked() {
    dsp_mode_.store(cfg_.mic_mode, std::memory_order_release);
    dsp_hpf_.store(cfg_.hpf_enabled != 0U, std::memory_order_release);
    dsp_limiter_.store(cfg_.limiter_enabled != 0U, std::memory_order_release);
    const float lin = std::pow(10.0f, cfg_.digital_gain_db / 20.0f);
    dsp_gain_lin_.store(lin, std::memory_order_release);
    dsp_gate_enabled_.store(cfg_.noise_gate_enabled != 0U, std::memory_order_release);
    const float th_lin = std::pow(10.0f, static_cast<float>(cfg_.noise_gate_db) / 20.0f);
    dsp_gate_thresh_sq_.store(th_lin * th_lin, std::memory_order_release);
}

void DeskbotAudioCodec::ApplyHardwareGainsInternalLocked() {
    if (input_dev_ == nullptr) {
        return;
    }
    MicConfigNvs snap{};
    {
        std::lock_guard<std::mutex> lock(cfg_mutex_);
        snap = cfg_;
    }
    // Physical ES7210 channel masks:
    //   CH0 (REG 0x43) = MIC1 (Front Mic 1 -> TDM slot 0)
    //   CH1 (REG 0x44) = MIC2 (Front Mic 2 -> TDM slot 2)
    //   CH2 (REG 0x45) = MIC3 (Playback Echo Ref -> TDM slot 1)
    //   CH3 (REG 0x46) = MIC4 (NC -> TDM slot 3)
    ESP_ERROR_CHECK_WITHOUT_ABORT(
        esp_codec_dev_set_in_channel_gain(input_dev_, ESP_CODEC_DEV_MAKE_CHANNEL_MASK(0), snap.mic1_gain_db));
    ESP_ERROR_CHECK_WITHOUT_ABORT(
        esp_codec_dev_set_in_channel_gain(input_dev_, ESP_CODEC_DEV_MAKE_CHANNEL_MASK(1), snap.mic2_gain_db));
    ESP_ERROR_CHECK_WITHOUT_ABORT(
        esp_codec_dev_set_in_channel_gain(input_dev_, ESP_CODEC_DEV_MAKE_CHANNEL_MASK(2), snap.ref_gain_db));
    ESP_ERROR_CHECK_WITHOUT_ABORT(
        esp_codec_dev_set_in_channel_gain(input_dev_, ESP_CODEC_DEV_MAKE_CHANNEL_MASK(3), 0.0f));

    ESP_LOGI(kTag, "Applied ES7210 gains: MIC1=%.1fdB, MIC2=%.1fdB, REF(MIC3)=%.1fdB",
             static_cast<double>(snap.mic1_gain_db),
             static_cast<double>(snap.mic2_gain_db),
             static_cast<double>(snap.ref_gain_db));
}

void DeskbotAudioCodec::ApplyHardwareGainsLocked() {
    if (!input_enabled_ || input_dev_ == nullptr) {
        return;
    }
    ApplyHardwareGainsInternalLocked();
}

bool DeskbotAudioCodec::ApplyMicConfig(const MicConfigNvs& cfg, bool persist_nvs) {
    MicConfigNvs clean = cfg;
    FinalizeMicConfig(clean);

    if (persist_nvs && !SaveConfigToNvs(clean)) return false;
    {
        std::lock_guard<std::mutex> lock(cfg_mutex_);
        cfg_ = clean;
        input_gain_ = clean.mic1_gain_db;
        SyncDspAtomicsFromCfgLocked();
    }

    std::lock_guard<std::mutex> lock(data_if_mutex_);
    ApplyHardwareGainsLocked();
    return true;
}

MicConfigNvs DeskbotAudioCodec::GetMicConfig() const {
    std::lock_guard<std::mutex> lock(cfg_mutex_);
    return cfg_;
}

bool DeskbotAudioCodec::ResetMicConfig(bool persist_nvs) {
    return ApplyMicConfig(MakeDefaultMicConfig(), persist_nvs);
}

void DeskbotAudioCodec::SetOutputVolume(int volume) {
    {
        std::lock_guard<std::mutex> lock(data_if_mutex_);
        if (output_enabled_ && output_dev_ != nullptr) {
            ESP_ERROR_CHECK_WITHOUT_ABORT(esp_codec_dev_set_out_vol(output_dev_, volume));
        }
    }
    AudioCodec::SetOutputVolume(volume);
}

void DeskbotAudioCodec::SetInputGain(float gain) {
    MicConfigNvs cfg = GetMicConfig();
    cfg.mic1_gain_db = gain;
    cfg.mic2_gain_db = gain;
    ApplyMicConfig(cfg, true);
}

// esp_codec_dev set_fmt stops the channel before reconfiguration. RX also
// reconfigures the shared TX clock when the startup sound has closed the DAC.
// Check the hardware state: the duplex driver can defer a close until its peer stops.
void DeskbotAudioCodec::PrepareI2sForOpenLocked(bool capture) {
    auto ensure_running = [](i2s_chan_handle_t channel) {
        i2s_chan_info_t info{};
        ESP_ERROR_CHECK(i2s_channel_get_info(channel, &info));
        if (!info.is_enabled) {
            ESP_ERROR_CHECK(i2s_channel_enable(channel));
        }
    };
    ensure_running(tx_handle_);
    if (capture) {
        ensure_running(rx_handle_);
    }
}

void DeskbotAudioCodec::EnableInput(bool enable) {
    std::lock_guard<std::mutex> lock(data_if_mutex_);
    if (enable == input_enabled_) {
        return;
    }
    if (enable) {
        // Capture all 4 TDM slots (MIC1, MIC3/Ref, MIC2, MIC4/NC) for 64-bit DMA alignment
        // and simultaneous dual-mic capture.
        esp_codec_dev_sample_info_t fs = {
            .bits_per_sample = 16,
            .channel = 4,
            .channel_mask = static_cast<uint16_t>(
                ESP_CODEC_DEV_MAKE_CHANNEL_MASK(0) |
                ESP_CODEC_DEV_MAKE_CHANNEL_MASK(1) |
                ESP_CODEC_DEV_MAKE_CHANNEL_MASK(2) |
                ESP_CODEC_DEV_MAKE_CHANNEL_MASK(3)),
            .sample_rate = static_cast<uint32_t>(input_sample_rate_),
            .mclk_multiple = 0,
        };
        PrepareI2sForOpenLocked(true);
        ESP_ERROR_CHECK(esp_codec_dev_open(input_dev_, &fs));
        hpf_x1_ = 0.0f;
        hpf_y1_ = 0.0f;
        hpf_x2_ = 0.0f;
        hpf_y2_ = 0.0f;
        gate_env_sq_ = 0.0f;
        gate_gain_ = 1.0f;
        aec_dig_gain_ = dsp_gain_lin_.load(std::memory_order_acquire);
        gate_hold_samples_ = 0U;
        last_ref_active_us_ = 0LL;
        ApplyHardwareGainsInternalLocked();
        const uint32_t warmup = static_cast<uint32_t>(std::max(input_sample_rate_, 16000) / 5);
        input_warmup_frames_.store(warmup, std::memory_order_release);
        AudioCodec::EnableInput(true);
    } else {
        AudioCodec::EnableInput(false);
        input_warmup_frames_.store(0U, std::memory_order_release);
        ESP_ERROR_CHECK(esp_codec_dev_close(input_dev_));
    }
}

void DeskbotAudioCodec::EnableOutput(bool enable) {
    std::lock_guard<std::mutex> lock(output_mutex_);
    if (!enable) {
        const int64_t now_us = esp_timer_get_time();
        const int64_t last_sfx = last_sfx_output_us_.load(std::memory_order_acquire);
        if (sfx_active_.load(std::memory_order_acquire) ||
            (last_sfx > 0 && (now_us - last_sfx) < 3000000LL)) {
            // Protect active EMO SFX playback or tail from AudioService's 15s idle power timer.
            return;
        }
    }

    std::lock_guard<std::mutex> data_lock(data_if_mutex_);
    if (enable == output_enabled_) {
        return;
    }
    if (enable) {
        esp_codec_dev_sample_info_t fs = {
            .bits_per_sample = 16,
            .channel = 1,
            .channel_mask = 0,
            .sample_rate = static_cast<uint32_t>(output_sample_rate_),
            .mclk_multiple = 0,
        };
        PrepareI2sForOpenLocked(false);
        ESP_ERROR_CHECK(esp_codec_dev_open(output_dev_, &fs));
        ESP_ERROR_CHECK(esp_codec_dev_set_out_vol(output_dev_, output_volume_));
    } else {
        ESP_ERROR_CHECK(esp_codec_dev_close(output_dev_));
    }
    AudioCodec::EnableOutput(enable);
}

int DeskbotAudioCodec::Read(int16_t* dest, int samples) {
    if (!input_enabled_ || dest == nullptr || samples <= 0) {
        return 0;
    }
    const int ret = esp_codec_dev_read(input_dev_, dest, samples * static_cast<int>(sizeof(int16_t)));
    return (ret == ESP_CODEC_DEV_OK) ? samples : 0;
}

int DeskbotAudioCodec::Write(const int16_t* data, int samples) {
    if (!output_enabled_ || data == nullptr || samples <= 0) {
        return 0;
    }
    ESP_ERROR_CHECK_WITHOUT_ABORT(
        esp_codec_dev_write(output_dev_, const_cast<int16_t*>(data), samples * static_cast<int>(sizeof(int16_t))));
    return samples;
}

void DeskbotAudioCodec::OutputData(std::vector<int16_t>& data) {
    const int64_t now_us = esp_timer_get_time();
    last_tts_output_us_.store(now_us, std::memory_order_release);

    const float target_rms = ComputeBlockRms01(data);
    const float prev = tts_rms_.load(std::memory_order_relaxed);
    const float smoothed = (target_rms > prev) ? (prev * 0.35f + target_rms * 0.65f)
                                               : (prev * 0.68f + target_rms * 0.32f);
    tts_rms_.store(smoothed, std::memory_order_release);

    std::lock_guard<std::mutex> lock(output_mutex_);
    Write(data.data(), static_cast<int>(data.size()));
}

bool DeskbotAudioCodec::InputData(std::vector<int16_t>& data) {
    if (!input_enabled_ || input_dev_ == nullptr || data.empty()) {
        return false;
    }

    const size_t out_ch = static_cast<size_t>(std::max(1, input_channels_));
    const size_t total_frames = data.size() / out_ch;
    if (total_frames == 0U) {
        return false;
    }

    const uint8_t mode = dsp_mode_.load(std::memory_order_acquire);
    const bool hpf_en = dsp_hpf_.load(std::memory_order_acquire);
    const bool lim_en = dsp_limiter_.load(std::memory_order_acquire);
    const float gain_lin = dsp_gain_lin_.load(std::memory_order_acquire);
    const bool gate_en = dsp_gate_enabled_.load(std::memory_order_acquire);
    const float gate_th_sq = dsp_gate_thresh_sq_.load(std::memory_order_acquire);
    const auto dbg_cb = mic_debug_tap_cb_.load(std::memory_order_acquire);
    void* dbg_user = mic_debug_tap_user_.load(std::memory_order_acquire);
    const auto music_cb = music_tap_cb_.load(std::memory_order_acquire);
    void* music_user = music_tap_user_.load(std::memory_order_acquire);

    constexpr float kGateEnvAlpha = 0.0028f;      // ~15 ms RMS EMA @ 24 kHz
    constexpr float kGateAttackAlpha = 0.015f;    // ~2.8 ms fast open on speech start
    constexpr float kGateReleaseAlpha = 0.00025f; // ~165 ms smooth close
    constexpr uint32_t kGateHoldSamples = 7200U;  // 300 ms hold @ 24 kHz
    constexpr float kGateFloorGain = 0.125f;      // -18 dB soft attenuation in idle silence

    size_t offset_frames = 0U;
    while (offset_frames < total_frames) {
        const size_t chunk_frames = std::min(total_frames - offset_frames, kMaxFramesPerCall);
        const int read_bytes = static_cast<int>(chunk_frames * 4U * sizeof(int16_t));
        const int ret = esp_codec_dev_read(input_dev_, tdm_rx_buf_.data(), read_bytes);
        if (ret != ESP_CODEC_DEV_OK) {
            return false;
        }

        const int64_t now_us = esp_timer_get_time();
        for (size_t f = 0U; f < chunk_frames; ++f) {
            const int16_t ref_s = tdm_rx_buf_[f * 4U + 1U];
            if (ref_s >= 160 || ref_s <= -160) {
                last_ref_active_us_ = now_us;
                break;
            }
        }
        const bool aec_linear_zone =
            HasRecentTts(450000LL) ||
            sfx_active_.load(std::memory_order_acquire) ||
            (last_ref_active_us_ > 0LL && (now_us - last_ref_active_us_) < 450000LL);

        const uint32_t warmup_before = input_warmup_frames_.load(std::memory_order_acquire);
        uint32_t warmup_rem = warmup_before;
        bool chunk_had_warmup = false;

        for (size_t f = 0U; f < chunk_frames; ++f) {
            // ES7210 TDM slot order: Slot0 = MIC1, Slot1 = MIC3 (Echo Ref), Slot2 = MIC2, Slot3 = MIC4
            const size_t tdm_idx = f * 4U;
            const int16_t m1_raw = tdm_rx_buf_[tdm_idx + 0U];
            const int16_t ref_raw = tdm_rx_buf_[tdm_idx + 1U];
            const int16_t m2_raw = tdm_rx_buf_[tdm_idx + 2U];

            const size_t dst_idx = (offset_frames + f) * out_ch;
            if (warmup_rem > 0U) {
                if (warmup_rem <= kHpfPrechargeFrames && hpf_en) {
                    const float m1_f = static_cast<float>(m1_raw);
                    const float y1 = kHpfAlpha * (hpf_y1_ + m1_f - hpf_x1_);
                    hpf_x1_ = m1_f;
                    hpf_y1_ = y1;

                    const float m2_f = static_cast<float>(m2_raw);
                    const float y2 = kHpfAlpha * (hpf_y2_ + m2_f - hpf_x2_);
                    hpf_x2_ = m2_f;
                    hpf_y2_ = y2;
                }
                data[dst_idx] = 0;
                if (out_ch >= 2U) {
                    data[dst_idx + 1U] = 0;
                }
                music_io_buf_[f * 2U + 0U] = 0;
                music_io_buf_[f * 2U + 1U] = 0;
                warmup_rem--;
                chunk_had_warmup = true;
                continue;
            }

            float m1 = static_cast<float>(m1_raw);
            float m2 = static_cast<float>(m2_raw);
            if (hpf_en) {
                const float y1 = kHpfAlpha * (hpf_y1_ + m1 - hpf_x1_);
                hpf_x1_ = m1;
                hpf_y1_ = y1;
                m1 = y1;

                const float y2 = kHpfAlpha * (hpf_y2_ + m2 - hpf_x2_);
                hpf_x2_ = m2;
                hpf_y2_ = y2;
                m2 = y2;
            }

            float combined = 0.0f;
            if (mode == static_cast<uint8_t>(MicInputMode::kMic1Only)) {
                combined = m1;
            } else if (mode == static_cast<uint8_t>(MicInputMode::kMic2Only)) {
                combined = m2;
            } else {
                combined = kDualSumScale * (m1 + m2);
            }

            // Pre-digital-boost PCM for MusicManager keeps music detection invariant to user digital boost
            const int32_t music_clamped = std::clamp<int32_t>(static_cast<int32_t>(std::lrintf(combined)), -32767, 32767);
            music_io_buf_[f * 2U + 0U] = static_cast<int16_t>(music_clamped);
            music_io_buf_[f * 2U + 1U] = ref_raw;

            // Cap digital boost at <= 0 dB during speaker playback to preserve AEC linearity.
            const float target_dig_gain = aec_linear_zone ? std::min(gain_lin, 1.0f) : gain_lin;
            const float dig_alpha = (target_dig_gain < aec_dig_gain_) ? 0.015f : 0.0005f;
            aec_dig_gain_ += (target_dig_gain - aec_dig_gain_) * dig_alpha;

            float boosted = combined * aec_dig_gain_;

            // AEC-safe soft downward expander: only attenuates idle silence when speaker playback + tail are quiet
            const float norm = boosted / 32768.0f;
            gate_env_sq_ += (norm * norm - gate_env_sq_) * kGateEnvAlpha;
            if (!gate_en || aec_linear_zone) {
                gate_gain_ += (1.0f - gate_gain_) * kGateAttackAlpha;
            } else {
                float target_gain = kGateFloorGain;
                if (gate_env_sq_ >= gate_th_sq) {
                    gate_hold_samples_ = kGateHoldSamples;
                    target_gain = 1.0f;
                } else if (gate_hold_samples_ > 0U) {
                    gate_hold_samples_--;
                    target_gain = 1.0f;
                }
                const float alpha = (target_gain > gate_gain_) ? kGateAttackAlpha : kGateReleaseAlpha;
                gate_gain_ += (target_gain - gate_gain_) * alpha;
            }
            boosted *= gate_gain_;

            // Keep waveform 100% linear during speaker playback so ESP-SR FD-AEC cancels echo cleanly
            if (lim_en && !aec_linear_zone) {
                const float x = boosted / 32768.0f;
                const float ax = std::fabs(x);
                if (ax > 0.70f) {
                    const float ex = ax - 0.70f;
                    const float y = 0.70f + 0.29f * (ex / (ex + 0.29f));
                    boosted = std::copysign(y, x) * 32768.0f;
                }
            }

            const int32_t clamped = std::clamp<int32_t>(static_cast<int32_t>(std::lrintf(boosted)), -32767, 32767);
            const int16_t mic_out = static_cast<int16_t>(clamped);

            data[dst_idx] = mic_out;
            if (out_ch >= 2U) {
                data[dst_idx + 1U] = ref_raw;
            }

            if (dbg_cb != nullptr) {
                debug_quad_buf_[tdm_idx + 0U] = m1_raw;
                debug_quad_buf_[tdm_idx + 1U] = m2_raw;
                debug_quad_buf_[tdm_idx + 2U] = mic_out;
                debug_quad_buf_[tdm_idx + 3U] = ref_raw;
            }
        }

        if (warmup_before > 0U) {
            const uint32_t consumed = warmup_before - warmup_rem;
            uint32_t cur = input_warmup_frames_.load(std::memory_order_acquire);
            while (cur > 0U) {
                const uint32_t next = (cur > consumed) ? (cur - consumed) : 0U;
                if (input_warmup_frames_.compare_exchange_weak(cur, next, std::memory_order_acq_rel)) {
                    break;
                }
            }
        }

        if (dbg_cb != nullptr && !chunk_had_warmup) {
            dbg_cb(debug_quad_buf_.data(), chunk_frames * 4U, 4U, dbg_user);
        }
        if (music_cb != nullptr && !chunk_had_warmup) {
            music_cb(music_io_buf_.data(), chunk_frames * 2U, 2U, music_user);
        }
        offset_frames += chunk_frames;
    }

    return true;
}

void DeskbotAudioCodec::SetMusicInputTap(MusicInputTapFn cb, void* user_data) {
    music_tap_user_.store(user_data, std::memory_order_release);
    music_tap_cb_.store(cb, std::memory_order_release);
}

void DeskbotAudioCodec::SetMicDebugTap(MicDebugTapFn cb, void* user_data) {
    mic_debug_tap_user_.store(user_data, std::memory_order_release);
    mic_debug_tap_cb_.store(cb, std::memory_order_release);
}

bool DeskbotAudioCodec::WriteSfxBlock(const int16_t* pcm, size_t samples) {
    if (pcm == nullptr || samples == 0U || samples > sfx_io_buf_.size()) {
        return false;
    }
    if (HasRecentTts(250000LL)) {
        return false;
    }

    std::lock_guard<std::mutex> lock(output_mutex_);
    if (!output_enabled()) {
        std::lock_guard<std::mutex> data_lock(data_if_mutex_);
        if (!output_enabled_ && output_dev_ != nullptr) {
            esp_codec_dev_sample_info_t fs = {
                .bits_per_sample = 16,
                .channel = 1,
                .channel_mask = 0,
                .sample_rate = static_cast<uint32_t>(output_sample_rate_),
                .mclk_multiple = 0,
            };
            PrepareI2sForOpenLocked(false);
            if (esp_codec_dev_open(output_dev_, &fs) == ESP_CODEC_DEV_OK) {
                esp_codec_dev_set_out_vol(output_dev_, output_volume_);
                AudioCodec::EnableOutput(true);
            }
        }
    }
    if (samples == sfx_io_buf_.size()) {
        std::memcpy(sfx_io_buf_.data(), pcm, samples * sizeof(int16_t));
    } else {
        std::memcpy(sfx_io_buf_.data(), pcm, samples * sizeof(int16_t));
        std::memset(sfx_io_buf_.data() + samples, 0, (sfx_io_buf_.size() - samples) * sizeof(int16_t));
    }
    Write(sfx_io_buf_.data(), static_cast<int>(sfx_io_buf_.size()));
    last_sfx_output_us_.store(esp_timer_get_time(), std::memory_order_release);
    return true;
}

void DeskbotAudioCodec::ReleaseSfxOutputIfIdle() {
    std::lock_guard<std::mutex> lock(output_mutex_);
    if (sfx_active_.load(std::memory_order_acquire)) {
        return;
    }
    if (!output_enabled()) {
        return;
    }
    // Keep TX clock alive while duplex RX is active so ES7210/I2S0 RX never stalls.
    if (duplex() && input_enabled()) {
        return;
    }
    if (HasRecentTts(3000000LL)) {
        return;
    }
    const int64_t now_us = esp_timer_get_time();
    const int64_t last_sfx = last_sfx_output_us_.load(std::memory_order_acquire);
    if (last_sfx > 0 && (now_us - last_sfx) >= 3000000LL) {
        std::lock_guard<std::mutex> data_lock(data_if_mutex_);
        if (output_enabled_ && output_dev_ != nullptr) {
            esp_codec_dev_close(output_dev_);
            AudioCodec::EnableOutput(false);
        }
    }
}

bool DeskbotAudioCodec::HasRecentTts(int64_t window_us) const {
    const int64_t last_tts = last_tts_output_us_.load(std::memory_order_acquire);
    if (last_tts <= 0) {
        return false;
    }
    return (esp_timer_get_time() - last_tts) < window_us;
}

float DeskbotAudioCodec::GetTtsRms() const {
    const int64_t last_tts = last_tts_output_us_.load(std::memory_order_acquire);
    if (last_tts <= 0 || (esp_timer_get_time() - last_tts) > 120000LL) {
        return 0.0f;
    }
    return tts_rms_.load(std::memory_order_acquire);
}

} // namespace deskbot_fw
