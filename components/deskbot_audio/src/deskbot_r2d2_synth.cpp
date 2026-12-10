#include "deskbot_r2d2_synth.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace deskbot {

namespace {

constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kPi    = 3.14159265358979323846f;
constexpr float kInvFs = 1.0f / static_cast<float>(kAudioSampleRateHz);

// 1-pole stage of 280 Hz 18 dB/oct micro-speaker HPF: rc = 1/(2*pi*280), alpha = rc/(rc + 1/24000)
constexpr float kHpf1Alpha = 0.9293f;

// 48 Hz subtle EMO robotic modulation & Comb filter constants (from EMO acoustic profile)
constexpr float kRingModHz      = 48.0f;
constexpr float kRingModWet     = 0.10f;
constexpr float kCombFeedback   = 0.40f;
constexpr float kCombWetBase    = 0.28f;

// Compressor constants: -22 dBFS, 5:1, attack 5 ms, release 60 ms @ 24 kHz
constexpr float kCompThreshLin  = 0.0794328f; // 10^(-22/20)
constexpr float kCompSlope      = 0.80f;      // 1 - 1/5.0
constexpr float kCompAtkCoeff   = 0.991701f;  // exp(-1 / (0.005 * 24000))
constexpr float kCompRelCoeff   = 0.999306f;  // exp(-1 / (0.060 * 24000))
constexpr float kLimiterCeil    = 0.89125f;   // -1.0 dBFS ceiling

inline float ClampF(float v, float lo, float hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline float WrapPhase(float p) {
    if (p >= kTwoPi) {
        p -= kTwoPi * std::floor(p / kTwoPi);
    } else if (p < 0.0f) {
        p += kTwoPi;
    }
    return p;
}

struct VowelTarget {
    float f1, f2, f3;
    float bw1, bw2, bw3;
    float nasal_att;
};

// Baseline vowel table before +20%..+25% EMO vocal-tract formant scaling
constexpr VowelTarget kVowels[] = {
    // kAh: warm open "ah"
    {740.0f, 1180.0f, 2550.0f, 92.0f, 118.0f, 160.0f, 1.00f},
    // kEe: bright cute "ee"
    {310.0f, 2280.0f, 3050.0f, 70.0f, 110.0f, 165.0f, 1.00f},
    // kOo: rounded "oo" / w-glide
    {340.0f, 880.0f,  2350.0f, 75.0f, 102.0f, 145.0f, 1.00f},
    // kEh: expressive "eh" ("yeah" / "hey")
    {560.0f, 1920.0f, 2650.0f, 80.0f, 112.0f, 155.0f, 1.00f},
    // kOh: rounded open "oh" ("whoa" / "aww")
    {590.0f, 920.0f,  2450.0f, 85.0f, 108.0f, 155.0f, 1.00f},
    // kUh: neutral questioning "uh" ("huh?" / "uh-oh")
    {660.0f, 1280.0f, 2480.0f, 86.0f, 112.0f, 155.0f, 1.00f},
    // kMm: closed nasal hum "mm" ("mm-hmm" / purr / loving)
    {295.0f, 960.0f,  2200.0f, 78.0f, 145.0f, 185.0f, 0.30f},
};

VowelTarget LookupVowel(VowelId id) {
    const uint8_t idx = static_cast<uint8_t>(id);
    if (idx < static_cast<uint8_t>(sizeof(kVowels) / sizeof(kVowels[0]))) {
        return kVowels[idx];
    }
    return kVowels[static_cast<uint8_t>(VowelId::kUh)];
}

// Warm Rosenberg-B glottal waveform + optional harmonic shimmer
inline float RosenbergGlottal(float p01, float sheen) {
    constexpr float kTp = 0.44f;
    constexpr float kTn = 0.14f;
    float g = 0.0f;
    if (p01 < kTp) {
        g = 0.5f * (1.0f - std::cos(kPi * (p01 / kTp)));
    } else if (p01 < (kTp + kTn)) {
        g = std::cos((kPi * 0.5f) * ((p01 - kTp) / kTn));
    }
    float out = g - 0.30f;
    if (sheen > 0.001f) {
        const float mod = std::sin(kTwoPi * p01);
        out += sheen * 0.32f * std::sin(kTwoPi * p01 * 2.0f + 0.55f * mod);
    }
    return out;
}

inline float EvalChirpWave(ChirpWave wave, float phase_rad, float fm_mod) {
    const float p = WrapPhase(phase_rad + fm_mod);
    switch (wave) {
        case ChirpWave::kTriangle: {
            const float norm = p * (1.0f / kTwoPi); // [0..1)
            return (norm < 0.5f) ? (4.0f * norm - 1.0f) : (3.0f - 4.0f * norm);
        }
        case ChirpWave::kSoftSaw: {
            // Quasi-bandlimited 4-harmonic sawtooth (rich buzz without harsh high-freq aliasing)
            return 0.62f * std::sin(p) + 0.31f * std::sin(2.0f * p) +
                   0.18f * std::sin(3.0f * p) + 0.10f * std::sin(4.0f * p);
        }
        case ChirpWave::kSine:
        default:
            return std::sin(p);
    }
}

} // namespace

void FormantResonator::Set(float freq_hz, float bw_hz) {
    const float fc = ClampF(freq_hz, 160.0f, 4800.0f);
    const float bw = ClampF(bw_hz, 40.0f, 900.0f);
    const float r = std::exp(-kPi * bw * kInvFs);
    a1 = -2.0f * r * std::cos(kTwoPi * fc * kInvFs);
    a2 = r * r;
    b0 = 0.5f * (1.0f - a2);
}

void BiquadFilter::SetHighPass(float freq_hz, float q) {
    const float fc = ClampF(freq_hz, 40.0f, 9000.0f);
    const float w0 = kTwoPi * fc * kInvFs;
    const float cs = std::cos(w0);
    const float sn = std::sin(w0);
    const float alpha = sn / (2.0f * std::max(0.25f, q));
    const float inv_a0 = 1.0f / (1.0f + alpha);
    b0 = ((1.0f + cs) * 0.5f) * inv_a0;
    b1 = -(1.0f + cs) * inv_a0;
    b2 = b0;
    a1 = (-2.0f * cs) * inv_a0;
    a2 = (1.0f - alpha) * inv_a0;
}

void BiquadFilter::SetLowPass(float freq_hz, float q) {
    const float fc = ClampF(freq_hz, 200.0f, 10800.0f);
    const float w0 = kTwoPi * fc * kInvFs;
    const float cs = std::cos(w0);
    const float sn = std::sin(w0);
    const float alpha = sn / (2.0f * std::max(0.25f, q));
    const float inv_a0 = 1.0f / (1.0f + alpha);
    b0 = ((1.0f - cs) * 0.5f) * inv_a0;
    b1 = (1.0f - cs) * inv_a0;
    b2 = b0;
    a1 = (-2.0f * cs) * inv_a0;
    a2 = (1.0f - alpha) * inv_a0;
}

void BiquadFilter::SetPeaking(float freq_hz, float q, float gain_db) {
    const float fc = ClampF(freq_hz, 150.0f, 9500.0f);
    const float A = std::pow(10.0f, gain_db * 0.025f);
    const float w0 = kTwoPi * fc * kInvFs;
    const float cs = std::cos(w0);
    const float sn = std::sin(w0);
    const float alpha = sn / (2.0f * std::max(0.25f, q));
    const float inv_a0 = 1.0f / (1.0f + alpha / A);
    b0 = (1.0f + alpha * A) * inv_a0;
    b1 = (-2.0f * cs) * inv_a0;
    b2 = (1.0f - alpha * A) * inv_a0;
    a1 = (-2.0f * cs) * inv_a0;
    a2 = (1.0f - alpha / A) * inv_a0;
}

void R2D2Synth::InitMasterEq() {
    if (eq_initialized_) {
        return;
    }
    // Match EMO Micro-Speaker EQ profile: 280 Hz HPF + 3200 Hz (+4 dB, Q=1.4) + 9800 Hz LPF
    hpf2_.SetHighPass(280.0f, 0.7071f);
    presence_eq_.SetPeaking(3200.0f, 1.4f, 4.0f);
    lpf_.SetLowPass(9800.0f, 0.7071f);
    eq_initialized_ = true;
}

void R2D2Synth::Reset() {
    InitMasterEq();
    phrase_ = PhraseDef{nullptr, 0U};
    syllable_idx_ = 0U;
    active_ = false;
    draining_tail_ = false;
    stopping_ = false;
    last_active_mode_ = SynthMode::kVoiceFormant;
    stop_samples_left_ = 0U;
    tail_samples_left_ = 0U;
    sample_in_syllable_ = 0U;
    delay_samples_ = 0U;
    dur_samples_ = 0U;
    asp_samples_ = 0U;
    tail_samples_ = 0U;
    ctrl_div_ = 0U;
    phase_c_ = 0.0f;
    phase_m_ = 0.0f;
    phase_vib_ = 0.0f;
    phase_am_ = 0.0f;
    glottal_phase_ = 0.0f;
    ring_phase_ = 0.0f;
    svf_low_ = 0.0f;
    svf_band_ = 0.0f;
    f1_.Reset();
    f2_.Reset();
    f3_.Reset();
    fric_.Reset();
    formant_primed_ = false;
    nasal_att_ = 1.0f;
    rad_x1_ = 0.0f;
    std::memset(comb_buf_, 0, sizeof(comb_buf_));
    comb_idx_ = 0U;
    comb_lp_ = 0.0f;
    hpf1_x1_ = 0.0f;
    hpf1_y1_ = 0.0f;
    hpf2_.Reset();
    presence_eq_.Reset();
    lpf_.Reset();
    comp_env_ = 0.0f;
    env_rms_ = 0.0f;
}

uint32_t R2D2Synth::NextRand() {
    rng_state_ = rng_state_ * 1664525U + 1013904223U;
    return rng_state_;
}

float R2D2Synth::NextNoise() {
    const uint32_t r = NextRand();
    const int32_t signed_val = static_cast<int32_t>(r >> 16) - 32768;
    return static_cast<float>(signed_val) * (1.0f / 32768.0f);
}

void R2D2Synth::StartPhrase(const PhraseDef& phrase,
                            float master_gain,
                            float pitch_scale,
                            float tempo_scale,
                            uint32_t jitter_seed,
                            bool apply_jitter) {
    InitMasterEq();
    if (phrase.syllables == nullptr || phrase.count == 0U) {
        RequestStop();
        return;
    }

    const bool was_silent = !active_;

    rng_state_ = (jitter_seed != 0U) ? (jitter_seed ^ 0xA5A55A5AU) : (rng_state_ ^ 0x13572468U);
    float pitch_jit = 1.0f;
    float tempo_jit = 1.0f;
    if (apply_jitter) {
        const float r1 = static_cast<float>((NextRand() >> 16) & 0xFFFFU) / 65535.0f;
        const float r2 = static_cast<float>((NextRand() >> 16) & 0xFFFFU) / 65535.0f;
        pitch_jit = 0.975f + r1 * 0.050f; // +/- 2.5% subtle natural voice variation
        tempo_jit = 0.960f + r2 * 0.080f;
    }

    phrase_ = phrase;
    syllable_idx_ = 0U;
    master_gain_ = ClampF(master_gain, 0.0f, 1.0f);
    pitch_scale_ = ClampF(pitch_scale * pitch_jit, 0.45f, 2.2f);
    tempo_scale_ = ClampF(tempo_scale * tempo_jit, 0.5f, 2.0f);

    active_ = true;
    draining_tail_ = false;
    stopping_ = false;
    stop_samples_left_ = 0U;
    tail_samples_left_ = 0U;

    if (was_silent) {
        phase_c_ = 0.0f;
        phase_m_ = 0.0f;
        phase_vib_ = 0.0f;
        phase_am_ = 0.0f;
        glottal_phase_ = 0.0f;
        ring_phase_ = 0.0f;
        svf_low_ = 0.0f;
        svf_band_ = 0.0f;
        f1_.Reset();
        f2_.Reset();
        f3_.Reset();
        fric_.Reset();
        formant_primed_ = false;
        rad_x1_ = 0.0f;
        std::memset(comb_buf_, 0, sizeof(comb_buf_));
        comb_idx_ = 0U;
        comb_lp_ = 0.0f;
        comp_env_ = 0.0f;
    }

    PrepareSyllable(0U);
}

void R2D2Synth::RequestStop() {
    if (!active_) {
        return;
    }
    if (!stopping_) {
        stopping_ = true;
        stop_samples_left_ = kFadeOutSamples;
    }
}

void R2D2Synth::PrepareSyllable(uint8_t idx) {
    if (phrase_.syllables == nullptr || idx >= phrase_.count) {
        // Instead of halting abruptly, smoothly drain comb/formant resonances for 280 ms
        draining_tail_ = true;
        tail_samples_left_ = kTailDrainSamples;
        return;
    }
    const SyllableDef& s = phrase_.syllables[idx];
    const bool is_last_syllable = (idx + 1U >= phrase_.count);
    auto ms_to_samples = [&](uint16_t ms, uint32_t min_val) -> uint32_t {
        const uint32_t n = static_cast<uint32_t>(
            std::lround(static_cast<float>(ms) * tempo_scale_ * static_cast<float>(kAudioSampleRateHz) * 0.001f));
        return std::max(min_val, n);
    };

    delay_samples_ = ms_to_samples(s.delay_ms, 0U);
    dur_samples_   = ms_to_samples(s.duration_ms, 480U);
    att_samples_   = ms_to_samples(std::max<uint16_t>(s.attack_ms, 8U), 192U);
    uint16_t min_rel_ms = is_last_syllable ? 65U : 32U;
    rel_samples_   = ms_to_samples(std::max<uint16_t>(s.release_ms, min_rel_ms), is_last_syllable ? 960U : 480U);
    if (is_last_syllable) {
        rel_samples_ = std::min(rel_samples_, std::max<uint32_t>(dur_samples_ / 2U, 480U));
    }
    dec_samples_   = (s.decay_ms > 0U) ? ms_to_samples(s.decay_ms, 0U) : 0U;

    if (att_samples_ + rel_samples_ > dur_samples_) {
        att_samples_ = dur_samples_ / 4U;
        rel_samples_ = is_last_syllable ? (dur_samples_ / 2U) : ((dur_samples_ * 2U) / 5U);
    }
    if (att_samples_ + dec_samples_ + rel_samples_ > dur_samples_) {
        dec_samples_ = (dur_samples_ > (att_samples_ + rel_samples_))
                           ? (dur_samples_ - att_samples_ - rel_samples_)
                           : 0U;
    }

    sustain_lvl_    = ClampF((s.sustain_level > 0.01f) ? s.sustain_level : 1.0f, 0.1f, 1.0f);
    comb_wet_scale_ = ClampF((s.comb_wet_scale >= 0.0f) ? s.comb_wet_scale : 1.0f, 0.0f, 1.5f);

    asp_samples_ = (s.aspiration_ms > 0U)
                       ? std::min(dur_samples_ / 2U, ms_to_samples(s.aspiration_ms, 0U))
                       : 0U;
    tail_samples_ = (s.consonant_tail > 0.01f) ? std::min(dur_samples_ / 3U, (kAudioSampleRateHz * 24U) / 1000U) : 0U;
    sample_in_syllable_ = 0U;
    ctrl_div_ = 0U;
    phase_vib_ = 0.0f;
    phase_am_ = 0.0f;
    fric_.Set(3200.0f, 700.0f);
    UpdateFormants(s, 0.0f, !formant_primed_);
}

void R2D2Synth::UpdateFormants(const SyllableDef& s, float u, bool immediate) {
    if (s.synth_mode != SynthMode::kVoiceFormant) {
        return;
    }
    const VowelTarget v0 = LookupVowel(s.vowel_start);
    const VowelTarget v1 = LookupVowel(s.vowel_end);
    const float g = std::pow(ClampF(u, 0.0f, 1.0f), 0.72f);
    // EMO profile: +15% to +25% formant shift (default ~1.22x)
    const float sc = ClampF((s.formant_scale > 0.5f) ? s.formant_scale : 1.22f, 0.9f, 1.6f);

    const float tgt_f1 = (v0.f1 + (v1.f1 - v0.f1) * g) * sc;
    const float tgt_f2 = (v0.f2 + (v1.f2 - v0.f2) * g) * sc;
    const float tgt_f3 = (v0.f3 + (v1.f3 - v0.f3) * g) * sc;
    const float tgt_bw1 = (v0.bw1 + (v1.bw1 - v0.bw1) * g) * (1.0f + 0.12f * s.robot_sheen);
    const float tgt_bw2 = (v0.bw2 + (v1.bw2 - v0.bw2) * g);
    const float tgt_bw3 = (v0.bw3 + (v1.bw3 - v0.bw3) * g);

    if (immediate || !formant_primed_) {
        cur_f1_ = tgt_f1;
        cur_f2_ = tgt_f2;
        cur_f3_ = tgt_f3;
        cur_bw1_ = tgt_bw1;
        cur_bw2_ = tgt_bw2;
        cur_bw3_ = tgt_bw3;
        formant_primed_ = true;
    } else {
        // Slew-limit formant center frequencies between syllables to avoid filter coefficient clicks
        constexpr float kFormantSlew = 0.35f;
        cur_f1_ += (tgt_f1 - cur_f1_) * kFormantSlew;
        cur_f2_ += (tgt_f2 - cur_f2_) * kFormantSlew;
        cur_f3_ += (tgt_f3 - cur_f3_) * kFormantSlew;
        cur_bw1_ += (tgt_bw1 - cur_bw1_) * kFormantSlew;
        cur_bw2_ += (tgt_bw2 - cur_bw2_) * kFormantSlew;
        cur_bw3_ += (tgt_bw3 - cur_bw3_) * kFormantSlew;
    }

    f1_.Set(cur_f1_, cur_bw1_);
    f2_.Set(cur_f2_, cur_bw2_);
    f3_.Set(cur_f3_, cur_bw3_);
    nasal_att_ = v0.nasal_att + (v1.nasal_att - v0.nasal_att) * g;
}

float R2D2Synth::EvaluatePitchHz(const SyllableDef& s, float u) const {
    const float f0 = std::max(80.0f, s.f_start_hz);
    const float fm = std::max(80.0f, s.f_mid_hz);
    const float f1 = std::max(80.0f, s.f_end_hz);
    float f = f0;
    switch (s.pitch_curve) {
        case PitchCurve::kLinear:
            f = f0 + (f1 - f0) * u;
            break;
        case PitchCurve::kExp:
            f = f0 * std::pow(f1 / f0, u);
            break;
        case PitchCurve::kSCurve: {
            const float su = u * u * (3.0f - 2.0f * u);
            f = f0 + (f1 - f0) * su;
            break;
        }
        case PitchCurve::kArch:
        case PitchCurve::kDip: {
            const float one_m_u = 1.0f - u;
            const float ctrl = 2.0f * fm - 0.5f * (f0 + f1);
            f = one_m_u * one_m_u * f0 + 2.0f * one_m_u * u * ctrl + u * u * f1;
            break;
        }
        default:
            f = f0 + (f1 - f0) * u;
            break;
    }
    return ClampF(f * pitch_scale_, 180.0f, 3600.0f);
}

void R2D2Synth::RenderBlock(int16_t* out_pcm, size_t frames) {
    if (out_pcm == nullptr || frames == 0U) {
        return;
    }
    InitMasterEq();

    if (!active_) {
        std::memset(out_pcm, 0, frames * sizeof(int16_t));
        env_rms_ *= 0.72f;
        if (env_rms_ < 0.002f) {
            env_rms_ = 0.0f;
        }
        return;
    }

    double sum_sq = 0.0;
    for (size_t i = 0; i < frames; ++i) {
        if (!active_) {
            out_pcm[i] = 0;
            continue;
        }

        if (!draining_tail_) {
            const uint32_t total_syl_samples = delay_samples_ + dur_samples_;
            while (!draining_tail_ && sample_in_syllable_ >= total_syl_samples) {
                syllable_idx_++;
                PrepareSyllable(syllable_idx_);
            }
        }

        float dry_sig = 0.0f;

        if (draining_tail_) {
            if (tail_samples_left_ == 0U) {
                active_ = false;
                draining_tail_ = false;
                out_pcm[i] = 0;
                continue;
            }
            // Clock the last active filter stage with 0 excitation for C1-continuous ring-out
            if (last_active_mode_ == SynthMode::kVoiceFormant) {
                const float y1 = f1_.Process(0.0f);
                const float y2 = f2_.Process(0.0f);
                const float y3 = f3_.Process(0.0f);
                const float tract = y1 * 0.95f + (y2 * 0.68f + y3 * 0.34f) * nasal_att_;
                const float rad = tract - 0.52f * rad_x1_;
                rad_x1_ = tract;
                dry_sig = rad * 1.35f;
            } else if (phrase_.syllables != nullptr && phrase_.count > 0U) {
                const SyllableDef& last_s = phrase_.syllables[phrase_.count - 1U];
                const float fc_safe = ClampF(last_s.filter_hz, 260.0f, 4800.0f);
                const float svf_f = ClampF(2.0f * std::sin(kPi * fc_safe * kInvFs), 0.01f, 0.72f);
                const float svf_q = 1.0f / std::max(0.55f, last_s.filter_q);
                svf_low_ += svf_f * svf_band_;
                const float svf_high = 0.0f - svf_low_ - svf_q * svf_band_;
                svf_band_ += svf_f * svf_high;
                const float filtered = (last_s.filter_mode == FilterMode::kBandPass) ? svf_band_ : svf_low_;
                dry_sig = filtered * 0.85f;
            }
            tail_samples_left_--;
        } else if (sample_in_syllable_ < delay_samples_) {
            // Inter-syllable silence gap: keep clocking the previous active filter with 0 excitation so states decay smoothly
            const SyllableDef& gap_s = (syllable_idx_ > 0U) ? phrase_.syllables[syllable_idx_ - 1U]
                                                            : phrase_.syllables[syllable_idx_];
            if (last_active_mode_ == SynthMode::kVoiceFormant) {
                const float y1 = f1_.Process(0.0f);
                const float y2 = f2_.Process(0.0f);
                const float y3 = f3_.Process(0.0f);
                const float tract = y1 * 0.95f + (y2 * 0.68f + y3 * 0.34f) * nasal_att_;
                const float rad = tract - 0.52f * rad_x1_;
                rad_x1_ = tract;
                dry_sig = rad * 1.35f;
            } else {
                const float fc_safe = ClampF(gap_s.filter_hz, 260.0f, 4800.0f);
                const float svf_f = ClampF(2.0f * std::sin(kPi * fc_safe * kInvFs), 0.01f, 0.72f);
                const float svf_q = 1.0f / std::max(0.55f, gap_s.filter_q);
                svf_low_ += svf_f * svf_band_;
                const float svf_high = 0.0f - svf_low_ - svf_q * svf_band_;
                svf_band_ += svf_f * svf_high;
                const float filtered = (gap_s.filter_mode == FilterMode::kBandPass) ? svf_band_ : svf_low_;
                dry_sig = filtered * 0.85f;
            }
        } else {
            const SyllableDef& s = phrase_.syllables[syllable_idx_];
            last_active_mode_ = s.synth_mode;
            const uint32_t pos = sample_in_syllable_ - delay_samples_;
            const float u = ClampF(static_cast<float>(pos) / static_cast<float>(dur_samples_), 0.0f, 1.0f);

            // Smooth cosine ADSR envelope with C1-continuous decay->release handoff and velvety release curve
            float env = sustain_lvl_;
            const uint32_t rel_start = (dur_samples_ > rel_samples_) ? (dur_samples_ - rel_samples_) : 0U;
            if (pos < att_samples_) {
                const float a = static_cast<float>(pos) / static_cast<float>(att_samples_);
                env = 0.5f * (1.0f - std::cos(kPi * a));
            } else if (dec_samples_ > 0U && pos < (att_samples_ + dec_samples_) && pos < rel_start) {
                const float d = static_cast<float>(pos - att_samples_) / static_cast<float>(dec_samples_);
                env = 1.0f + (sustain_lvl_ - 1.0f) * ClampF(d, 0.0f, 1.0f);
            }
            if (pos >= rel_start) {
                float start_env = 1.0f;
                if (rel_start < att_samples_) {
                    const float a_r = static_cast<float>(rel_start) / static_cast<float>(att_samples_);
                    start_env = 0.5f * (1.0f - std::cos(kPi * ClampF(a_r, 0.0f, 1.0f)));
                } else if (dec_samples_ > 0U && rel_start < (att_samples_ + dec_samples_)) {
                    const float d_r = static_cast<float>(rel_start - att_samples_) / static_cast<float>(dec_samples_);
                    start_env = 1.0f + (sustain_lvl_ - 1.0f) * ClampF(d_r, 0.0f, 1.0f);
                } else if (dec_samples_ > 0U) {
                    start_env = sustain_lvl_;
                }
                const float r = static_cast<float>(dur_samples_ - pos) / static_cast<float>(rel_samples_);
                const float rc = 0.5f * (1.0f - std::cos(kPi * ClampF(r, 0.0f, 1.0f)));
                env = start_env * rc * (0.35f + 0.65f * rc);
            }

            // Shared pitch contour + smooth vibrato
            float f_c = EvaluatePitchHz(s, u);
            if (s.vib_hz > 0.1f && s.vib_depth_semi > 0.001f) {
                phase_vib_ = WrapPhase(phase_vib_ + kTwoPi * s.vib_hz * kInvFs);
                const float vib_semi = std::sin(phase_vib_) * s.vib_depth_semi;
                f_c *= std::pow(2.0f, vib_semi / 12.0f);
            }

            // Shared AM tremolo (EMO warm purr)
            float am_mul = 1.0f;
            if (s.am_hz > 0.1f && s.am_depth > 0.001f) {
                phase_am_ = WrapPhase(phase_am_ + kTwoPi * s.am_hz * kInvFs);
                const float lfo01 = 0.5f * (1.0f + std::sin(phase_am_));
                am_mul = (1.0f - s.am_depth) + s.am_depth * lfo01;
            }

            // Apply ADSR gain BEFORE resonators/SVF so resonator internal energy fades smoothly to 0
            // before entering inter-syllable gaps or draining_tail_ (eliminating step jumps/clicks).
            const float gain_env = env * am_mul * s.gain * master_gain_;

            if (s.synth_mode == SynthMode::kVoiceFormant) {
                if ((ctrl_div_ & 15U) == 0U) {
                    UpdateFormants(s, u, false);
                }
                ctrl_div_++;

                glottal_phase_ += f_c * kInvFs;
                if (glottal_phase_ >= 1.0f) {
                    glottal_phase_ -= std::floor(glottal_phase_);
                }

                const float glottal = RosenbergGlottal(glottal_phase_, s.robot_sheen);
                const float breath_src = NextNoise() * 0.42f;

                float voice_blend = 1.0f;
                if (asp_samples_ > 0U && pos < asp_samples_) {
                    voice_blend = static_cast<float>(pos) / static_cast<float>(asp_samples_);
                }
                const float asp_amp = (1.0f - voice_blend) * 0.80f + s.breathiness * 0.42f;
                const float gated_exc = (glottal * voice_blend + breath_src * asp_amp) * gain_env;

                const float y1 = f1_.Process(gated_exc);
                const float y2 = f2_.Process(gated_exc);
                const float y3 = f3_.Process(gated_exc);
                float tract = y1 * 0.95f + (y2 * 0.68f + y3 * 0.34f) * nasal_att_;

                if (tail_samples_ > 0U && pos >= (dur_samples_ - tail_samples_)) {
                    const float tu = static_cast<float>(dur_samples_ - pos) / static_cast<float>(tail_samples_);
                    const float burst_env = std::sin(kPi * ClampF(tu, 0.0f, 1.0f));
                    tract += fric_.Process(NextNoise()) * s.consonant_tail * burst_env * gain_env * 0.45f;
                }

                const float rad = tract - 0.52f * rad_x1_;
                rad_x1_ = tract;
                dry_sig = rad * 1.35f;
            } else {
                // EMO Non-Verbal Chirps (Sine / Triangle / SoftSaw + optional FM + SVF)
                const float f_m = f_c * s.fm_ratio;
                const float fm_idx = s.fm_index_start + (s.fm_index_end - s.fm_index_start) * u;
                phase_m_ = WrapPhase(phase_m_ + kTwoPi * f_m * kInvFs);
                phase_c_ = WrapPhase(phase_c_ + kTwoPi * f_c * kInvFs);
                const float fm_mod = fm_idx * std::sin(phase_m_);
                const float wave_sig = EvalChirpWave(s.wave, phase_c_, fm_mod);

                const float raw_mix = (wave_sig * (1.0f - s.noise_mix) + NextNoise() * s.noise_mix) * gain_env;
                const float fc_safe = ClampF(s.filter_hz, 260.0f, 4800.0f);
                const float svf_f = ClampF(2.0f * std::sin(kPi * fc_safe * kInvFs), 0.01f, 0.72f);
                const float svf_q = 1.0f / std::max(0.55f, s.filter_q);
                svf_low_ += svf_f * svf_band_;
                const float svf_high = raw_mix - svf_low_ - svf_q * svf_band_;
                svf_band_ += svf_f * svf_high;

                const float filtered = (s.filter_mode == FilterMode::kBandPass) ? svf_band_ : svf_low_;
                dry_sig = filtered * 0.85f;
            }
        }

        // ---------------------------------------------------------------------
        // EMO MASTER DSP CHAIN:
        // 1. Short Comb Filter (12.5 ms delay, fb 0.40, wet ~0.28, warm LP damping)
        // ---------------------------------------------------------------------
        const float delayed = comb_buf_[comb_idx_];
        comb_lp_ = 0.68f * delayed + 0.32f * comb_lp_; // Warm damped metallic feedback
        comb_buf_[comb_idx_] = dry_sig + comb_lp_ * kCombFeedback;
        comb_idx_++;
        if (comb_idx_ >= kCombDelaySamples) {
            comb_idx_ = 0U;
        }
        const float wet_mix = kCombWetBase * comb_wet_scale_;
        float tex_sig = dry_sig * (1.0f - 0.35f * wet_mix) + delayed * wet_mix;

        // 2. Subtle 48 Hz Ring Mod / Robotic Sheen (wet 10%)
        ring_phase_ = WrapPhase(ring_phase_ + kTwoPi * kRingModHz * kInvFs);
        const float rm_sig = tex_sig * std::sin(ring_phase_);
        tex_sig = tex_sig * (1.0f - kRingModWet * comb_wet_scale_) + rm_sig * (kRingModWet * comb_wet_scale_);

        // 3. Micro-Speaker EQ (280 Hz 18 dB/oct HPF -> 3200 Hz +4 dB Presence -> 9800 Hz LPF)
        const float hp1 = kHpf1Alpha * (hpf1_y1_ + tex_sig - hpf1_x1_);
        hpf1_x1_ = tex_sig;
        hpf1_y1_ = hp1;
        float eq_sig = hpf2_.Process(hp1);
        eq_sig = presence_eq_.Process(eq_sig);
        eq_sig = lpf_.Process(eq_sig);

        // 4. Dynamics Compressor (-22 dBFS, 5:1, 5 ms atk / 60 ms rel)
        const float abs_eq = std::fabs(eq_sig);
        const float coeff = (abs_eq > comp_env_) ? kCompAtkCoeff : kCompRelCoeff;
        comp_env_ = coeff * comp_env_ + (1.0f - coeff) * abs_eq;
        float comp_gain = 1.45f; // Gentle make-up gain so quiet consonant tails stay audible
        if (comp_env_ > kCompThreshLin) {
            comp_gain *= std::pow(kCompThreshLin / comp_env_, kCompSlope);
        }
        float final_s = eq_sig * comp_gain;

        // Smooth 180 ms post-compressor squared-cosine fade so compressor never pumps the tail back up
        if (draining_tail_ && tail_samples_left_ < kTailFadeSamples) {
            const float tf = static_cast<float>(tail_samples_left_) / static_cast<float>(kTailFadeSamples);
            const float c = 0.5f * (1.0f - std::cos(kPi * ClampF(tf, 0.0f, 1.0f)));
            final_s *= c * c;
        }

        if (stopping_) {
            if (stop_samples_left_ == 0U) {
                active_ = false;
                draining_tail_ = false;
                stopping_ = false;
                out_pcm[i] = 0;
                continue;
            }
            const float fade = static_cast<float>(stop_samples_left_) / static_cast<float>(kFadeOutSamples);
            final_s *= 0.5f * (1.0f - std::cos(kPi * ClampF(fade, 0.0f, 1.0f)));
            stop_samples_left_--;
        }

        // 5. Smooth Soft Ceiling Limiter (-1.0 dBFS ceiling)
        const float limited = std::tanh(final_s * 0.95f) * kLimiterCeil;
        const int16_t sample_i16 = static_cast<int16_t>(std::lround(ClampF(limited, -1.0f, 1.0f) * 32767.0f));
        out_pcm[i] = sample_i16;

        const double norm = static_cast<double>(sample_i16) / 32768.0;
        sum_sq += norm * norm;
        if (!draining_tail_) {
            sample_in_syllable_++;
        }
    }

    const float block_rms = static_cast<float>(std::sqrt(sum_sq / static_cast<double>(frames)));
    const float boosted = ClampF(block_rms * 3.0f, 0.0f, 1.0f);
    env_rms_ = (boosted > env_rms_) ? (env_rms_ * 0.35f + boosted * 0.65f)
                                    : (env_rms_ * 0.72f + boosted * 0.28f);
}

} // namespace deskbot
