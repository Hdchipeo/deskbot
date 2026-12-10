#include "deskbot_music_analyzer.h"

#include <cmath>

namespace deskbot {

namespace {

constexpr float kPi = 3.14159265358979323846f;

struct FftTables {
    float hann[MusicAnalyzer::kFftSize]{};
    float tw_cos[MusicAnalyzer::kFftSize / 2U]{};
    float tw_sin[MusicAnalyzer::kFftSize / 2U]{};
    uint8_t bit_rev[MusicAnalyzer::kFftSize]{};
    bool initialized = false;
};

FftTables& GetFftTables() {
    static FftTables tbl{};
    if (!tbl.initialized) {
        for (size_t i = 0; i < MusicAnalyzer::kFftSize; ++i) {
            tbl.hann[i] = 0.5f * (1.0f - std::cos((2.0f * kPi * static_cast<float>(i)) /
                                                  static_cast<float>(MusicAnalyzer::kFftSize - 1U)));
            uint8_t r = 0U;
            uint8_t v = static_cast<uint8_t>(i);
            for (int b = 0; b < 8; ++b) {
                r = static_cast<uint8_t>((r << 1U) | (v & 1U));
                v >>= 1U;
            }
            tbl.bit_rev[i] = r;
        }
        for (size_t k = 0; k < MusicAnalyzer::kFftSize / 2U; ++k) {
            const float ang = -2.0f * kPi * static_cast<float>(k) / static_cast<float>(MusicAnalyzer::kFftSize);
            tbl.tw_cos[k] = std::cos(ang);
            tbl.tw_sin[k] = std::sin(ang);
        }
        tbl.initialized = true;
    }
    return tbl;
}

} // namespace

void ComputeHannFft256Mag(const float time_samples[MusicAnalyzer::kFftSize],
                          float out_mag[MusicAnalyzer::kFftBins],
                          float work_re[MusicAnalyzer::kFftSize],
                          float work_im[MusicAnalyzer::kFftSize]) {
    const FftTables& tbl = GetFftTables();

    // Bit-reversed input load with Hann windowing and mean removal
    float mean = 0.0f;
    for (size_t i = 0; i < MusicAnalyzer::kFftSize; ++i) {
        mean += time_samples[i];
    }
    mean /= static_cast<float>(MusicAnalyzer::kFftSize);

    for (size_t i = 0; i < MusicAnalyzer::kFftSize; ++i) {
        const uint8_t dst = tbl.bit_rev[i];
        work_re[dst] = (time_samples[i] - mean) * tbl.hann[i];
        work_im[dst] = 0.0f;
    }

    // Iterative Radix-2 Cooley-Tukey FFT (8 stages for N=256)
    for (size_t len = 2U; len <= MusicAnalyzer::kFftSize; len <<= 1U) {
        const size_t half = len >> 1U;
        const size_t step = MusicAnalyzer::kFftSize / len;
        for (size_t i = 0; i < MusicAnalyzer::kFftSize; i += len) {
            size_t tw_idx = 0U;
            for (size_t j = 0; j < half; ++j) {
                const float wr = tbl.tw_cos[tw_idx];
                const float wi = tbl.tw_sin[tw_idx];
                const size_t idx_a = i + j;
                const size_t idx_b = idx_a + half;
                const float tr = wr * work_re[idx_b] - wi * work_im[idx_b];
                const float ti = wr * work_im[idx_b] + wi * work_re[idx_b];
                work_re[idx_b] = work_re[idx_a] - tr;
                work_im[idx_b] = work_im[idx_a] - ti;
                work_re[idx_a] += tr;
                work_im[idx_a] += ti;
                tw_idx += step;
            }
        }
    }

    // Normalize magnitudes for bins 0..127 (Hann coherent gain ~0.5 -> 2/(N*0.5) = 4/N)
    constexpr float kNorm = 4.0f / static_cast<float>(MusicAnalyzer::kFftSize);
    for (size_t k = 0; k < MusicAnalyzer::kFftBins; ++k) {
        const float mag = std::sqrt(work_re[k] * work_re[k] + work_im[k] * work_im[k]) * kNorm;
        out_mag[k] = mag;
    }
}

void ComputeHannFft256Mag(const float time_samples[MusicAnalyzer::kFftSize],
                          float out_mag[MusicAnalyzer::kFftBins]) {
    float re[MusicAnalyzer::kFftSize]{};
    float im[MusicAnalyzer::kFftSize]{};
    ComputeHannFft256Mag(time_samples, out_mag, re, im);
}

} // namespace deskbot
