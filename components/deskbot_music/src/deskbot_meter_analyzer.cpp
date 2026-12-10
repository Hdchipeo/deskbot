#include "deskbot_meter_analyzer.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace deskbot {

namespace {

inline float ClampF(float v, float lo, float hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

} // namespace

void MeterAnalyzer::Reset() {
    std::memset(sub_hist_, 0, sizeof(sub_hist_));
    subdivision_ = BeatSubdivision::kUnknown;
    swing_ratio_ = 0.50f;
    sub_conf_ = 0.0f;
    offbeat_ratio_ = 0.0f;

    cur_low_max_ = 0.0f;
    cur_mid_max_ = 0.0f;
    cur_high_max_ = 0.0f;
    cur_energy_sum_ = 0.0f;
    std::memset(cur_band_acc_, 0, sizeof(cur_band_acc_));
    cur_frames_ = 0U;
    std::memset(prev_beat_bands_, 0, sizeof(prev_beat_bands_));
    has_prev_beat_bands_ = false;

    std::memset(beats_, 0, sizeof(beats_));
    beat_wr_ = 0U;
    beat_filled_ = 0U;
    beat_seq_ = 0U;

    meter_belief_[0] = 0.30f;
    meter_belief_[1] = 0.30f;
    meter_belief_[2] = 0.40f;
    meter_ = TimeSignature::kUnknown;
    meter_conf_ = 0.0f;
    beats_per_bar_ = 4U;
    downbeat_offset_ = 0U;
    bar_beat_ = 0U;
    four_on_floor_ = 0.0f;
    backbeat_ = 0.0f;
}

int8_t MeterAnalyzer::GetTempoSubdivisionHint() const {
    if (sub_conf_ < 0.40f) {
        return 0;
    }
    if (subdivision_ == BeatSubdivision::kTernary) {
        return 1;
    }
    if (subdivision_ == BeatSubdivision::kBinary) {
        return -1;
    }
    return 0;
}

void MeterAnalyzer::UpdateSubdivision() {
    const float bin0 = sub_hist_[0] + 0.35f * (sub_hist_[1] + sub_hist_[11]);
    const float bin_half = sub_hist_[5] + sub_hist_[6] + sub_hist_[7];
    const float bin_quarter = sub_hist_[3] + sub_hist_[9];
    const float bin_tri = std::min(sub_hist_[4], sub_hist_[8]) + 0.35f * (sub_hist_[4] + sub_hist_[8]);
    const float bin_swing = (sub_hist_[7] + sub_hist_[8]) - 0.65f * sub_hist_[4];
    const float offbeat_total = bin_half + bin_quarter + sub_hist_[4] + sub_hist_[8];
    offbeat_ratio_ = ClampF(sub_hist_[6] / std::max(sub_hist_[0], 0.01f), 0.0f, 3.0f);

    // Estimate swing ratio from centroid of off-beat zone bins [5..9] (~0.42..0.83)
    float w_sum = 0.0f;
    float p_sum = 0.0f;
    for (size_t b = 4U; b <= 9U; ++b) {
        const float ph = (static_cast<float>(b) + 0.5f) / static_cast<float>(kSubBins);
        p_sum += ph * sub_hist_[b];
        w_sum += sub_hist_[b];
    }
    if (w_sum > 0.05f && offbeat_total > 0.20f * bin0) {
        const float raw_sw = ClampF(p_sum / w_sum, 0.45f, 0.72f);
        swing_ratio_ = swing_ratio_ * 0.75f + raw_sw * 0.25f;
    } else {
        swing_ratio_ = swing_ratio_ * 0.90f + 0.50f * 0.10f;
    }

    if (offbeat_total < 0.22f * std::max(bin0, 0.01f)) {
        subdivision_ = BeatSubdivision::kBinary;
        sub_conf_ = 0.25f;
        return;
    }

    if (bin_swing > 1.15f * std::max(sub_hist_[6], 0.01f) &&
        sub_hist_[4] < 0.45f * std::max(sub_hist_[8], 0.01f) &&
        swing_ratio_ >= 0.59f) {
        subdivision_ = BeatSubdivision::kSwing;
        sub_conf_ = ClampF((bin_swing - sub_hist_[6]) / std::max(bin_swing + sub_hist_[6], 0.01f), 0.2f, 1.0f);
    } else if (bin_tri > 1.02f * (sub_hist_[6] + 0.35f * bin_quarter)) {
        subdivision_ = BeatSubdivision::kTernary;
        sub_conf_ = ClampF((bin_tri - sub_hist_[6]) / std::max(bin_tri + sub_hist_[6], 0.01f), 0.2f, 1.0f);
    } else {
        subdivision_ = BeatSubdivision::kBinary;
        const float str8 = sub_hist_[6] + 0.5f * bin_quarter;
        sub_conf_ = ClampF((str8 - bin_tri * 0.5f) / std::max(str8 + bin_tri, 0.01f), 0.2f, 1.0f);
    }
}

void MeterAnalyzer::EvaluateGrouping(float bpm) {
    if (beat_filled_ < 6U) {
        return;
    }

    // 1. Evaluate Fisher grouping ratio across m = 2, 3, 4 beats per bar
    float fisher[3]{}; // index 0->m=2, 1->m=3, 2->m=4
    float best_low_cv = 0.0f;

    // Mean/variance of low_accent for Dembow 3-3-2 check + 4-on-the-floor feature
    float low_sum = 0.0f;
    float low_sq = 0.0f;
    float min_low_recent4 = 1e9f;
    float max_low_recent4 = 1e-6f;
    for (size_t i = 0U; i < beat_filled_; ++i) {
        const float l = beats_[i].low_accent;
        low_sum += l;
        low_sq += l * l;
    }
    const size_t recent4 = std::min<size_t>(4U, beat_filled_);
    for (size_t k = 0U; k < recent4; ++k) {
        const size_t idx = (beat_wr_ + kBeatRing - 1U - k) % kBeatRing;
        min_low_recent4 = std::min(min_low_recent4, beats_[idx].low_accent);
        max_low_recent4 = std::max(max_low_recent4, beats_[idx].low_accent);
    }
    const float low_mean = low_sum / static_cast<float>(beat_filled_);
    const float low_std = std::sqrt(std::max(0.0f, low_sq / static_cast<float>(beat_filled_) - low_mean * low_mean));
    best_low_cv = low_std / std::max(low_mean, 1e-4f);
    const float fof_instant = (max_low_recent4 > 0.04f)
                                  ? ClampF((min_low_recent4 / max_low_recent4 - 0.30f) / 0.55f, 0.0f, 1.0f)
                                  : 0.0f;
    four_on_floor_ = four_on_floor_ * 0.70f + fof_instant * 0.30f;

    float mu4[4]{};
    float mu2[2]{};
    float max_w4 = 1e-4f;

    for (size_t mi = 0U; mi < 3U; ++mi) {
        const size_t m = mi + 2U;
        float g_sum[4]{};
        float g_sq[4]{};
        uint32_t g_cnt[4]{};
        float total_sum = 0.0f;

        for (size_t i = 0U; i < beat_filled_; ++i) {
            const size_t g = beats_[i].seq % m;
            const float w = beats_[i].weight;
            g_sum[g] += w;
            g_sq[g] += w * w;
            g_cnt[g]++;
            total_sum += w;
        }
        const float mean_all = total_sum / static_cast<float>(beat_filled_);
        float var_between = 0.0f;
        float var_within = 0.0f;
        for (size_t g = 0U; g < m; ++g) {
            if (g_cnt[g] == 0U) {
                continue;
            }
            const float mu = g_sum[g] / static_cast<float>(g_cnt[g]);
            if (m == 4U) {
                mu4[g] = mu;
                max_w4 = std::max(max_w4, mu);
            } else if (m == 2U) {
                mu2[g] = mu;
            }
            const float diff = mu - mean_all;
            var_between += static_cast<float>(g_cnt[g]) * diff * diff;
            var_within += std::max(0.0f, g_sq[g] - static_cast<float>(g_cnt[g]) * mu * mu);
        }
        var_between /= static_cast<float>(beat_filled_);
        var_within /= static_cast<float>(beat_filled_);
        fisher[mi] = var_between / (var_within + 0.015f);
    }

    // Distinguish 2/4 vs 4/4: if beats 0 and 2 differ significantly, prefer m=4;
    // if strict 2-beat alternation (0~2 and 1~3) with strong 0 vs 1 contrast, boost m=2.
    const float diff_02 = std::fabs(mu4[0] - mu4[2]);
    const float diff_13 = std::fabs(mu4[1] - mu4[3]);
    const float alt_sym = ClampF((diff_02 + 0.5f * diff_13) / max_w4, 0.0f, 1.0f);
    if (alt_sym < 0.16f && std::fabs(mu2[0] - mu2[1]) / max_w4 > 0.12f &&
        (subdivision_ == BeatSubdivision::kTernary || offbeat_ratio_ < 0.40f)) {
        fisher[0] *= 1.65f; // True 2/4 or 6/8 alternation
    } else {
        fisher[2] *= 1.25f; // True 4/4 asymmetry (kick vs kick2 or chord change every 4 beats)
    }

    // Uniform bass / 4-on-floor or swing guard: continuous kick / swing should not falsely trigger 3/4 waltz
    if (four_on_floor_ > 0.38f || best_low_cv < 0.30f || subdivision_ == BeatSubdivision::kSwing) {
        fisher[1] *= 0.28f;
    }
    if (subdivision_ == BeatSubdivision::kTernary) {
        // 6/8 compound meter behaves as 2 dotted-quarter beats per bar
        fisher[0] *= 1.35f;
    } else if (subdivision_ == BeatSubdivision::kSwing) {
        fisher[2] *= 1.20f;
    }

    // Soft Bayesian prior favors 4/4 on flat/uniform beats and prevents noise amplification into 3/4 waltz
    fisher[0] += 0.015f;
    fisher[1] += 0.008f;
    fisher[2] += 0.055f;

    // Normalize instantaneous probabilities and smooth into meter_belief_ (faster during initial warmup)
    const float f_sum = std::max(fisher[0] + fisher[1] + fisher[2], 1e-4f);
    const float m_alpha = (beat_filled_ < 16U) ? 0.35f : 0.18f;
    for (size_t mi = 0U; mi < 3U; ++mi) {
        const float p = fisher[mi] / f_sum;
        meter_belief_[mi] = meter_belief_[mi] * (1.0f - m_alpha) + p * m_alpha;
    }

    size_t best_mi = 2U;
    if (meter_belief_[0] > meter_belief_[1] && meter_belief_[0] > meter_belief_[2]) {
        best_mi = 0U;
    } else if (meter_belief_[1] > meter_belief_[0] && meter_belief_[1] > meter_belief_[2]) {
        best_mi = 1U;
    }

    const float second_b = std::max(meter_belief_[(best_mi + 1U) % 3U], meter_belief_[(best_mi + 2U) % 3U]);
    const float margin = ClampF((meter_belief_[best_mi] - second_b) * 2.2f, 0.0f, 1.0f);
    const float readiness = ClampF(static_cast<float>(beat_filled_ - 4U) / 10.0f, 0.0f, 1.0f);
    meter_conf_ = ClampF(0.25f + 0.75f * margin, 0.0f, 1.0f) * readiness;

    if (best_mi == 1U) {
        beats_per_bar_ = 3U;
        meter_ = TimeSignature::k3_4;
    } else if (subdivision_ == BeatSubdivision::kTernary && sub_conf_ >= 0.25f && bpm >= 58.0f && bpm <= 125.0f) {
        beats_per_bar_ = 2U;
        meter_ = TimeSignature::k6_8;
    } else if (best_mi == 0U) {
        beats_per_bar_ = 2U;
        meter_ = TimeSignature::k2_4;
    } else {
        beats_per_bar_ = 4U;
        meter_ = TimeSignature::k4_4;
    }

    // Find true downbeat offset o in [0 .. beats_per_bar_-1]
    float best_db_score = -1e9f;
    uint8_t best_o = 0U;
    float low_g[4]{};
    float mid_g[4]{};
    float flux_g[4]{};
    float w_g[4]{};
    uint32_t cnt_g[4]{};
    for (size_t i = 0U; i < beat_filled_; ++i) {
        const size_t g = beats_[i].seq % beats_per_bar_;
        low_g[g] += beats_[i].low_accent;
        mid_g[g] += beats_[i].mid_accent;
        flux_g[g] += beats_[i].band_flux;
        w_g[g] += beats_[i].weight;
        cnt_g[g]++;
    }
    for (uint8_t o = 0U; o < beats_per_bar_; ++o) {
        const float denom = static_cast<float>(std::max<uint32_t>(1U, cnt_g[o]));
        const float l_m = low_g[o] / denom;
        const float m_m = mid_g[o] / denom;
        const float f_m = flux_g[o] / denom;
        const float w_m = w_g[o] / denom;
        const float db_score = 1.35f * l_m + 1.10f * f_m + 0.35f * w_m - 0.25f * m_m;
        if (db_score > best_db_score) {
            best_db_score = db_score;
            best_o = o;
        }
    }
    downbeat_offset_ = best_o;

    // Backbeat score: odd beats (1, 3 in 4/4; 1 in 2/4) carry higher mid/snare accent than even beats
    if (beats_per_bar_ == 2U || beats_per_bar_ == 4U) {
        float odd_mid = 0.0f;
        float even_mid = 0.0f;
        uint32_t odd_n = 0U;
        uint32_t even_n = 0U;
        for (uint8_t o = 0U; o < beats_per_bar_; ++o) {
            const uint8_t bar_pos = static_cast<uint8_t>((o + beats_per_bar_ - (downbeat_offset_ % beats_per_bar_)) % beats_per_bar_);
            const float avg_m = mid_g[o] / static_cast<float>(std::max<uint32_t>(1U, cnt_g[o]));
            if ((bar_pos & 1U) == 1U) {
                odd_mid += avg_m;
                odd_n++;
            } else {
                even_mid += avg_m;
                even_n++;
            }
        }
        const float odd_avg = odd_mid / static_cast<float>(std::max<uint32_t>(1U, odd_n));
        const float even_avg = even_mid / static_cast<float>(std::max<uint32_t>(1U, even_n));
        const float bb_raw = ClampF((odd_avg / std::max(even_avg, 1e-4f) - 1.02f) / 0.85f, 0.0f, 1.0f);
        backbeat_ = backbeat_ * 0.70f + bb_raw * 0.30f;
    } else {
        backbeat_ *= 0.85f;
    }
}

MeterOutput MeterAnalyzer::Step(const OnsetFrame& onset,
                                float beat_phase,
                                bool beat_hit,
                                float bpm,
                                bool active_above_floor) {
    MeterOutput out{};

    // Decay subdivision histogram smoothly over ~16 beats
    for (size_t i = 0U; i < kSubBins; ++i) {
        sub_hist_[i] *= 0.9965f;
    }

    if (active_above_floor && onset.primed) {
        const size_t bin = std::min(kSubBins - 1U, static_cast<size_t>(ClampF(beat_phase, 0.0f, 0.999f) * kSubBins));
        sub_hist_[bin] += onset.odf_sub;

        // Track intra-beat maxima for grouping (unwhitened kick-dominant low accent excludes 195 Hz snare)
        const float low_a = 0.85f * onset.odf_kick_raw + 0.15f * onset.odf_low + 0.45f * onset.bass_transient;
        cur_low_max_ = std::max(cur_low_max_, low_a);
        cur_mid_max_ = std::max(cur_mid_max_, onset.odf_mid);
        cur_high_max_ = std::max(cur_high_max_, onset.odf_high);
        cur_energy_sum_ += onset.energy;
        for (size_t b = 0U; b < 5U; ++b) {
            cur_band_acc_[b] += onset.norm_bands[b];
        }
        cur_frames_++;
    }

    bool downbeat_now = false;
    if (beat_hit) {
        UpdateSubdivision();

        if (cur_frames_ > 0U && active_above_floor) {
            BeatSummary sum{};
            sum.seq = beat_seq_;
            sum.low_accent = cur_low_max_;
            sum.mid_accent = cur_mid_max_;
            sum.high_accent = cur_high_max_;
            sum.total_energy = cur_energy_sum_ / static_cast<float>(cur_frames_);

            float cur_bands[5]{};
            for (size_t b = 0U; b < 5U; ++b) {
                cur_bands[b] = cur_band_acc_[b] / static_cast<float>(cur_frames_);
            }
            if (has_prev_beat_bands_) {
                float flux = 0.0f;
                for (size_t b = 0U; b < 5U; ++b) {
                    flux += std::fabs(cur_bands[b] - prev_beat_bands_[b]);
                }
                sum.band_flux = flux * 0.25f;
            }
            std::memcpy(prev_beat_bands_, cur_bands, sizeof(prev_beat_bands_));
            has_prev_beat_bands_ = true;

            sum.weight = 1.25f * sum.low_accent + 0.45f * sum.mid_accent + 0.85f * sum.band_flux;

            beats_[beat_wr_] = sum;
            beat_wr_ = (beat_wr_ + 1U) % kBeatRing;
            if (beat_filled_ < kBeatRing) {
                beat_filled_++;
            }
            beat_seq_++;
        }

        cur_low_max_ = 0.0f;
        cur_mid_max_ = 0.0f;
        cur_high_max_ = 0.0f;
        cur_energy_sum_ = 0.0f;
        std::memset(cur_band_acc_, 0, sizeof(cur_band_acc_));
        cur_frames_ = 0U;

        EvaluateGrouping(bpm);

        const uint32_t latest_seq = (beat_seq_ > 0U) ? (beat_seq_ - 1U) : 0U;
        bar_beat_ = static_cast<uint8_t>((latest_seq + beats_per_bar_ - (downbeat_offset_ % beats_per_bar_)) % beats_per_bar_);
        downbeat_now = (bar_beat_ == 0U);
    }

    out.meter = meter_;
    out.meter_conf = meter_conf_;
    out.beats_per_bar = beats_per_bar_;
    out.bar_beat = bar_beat_;
    out.bar_phase = (static_cast<float>(bar_beat_) + ClampF(beat_phase, 0.0f, 0.999f)) /
                    static_cast<float>(beats_per_bar_);
    out.is_downbeat = downbeat_now;
    out.subdivision = subdivision_;
    out.swing_ratio = swing_ratio_;
    out.four_on_floor = four_on_floor_;
    out.backbeat = backbeat_;
    return out;
}

} // namespace deskbot
