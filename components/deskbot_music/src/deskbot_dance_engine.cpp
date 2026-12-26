#include "deskbot_dance_engine.h"

#include <algorithm>
#include <cmath>

namespace deskbot {

namespace {

constexpr float kTwoPi = 6.28318530718f;
constexpr float kPi    = 3.14159265359f;

inline float ClampF(float v, float lo, float hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline float SmoothStep01(float t) {
    t = ClampF(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

} // namespace

void DanceEngine::Init(const MusicConfigNvs& cfg) {
    SetConfig(cfg);
    nod_locked_ = false;
    blend_alpha_ = 0.0f;
    continuous_dance_s_ = 0.0f;
    thermal_load_ema_ = 0.0f;
    thermal_scale_ = 1.0f;
    fading_out_ = false;
    last_pose_ = DancePoseOut{};
}

void DanceEngine::SetConfig(const MusicConfigNvs& cfg) {
    cfg_ = ValidateMusicConfig(cfg) ? cfg : MakeDefaultMusicConfig();
    style_override_ = static_cast<DanceStyle>(cfg_.preferred_style);
}

void DanceEngine::SetStyleOverride(DanceStyle style) {
    if (static_cast<uint8_t>(style) < static_cast<uint8_t>(DanceStyle::kCount)) {
        style_override_ = style;
    }
}

void DanceEngine::Reset(bool smooth_fade) {
    if (!smooth_fade) {
        nod_locked_ = false;
        blend_alpha_ = 0.0f;
        fading_out_ = false;
        last_pose_.blend_alpha = 0.0f;
    } else {
        fading_out_ = true;
    }
}

void DanceEngine::StepBeatNod(const MusicFrame& frame, float dt_s, float gain) {
    // Advance both axes together, independently of the manual styles' lead_phase.
    const uint8_t meter = std::clamp<uint8_t>(frame.beats_per_bar, 2, 4);
    const float hz = frame.bpm / 60.0f;
    if (!nod_locked_) {
        nod_phase_ = frame.beat_phase;
        nod_amplitude_ = 0.0f;
        pan_gain_ = 0.0f;
        phrase_meter_ = meter;
        phrase_beat_ = frame.bar_beat % meter;
        nod_locked_ = true;
    } else {
        // Predict between audio updates. Pull toward the nearest beat across
        // the 1 -> 0 boundary without reversing on PLL corrections.
        const float advance = hz * dt_s;
        nod_phase_ += advance;
        float error = frame.beat_phase - nod_phase_;
        error -= std::round(error);
        const float limit = 0.12f * advance;
        nod_phase_ += ClampF(error * dt_s / (0.080f + dt_s), -limit, limit);
        if (nod_phase_ >= 1.0f) {
            nod_phase_ -= 1.0f;
            // Re-align the phrase only where all patterns meet at rest.
            if (++phrase_beat_ == 8 * phrase_meter_) {
                phrase_meter_ = meter;
                // The audio snapshot may still refer to the preceding beat.
                // If the meter shifted, keep nodding at center until beat one.
                const int index = (frame.bar_beat + (frame.beat_phase > 0.5f ? 1 : 0)) % meter;
                phrase_beat_ = frame.meter_conf >= 0.45f && index ? index - meter : 0;
            }
        }
    }

    // For a sinusoid peak acceleration = A * omega^2. Reserve margin below
    // the 520 deg/s² motion limit for phase correction and gain changes.
    const float omega = kTwoPi * hz;
    const float cap = std::min(4.8f, 440.0f / (omega * omega));
    const float target = cap * gain;
    nod_amplitude_ += (target - nod_amplitude_) * dt_s / (0.120f + dt_s);
    nod_amplitude_ = std::min(nod_amplitude_, cap);

    const float phase = nod_phase_ + hz * kNodLeadMs * 0.001f;
    // Four two-bar gestures. End each at center with zero lateral speed.
    // Only the pan pattern changes, so every kick still gets a full nod.
    const float pair = std::max(0.0f, phrase_beat_ + phase) / (2.0f * phrase_meter_);
    const float u = pair - std::floor(pair);
    const float a = kTwoPi * u;
    const float pair_rate = omega / (2.0f * phrase_meter_);
    float shape, curvature;
    switch (static_cast<unsigned>(pair) % 4U) {
        case 0: { // Turn left, then right, peaking halfway through each bar.
            const float side = std::sin(a);
            shape = -side * std::fabs(side);
            curvature = 2.0f;
            break;
        }
        case 1: // Weave twice with an envelope strongest near the bar change.
            shape = 0.5f * (1.0f - std::cos(a)) * std::sin(2.0f * a);
            curvature = 4.5f;
            break;
        case 2: { // Two taps to each side.
            const float tap = std::sin(2.0f * a);
            shape = (u < 0.5f ? -1.0f : 1.0f) * tap * tap;
            curvature = 8.0f;
            break;
        }
        default: // Long sweep with a still point on the next downbeat.
            shape = 0.5f * (1.0f - std::cos(a));
            curvature = 0.5f;
            break;
    }
    const float pan_cap = std::min(14.0f, 350.0f / (curvature * pair_rate * pair_rate));
    pan_gain_ += (gain - pan_gain_) * dt_s / (0.250f + dt_s);
    last_pose_ = DancePoseOut{};
    last_pose_.pan_deg = pan_gain_ * pan_cap * shape;
    last_pose_.tilt_deg = 3.0f * (cfg_.dance_intensity_pct / 100.0f)
                          - nod_amplitude_ * std::cos(kTwoPi * phase);
}

DancePoseOut DanceEngine::Step(const MusicFrame& frame, float est_current_ma, uint32_t dt_ms) {
    const float dt_s = ClampF(static_cast<float>(dt_ms) * 0.001f, 0.001f, 0.050f);
    const bool active_music =
        (cfg_.enabled != 0U) && frame.external_music_active && (frame.state != MusicDetectState::kSuspended);

    const bool tempo_ready = style_override_ != DanceStyle::kAuto ||
        (frame.bpm >= 58.0f && frame.bpm <= 185.0f && std::isfinite(frame.beat_phase));
    // 400 ms zero-jump fade-in / fade-out envelope
    constexpr float kBlendRate = 2.5f; // 1 / 0.4 s
    if (active_music && tempo_ready && !fading_out_) {
        blend_alpha_ = ClampF(blend_alpha_ + kBlendRate * dt_s, 0.0f, 1.0f);
    } else {
        blend_alpha_ = ClampF(blend_alpha_ - kBlendRate * dt_s, 0.0f, 1.0f);
        if (blend_alpha_ <= 0.001f) {
            fading_out_ = false;
        }
    }

    // Track continuous duty cycle and MG90S thermal/current protection
    if (active_music) {
        continuous_dance_s_ += dt_s;
        thermal_load_ema_ += (est_current_ma - thermal_load_ema_) * (dt_s / 60.0f);
    } else {
        continuous_dance_s_ = std::max(0.0f, continuous_dance_s_ - dt_s * 2.0f);
        thermal_load_ema_ += (25.0f - thermal_load_ema_) * (dt_s / 30.0f);
    }

    const float max_cont_s = static_cast<float>(std::max<uint8_t>(1U, cfg_.max_continuous_min)) * 60.0f;
    const bool time_derate = (continuous_dance_s_ > max_cont_s);
    const bool current_derate = (thermal_load_ema_ > 340.0f);
    const float target_thermal = (time_derate || current_derate) ? 0.55f : 1.0f;
    thermal_scale_ += (target_thermal - thermal_scale_) * ClampF(dt_s * 0.8f, 0.0f, 1.0f);

    if (blend_alpha_ <= 0.001f) {
        nod_locked_ = false;
        last_pose_ = DancePoseOut{};
        last_pose_.thermal_scale = thermal_scale_;
        return last_pose_;
    }

    // If holding over silence, gracefully attenuate motion amplitude to 35%
    const float holdover_scale = (frame.state == MusicDetectState::kHoldover) ? 0.35f : 1.0f;
    const float intensity = (static_cast<float>(cfg_.dance_intensity_pct) / 100.0f) *
                            thermal_scale_ * holdover_scale *
                            ClampF(0.55f + 0.50f * frame.energy, 0.35f, 1.05f);

    const DanceStyle style = style_override_;
    if (style == DanceStyle::kAuto) {
        // Keep the pulse across genre changes and every eighth bar. On loss
        // of tempo fade the last valid pose instead of synthesizing a beat.
        if (active_music && tempo_ready && !fading_out_) {
            const float gain = (cfg_.dance_intensity_pct / 100.0f) * thermal_scale_ * holdover_scale;
            StepBeatNod(frame, dt_s, gain);
        } else {
            nod_locked_ = false;
        }
        last_pose_.blend_alpha = blend_alpha_;
        last_pose_.thermal_scale = thermal_scale_;
        return last_pose_;
    }
    nod_locked_ = false;
    const float ph = ClampF(frame.lead_phase, 0.0f, 0.9999f);
    const uint8_t bpb = (frame.beats_per_bar >= 2U && frame.beats_per_bar <= 4U) ? frame.beats_per_bar : 4U;
    const uint8_t b_cur = static_cast<uint8_t>(frame.bar_beat % bpb);
    const float bar_pos = (static_cast<float>(b_cur) + ph) / static_cast<float>(bpb); // [0..1) across bar

    // Phrase Breathing: every 8 bars (last bar in every 8-bar phrase) performs a subtle rest pose
    const uint16_t bar_idx = static_cast<uint16_t>(frame.beat_counter / bpb);
    const bool in_rest = ((bar_idx % 8U) == 7U);

    float pan = 0.0f;
    float tilt = 4.0f;
    float gaze_x = 0.0f;
    float gaze_y = 0.0f;

    if (in_rest) {
        // Cool head-tilt appreciation pose during phrase rest (cuts current ~25%)
        const float rest_t = bar_pos;
        const float sway = std::sin(rest_t * kPi);
        pan = ((bar_idx & 8U) != 0U ? 1.0f : -1.0f) * 10.0f * sway * intensity;
        tilt = (5.0f + 5.0f * sway) * intensity;
        gaze_x = ClampF(pan / 35.0f, -0.45f, 0.45f);
        gaze_y = -0.10f;
    } else {
        // Half-time safeguard at high tempo (>145 BPM) to stay well within MG90S accel budget
        const bool half_time = (frame.bpm > 145.0f);
        const float beat_u = half_time ? (((b_cur & 1U) == 0U) ? (ph * 0.5f) : (0.5f + ph * 0.5f)) : ph;

        // Sharp downbeat nod envelope: dips down near phase 0, lifts smoothly on off-beat
        const float nod_shape = -std::cos(beat_u * kTwoPi);
        const float downbeat_boost = (b_cur == 0U) ? 1.25f : 0.85f;

        switch (style) {
            case DanceStyle::kLofiSway: {
                pan = 14.0f * std::sin(bar_pos * kTwoPi) * intensity;
                tilt = (4.5f + 3.5f * std::sin(bar_pos * kTwoPi * 2.0f)) * intensity;
                gaze_x = pan * 0.018f;
                gaze_y = -0.04f * std::sin(bar_pos * kTwoPi * 2.0f);
                break;
            }
            case DanceStyle::kPopBounce: {
                const uint8_t half_b = std::max<uint8_t>(1U, bpb / 2U);
                const float side = (b_cur < half_b) ? -1.0f : 1.0f;
                const float seg_u = (b_cur < half_b)
                                        ? ((static_cast<float>(b_cur) + ph) / static_cast<float>(half_b))
                                        : ((static_cast<float>(b_cur - half_b) + ph) / static_cast<float>(bpb - half_b));
                pan = side * 16.0f * (2.0f * SmoothStep01(seg_u) - 1.0f) * intensity;
                const float bb_pop = (frame.backbeat > 0.35f && (b_cur & 1U) == 1U)
                                         ? (3.0f * std::exp(-ph * 4.5f)) : 0.0f;
                tilt = (3.5f + 6.5f * nod_shape * downbeat_boost + bb_pop) * intensity;
                gaze_x = pan * 0.020f;
                gaze_y = -nod_shape * 0.14f;
                break;
            }
            case DanceStyle::kPartyFigure8: {
                // Lissajous figure-8 over the detected bar length
                pan = 20.0f * std::sin(bar_pos * kTwoPi) * intensity;
                tilt = (3.0f + 7.5f * nod_shape * downbeat_boost + 2.5f * std::sin(bar_pos * kTwoPi * 2.0f)) * intensity;
                gaze_x = pan * 0.020f;
                gaze_y = -nod_shape * 0.16f;
                break;
            }
            case DanceStyle::kFunkDoubleTap: {
                // Double-step pan groove + crisp snare chin lift on backbeats 2 & 4
                const float step_dir = ((b_cur & 2U) == 0U) ? 1.0f : -1.0f;
                const float sub = ((b_cur & 1U) == 0U) ? 0.55f : 1.0f;
                pan = step_dir * (18.0f * sub * SmoothStep01(ph)) * intensity;
                const float snare_pop = ((b_cur & 1U) == 1U) ? (4.5f * frame.bands[3] * std::exp(-ph * 4.0f)) : 0.0f;
                tilt = (3.5f + 5.0f * nod_shape + snare_pop) * intensity;
                gaze_x = pan * 0.022f;
                gaze_y = -0.10f * nod_shape;
                break;
            }
            case DanceStyle::kWaltzGlide: {
                // Classic 3/4 "ONE-two-three" sweeping glide alternating left/right each bar
                const float dir = ((bar_idx & 1U) == 0U) ? 1.0f : -1.0f;
                pan = dir * 21.0f * (-std::cos(bar_pos * kPi)) * intensity;
                // Beat 0 dips gracefully down-forward; beats 1..2 float upward gently
                const float waltz_rise = (b_cur == 0U)
                                             ? (-4.5f * std::sin(ph * kPi))
                                             : (5.5f * std::sin(((static_cast<float>(b_cur - 1U) + ph) * 0.5f) * kPi));
                tilt = (5.0f + waltz_rise) * intensity;
                gaze_x = pan * 0.020f;
                gaze_y = -waltz_rise * 0.025f;
                break;
            }
            case DanceStyle::kSwingSway: {
                // 6/8 or 4/4 shuffle rolling boat-sway with triplet/swing lift
                const float swing_ph = (ph < frame.swing_ratio)
                                           ? (0.5f * ph / std::max(0.35f, frame.swing_ratio))
                                           : (0.5f + 0.5f * (ph - frame.swing_ratio) / std::max(0.25f, 1.0f - frame.swing_ratio));
                pan = 18.0f * std::sin(bar_pos * kTwoPi) * intensity;
                tilt = (4.5f - 6.0f * std::cos(swing_ph * kTwoPi)) * intensity;
                gaze_x = pan * 0.020f;
                gaze_y = -0.12f * std::sin(swing_ph * kTwoPi);
                break;
            }
            case DanceStyle::kAcousticDrift:
            default: {
                pan = 12.0f * std::sin(bar_pos * kTwoPi * 0.5f + static_cast<float>(bar_idx) * kPi) * intensity;
                tilt = (7.0f + 4.0f * std::sin(bar_pos * kTwoPi)) * intensity;
                gaze_x = pan * 0.015f;
                gaze_y = -0.14f;
                break;
            }
        }
    }

    last_pose_.pan_deg = ClampF(pan, -32.0f, 32.0f);
    last_pose_.tilt_deg = ClampF(tilt, -12.0f, 20.0f);
    last_pose_.gaze_x = ClampF(gaze_x, -0.60f, 0.60f);
    last_pose_.gaze_y = ClampF(gaze_y, -0.45f, 0.45f);
    last_pose_.blend_alpha = blend_alpha_;
    last_pose_.thermal_scale = thermal_scale_;
    last_pose_.active_style = style;
    last_pose_.in_phrase_rest = in_rest;
    return last_pose_;
}

} // namespace deskbot
