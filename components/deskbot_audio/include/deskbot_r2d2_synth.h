#pragma once

#include "deskbot_audio_types.h"
#include <cstddef>
#include <cstdint>

namespace deskbot {

// 2-pole zero-DC/zero-Nyquist bandpass resonator with unity peak gain (Klatt formant stage).
struct FormantResonator {
    float b0 = 0.0f;
    float a1 = 0.0f;
    float a2 = 0.0f;
    float x1 = 0.0f;
    float x2 = 0.0f;
    float y1 = 0.0f;
    float y2 = 0.0f;

    void Reset() {
        x1 = 0.0f;
        x2 = 0.0f;
        y1 = 0.0f;
        y2 = 0.0f;
    }

    void Set(float freq_hz, float bw_hz);

    inline float Process(float x) {
        const float y = b0 * (x - x2) - a1 * y1 - a2 * y2;
        x2 = x1;
        x1 = x;
        y2 = y1;
        y1 = y;
        return y;
    }
};

// Direct Form I Audio EQ Biquad filter (High-Pass, Low-Pass, Peaking Presence EQ).
struct BiquadFilter {
    float b0 = 1.0f;
    float b1 = 0.0f;
    float b2 = 0.0f;
    float a1 = 0.0f;
    float a2 = 0.0f;
    float x1 = 0.0f;
    float x2 = 0.0f;
    float y1 = 0.0f;
    float y2 = 0.0f;

    void Reset() {
        x1 = 0.0f;
        x2 = 0.0f;
        y1 = 0.0f;
        y2 = 0.0f;
    }

    void SetHighPass(float freq_hz, float q);
    void SetLowPass(float freq_hz, float q);
    void SetPeaking(float freq_hz, float q, float gain_db);

    inline float Process(float x) {
        const float y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1;
        x1 = x;
        y2 = y1;
        y1 = y;
        return y;
    }
};

// Zero-allocation EMO Voice + Non-Verbal Chirp DSP Synthesizer at 24 kHz mono:
// 1. Source/Tract: Rosenberg glottal + 3 parallel F1/F2/F3 resonators (+20% formant shift),
//    or EMO Non-Verbal Chirps (Sine / Triangle / Soft Saw + full ADSR + pitch curves)
// 2. Robotic Modulation: 12.5 ms Comb Filter (fb 0.45, wet 0.28) + subtle 48 Hz Ring Mod (0.10)
// 3. Micro-Speaker EQ: 280 Hz 18 dB/oct HPF -> 3200 Hz +4 dB Presence Boost -> 9800 Hz LPF
// 4. Dynamics & Smooth Tail: 5:1 Compressor (-22 dBFS, 5/60 ms) -> -1 dBFS Soft Limiter + 280 ms velvet tail
class R2D2Synth {
public:
    R2D2Synth() = default;
    ~R2D2Synth() = default;

    void Reset();

    // Starts synthesis of a multi-syllable phrase immediately (with optional organic jitter).
    void StartPhrase(const PhraseDef& phrase,
                     float master_gain,
                     float pitch_scale = 1.0f,
                     float tempo_scale = 1.0f,
                     uint32_t jitter_seed = 0U,
                     bool apply_jitter = true);

    // Triggers a 14 ms click-free half-cosine fade-out and drains active state.
    void RequestStop();

    // Synthesizes `frames` mono 16-bit PCM samples into `out_pcm`. Always overwrites entire buffer.
    void RenderBlock(int16_t* out_pcm, size_t frames);

    bool IsActive() const { return active_; }
    float GetLiveRms() const { return env_rms_; }

private:
    float EvaluatePitchHz(const SyllableDef& s, float u) const;
    float NextNoise();
    uint32_t NextRand();
    void UpdateFormants(const SyllableDef& s, float u, bool immediate = false);
    void InitMasterEq();

    static constexpr size_t   kFadeOutSamples   = (kAudioSampleRateHz * 14U) / 1000U;   // 14 ms smooth stop
    static constexpr size_t   kCombDelaySamples = (kAudioSampleRateHz * 125U) / 10000U; // 12.5 ms = 300 samples
    static constexpr uint32_t kTailDrainSamples = (kAudioSampleRateHz * 280U) / 1000U;  // 280 ms velvet tail
    static constexpr uint32_t kTailFadeSamples  = (kAudioSampleRateHz * 180U) / 1000U;  // 180 ms post-comp velvet fade

    PhraseDef phrase_{nullptr, 0U};
    uint8_t   syllable_idx_ = 0U;
    bool      active_ = false;
    bool      draining_tail_ = false;
    bool      stopping_ = false;
    SynthMode last_active_mode_ = SynthMode::kVoiceFormant;
    size_t    stop_samples_left_ = 0U;
    uint32_t  tail_samples_left_ = 0U;

    uint32_t sample_in_syllable_ = 0U;
    uint32_t delay_samples_ = 0U;
    uint32_t dur_samples_ = 0U;
    uint32_t att_samples_ = 1U;
    uint32_t dec_samples_ = 0U;
    uint32_t rel_samples_ = 1U;
    float    sustain_lvl_ = 1.0f;
    float    comb_wet_scale_ = 1.0f;
    uint32_t asp_samples_ = 0U;
    uint32_t tail_samples_ = 0U;
    uint32_t ctrl_div_ = 0U;

    float master_gain_ = 0.75f;
    float pitch_scale_ = 1.0f;
    float tempo_scale_ = 1.0f;

    float phase_c_ = 0.0f;
    float phase_m_ = 0.0f;
    float phase_vib_ = 0.0f;
    float phase_am_ = 0.0f;
    float glottal_phase_ = 0.0f;
    float ring_phase_ = 0.0f;

    // Chamberlin State Variable Filter state (kEmoChirp LP/BP)
    float svf_low_ = 0.0f;
    float svf_band_ = 0.0f;

    // Parallel vocal-tract resonators + consonant tail filter (kVoiceFormant)
    FormantResonator f1_{};
    FormantResonator f2_{};
    FormantResonator f3_{};
    FormantResonator fric_{};
    float cur_f1_ = 660.0f;
    float cur_f2_ = 1280.0f;
    float cur_f3_ = 2480.0f;
    float cur_bw1_ = 86.0f;
    float cur_bw2_ = 112.0f;
    float cur_bw3_ = 155.0f;
    bool  formant_primed_ = false;
    float nasal_att_ = 1.0f;
    float rad_x1_ = 0.0f;

    // EMO Short Comb Delay (12.5 ms @ 24 kHz)
    float  comb_buf_[kCombDelaySamples]{};
    size_t comb_idx_ = 0U;
    float  comb_lp_ = 0.0f;

    // Micro-Speaker EQ (18 dB/oct 280 Hz HPF + 3.2 kHz +4 dB Presence + 9.8 kHz LPF)
    float        hpf1_x1_ = 0.0f;
    float        hpf1_y1_ = 0.0f;
    BiquadFilter hpf2_{};
    BiquadFilter presence_eq_{};
    BiquadFilter lpf_{};
    bool         eq_initialized_ = false;

    // Dynamics Compressor (-22 dBFS, 5:1, 5 ms atk / 60 ms rel)
    float comp_env_ = 0.0f;

    float env_rms_ = 0.0f;
    uint32_t rng_state_ = 0x9E3779B9U;

    void PrepareSyllable(uint8_t idx);
};

} // namespace deskbot
