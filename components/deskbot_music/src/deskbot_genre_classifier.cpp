#include "deskbot_genre_classifier.h"

#include <algorithm>
#include <cmath>

namespace deskbot {

namespace {

inline float ClampF(float v, float lo, float hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline float BandScore(float val, float lo, float hi, float soft) {
    if (val < lo) {
        return ClampF(1.0f - (lo - val) / std::max(soft, 1e-3f), 0.0f, 1.0f);
    }
    if (val > hi) {
        return ClampF(1.0f - (val - hi) / std::max(soft, 1e-3f), 0.0f, 1.0f);
    }
    return 1.0f;
}

} // namespace

void GenreClassifier::Reset() {
    current_ = MusicVibe::kNone;
    cand_ = MusicVibe::kNone;
    hold_s_ = 0.0f;
    cand_s_ = 0.0f;
    refined_initial_ = false;
}

GenreOutput GenreClassifier::Update(const GenreInput& in, bool external_music_active, float dt_s) {
    GenreOutput out{};
    if (!external_music_active) {
        Reset();
        return out;
    }

    // Score each of the 8 genres in [0..1]
    static constexpr size_t kNum = 8U;
    static constexpr MusicVibe kVibes[kNum] = {
        MusicVibe::kLofiChill,
        MusicVibe::kPopGroove,
        MusicVibe::kNeonParty,
        MusicVibe::kDiscoFunk,
        MusicVibe::kRockEnergy,
        MusicVibe::kAcousticDream,
        MusicVibe::kWaltz,
        MusicVibe::kSwingShuffle,
    };
    float scores[kNum]{};

    const bool is_waltz_meter = (in.meter == TimeSignature::k3_4 && in.meter_conf >= 0.55f);
    const float sw_th = (current_ == MusicVibe::kSwingShuffle) ? 0.55f : 0.60f;
    const bool is_swing_or_68 =
        !is_waltz_meter &&
        ((in.meter == TimeSignature::k6_8 && in.meter_conf >= 0.40f) ||
         (in.subdivision == BeatSubdivision::kTernary) ||
         (in.subdivision == BeatSubdivision::kSwing) ||
         (in.swing_ratio >= sw_th));

    // 0. Hip-hop / Lofi: 65..95 BPM, strong sub/bass, backbeat, softer treble, non-waltz/non-6_8
    scores[0] = 0.38f * BandScore(in.bpm, 64.0f, 95.0f, 12.0f) +
                0.24f * ClampF(in.bass * 1.35f, 0.0f, 1.0f) +
                0.18f * ClampF(1.0f - in.four_on_floor, 0.0f, 1.0f) +
                0.12f * ClampF(in.backbeat * 1.4f, 0.0f, 1.0f) +
                0.08f * BandScore(in.centroid_hz, 200.0f, 1250.0f, 500.0f);
    if (is_waltz_meter || is_swing_or_68) scores[0] *= 0.35f;
    if (in.bass < 0.14f) scores[0] *= 0.35f; // Separates from Acoustic ballad

    // 1. Pop: 85..138 BPM, strong backbeat, balanced spectrum
    scores[1] = 0.30f * BandScore(in.bpm, 86.0f, 138.0f, 15.0f) +
                0.28f * ClampF(in.backbeat * 1.45f, 0.0f, 1.0f) +
                0.16f * BandScore(in.centroid_hz, 450.0f, 1450.0f, 450.0f) +
                0.14f * ClampF(1.0f - in.four_on_floor * 0.65f, 0.0f, 1.0f) +
                0.12f * BandScore(in.hi_mid, 0.08f, 0.48f, 0.20f);
    if (is_waltz_meter) scores[1] *= 0.40f;
    if (is_swing_or_68) scores[1] *= 0.50f;

    // 2. EDM / House (NeonParty): 116..145 BPM, strong 4-on-the-floor kick, strong bass
    scores[2] = 0.30f * BandScore(in.bpm, 118.0f, 140.0f, 12.0f) +
                0.38f * in.four_on_floor +
                0.20f * ClampF(in.bass * 1.3f, 0.0f, 1.0f) +
                0.12f * ClampF(1.0f - in.backbeat * 0.85f, 0.0f, 1.0f);
    if (is_waltz_meter || is_swing_or_68) scores[2] *= 0.30f;

    // 3. Disco / Funk: 100..126 BPM, 4-on-the-floor + bright guitar/hat mid-highs
    scores[3] = 0.26f * BandScore(in.bpm, 102.0f, 126.0f, 10.0f) +
                0.30f * in.four_on_floor +
                0.24f * BandScore(in.centroid_hz, 900.0f, 2200.0f, 350.0f) +
                0.20f * ClampF(in.hi_mid * 2.2f, 0.0f, 1.0f);
    if (is_waltz_meter || is_swing_or_68) scores[3] *= 0.35f;

    // 4. Rock: backbeat + crunchy bright upper-mid spectrum + higher tempo (100..172)
    scores[4] = 0.24f * BandScore(in.bpm, 105.0f, 172.0f, 16.0f) +
                0.26f * ClampF(in.backbeat * 1.5f, 0.0f, 1.0f) +
                0.26f * BandScore(in.centroid_hz, 1100.0f, 2600.0f, 350.0f) +
                0.24f * ClampF(in.hi_mid * 2.4f, 0.0f, 1.0f);
    if (is_waltz_meter || is_swing_or_68) scores[4] *= 0.35f;

    // 5. Acoustic / Ballad: slow tempo (<92), LOW bass & kick, sparse drums
    scores[5] = 0.32f * BandScore(in.bpm, 58.0f, 88.0f, 12.0f) +
                0.32f * ClampF(1.0f - in.bass * 3.8f, 0.0f, 1.0f) +
                0.20f * ClampF(1.0f - in.four_on_floor, 0.0f, 1.0f) +
                0.16f * ClampF(1.0f - in.backbeat, 0.0f, 1.0f);
    if (is_waltz_meter) scores[5] *= 0.45f;

    // 6. Waltz (3/4): gated cleanly on confirmed 3/4 meter
    scores[6] = is_waltz_meter
                    ? (0.72f + 0.25f * in.meter_conf)
                    : 0.05f;

    // 7. Swing / Shuffle / 6/8: gated on compound 6/8 or ternary/swing subdivision (suppressed on true 3/4 waltz)
    scores[7] = is_swing_or_68
                    ? (0.68f + 0.28f * std::max(in.meter_conf, ClampF((in.swing_ratio - 0.56f) * 6.0f, 0.0f, 1.0f)))
                    : 0.05f;
    if (is_waltz_meter) scores[7] *= 0.25f;

    size_t best_i = 1U;
    float best_s = -1.0f;
    size_t cur_i = kNum;
    for (size_t i = 0U; i < kNum; ++i) {
        if (scores[i] > best_s) {
            best_s = scores[i];
            best_i = i;
        }
        if (kVibes[i] == current_) {
            cur_i = i;
        }
    }
    const MusicVibe best_vibe = kVibes[best_i];

    // Second-best score for confidence margin
    float second_s = 0.0f;
    for (size_t i = 0U; i < kNum; ++i) {
        if (i != best_i && scores[i] > second_s) {
            second_s = scores[i];
        }
    }
    out.conf = ClampF((best_s - second_s) * 2.5f, 0.0f, 1.0f);

    if (current_ == MusicVibe::kNone) {
        current_ = best_vibe;
        hold_s_ = 0.0f;
        cand_ = MusicVibe::kNone;
        cand_s_ = 0.0f;
        refined_initial_ = false;
        out.vibe = current_;
        return out;
    }

    hold_s_ += dt_s;
    if (best_vibe == current_) {
        cand_ = MusicVibe::kNone;
        cand_s_ = 0.0f;
    } else {
        if (cand_ != best_vibe) {
            cand_ = best_vibe;
            cand_s_ = dt_s;
        } else {
            cand_s_ += dt_s;
        }

        const float cur_s = (cur_i < kNum) ? scores[cur_i] : 0.0f;
        const float margin = best_s - cur_s;

        // One-shot early refinement once structural meter/subdivision finishes warming up (~4-14s)
        const bool early_structural_lock =
            !refined_initial_ && hold_s_ <= 14.0f && cand_s_ >= 1.5f && margin >= 0.16f &&
            (best_vibe == MusicVibe::kWaltz || best_vibe == MusicVibe::kSwingShuffle);

        // Immediate escape if an early structural genre (waltz/swing) is strongly contradicted by updated meter
        const bool structural_contradiction =
            (((current_ == MusicVibe::kWaltz && !is_waltz_meter && cand_s_ >= 1.5f) ||
              (current_ == MusicVibe::kSwingShuffle && !is_swing_or_68 && cand_s_ >= 3.0f)) &&
             margin >= 0.35f);

        // Steady-state hysteresis: >=16s hold + >=4s continuous lead + >=0.15 margin
        const bool steady_switch = (hold_s_ >= 16.0f && cand_s_ >= 4.0f && margin >= 0.15f);

        if (early_structural_lock || structural_contradiction || steady_switch) {
            current_ = best_vibe;
            hold_s_ = 0.0f;
            cand_ = MusicVibe::kNone;
            cand_s_ = 0.0f;
            if (early_structural_lock || steady_switch) {
                refined_initial_ = true;
            }
        }
    }

    out.vibe = current_;
    return out;
}

} // namespace deskbot
