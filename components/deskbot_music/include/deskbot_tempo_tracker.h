#pragma once

#include "deskbot_music_types.h"

#include <cstddef>
#include <cstdint>

namespace deskbot {

struct TempoOutput {
    float    bpm = 0.0f;
    float    periodicity = 0.0f;
    float    beat_phase = 0.0f;
    float    lead_phase = 0.0f;
    bool     beat_hit = false;
    uint16_t beat_counter = 0U;
    bool     locked_once = false;
    bool     psram_backed = false;
};

// 64 log-spaced comb resonators + high-precision 8.2s integer-lag ACF (lags 30..94) +
// 5-ratio metrical level disambiguation (T, 2T, T/2, 3T/2, 2T/3). PSRAM-backed on ESP32-S3 (~30 KB).
class TempoTracker {
public:
    static constexpr size_t kNumResonators = 64U;
    static constexpr size_t kMaxResLag = 100U;
    static constexpr size_t kOdfHistoryLen = 768U; // ~8.19 seconds @ 93.75 Hz
    static constexpr size_t kMinLag = 30U;         // ~187.5 BPM
    static constexpr size_t kMaxLag = 94U;         // ~59.8 BPM
    static constexpr size_t kCombLagMax = kMaxLag + 4U; // 98 allows 2*lag check around 120 BPM
    static constexpr float  kFrameHz = 12000.0f / 128.0f;

    TempoTracker() = default;
    ~TempoTracker();

    TempoTracker(const TempoTracker&) = delete;
    TempoTracker& operator=(const TempoTracker&) = delete;

    bool Init();
    void Reset();

    // Advance one 10.67 ms FFT frame.
    // `pll_drive` uses unwhitened sub-bass flux on drum tracks or mid-band flux on no-kick acoustic songs.
    TempoOutput Step(float odf_fused,
                     float pll_drive,
                     bool allow_tempo_update,
                     bool external_music_active,
                     int8_t sub_hint,
                     float dt_s);

    // Smoothly decays periodicity and clears active lock when external music goes silent.
    void DecayOnSilence(float dt_s);

    float GetBpm() const { return smooth_bpm_; }
    float GetPeriodicity() const { return beat_periodicity_; }
    bool  IsPsramBacked() const { return psram_backed_; }

private:
    struct Workspace {
        float res_delay[kNumResonators][kMaxResLag]{};
        float res_energy[kNumResonators]{};
        float res_periods[kNumResonators]{};
        float res_bpms[kNumResonators]{};
        float res_decays[kNumResonators]{};
        float odf_hist[kOdfHistoryLen]{};
        float odf_lin[kOdfHistoryLen]{};
        float lag_acf[kCombLagMax + 1U]{};
        float lag_belief[kCombLagMax + 1U]{};
    };

    float LookupResEnergyForLag(float lag) const;
    float EstimateResonatorPhase(size_t res_idx) const;
    void  FinishTempoEvaluation(bool external_music_active, int8_t sub_hint);

    Workspace* ws_ = nullptr;
    bool       psram_backed_ = false;
    bool       owns_heap_ = false;

    size_t   res_write_idx_ = 0U;
    size_t   odf_write_idx_ = 0U;
    size_t   odf_filled_ = 0U;
    float    odf_lp1_ = 0.0f;
    float    odf_lp2_ = 0.0f;
    float    odf_mean_ = 0.0f;
    float    kick_lp1_ = 0.0f;
    float    kick_lp2_ = 0.0f;
    float    prev_kick_ = 0.0f;
    float    prev_prev_kick_ = 0.0f;
    float    kick_mean_ = 0.0f;
    float    kick_var_ = 0.0f;

    uint32_t eval_div_ = 0U;
    bool     belief_primed_ = false;
    bool     locked_once_ = false;
    uint8_t  jump_confirm_ = 0U;
    bool     acf_in_progress_ = false;
    size_t   acf_cursor_ = kMinLag;
    size_t   acf_n_ = 0U;
    float    acf_res_min_ = 0.0f;
    float    acf_res_span_ = 1e-5f;
    float    acf_res_contrast_ = 0.0f;
    size_t   active_res_idx_ = 32U;
    float    raw_bpm_ = 115.0f;
    float    smooth_bpm_ = 0.0f;
    float    beat_periodicity_ = 0.0f;

    float    beat_phase_ = 0.0f;
    float    pll_freq_trim_ = 0.0f;
    float    time_since_beat_s_ = 1.0f;
    float    time_since_pull_s_ = 2.0f;
    uint8_t  out_of_phase_kicks_ = 0U;
    uint16_t beat_counter_ = 0U;
};

} // namespace deskbot
