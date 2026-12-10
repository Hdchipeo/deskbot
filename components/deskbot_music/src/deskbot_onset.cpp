#include "deskbot_onset.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace deskbot {

namespace {

inline float ClampF(float v, float lo, float hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline float FastLog2f(float x) {
    if (x <= 1e-12f) {
        return -40.0f;
    }
    uint32_t bits = 0U;
    std::memcpy(&bits, &x, sizeof(bits));
    const float exp_f = static_cast<float>(static_cast<int32_t>((bits >> 23U) & 0xFFU) - 127);
    bits = (bits & 0x007FFFFFU) | 0x3F800000U;
    float m = 1.0f;
    std::memcpy(&m, &bits, sizeof(m));
    const float t = m - 1.0f;
    return exp_f + t * (1.442695f + t * (-0.721347f + t * (0.480898f - 0.202246f * t)));
}

inline float FastLogf(float x) {
    return FastLog2f(x) * 0.69314718f;
}

} // namespace

void OnsetExtractor::Reset() {
    prime_frames_ = 0U;
    noise_primed_ = false;
    std::memset(bin_noise_, 0, sizeof(bin_noise_));
    std::memset(prev_log_mag_, 0, sizeof(prev_log_mag_));
    std::memset(prev_raw_log_, 0, sizeof(prev_raw_log_));
    for (size_t k = 0U; k < kBins; ++k) {
        bin_peak_[k] = 0.04f;
    }
    for (size_t b = 0U; b < 5U; ++b) {
        band_agc_peak_[b] = 0.05f;
        smooth_bands_[b] = 0.0f;
    }
    bass_avg_ = 0.0f;
    bass_env_ = 0.0f;
}

OnsetFrame OnsetExtractor::Process(const float mag_agc[kBins], float servo_floor_agc, float agc_gain) {
    constexpr float kHopDtS = 128.0f / 12000.0f;
    OnsetFrame out{};

    if (!noise_primed_) {
        for (size_t k = 0U; k < kBins; ++k) {
            bin_noise_[k] = mag_agc[k] * 0.12f;
            bin_peak_[k] = std::max(0.03f, mag_agc[k]);
        }
        noise_primed_ = true;
    }

    // Track per-bin noise floor (minimum tracking drops quickly when floor falls, rises slowly on steady hum)
    // and adaptive spectral whitening peak (Stowell & Plumbley 2007).
    float clean_bins[kBins]{};
    float total_noise_e = 0.0f;
    float total_sig_e = 0.0f;

    for (size_t k = 1U; k < 124U; ++k) {
        const float raw_m = (k >= 6U && k <= 54U) ? std::max(0.0f, mag_agc[k] - servo_floor_agc) : mag_agc[k];
        if (raw_m < bin_noise_[k]) {
            bin_noise_[k] += (raw_m - bin_noise_[k]) * 0.06f;
        } else {
            // Very slow upward drift filters out 50 Hz mains hum and stationary fan/servo tones
            const float up_alpha = (k <= 2U || (k >= 6U && k <= 18U)) ? 0.0025f : 0.0010f;
            bin_noise_[k] += (raw_m - bin_noise_[k]) * up_alpha;
        }

        const float denoised = std::max(0.0f, raw_m - bin_noise_[k] * 1.15f);
        if (denoised > bin_peak_[k]) {
            bin_peak_[k] += (denoised - bin_peak_[k]) * 0.35f;
        } else {
            bin_peak_[k] = std::max(0.025f, bin_peak_[k] * 0.992f);
        }

        clean_bins[k] = denoised;
        total_noise_e += bin_noise_[k];
        total_sig_e += denoised;
    }
    out.snr_spectral = ClampF(total_sig_e / std::max(total_noise_e, 1e-4f), 0.0f, 30.0f);

    // 5 perceptual frequency bands (46.875 Hz/bin @ 12 kHz)
    auto band_avg = [&](size_t b0, size_t b1) -> float {
        float sum = 0.0f;
        for (size_t k = b0; k < b1; ++k) {
            sum += clean_bins[k];
        }
        return sum / static_cast<float>(b1 - b0);
    };
    out.raw_bands[0] = band_avg(1U, 4U);    // Sub-Bass: 47..188 Hz
    out.raw_bands[1] = band_avg(4U, 10U);   // Bass/Low-Mid: 188..469 Hz
    out.raw_bands[2] = band_avg(10U, 27U);  // Mid/Vocal: 469..1265 Hz
    out.raw_bands[3] = band_avg(27U, 65U);  // Hi-Mid/Snare: 1265..3047 Hz
    out.raw_bands[4] = band_avg(65U, 124U); // High/Hat: 3047..5812 Hz

    // Spectral flatness, centroid, and 5-band AGC
    float log_sum = 0.0f;
    float lin_sum = 0.0f;
    float weighted_freq = 0.0f;
    float total_mag_energy = 0.0f;
    float flux_low = 0.0f;
    float flux_kick_raw = 0.0f;
    float flux_mid = 0.0f;
    float flux_high = 0.0f;
    float flux_sub_mid = 0.0f;
    float flux_sub_high = 0.0f;

    // Slight compression factor scaled down at extreme noise-only AGC gains
    const float flux_gain = (agc_gain > 120.0f) ? 14.0f : 22.0f;

    if (prime_frames_ < 2U) {
        for (size_t k = 1U; k < 124U; ++k) {
            const float whitened = clean_bins[k] / std::max(bin_peak_[k], 0.025f);
            prev_log_mag_[k] = FastLogf(1.0f + flux_gain * whitened);
            prev_raw_log_[k] = FastLogf(1.0f + 25.0f * clean_bins[k]);
        }
        prime_frames_++;
        out.primed = false;
        return out;
    }

    for (size_t k = 1U; k < 124U; ++k) {
        const float raw_l = FastLogf(1.0f + 25.0f * clean_bins[k]);
        const float rdiff = std::max(0.0f, raw_l - prev_raw_log_[k]);
        prev_raw_log_[k] = raw_l;

        // Whitened spectral flux for crisp hi-hat / ride subdivision detection
        if (k >= 8U) {
            const float whitened = clean_bins[k] / std::max(bin_peak_[k], 0.025f);
            const float lm = FastLogf(1.0f + flux_gain * whitened);
            const float wdiff = std::max(0.0f, lm - prev_log_mag_[k]);
            prev_log_mag_[k] = lm;
            if (k <= 43U) {
                flux_sub_mid += wdiff;
            } else {
                flux_sub_high += wdiff;
            }
        }

        // Unwhitened energy-preserving flux for tempo & downbeat accent (prevents quiet hat hijacks)
        if (k <= 7U) {
            flux_low += rdiff;
            if (k <= 3U) {
                flux_kick_raw += rdiff;
            }
        } else if (k <= 43U) {
            flux_mid += rdiff;
        } else {
            flux_high += rdiff;
        }

        const float p = clean_bins[k] + 1e-6f;
        lin_sum += p;
        log_sum += FastLogf(p);
        const float freq_hz = static_cast<float>(k) * (12000.0f / 256.0f);
        weighted_freq += freq_hz * clean_bins[k];
        total_mag_energy += clean_bins[k];
    }

    out.odf_low = flux_low / 7.0f;
    out.odf_kick_raw = flux_kick_raw / 3.0f;
    out.odf_mid = flux_mid / 18.0f;
    out.odf_high = flux_high / 30.0f;
    out.odf_sub = 0.45f * (flux_sub_mid / 36.0f) + 0.55f * (flux_sub_high / 80.0f);

    const float bass_sum = out.raw_bands[0] * 3.0f;
    out.bass_ratio = ClampF(bass_sum / std::max(total_mag_energy, 1e-5f), 0.0f, 1.0f);
    out.hi_mid_ratio = ClampF((out.raw_bands[3] * 38.0f) / std::max(total_mag_energy, 1e-5f), 0.0f, 1.0f);

    // Preserve unwhitened energy hierarchy across drums and chord/strums
    if (out.bass_ratio >= 0.12f) {
        out.odf_fused = 0.62f * out.odf_kick_raw + 0.32f * out.odf_mid + 0.06f * out.odf_high;
    } else {
        out.odf_fused = 0.25f * out.odf_low + 0.65f * out.odf_mid + 0.10f * out.odf_high;
    }

    const float arith_mean = lin_sum / 123.0f;
    const float geom_mean = std::exp(log_sum / 123.0f);
    out.flatness = ClampF(geom_mean / std::max(arith_mean, 1e-6f), 0.0f, 1.0f);
    out.centroid_hz = (total_mag_energy > 1e-5f) ? (weighted_freq / total_mag_energy) : 600.0f;

    float band_sum = 0.0f;
    for (size_t b = 0U; b < 5U; ++b) {
        const float target_peak = std::max(0.015f, out.raw_bands[b]);
        if (target_peak > band_agc_peak_[b]) {
            band_agc_peak_[b] = band_agc_peak_[b] * 0.85f + target_peak * 0.15f;
        } else {
            band_agc_peak_[b] = std::max(0.015f, band_agc_peak_[b] * 0.9965f);
        }
        const float norm = ClampF(out.raw_bands[b] / band_agc_peak_[b], 0.0f, 1.0f);
        const float coef = (norm > smooth_bands_[b]) ? 0.55f : 0.20f;
        smooth_bands_[b] += (norm - smooth_bands_[b]) * coef;
        out.norm_bands[b] = smooth_bands_[b];
        band_sum += smooth_bands_[b];
    }
    out.energy = ClampF(band_sum / 5.0f, 0.0f, 1.0f);

    const float sub_norm = smooth_bands_[0] * 0.65f + smooth_bands_[1] * 0.35f;
    bass_avg_ += (sub_norm - bass_avg_) * 0.04f;
    const float kick_trans = ClampF((sub_norm - bass_avg_) * 2.4f, 0.0f, 1.0f);
    if (kick_trans > bass_env_) {
        bass_env_ = kick_trans;
    } else {
        bass_env_ *= std::exp(-kHopDtS * 8.5f);
    }
    out.bass_transient = bass_env_;
    out.primed = true;
    return out;
}

} // namespace deskbot
