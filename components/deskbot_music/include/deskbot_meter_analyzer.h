#pragma once

#include "deskbot_music_types.h"
#include "deskbot_onset.h"

#include <cstddef>
#include <cstdint>

namespace deskbot {

struct MeterOutput {
    TimeSignature   meter = TimeSignature::kUnknown;
    float           meter_conf = 0.0f;
    uint8_t         beats_per_bar = 4U;
    uint8_t         bar_beat = 0U;
    float           bar_phase = 0.0f;
    bool            is_downbeat = false;
    BeatSubdivision subdivision = BeatSubdivision::kUnknown;
    float           swing_ratio = 0.50f;
    float           four_on_floor = 0.0f;
    float           backbeat = 0.0f;
};

// Beat-synchronous meter, downbeat, subdivision, swing, 4-on-floor & backbeat analyzer (~2 KB static RAM).
class MeterAnalyzer {
public:
    static constexpr size_t kSubBins = 12U;
    static constexpr size_t kBeatRing = 32U;

    MeterAnalyzer() = default;

    void Reset();

    // Update frame-level onset accumulators and compute output state (evaluates grouping on beat_hit).
    MeterOutput Step(const OnsetFrame& onset,
                     float beat_phase,
                     bool beat_hit,
                     float bpm,
                     bool active_above_floor);

    // Hints TempoTracker: +1 for ternary/6_8 tendency, -1 for strict binary, 0 for unknown.
    int8_t GetTempoSubdivisionHint() const;

private:
    struct BeatSummary {
        uint32_t seq = 0U;
        float low_accent = 0.0f;
        float mid_accent = 0.0f;
        float high_accent = 0.0f;
        float total_energy = 0.0f;
        float band_flux = 0.0f;
        float weight = 0.0f;
    };

    void UpdateSubdivision();
    void EvaluateGrouping(float bpm);

    // 12-bin beat-phase histogram over [0..1)
    float sub_hist_[kSubBins]{};
    BeatSubdivision subdivision_ = BeatSubdivision::kUnknown;
    float swing_ratio_ = 0.50f;
    float sub_conf_ = 0.0f;
    float offbeat_ratio_ = 0.0f;

    // Intra-beat envelope accumulators
    float cur_low_max_ = 0.0f;
    float cur_mid_max_ = 0.0f;
    float cur_high_max_ = 0.0f;
    float cur_energy_sum_ = 0.0f;
    float cur_band_acc_[5]{};
    uint32_t cur_frames_ = 0U;
    float prev_beat_bands_[5]{};
    bool  has_prev_beat_bands_ = false;

    // 32-beat rolling summary ring
    BeatSummary beats_[kBeatRing]{};
    size_t beat_wr_ = 0U;
    size_t beat_filled_ = 0U;
    uint32_t beat_seq_ = 0U;

    // Smoothed meter belief & outputs
    float meter_belief_[3]{0.30f, 0.30f, 0.40f}; // [m=2, m=3, m=4]
    TimeSignature meter_ = TimeSignature::kUnknown;
    float meter_conf_ = 0.0f;
    uint8_t beats_per_bar_ = 4U;
    uint8_t downbeat_offset_ = 0U;
    uint8_t bar_beat_ = 0U;
    float four_on_floor_ = 0.0f;
    float backbeat_ = 0.0f;
};

} // namespace deskbot
