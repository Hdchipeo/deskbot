#include "deskbot_music_analyzer.h"

#include <algorithm>
#include <cmath>
#include <cstring>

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

} // namespace

void MusicAnalyzer::Init(uint32_t input_sample_rate_hz, const MusicConfigNvs& cfg) {
    input_rate_hz_ = (input_sample_rate_hz >= 12000U) ? input_sample_rate_hz : 24000U;
    decim_factor_ = std::max<uint32_t>(1U, input_rate_hz_ / 12000U);
    tempo_.Init();
    SetConfig(cfg);
    Reset();
}

void MusicAnalyzer::Reset() {
    for (float& v : aa_hist_) v = 0.0f;
    decim_phase_ = 0U;
    std::memset(frame_buf_, 0, sizeof(frame_buf_));
    hop_accum_ = 0U;

    onset_.Reset();
    tempo_.Reset();
    meter_.Reset();
    genre_.Reset();

    feat_tonality_ema_ = 0.0f;
    feat_continuity_ema_ = 0.0f;
    feat_bass_ema_ = 0.0f;
    raw_bass_ema_ = 0.0f;
    feat_onset_ema_ = 0.0f;
    mod_lp_ = 0.0f;
    mod_hp_ = 0.0f;
    mod_energy_ema_ = 0.0f;
    env_total_ema_ = 1e-4f;
    centroid_ema_ = 600.0f;
    hi_mid_ema_ = 0.0f;
    flatness_ema_ = 0.3f;

    candidate_timer_s_ = 0.0f;
    holdover_timer_s_ = 0.0f;
    prev_meter_bpm_ = 0.0f;
    cand_bpm_anchor_ = 0.0f;
    self_audio_hold_s_ = 0.0f;
    last_mic_rms_ = 0.0f;
    last_ref_rms_ = 0.0f;
    agc_rms_ema_ = 0.01f;
    agc_gain_ = 1.0f;
    raw_env_ema_ = 1e-4f;
    noise_floor_rms_ = 0.00055f;
    for (float& m : subwin_min_) m = 1.0f;
    cur_subwin_min_ = 1.0f;
    subwin_timer_s_ = 0.0f;
    subwin_idx_ = 0U;
    subwin_filled_ = 0U;
    subwin_odf_max_ = 0.0f;
    subwin_odf_sum_ = 0.0f;
    subwin_odf_frames_ = 0U;
    active_music_rms_ema_ = 0.0f;
    quiet_drop_s_ = 0.0f;
    last_speech_pen_ = 0.0f;
    last_continuity_score_ = 0.0f;
    last_onset_score_ = 0.0f;
    manual_beat_phase_ = 0.0f;
    manual_beat_counter_ = 0U;

    const uint32_t prev_seq = frame_.seq;
    frame_ = MusicFrame{};
    frame_.seq = prev_seq + 1U;
    frame_.state = suspended_ ? MusicDetectState::kSuspended : MusicDetectState::kIdleSilence;
}

void MusicAnalyzer::SetConfig(const MusicConfigNvs& cfg) {
    cfg_ = ValidateMusicConfig(cfg) ? cfg : MakeDefaultMusicConfig();
    if (cfg_.enabled == 0U) {
        Reset();
    }
}

void MusicAnalyzer::SetSuspended(bool suspended) {
    if (suspended_ == suspended) {
        return;
    }
    suspended_ = suspended;
    if (suspended_) {
        candidate_timer_s_ = 0.0f;
        holdover_timer_s_ = 0.0f;
        quiet_drop_s_ = 0.0f;
        frame_.state = MusicDetectState::kSuspended;
        frame_.external_music_active = false;
        frame_.beat_hit = false;
        frame_.is_downbeat = false;
        frame_.bass_pulse = 0.0f;
        frame_.seq++;
    } else {
        frame_.state = MusicDetectState::kIdleSilence;
        frame_.external_music_active = false;
        frame_.seq++;
    }
}

void MusicAnalyzer::SetExternalSelfAudio(bool active) {
    external_self_audio_ = active;
    if (active) {
        self_audio_hold_s_ = 0.60f;
    }
}

void MusicAnalyzer::SetServoActivity(float activity_01) {
    servo_activity_ = ClampF(activity_01, 0.0f, 1.0f);
}

void MusicAnalyzer::SetManualTestBeat(bool enabled, float bpm, MusicVibe vibe, float energy) {
    manual_test_enabled_ = enabled;
    manual_test_bpm_ = ClampF(bpm, 60.0f, 180.0f);
    manual_test_vibe_ = (vibe == MusicVibe::kNone) ? MusicVibe::kPopGroove : vibe;
    manual_test_energy_ = ClampF(energy, 0.1f, 1.0f);
    if (!enabled) {
        Reset();
    } else {
        manual_beat_phase_ = 0.0f;
        manual_beat_counter_ = 0U;
        frame_.bpm = manual_test_bpm_;
        frame_.vibe = manual_test_vibe_;
        frame_.meter = (vibe == MusicVibe::kWaltz) ? TimeSignature::k3_4
                     : ((vibe == MusicVibe::kSwingShuffle) ? TimeSignature::k6_8 : TimeSignature::k4_4);
        frame_.beats_per_bar = (frame_.meter == TimeSignature::k3_4) ? 3U : ((frame_.meter == TimeSignature::k6_8) ? 2U : 4U);
        frame_.meter_conf = 0.90f;
        frame_.genre_conf = 0.90f;
        frame_.beat_conf = 0.95f;
        frame_.music_score = 0.95f;
        frame_.state = suspended_ ? MusicDetectState::kSuspended : MusicDetectState::kMusicActive;
        frame_.external_music_active = !suspended_;
        frame_.seq++;
    }
}

void MusicAnalyzer::StepManualTestBeat(uint32_t dt_ms) {
    if (!manual_test_enabled_) {
        return;
    }
    const float dt_s = ClampF(static_cast<float>(dt_ms) * 0.001f, 0.001f, 0.050f);
    if (suspended_ || cfg_.enabled == 0U) {
        frame_.state = MusicDetectState::kSuspended;
        frame_.external_music_active = false;
        frame_.beat_hit = false;
        frame_.is_downbeat = false;
        frame_.bass_pulse *= 0.85f;
        frame_.seq++;
        return;
    }

    const float old_phase = manual_beat_phase_;
    manual_beat_phase_ = Frac01(manual_beat_phase_ + (manual_test_bpm_ / 60.0f) * dt_s);
    const bool hit = (manual_beat_phase_ < old_phase);
    if (hit) {
        manual_beat_counter_++;
        frame_.bass_pulse = 1.0f;
    } else {
        frame_.bass_pulse = std::max(0.0f, frame_.bass_pulse * std::exp(-dt_s * 9.0f));
    }

    const uint8_t bpb = (manual_test_vibe_ == MusicVibe::kWaltz) ? 3U
                      : ((manual_test_vibe_ == MusicVibe::kSwingShuffle) ? 2U : 4U);
    const float ph = manual_beat_phase_;
    frame_.state = MusicDetectState::kMusicActive;
    frame_.external_music_active = true;
    frame_.vibe = manual_test_vibe_;
    frame_.meter = (bpb == 3U) ? TimeSignature::k3_4 : ((bpb == 2U) ? TimeSignature::k6_8 : TimeSignature::k4_4);
    frame_.subdivision = (manual_test_vibe_ == MusicVibe::kSwingShuffle) ? BeatSubdivision::kSwing : BeatSubdivision::kBinary;
    frame_.meter_conf = 0.90f;
    frame_.genre_conf = 0.90f;
    frame_.beats_per_bar = bpb;
    frame_.bpm = manual_test_bpm_;
    frame_.beat_conf = 0.94f;
    frame_.music_score = 0.92f;
    frame_.beat_phase = ph;
    frame_.lead_phase = Frac01(ph + 0.045f * (manual_test_bpm_ / 60.0f));
    frame_.beat_counter = manual_beat_counter_;
    frame_.bar_beat = static_cast<uint8_t>(manual_beat_counter_ % bpb);
    frame_.bar_phase = (static_cast<float>(frame_.bar_beat) + ph) / static_cast<float>(bpb);
    frame_.beat_hit = hit;
    frame_.is_downbeat = (hit && frame_.bar_beat == 0U);
    frame_.energy = manual_test_energy_;

    const float kick = frame_.bass_pulse;
    const float snare = ((frame_.bar_beat & 1U) == 1U)
                            ? std::exp(-ph * 8.0f)
                            : std::exp(-Frac01(ph + 0.5f) * 10.0f) * 0.35f;
    const float hat = std::exp(-Frac01(ph * 2.0f) * 10.0f);
    frame_.bands[0] = ClampF(0.20f + 0.78f * kick * manual_test_energy_, 0.0f, 1.0f);
    frame_.bands[1] = ClampF(0.22f + 0.65f * kick * manual_test_energy_, 0.0f, 1.0f);
    frame_.bands[2] = ClampF((0.35f + 0.30f * std::sin(ph * 6.2831853f)) * manual_test_energy_, 0.0f, 1.0f);
    frame_.bands[3] = ClampF((0.20f + 0.68f * snare) * manual_test_energy_, 0.0f, 1.0f);
    frame_.bands[4] = ClampF((0.15f + 0.62f * hat) * manual_test_energy_, 0.0f, 1.0f);
    frame_.seq++;
}

bool MusicAnalyzer::PushPcm(const int16_t* pcm, size_t total_samples, uint8_t channels) {
    if (manual_test_enabled_ || pcm == nullptr || total_samples == 0U || channels == 0U) {
        return false;
    }
    if (cfg_.enabled == 0U) {
        return false;
    }

    const size_t frames_in = total_samples / channels;
    if (frames_in == 0U) {
        return false;
    }

    // Track echo-reference RMS on channel 1 (MIC3 playback reference on ES7210)
    if (channels >= 2U) {
        float ref_sq = 0.0f;
        size_t ref_cnt = 0U;
        for (size_t i = 0; i < frames_in; i += 2U) {
            const float s = static_cast<float>(pcm[i * channels + 1U]) / 32768.0f;
            ref_sq += s * s;
            ref_cnt++;
        }
        last_ref_rms_ = (ref_cnt > 0U) ? std::sqrt(ref_sq / static_cast<float>(ref_cnt)) : 0.0f;
        if (last_ref_rms_ > 0.015f) {
            self_audio_hold_s_ = 0.60f;
        }
    } else {
        last_ref_rms_ = 0.0f;
    }

    if (suspended_) {
        return false;
    }

    bool produced_frame = false;
    const float inv32768 = 1.0f / 32768.0f;

    for (size_t i = 0; i < frames_in; ++i) {
        const float x = static_cast<float>(pcm[i * channels]) * inv32768;

        // 4-tap anti-alias FIR before 2:1 decimation (24 kHz -> 12 kHz)
        aa_hist_[3] = aa_hist_[2];
        aa_hist_[2] = aa_hist_[1];
        aa_hist_[1] = aa_hist_[0];
        aa_hist_[0] = x;

        decim_phase_++;
        if (decim_phase_ < decim_factor_) {
            continue;
        }
        decim_phase_ = 0U;

        const float y = (decim_factor_ >= 2U)
                            ? (0.15f * aa_hist_[3] + 0.35f * aa_hist_[2] + 0.35f * aa_hist_[1] + 0.15f * aa_hist_[0])
                            : x;

        if (hop_accum_ < kHopSamples12k) {
            frame_buf_[kHopSamples12k + hop_accum_] = y;
            hop_accum_++;
        }

        if (hop_accum_ >= kHopSamples12k) {
            ProcessFftFrame();
            for (size_t k = 0; k < kHopSamples12k; ++k) {
                frame_buf_[k] = frame_buf_[k + kHopSamples12k];
            }
            hop_accum_ = 0U;
            produced_frame = true;
        }
    }

    return produced_frame;
}

void MusicAnalyzer::ProcessFftFrame() {
    constexpr float kHopDtS = static_cast<float>(kHopSamples12k) / 12000.0f; // 0.010667 s

    if (self_audio_hold_s_ > 0.0f) {
        self_audio_hold_s_ = std::max(0.0f, self_audio_hold_s_ - kHopDtS);
    }

    // Raw time-domain RMS (hardware FP32)
    float sq_sum = 0.0f;
    for (size_t i = 0; i < kFftSize; ++i) {
        const float s = frame_buf_[i];
        sq_sum += s * s;
    }
    const float raw_rms = std::sqrt(sq_sum / static_cast<float>(kFftSize));
    last_mic_rms_ = raw_rms;

    // Freeze classifier/ODF when Deskbot's own speaker audio is active
    if (external_self_audio_ || self_audio_hold_s_ > 0.0f) {
        frame_.beat_hit = false;
        frame_.is_downbeat = false;
        frame_.bass_pulse *= 0.88f;
        for (size_t b = 0U; b < 5U; ++b) {
            frame_.bands[b] *= 0.90f;
        }
        if (frame_.state == MusicDetectState::kCandidate) {
            candidate_timer_s_ = 0.0f;
            frame_.state = MusicDetectState::kIdleSilence;
        }
        frame_.seq++;
        return;
    }

    // Fast downward tracking & gentle idle drift; upward step runs via 0.75s minimum-statistics subwindows after ODF check.
    if (raw_rms < noise_floor_rms_) {
        noise_floor_rms_ += (raw_rms - noise_floor_rms_) * 0.04f;
    } else if (frame_.state == MusicDetectState::kIdleSilence && raw_rms < noise_floor_rms_ * 1.6f) {
        noise_floor_rms_ += (raw_rms - noise_floor_rms_) * 0.0015f;
    }
    noise_floor_rms_ = ClampF(noise_floor_rms_, 0.00025f, 0.025f);

    // Bounded Input Digital AGC: floor tied to noise_floor_rms_ prevents empty room hum from being over-amplified
    const float agc_alpha = (raw_rms > agc_rms_ema_) ? 0.025f : 0.006f;
    agc_rms_ema_ += (raw_rms - agc_rms_ema_) * agc_alpha;
    const float agc_denom = std::max(agc_rms_ema_, std::max(noise_floor_rms_ * 2.1f, 0.0011f));
    agc_gain_ = ClampF(0.18f / agc_denom, 1.0f, 150.0f);
    const float norm_rms = raw_rms * agc_gain_;

    ComputeHannFft256Mag(frame_buf_, fft_mag_, fft_re_, fft_im_);
    for (size_t k = 0U; k < kFftBins; ++k) {
        fft_mag_[k] *= agc_gain_;
    }

    const float servo_floor_agc = servo_activity_ * 0.0025f * std::min(agc_gain_, 40.0f);
    const OnsetFrame onset = onset_.Process(fft_mag_, servo_floor_agc, agc_gain_);
    if (!onset.primed) {
        return;
    }

    if (raw_rms < cur_subwin_min_) {
        cur_subwin_min_ = raw_rms;
    }
    if (onset.odf_fused > subwin_odf_max_) {
        subwin_odf_max_ = onset.odf_fused;
    }
    subwin_odf_sum_ += onset.odf_fused;
    subwin_odf_frames_++;
    subwin_timer_s_ += kHopDtS;

    if (subwin_timer_s_ >= 0.75f && subwin_odf_frames_ > 0U) {
        subwin_min_[subwin_idx_] = cur_subwin_min_;
        subwin_idx_ = static_cast<uint8_t>((subwin_idx_ + 1U) & 3U);
        if (subwin_filled_ < 4U) {
            subwin_filled_++;
        }
        const float odf_max = subwin_odf_max_;
        const float odf_mean = subwin_odf_sum_ / static_cast<float>(subwin_odf_frames_);
        cur_subwin_min_ = 1.0f;
        subwin_odf_max_ = 0.0f;
        subwin_odf_sum_ = 0.0f;
        subwin_odf_frames_ = 0U;
        subwin_timer_s_ = 0.0f;

        const bool no_beat_spikes = (odf_max < 0.18f) || (odf_max < odf_mean * 3.0f);
        const bool allow_early = (subwin_filled_ >= 2U) && no_beat_spikes &&
                                 (tempo_.GetPeriodicity() < 0.32f) &&
                                 (frame_.state == MusicDetectState::kIdleSilence ||
                                  frame_.state == MusicDetectState::kCandidate);
        const bool allow_idle_3s = (subwin_filled_ >= 4U) &&
                                   (tempo_.GetPeriodicity() < 0.25f) &&
                                   (frame_.state == MusicDetectState::kIdleSilence);
        if (allow_early || allow_idle_3s) {
            float floor_min = subwin_min_[0];
            for (uint8_t i = 1U; i < subwin_filled_; ++i) {
                if (subwin_min_[i] < floor_min) floor_min = subwin_min_[i];
            }
            if (floor_min > noise_floor_rms_ && floor_min < 0.025f) {
                noise_floor_rms_ = ClampF(noise_floor_rms_ + (floor_min - noise_floor_rms_) * 0.50f,
                                          0.00025f, 0.025f);
            }
        }
    }

    for (size_t b = 0U; b < 5U; ++b) {
        frame_.bands[b] = onset.norm_bands[b];
    }
    frame_.energy = onset.energy;

    // Active drop-out check: when music stops and only room/servo hum remains, do NOT feed tempo tracker
    const bool above_room_floor = (raw_rms > std::max(noise_floor_rms_ * 1.45f, 0.00070f)) &&
                                  (!frame_.external_music_active ||
                                   raw_rms > active_music_rms_ema_ * 0.28f ||
                                   onset.snr_spectral > 1.8f);

    // Smooth pure sub-bass EMA keeps kickless acoustic strums on mid-band PLL
    const float pll_drive = (raw_bass_ema_ >= 0.14f)
                              ? onset.odf_kick_raw
                              : (0.45f * onset.odf_low + 0.55f * onset.odf_mid);

    // Use 0.5s smoothed raw_env_ema_ and freeze MeterAnalyzer during fade-out / holdover
    const bool track_active = (raw_env_ema_ > std::max(noise_floor_rms_ * 1.38f, 0.00065f)) &&
                              (frame_.state != MusicDetectState::kHoldover) &&
                              (!frame_.external_music_active || quiet_drop_s_ < 0.35f);

    const TempoOutput t_out = tempo_.Step(onset.odf_fused,
                                          pll_drive,
                                          above_room_floor,
                                          frame_.external_music_active,
                                          meter_.GetTempoSubdivisionHint(),
                                          kHopDtS);

    if (t_out.bpm > 55.0f && t_out.periodicity > 0.25f &&
        (prev_meter_bpm_ < 1.0f || std::fabs(t_out.bpm - prev_meter_bpm_) > 0.15f * prev_meter_bpm_)) {
        meter_.Reset();
        prev_meter_bpm_ = t_out.bpm;
    }

    const MeterOutput m_out = meter_.Step(onset,
                                          t_out.beat_phase,
                                          t_out.beat_hit,
                                          (t_out.bpm > 0.0f) ? t_out.bpm : 115.0f,
                                          track_active && (above_room_floor || !frame_.external_music_active));

    frame_.bpm = t_out.bpm;
    frame_.beat_conf = t_out.periodicity;
    frame_.beat_phase = t_out.beat_phase;
    frame_.lead_phase = t_out.lead_phase;
    frame_.beat_hit = t_out.beat_hit;
    frame_.beat_counter = t_out.beat_counter;

    frame_.meter = m_out.meter;
    frame_.meter_conf = m_out.meter_conf;
    frame_.beats_per_bar = m_out.beats_per_bar;
    frame_.bar_beat = m_out.bar_beat;
    frame_.bar_phase = m_out.bar_phase;
    frame_.is_downbeat = m_out.is_downbeat;
    frame_.subdivision = m_out.subdivision;
    frame_.swing_ratio = m_out.swing_ratio;
    frame_.four_on_floor = m_out.four_on_floor;
    frame_.backbeat = m_out.backbeat;

    frame_.bass_pulse = ClampF(std::max(onset.bass_transient, t_out.beat_hit ? 0.85f : 0.0f), 0.0f, 1.0f);

    UpdateClassifier(onset, norm_rms, raw_rms, kHopDtS);
    frame_.seq++;
}

void MusicAnalyzer::UpdateClassifier(const OnsetFrame& onset, float norm_rms, float raw_rms, float dt_s) {
    raw_env_ema_ += (raw_rms - raw_env_ema_) * 0.018f;

    // Track active music envelope using 0.5s smoothed raw_env_ema_ so brief gaps between notes don't drop out
    const bool looks_quiet_drop =
        frame_.external_music_active &&
        (raw_env_ema_ < std::max(noise_floor_rms_ * 1.48f, active_music_rms_ema_ * 0.35f));

    if (frame_.state == MusicDetectState::kMusicActive && !looks_quiet_drop) {
        if (active_music_rms_ema_ <= 1e-6f) {
            active_music_rms_ema_ = raw_env_ema_;
        } else {
            active_music_rms_ema_ += (raw_env_ema_ - active_music_rms_ema_) * 0.02f;
        }
    }

    if (looks_quiet_drop) {
        quiet_drop_s_ += dt_s;
        if (quiet_drop_s_ >= 0.8f) {
            tempo_.DecayOnSilence(dt_s);
        }
    } else {
        quiet_drop_s_ = std::max(0.0f, quiet_drop_s_ - dt_s * 2.0f);
    }

    // 1. Tonality: music has harmonic peaks -> lower flatness than fan/white noise (gated by spectral SNR above room floor)
    const float spec_snr_gate = ClampF((onset.snr_spectral - 0.08f) / 0.28f, 0.0f, 1.0f);
    const float tonality = ClampF((1.0f - onset.flatness - 0.10f) / 0.55f, 0.0f, 1.0f) * spec_snr_gate;
    feat_tonality_ema_ += (tonality - feat_tonality_ema_) * 0.020f;

    // 2. Continuity & level-invariant 4 Hz speech modulation penalty
    env_total_ema_ += (norm_rms - env_total_ema_) * 0.008f;
    mod_lp_ += (norm_rms - mod_lp_) * 0.35f;
    mod_hp_ += (norm_rms - mod_hp_) * 0.08f;
    const float syllabic_band = std::fabs(mod_lp_ - mod_hp_);
    mod_energy_ema_ += (syllabic_band - mod_energy_ema_) * 0.02f;

    const float is_active = (raw_rms > std::max(noise_floor_rms_ * 1.35f, 0.00055f) &&
                             norm_rms > 0.030f) ? 1.0f : 0.0f;
    feat_continuity_ema_ += (is_active - feat_continuity_ema_) * 0.015f;

    const float mod_ratio = ClampF(mod_energy_ema_ / std::max(env_total_ema_, 1e-4f), 0.0f, 2.0f);
    const float per_boost = tempo_.GetPeriodicity();
    const float snr_rms = raw_env_ema_ / std::max(noise_floor_rms_, 0.00025f);
    const float mod_thresh = (per_boost > 0.35f && raw_bass_ema_ > 0.14f) ? 0.28f : 0.18f;
    float speech_mod_penalty = ClampF((mod_ratio - mod_thresh) / 0.26f, 0.0f, 1.0f);
    if (per_boost > 0.45f && raw_bass_ema_ > 0.14f) {
        speech_mod_penalty *= ClampF((0.68f - per_boost) / 0.25f, 0.15f, 1.0f);
    }
    if (frame_.state == MusicDetectState::kMusicActive && snr_rms > 3.0f && per_boost > 0.25f) {
        // Protect real high-SNR songs on phone speakers during mid-song vocal phrases or funky stabs
        speech_mod_penalty *= 0.45f;
    }
    const float continuity_score = ClampF(feat_continuity_ema_ * (1.0f - 0.65f * speech_mod_penalty), 0.0f, 1.0f);
    last_speech_pen_ = speech_mod_penalty;
    last_continuity_score_ = continuity_score;

    // 3. Bass presence (raw sub-bass EMA for genre/PLL; periodic floor kept only for music/speech gate)
    const float raw_bass_norm = ClampF(onset.bass_ratio * 2.5f, 0.0f, 1.0f);
    raw_bass_ema_ += (raw_bass_norm - raw_bass_ema_) * 0.025f;
    const float bass_feat = ClampF(std::max(onset.bass_ratio * 2.8f,
                                            (per_boost > 0.42f && feat_tonality_ema_ > 0.60f &&
                                             last_speech_pen_ < 0.25f)
                                                ? 0.28f
                                                : 0.0f),
                                   0.0f, 1.0f);
    feat_bass_ema_ += (bass_feat - feat_bass_ema_) * 0.020f;

    // 4. Onset density from energy flux (higher threshold & spectral SNR gate ignore stationary noise jitter)
    const float onset_hit = (onset.odf_fused > 0.045f && onset.snr_spectral > 0.14f) ? 1.0f : 0.0f;
    feat_onset_ema_ += (onset_hit - feat_onset_ema_) * 0.025f;
    const float onset_score = ClampF(feat_onset_ema_ * 3.5f, 0.0f, 1.0f);
    last_onset_score_ = onset_score;

    // 5. Fused Music Score [0..1]
    const float raw_score =
        0.40f * ClampF((per_boost - 0.10f) * 1.35f, 0.0f, 1.0f) +
        0.16f * continuity_score +
        0.18f * feat_tonality_ema_ +
        0.16f * feat_bass_ema_ +
        0.10f * onset_score -
        0.18f * speech_mod_penalty;

    // Dual Gate: (a) absolute -67..-57 dBFS MEMS gate, (b) relative SNR over room noise floor
    const float abs_gate = ClampF((raw_env_ema_ - 0.00045f) / 0.00095f, 0.0f, 1.0f);
    const float snr_gate = ClampF((snr_rms - 1.55f) / 0.95f, 0.0f, 1.0f);
    const float drop_atten = (quiet_drop_s_ >= 0.8f)
                                 ? ClampF(1.0f - (quiet_drop_s_ - 0.8f) * 1.4f, 0.0f, 1.0f)
                                 : 1.0f;

    const float music_score = ClampF(raw_score * abs_gate * snr_gate * drop_atten, 0.0f, 1.0f);
    frame_.music_score = music_score;

    centroid_ema_ += (onset.centroid_hz - centroid_ema_) * 0.020f;
    hi_mid_ema_ += (onset.hi_mid_ratio - hi_mid_ema_) * 0.025f;
    flatness_ema_ += (onset.flatness - flatness_ema_) * 0.020f;

    const float sens_norm = static_cast<float>(cfg_.sensitivity_pct) / 100.0f;
    const float enter_th = ClampF(0.76f - sens_norm * 0.23f, 0.48f, 0.80f);
    const float exit_th = ClampF(enter_th - 0.20f, 0.26f, 0.56f);

    if (cfg_.auto_detect == 0U || cfg_.enabled == 0U) {
        candidate_timer_s_ = 0.0f;
        holdover_timer_s_ = 0.0f;
        quiet_drop_s_ = 0.0f;
        active_music_rms_ema_ = 0.0f;
        frame_.state = MusicDetectState::kIdleSilence;
        frame_.external_music_active = false;
        frame_.bpm = 0.0f;
        frame_.meter = TimeSignature::kUnknown;
        frame_.vibe = MusicVibe::kNone;
        return;
    }

    switch (frame_.state) {
        case MusicDetectState::kIdleSilence:
            if (music_score >= enter_th && per_boost >= 0.30f) {
                frame_.state = MusicDetectState::kCandidate;
                candidate_timer_s_ = dt_s;
                cand_bpm_anchor_ = frame_.bpm;
            } else if (raw_env_ema_ <= std::max(noise_floor_rms_ * 1.42f, 0.00068f)) {
                tempo_.DecayOnSilence(dt_s);
                if (tempo_.GetPeriodicity() < 0.12f) {
                    frame_.bpm = 0.0f;
                    frame_.beat_conf = 0.0f;
                    frame_.meter = TimeSignature::kUnknown;
                    frame_.meter_conf = 0.0f;
                    frame_.subdivision = BeatSubdivision::kUnknown;
                }
            }
            break;

        case MusicDetectState::kCandidate: {
            if (cand_bpm_anchor_ < 55.0f && frame_.bpm >= 55.0f) {
                cand_bpm_anchor_ = frame_.bpm;
            }
            const bool bpm_stable =
                (frame_.bpm >= 55.0f && cand_bpm_anchor_ >= 55.0f &&
                 (std::fabs(frame_.bpm - cand_bpm_anchor_) <= 0.14f * cand_bpm_anchor_ ||
                  std::fabs(frame_.bpm - 0.5f * cand_bpm_anchor_) <= 0.08f * frame_.bpm ||
                  std::fabs(frame_.bpm - 2.0f * cand_bpm_anchor_) <= 0.14f * cand_bpm_anchor_));
            if (music_score >= enter_th - 0.05f && per_boost >= 0.30f && bpm_stable) {
                candidate_timer_s_ += dt_s;
                if (candidate_timer_s_ >= 2.4f) {
                    frame_.state = MusicDetectState::kMusicActive;
                    candidate_timer_s_ = 0.0f;
                    cand_bpm_anchor_ = 0.0f;
                    holdover_timer_s_ = 0.0f;
                    quiet_drop_s_ = 0.0f;
                    active_music_rms_ema_ = raw_env_ema_;
                }
            } else if (music_score >= enter_th - 0.05f && per_boost >= 0.30f && !bpm_stable && frame_.bpm >= 55.0f) {
                candidate_timer_s_ = std::max(0.0f, candidate_timer_s_ - dt_s * 2.5f);
                if (candidate_timer_s_ <= 0.01f) {
                    cand_bpm_anchor_ = frame_.bpm;
                    candidate_timer_s_ = dt_s;
                }
            } else {
                candidate_timer_s_ = std::max(0.0f, candidate_timer_s_ - dt_s * 1.5f);
                if (candidate_timer_s_ <= 0.01f && music_score < exit_th + 0.05f) {
                    candidate_timer_s_ = 0.0f;
                    cand_bpm_anchor_ = 0.0f;
                    prev_meter_bpm_ = 0.0f;
                    tempo_.Reset();
                    meter_.Reset();
                    genre_.Reset();
                    frame_.state = MusicDetectState::kIdleSilence;
                    frame_.bpm = 0.0f;
                    frame_.beat_conf = 0.0f;
                    frame_.meter = TimeSignature::kUnknown;
                    frame_.meter_conf = 0.0f;
                    frame_.subdivision = BeatSubdivision::kUnknown;
                    frame_.genre_conf = 0.0f;
                    frame_.vibe = MusicVibe::kNone;
                }
            }
            break;
        }

        case MusicDetectState::kMusicActive:
            if (music_score < exit_th || quiet_drop_s_ >= 1.2f) {
                frame_.state = MusicDetectState::kHoldover;
                holdover_timer_s_ = 0.0f;
            }
            break;

        case MusicDetectState::kHoldover:
            if (music_score >= enter_th - 0.06f && quiet_drop_s_ < 0.8f) {
                frame_.state = MusicDetectState::kMusicActive;
                holdover_timer_s_ = 0.0f;
            } else {
                holdover_timer_s_ += dt_s;
                tempo_.DecayOnSilence(dt_s);
                if (holdover_timer_s_ >= 3.5f) {
                    // Music stopped: exit cleanly and reset tempo/meter/genre so BPM never freezes!
                    holdover_timer_s_ = 0.0f;
                    quiet_drop_s_ = 0.0f;
                    active_music_rms_ema_ = 0.0f;
                    tempo_.Reset();
                    meter_.Reset();
                    genre_.Reset();
                    frame_.state = MusicDetectState::kIdleSilence;
                    frame_.bpm = 0.0f;
                    frame_.beat_conf = 0.0f;
                    frame_.meter = TimeSignature::kUnknown;
                    frame_.meter_conf = 0.0f;
                    frame_.subdivision = BeatSubdivision::kUnknown;
                    frame_.genre_conf = 0.0f;
                    frame_.vibe = MusicVibe::kNone;
                }
            }
            break;

        case MusicDetectState::kSuspended:
            break;
    }

    frame_.external_music_active =
        (frame_.state == MusicDetectState::kMusicActive || frame_.state == MusicDetectState::kHoldover);

    GenreInput g_in{};
    g_in.bpm = (frame_.bpm > 0.0f) ? frame_.bpm : 115.0f;
    g_in.meter = frame_.meter;
    g_in.meter_conf = frame_.meter_conf;
    g_in.subdivision = frame_.subdivision;
    g_in.swing_ratio = frame_.swing_ratio;
    g_in.four_on_floor = frame_.four_on_floor;
    g_in.backbeat = frame_.backbeat;
    g_in.bass = raw_bass_ema_;
    g_in.centroid_hz = centroid_ema_;
    g_in.hi_mid = hi_mid_ema_;
    g_in.flatness = flatness_ema_;
    g_in.energy = frame_.energy;
    g_in.onset = onset_score;

    if (frame_.state != MusicDetectState::kHoldover) {
        const GenreOutput g_out = genre_.Update(g_in, frame_.external_music_active, dt_s);
        frame_.vibe = g_out.vibe;
        frame_.genre_conf = g_out.conf;
    }
}

MusicDebugMetrics MusicAnalyzer::GetDebugMetrics() const {
    MusicDebugMetrics dbg{};
    dbg.raw_rms = last_mic_rms_;
    dbg.noise_floor_rms = noise_floor_rms_;
    dbg.agc_gain = agc_gain_;
    dbg.periodicity = tempo_.GetPeriodicity();
    dbg.continuity = last_continuity_score_;
    dbg.tonality = feat_tonality_ema_;
    dbg.bass = feat_bass_ema_;
    dbg.onset = last_onset_score_;
    dbg.speech_pen = last_speech_pen_;
    dbg.psram_backed = tempo_.IsPsramBacked();
    return dbg;
}

} // namespace deskbot
