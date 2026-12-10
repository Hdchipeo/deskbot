#pragma once

#include <cstddef>
#include <cstdint>

namespace deskbot {

struct OnsetFrame {
    bool  primed = false;
    float odf_fused = 0.0f;
    float odf_low = 0.0f;
    float odf_kick_raw = 0.0f;
    float odf_mid = 0.0f;
    float odf_high = 0.0f;
    float odf_sub = 0.0f;
    float flatness = 0.5f;
    float centroid_hz = 600.0f;
    float bass_ratio = 0.0f;
    float hi_mid_ratio = 0.0f;
    float raw_bands[5]{};
    float norm_bands[5]{};
    float energy = 0.0f;
    float bass_transient = 0.0f;
    float snr_spectral = 1.0f;
};

// Per-bin minimum-tracking noise suppression + Stowell-Plumbley adaptive spectral whitening +
// 3-band half-wave log spectral flux onset extractor (~1.5 KB internal footprint, zero heap alloc).
class OnsetExtractor {
public:
    static constexpr size_t kBins = 128U;

    OnsetExtractor() = default;

    void Reset();
    OnsetFrame Process(const float mag_agc[kBins], float servo_floor_agc, float agc_gain);

private:
    uint8_t prime_frames_ = 0U;
    float bin_noise_[kBins]{};
    float bin_peak_[kBins]{};
    float prev_log_mag_[kBins]{};
    float prev_raw_log_[kBins]{};
    float band_agc_peak_[5]{0.05f, 0.05f, 0.05f, 0.05f, 0.05f};
    float smooth_bands_[5]{};
    float bass_avg_ = 0.0f;
    float bass_env_ = 0.0f;
    bool  noise_primed_ = false;
};

} // namespace deskbot
