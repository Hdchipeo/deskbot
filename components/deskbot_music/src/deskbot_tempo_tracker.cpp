#include "deskbot_tempo_tracker.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>

#ifdef ESP_PLATFORM
#include <esp_heap_caps.h>
#endif

namespace deskbot {

namespace {

inline float ClampF(float v, float lo, float hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline float Frac01(float v) {
    float f = std::fmod(v, 1.0f);
    if (f < 0.0f) f += 1.0f;
    return f;
}

// Flat plateau prior across realistic beat tempos [70..148 BPM] so 72/90/140 BPM are treated fairly
// while still discouraging extreme <64 BPM bar-locks and >168 BPM subdivision locks (e.g. 170 vs 85 BPM).
inline float TempoPlateauPrior(float bpm) {
    if (bpm >= 70.0f && bpm <= 148.0f) {
        return 1.0f;
    }
    if (bpm < 70.0f) {
        const float z = (70.0f - bpm) / 14.0f;
        return std::exp(-0.5f * z * z);
    }
    const float z = (bpm - 148.0f) / 26.0f;
    return std::exp(-0.5f * z * z);
}

} // namespace

TempoTracker::~TempoTracker() {
    if (ws_ != nullptr) {
#ifdef ESP_PLATFORM
        if (psram_backed_) {
            heap_caps_free(ws_);
        } else if (owns_heap_) {
            delete ws_;
        }
#else
        if (owns_heap_) {
            delete ws_;
        }
#endif
        ws_ = nullptr;
    }
}

bool TempoTracker::Init() {
    if (ws_ == nullptr) {
#ifdef ESP_PLATFORM
        void* mem = heap_caps_calloc(1U, sizeof(Workspace), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (mem != nullptr) {
            ws_ = new (mem) Workspace();
            psram_backed_ = true;
            owns_heap_ = false;
        } else {
            ws_ = new (std::nothrow) Workspace();
            psram_backed_ = false;
            owns_heap_ = (ws_ != nullptr);
        }
#else
        ws_ = new (std::nothrow) Workspace();
        psram_backed_ = false;
        owns_heap_ = (ws_ != nullptr);
#endif
    }
    if (ws_ == nullptr) {
        return false;
    }

    constexpr float kMinBpm = 58.0f;
    constexpr float kMaxBpm = 185.0f;
    const float ratio = std::pow(kMaxBpm / kMinBpm, 1.0f / static_cast<float>(kNumResonators - 1U));
    float bpm = kMinBpm;
    for (size_t r = 0U; r < kNumResonators; ++r) {
        const float period = ClampF((kFrameHz * 60.0f) / bpm, 28.0f, static_cast<float>(kMaxResLag - 2U));
        ws_->res_bpms[r] = bpm;
        ws_->res_periods[r] = period;
        ws_->res_decays[r] = std::pow(0.5f, period / (1.7f * kFrameHz));
        bpm *= ratio;
    }

    Reset();
    return true;
}

void TempoTracker::Reset() {
    if (ws_ != nullptr) {
        std::memset(ws_->res_delay, 0, sizeof(ws_->res_delay));
        std::memset(ws_->res_energy, 0, sizeof(ws_->res_energy));
        std::memset(ws_->odf_hist, 0, sizeof(ws_->odf_hist));
        std::memset(ws_->odf_lin, 0, sizeof(ws_->odf_lin));
        std::memset(ws_->lag_acf, 0, sizeof(ws_->lag_acf));
        std::memset(ws_->lag_belief, 0, sizeof(ws_->lag_belief));
    }
    res_write_idx_ = 0U;
    odf_write_idx_ = 0U;
    odf_filled_ = 0U;
    odf_lp1_ = 0.0f;
    odf_lp2_ = 0.0f;
    odf_mean_ = 0.0f;
    kick_lp1_ = 0.0f;
    kick_lp2_ = 0.0f;
    prev_kick_ = 0.0f;
    prev_prev_kick_ = 0.0f;
    kick_mean_ = 0.0f;
    kick_var_ = 0.0f;

    eval_div_ = 0U;
    belief_primed_ = false;
    locked_once_ = false;
    jump_confirm_ = 0U;
    acf_in_progress_ = false;
    acf_cursor_ = kMinLag - 1U;
    acf_n_ = 0U;
    acf_res_min_ = 0.0f;
    acf_res_span_ = 1e-5f;
    acf_res_contrast_ = 0.0f;
    active_res_idx_ = 32U;
    raw_bpm_ = 115.0f;
    smooth_bpm_ = 0.0f;
    beat_periodicity_ = 0.0f;

    beat_phase_ = 0.0f;
    pll_freq_trim_ = 0.0f;
    time_since_beat_s_ = 1.0f;
    time_since_pull_s_ = 2.0f;
    out_of_phase_kicks_ = 0U;
    beat_counter_ = 0U;
}

float TempoTracker::LookupResEnergyForLag(float lag) const {
    if (ws_ == nullptr || lag < static_cast<float>(kMinLag) || lag > static_cast<float>(kMaxLag)) {
        return 0.0f;
    }
    const float bpm = 5625.0f / lag;
    const float norm = ClampF(std::log(bpm / 58.0f) / std::log(185.0f / 58.0f), 0.0f, 1.0f);
    const size_t r = std::min(kNumResonators - 1U, static_cast<size_t>(std::lround(norm * (kNumResonators - 1U))));
    // Exact noise-floor-neutral normalization for IIR comb energy: flat sigma across all lags on broadband noise
    const float d = ws_->res_decays[r];
    return std::sqrt(ws_->res_energy[r] * std::max(1e-4f, 1.0f - d * d));
}

float TempoTracker::EstimateResonatorPhase(size_t res_idx) const {
    if (ws_ == nullptr || res_idx >= kNumResonators) {
        return beat_phase_;
    }
    const float period = ws_->res_periods[res_idx];
    const size_t plen = std::max<size_t>(4U, static_cast<size_t>(std::lround(period)));
    float max_val = -1e9f;
    size_t best_age = 0U;
    for (size_t age = 0U; age < plen; ++age) {
        const size_t idx = (res_write_idx_ + kMaxResLag - 1U - age) % kMaxResLag;
        const float v = ws_->res_delay[res_idx][idx];
        if (v > max_val) {
            max_val = v;
            best_age = age;
        }
    }
    return Frac01(static_cast<float>(best_age) / period);
}

void TempoTracker::DecayOnSilence(float dt_s) {
    beat_periodicity_ = std::max(0.0f, beat_periodicity_ - dt_s * 0.50f);
    if (ws_ != nullptr && belief_primed_) {
        const float att = std::exp(-dt_s * 0.85f);
        for (size_t lag = kMinLag - 1U; lag <= kCombLagMax; ++lag) {
            ws_->lag_belief[lag] *= att;
        }
        for (size_t r = 0U; r < kNumResonators; ++r) {
            ws_->res_energy[r] *= att;
        }
    }
}

TempoOutput TempoTracker::Step(float odf_fused,
                               float pll_drive,
                               bool allow_tempo_update,
                               bool external_music_active,
                               int8_t sub_hint,
                               float dt_s) {
    TempoOutput out{};
    if (ws_ == nullptr) {
        return out;
    }

    // 1. 2-stage 6 Hz LPF suppresses >12 Hz FFT harmonic beating aliases
    odf_lp1_ += (odf_fused - odf_lp1_) * 0.32f;
    odf_lp2_ += (odf_lp1_ - odf_lp2_) * 0.32f;
    odf_mean_ += (odf_lp2_ - odf_mean_) * 0.020f;
    const float x_ac = std::max(0.0f, odf_lp2_ - 0.65f * odf_mean_);

    ws_->odf_hist[odf_write_idx_] = odf_lp2_;
    odf_write_idx_ = (odf_write_idx_ + 1U) % kOdfHistoryLen;
    if (odf_filled_ < kOdfHistoryLen) {
        odf_filled_++;
    }

    // 2. Update 64 continuous comb resonators (~320 FP32 ops/frame)
    for (size_t r = 0U; r < kNumResonators; ++r) {
        const float p = ws_->res_periods[r];
        const size_t p_int = static_cast<size_t>(p);
        const float frac = p - static_cast<float>(p_int);
        const size_t i0 = (res_write_idx_ + kMaxResLag - p_int) % kMaxResLag;
        const size_t i1 = (res_write_idx_ + kMaxResLag - p_int - 1U) % kMaxResLag;
        const float delayed = ws_->res_delay[r][i0] * (1.0f - frac) + ws_->res_delay[r][i1] * frac;
        const float y = x_ac + ws_->res_decays[r] * delayed;
        ws_->res_delay[r][res_write_idx_] = y;
        ws_->res_energy[r] = ws_->res_energy[r] * 0.985f + (y * y) * 0.015f;
    }
    res_write_idx_ = (res_write_idx_ + 1U) % kMaxResLag;

    // 3. 2-stage 8 Hz LPF on PLL drive (kick flux or mid-band acoustic strums)
    kick_lp1_ += (pll_drive - kick_lp1_) * 0.40f;
    kick_lp2_ += (kick_lp1_ - kick_lp2_) * 0.40f;
    kick_mean_ += (kick_lp2_ - kick_mean_) * 0.025f;
    const float kdiff = kick_lp2_ - kick_mean_;
    kick_var_ += (kdiff * kdiff - kick_var_) * 0.025f;
    const float kick_std = std::sqrt(std::max(kick_var_, 1e-8f));

    // 4. Incremental time-sliced 8.2s integer-lag ACF (~12 lags/frame -> <0.5ms peak CPU)
    eval_div_++;
    const uint32_t period_div = locked_once_ ? 48U : 16U;
    if (allow_tempo_update && odf_filled_ >= 220U && !acf_in_progress_ && (eval_div_ % period_div == 0U)) {
        const size_t n = odf_filled_;
        const size_t start_idx = (odf_write_idx_ + kOdfHistoryLen - n) % kOdfHistoryLen;
        float win_mean = 0.0f;
        for (size_t i = 0U; i < n; ++i) {
            const float v = ws_->odf_hist[(start_idx + i) % kOdfHistoryLen];
            ws_->odf_lin[i] = v;
            win_mean += v;
        }
        win_mean /= static_cast<float>(n);
        for (size_t i = 0U; i < n; ++i) {
            ws_->odf_lin[i] -= win_mean;
        }

        float res_min = 1e9f;
        float res_max = 0.0f;
        for (size_t lag = kMinLag; lag <= kMaxLag; ++lag) {
            const float rv = LookupResEnergyForLag(static_cast<float>(lag));
            res_min = std::min(res_min, rv);
            res_max = std::max(res_max, rv);
        }
        acf_res_min_ = (res_min < 1e8f) ? res_min : 0.0f;
        acf_res_span_ = std::max(res_max - acf_res_min_, 1e-5f);
        acf_res_contrast_ = ClampF((res_max - acf_res_min_) / std::max(res_max, 1e-5f), 0.0f, 1.0f);
        acf_n_ = n;
        acf_cursor_ = kMinLag - 1U;
        acf_in_progress_ = true;
        std::memset(ws_->lag_acf, 0, sizeof(ws_->lag_acf));
    }

    if (acf_in_progress_) {
        const size_t lag_end = std::min(kCombLagMax, acf_cursor_ + 11U);
        const float* lin = ws_->odf_lin;
        for (size_t lag = acf_cursor_; lag <= lag_end; ++lag) {
            const size_t count = (acf_n_ > lag) ? (acf_n_ - lag) : 0U;
            float acf = 0.0f;
            if (count > 24U) {
                float cov = 0.0f;
                float ea = 1e-8f;
                float eb = 1e-8f;
                for (size_t i = 0U; i < count; i += 2U) {
                    const float da = lin[i];
                    const float db = lin[i + lag];
                    cov += da * db;
                    ea += da * da;
                    eb += db * db;
                }
                acf = ClampF(cov / std::sqrt(ea * eb), 0.0f, 1.0f);
            }
            float res_comp = 0.0f;
            if (lag <= kMaxLag) {
                const float rv = LookupResEnergyForLag(static_cast<float>(lag));
                res_comp = ClampF((rv - acf_res_min_) / acf_res_span_, 0.0f, 1.0f) * acf_res_contrast_;
            }
            ws_->lag_acf[lag] = 0.80f * acf + 0.20f * res_comp;
        }
        acf_cursor_ = lag_end + 1U;
        if (acf_cursor_ > kCombLagMax) {
            acf_in_progress_ = false;
            FinishTempoEvaluation(external_music_active, sub_hint);
        }
    }

    // 5. Continuous Dual-Source Beat Phase Advancement (Kick/Onset PLL + Resonator fallback)
    const float eff_bpm = (smooth_bpm_ >= 58.0f) ? smooth_bpm_ : raw_bpm_;
    time_since_beat_s_ += dt_s;
    time_since_pull_s_ += dt_s;
    const float beat_period_s = 60.0f / std::max(eff_bpm, 60.0f);
    const float min_beat_gap_s = std::max(0.24f, 0.55f * beat_period_s);
    const float base_hz = ClampF(eff_bpm / 60.0f + pll_freq_trim_, 0.95f, 3.05f);
    const float old_phase = beat_phase_;
    beat_phase_ = Frac01(beat_phase_ + base_hz * dt_s);
    const bool natural_wrap = (old_phase > 0.60f && beat_phase_ < 0.40f);

    const bool is_onset_peak = (prev_kick_ > prev_prev_kick_) && (prev_kick_ > kick_lp2_) &&
                               (prev_kick_ > kick_mean_ + 0.80f * kick_std) &&
                               (prev_kick_ > 0.008f);
    prev_prev_kick_ = prev_kick_;
    prev_kick_ = kick_lp2_;

    bool force_wrap_hit = false;
    if (is_onset_peak) {
        const float det_phase = ClampF(0.052f * (eff_bpm / 60.0f), 0.03f, 0.18f);
        if (!locked_once_) {
            beat_phase_ = det_phase;
            time_since_pull_s_ = 0.0f;
        } else {
            float err = beat_phase_ - det_phase;
            if (err >= 0.5f) err -= 1.0f;
            if (err < -0.5f) err += 1.0f;

            if (time_since_pull_s_ > 3.5f) {
                if (beat_phase_ > 0.55f && time_since_beat_s_ >= min_beat_gap_s) {
                    force_wrap_hit = true;
                }
                beat_phase_ = det_phase;
                pll_freq_trim_ = 0.0f;
                out_of_phase_kicks_ = 0U;
                time_since_pull_s_ = 0.0f;
            } else if (std::fabs(err) < 0.30f) {
                out_of_phase_kicks_ = 0U;
                const float target = beat_phase_ - 0.28f * err;
                if (beat_phase_ > 0.70f && target >= 1.0f) {
                    beat_phase_ = target - 1.0f;
                    force_wrap_hit = (time_since_beat_s_ >= min_beat_gap_s);
                } else if (beat_phase_ < 0.35f && target < 0.0f) {
                    beat_phase_ = 0.0f;
                } else {
                    beat_phase_ = Frac01(target);
                }
                pll_freq_trim_ = ClampF(pll_freq_trim_ - 0.015f * err, -0.06f, 0.06f);
                time_since_pull_s_ = 0.0f;
            } else {
                out_of_phase_kicks_++;
                if (out_of_phase_kicks_ >= 2U || time_since_pull_s_ > 1.3f) {
                    if (beat_phase_ > 0.55f && time_since_beat_s_ >= min_beat_gap_s) {
                        force_wrap_hit = true;
                    }
                    beat_phase_ = det_phase;
                    pll_freq_trim_ = 0.0f;
                    out_of_phase_kicks_ = 0U;
                    time_since_pull_s_ = 0.0f;
                }
            }
        }
    }

    bool hit = false;
    if ((natural_wrap || force_wrap_hit) && time_since_beat_s_ >= min_beat_gap_s) {
        hit = true;
        time_since_beat_s_ = 0.0f;
        beat_counter_++;
    }

    out.bpm = (smooth_bpm_ >= 58.0f) ? smooth_bpm_ : 0.0f;
    out.periodicity = ClampF(beat_periodicity_, 0.0f, 1.0f);
    out.beat_phase = beat_phase_;
    out.lead_phase = Frac01(beat_phase_ + 0.045f * (eff_bpm / 60.0f));
    out.beat_hit = hit;
    out.beat_counter = beat_counter_;
    out.locked_once = locked_once_;
    out.psram_backed = psram_backed_;
    return out;
}

void TempoTracker::FinishTempoEvaluation(bool external_music_active, int8_t sub_hint) {
    if (ws_ == nullptr) {
        return;
    }

    if (!belief_primed_) {
        std::memcpy(ws_->lag_belief, ws_->lag_acf, sizeof(ws_->lag_belief));
        belief_primed_ = true;
    } else {
        const float alpha = (locked_once_ && external_music_active) ? 0.16f : 0.40f;
        for (size_t lag = kMinLag - 1U; lag <= kCombLagMax; ++lag) {
            ws_->lag_belief[lag] += (ws_->lag_acf[lag] - ws_->lag_belief[lag]) * alpha;
        }
    }

    // Require true local maximum so downward lag=0 slow-swell tail never pins onto kMinLag (182 BPM wall)
    auto is_valid_peak = [&](size_t l) -> bool {
        if (l < kMinLag || l > kMaxLag) return false;
        const float b = ws_->lag_belief[l];
        if (b <= 0.05f) return false;
        if (l == kMinLag) {
            return (b > ws_->lag_belief[l - 1U] + 0.015f) && (b >= ws_->lag_belief[l + 1U]);
        }
        return (b >= ws_->lag_belief[l - 1U]) && (b >= ws_->lag_belief[l + 1U]);
    };

    // Primary lag selection strictly inside [kMinLag..kMaxLag] (60..187.5 BPM)
    float best_weighted = -1.0f;
    size_t best_lag = 48U;
    bool found_peak = false;
    float sum_pos = 0.0f;
    int pos_cnt = 0;
    for (size_t lag = kMinLag; lag <= kMaxLag; ++lag) {
        const float b = ws_->lag_belief[lag];
        sum_pos += b;
        pos_cnt++;
        if (!is_valid_peak(lag)) {
            continue;
        }
        const float bpm_c = 5625.0f / static_cast<float>(lag);
        const float prior = TempoPlateauPrior(bpm_c);
        const float weighted = b * (0.68f + 0.32f * prior);
        if (weighted > best_weighted) {
            best_weighted = weighted;
            best_lag = lag;
            found_peak = true;
        }
    }

    if (!found_peak) {
        beat_periodicity_ *= 0.70f;
        return;
    }

    // Local maximum lookup in plain lag_belief over [kMinLag..kMaxLag]
    auto eval_lag_local_max = [&](float target_f, size_t& out_lag) -> float {
        if (target_f < static_cast<float>(kMinLag) || target_f > static_cast<float>(kMaxLag)) {
            return 0.0f;
        }
        const size_t ctr = static_cast<size_t>(std::lround(target_f));
        const size_t lo = (ctr > 2U) ? std::max(kMinLag, ctr - 2U) : kMinLag;
        const size_t hi = std::min(kMaxLag, ctr + 2U);
        float mx = 0.0f;
        out_lag = ctr;
        for (size_t l = lo; l <= hi; ++l) {
            if (l == kMinLag && ws_->lag_belief[l] <= ws_->lag_belief[l - 1U] + 0.015f) {
                continue;
            }
            if (ws_->lag_belief[l] > mx) {
                mx = ws_->lag_belief[l];
                out_lag = l;
            }
        }
        return mx;
    };

    // 5-ratio Metrical Level Disambiguation around anchor {L, L/2, 2*L, 2*L/3, 3*L/2, L/3}
    const float anchor_val = ws_->lag_belief[best_lag];
    const float anchor_f = static_cast<float>(best_lag);
    const float lag_cands[] = {
        anchor_f,
        anchor_f * 0.5f,          // 2x BPM (fixes bar-rate octave lock, e.g., 68 -> 136 or 60 -> 120)
        anchor_f * 2.0f,          // 0.5x BPM (fixes 16th-hat doubling, e.g., 144 -> 72)
        anchor_f * (2.0f / 3.0f), // 1.5x BPM (fixes 3:2 triplet/hemiola)
        anchor_f * 1.5f,          // 2/3 BPM (fixes 3:2 dotted lock)
        (anchor_f >= 80.0f) ? (anchor_f / 3.0f) : 0.0f, // 3x BPM when locked to 3/4 bar rate
    };

    size_t chosen_lag = best_lag;
    float chosen_score = -1.0f;
    for (size_t c = 0U; c < 6U; ++c) {
        if (lag_cands[c] <= 0.0f) continue;
        size_t clag = 0U;
        const float val = eval_lag_local_max(lag_cands[c], clag);
        if (val <= 0.0f) continue;

        const float cbpm = 5625.0f / static_cast<float>(clag);
        if (cbpm < 60.0f || cbpm > 182.0f) continue;

        const float anchor_bpm = 5625.0f / anchor_f;
        const float prior = TempoPlateauPrior(cbpm);
        float bias = 1.0f;

        if (c == 1U) { // 2x faster BPM: recover <70 bar lock or 70..83 alternating kick-snare (140..165), block 85->170
            const float req_ratio = (anchor_bpm < 70.0f) ? 0.35f : ((anchor_bpm <= 83.0f) ? 0.72f : 0.94f);
            if (val < req_ratio * anchor_val) {
                continue;
            }
            if (anchor_bpm < 70.0f && cbpm <= 145.0f) {
                bias *= 1.40f;
            } else if (anchor_bpm <= 83.0f && cbpm <= 165.0f && val >= 0.72f * anchor_val) {
                bias *= 1.22f;
            }
        } else if (c == 5U) { // 3x faster BPM (e.g. 180 BPM waltz vs 60 BPM bar rate)
            if (anchor_bpm >= 70.0f || val < 0.45f * anchor_val) {
                continue;
            }
            bias *= 1.30f;
        } else if (c == 3U) { // 1.5x (3:2): never step up 1.5x unless overwhelmingly stronger than anchor
            if (val < 1.08f * anchor_val) {
                continue;
            }
        } else if (c == 2U) { // 0.5x slower BPM: recover 2x harmonic when slower lag is strong
            if (cbpm < 70.0f || anchor_bpm < 142.0f || val < 0.94f * anchor_val) {
                continue;
            }
            bias *= 1.15f;
        } else if (c == 4U) { // 2/3x slower BPM: prevent funky 16ths from tripling down
            if (cbpm < 66.0f || anchor_bpm < 95.0f || val < 0.96f * anchor_val) {
                continue;
            }
            bias *= 1.15f;
        }

        if (sub_hint > 0 && c == 5U) {
            bias *= 1.10f;
        }

        // Temporal inertia toward currently locked tempo
        if (locked_once_ && std::fabs(cbpm - smooth_bpm_) < 6.0f) {
            bias *= 1.10f;
        }

        const float score = val * (0.72f + 0.28f * prior) * bias;
        if (score > chosen_score) {
            chosen_score = score;
            chosen_lag = clag;
        }
    }
    best_lag = chosen_lag;

    // Comb reinforcement with 2*lag on lag_belief_ + parabolic fit for 0.04 BPM precision
    const bool use_2x_comb = ((best_lag + 1U) * 2U <= kCombLagMax);
    auto comb_val = [&](size_t l) -> float {
        if (l < kMinLag || l > kMaxLag) return 0.0f;
        if (use_2x_comb) {
            return 0.65f * ws_->lag_belief[l] + 0.35f * ws_->lag_belief[l * 2U];
        }
        return ws_->lag_belief[l];
    };

    if (best_lag > kMinLag && comb_val(best_lag - 1U) > comb_val(best_lag)) {
        best_lag--;
    } else if (best_lag < kMaxLag && comb_val(best_lag + 1U) > comb_val(best_lag)) {
        best_lag++;
    }

    float refined_lag = static_cast<float>(best_lag);
    if (best_lag > kMinLag && best_lag < kMaxLag) {
        const float y0 = comb_val(best_lag - 1U);
        const float y1 = comb_val(best_lag);
        const float y2 = comb_val(best_lag + 1U);
        const float denom = 2.0f * (y0 - 2.0f * y1 + y2);
        if (std::fabs(denom) > 1e-6f) {
            refined_lag += ClampF((y0 - y2) / denom, -0.5f, 0.5f);
        }
    }

    const float cand_bpm = ClampF(5625.0f / refined_lag, 60.0f, 182.0f);
    const float norm_r = ClampF(std::log(cand_bpm / 58.0f) / std::log(185.0f / 58.0f), 0.0f, 1.0f);
    active_res_idx_ = std::min(kNumResonators - 1U, static_cast<size_t>(std::lround(norm_r * (kNumResonators - 1U))));

    const float mean_acf = (pos_cnt > 0) ? (sum_pos / static_cast<float>(pos_cnt)) : 0.0f;
    const float raw_peak = ws_->lag_belief[best_lag];
    const float contrast = ClampF((raw_peak - mean_acf) * 2.2f, 0.0f, 1.0f);
    const float conf = ClampF(0.60f * raw_peak + 0.40f * contrast, 0.0f, 1.0f);
    beat_periodicity_ = beat_periodicity_ * 0.55f + conf * 0.45f;

    const float min_conf = locked_once_ ? 0.28f : 0.22f;
    if (conf > min_conf) {
        raw_bpm_ = cand_bpm;
        if (!locked_once_) {
            smooth_bpm_ = (smooth_bpm_ < 1.0f) ? cand_bpm : (smooth_bpm_ * 0.5f + cand_bpm * 0.5f);
            if (odf_filled_ >= 310U) {
                smooth_bpm_ = cand_bpm;
                locked_once_ = true;
                jump_confirm_ = 0U;
                time_since_pull_s_ = 2.0f;
            }
        } else {
            const float diff = std::fabs(raw_bpm_ - smooth_bpm_);
            if (diff < 6.0f) {
                jump_confirm_ = 0U;
                smooth_bpm_ += (raw_bpm_ - smooth_bpm_) * 0.25f;
            } else if (diff > 15.0f) {
                if (conf > 0.34f) {
                    jump_confirm_++;
                    if (jump_confirm_ >= 5U) { // ~2.5s consensus at 0.51s eval
                        smooth_bpm_ = raw_bpm_;
                        jump_confirm_ = 0U;
                        time_since_pull_s_ = 2.0f;
                    }
                } else if (jump_confirm_ > 0U) {
                    jump_confirm_--;
                }
            } else {
                jump_confirm_ = 0U;
                smooth_bpm_ += (raw_bpm_ - smooth_bpm_) * 0.14f;
            }
        }
    }
}

} // namespace deskbot
