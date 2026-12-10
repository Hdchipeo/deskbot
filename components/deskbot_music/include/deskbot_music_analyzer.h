#pragma once

#include "deskbot_genre_classifier.h"
#include "deskbot_meter_analyzer.h"
#include "deskbot_music_types.h"
#include "deskbot_onset.h"
#include "deskbot_tempo_tracker.h"

#include <cstddef>
#include <cstdint>

namespace deskbot {

struct MusicDebugMetrics {
    float raw_rms = 0.0f;
    float noise_floor_rms = 0.0006f;
    float agc_gain = 1.0f;
    float periodicity = 0.0f;
    float continuity = 0.0f;
    float tonality = 0.0f;
    float bass = 0.0f;
    float onset = 0.0f;
    float speech_pen = 0.0f;
    bool  psram_backed = false;
};

// Computes 256-point Hann-windowed real FFT magnitude spectrum (bins 0..127) using caller scratch.
void ComputeHannFft256Mag(const float time_samples[256],
                          float out_mag[128],
                          float work_re[256],
                          float work_im[256]);
void ComputeHannFft256Mag(const float time_samples[256], float out_mag[128]);

// Portable C++17 Zero-Hot-Path-Allocation Real-Time Music Detector, Tempo/Meter/Genre Engine.
// Input: 24 kHz (or configured) mono or 2-ch interleaved [mic, echo_ref] int16 PCM.
class MusicAnalyzer {
public:
    static constexpr size_t kFftSize = 256U;
    static constexpr size_t kFftBins = kFftSize / 2U;
    static constexpr size_t kHopSamples12k = 128U; // 10.67 ms @ 12 kHz -> 93.75 Hz frame rate

    MusicAnalyzer() = default;

    void Init(uint32_t input_sample_rate_hz = 24000U,
              const MusicConfigNvs& cfg = MakeDefaultMusicConfig());
    void Reset();

    void SetConfig(const MusicConfigNvs& cfg);
    const MusicConfigNvs& GetConfig() const { return cfg_; }

    // Suspend immediately during Listening, Speaking, Thinking, Sleepy, Touch, etc.
    void SetSuspended(bool suspended);
    bool IsSuspended() const { return suspended_; }

    // Set true while Xiaozhi TTS or Deskbot EMO SFX is playing on the speaker.
    void SetExternalSelfAudio(bool active);

    // Normalized servo angular speed [0..1] for adaptive mid-band gear-noise floor compensation.
    void SetServoActivity(float activity_01);

    // Optional deterministic test-beat generator override (useful in Simulator Tab 2).
    void SetManualTestBeat(bool enabled, float bpm, MusicVibe vibe, float energy = 0.78f);
    void StepManualTestBeat(uint32_t dt_ms);

    // Push interleaved int16 PCM (ch0=mic, ch1=ref if channels==2). Zero hot-path heap allocs.
    // Returns true whenever at least one new FFT frame (~10.67 ms) was processed.
    bool PushPcm(const int16_t* pcm, size_t total_samples, uint8_t channels);

    const MusicFrame& GetFrame() const { return frame_; }
    MusicDebugMetrics GetDebugMetrics() const;
    float GetLatestMicRms() const { return last_mic_rms_; }
    float GetLatestRefRms() const { return last_ref_rms_; }

private:
    void ProcessFftFrame();
    void UpdateClassifier(const OnsetFrame& onset, float norm_rms, float raw_rms, float dt_s);

    MusicConfigNvs cfg_ = MakeDefaultMusicConfig();
    uint32_t input_rate_hz_ = 24000U;
    uint32_t decim_factor_ = 2U;

    // Modular DSP pipeline
    OnsetExtractor  onset_{};
    TempoTracker    tempo_{};
    MeterAnalyzer   meter_{};
    GenreClassifier genre_{};

    // Anti-alias decimation state (24 kHz -> 12 kHz)
    float aa_hist_[4]{};
    uint32_t decim_phase_ = 0U;

    // Sliding 256-sample 12 kHz frame buffer
    float frame_buf_[kFftSize]{};
    size_t hop_accum_ = 0U;

    // Gating & compensation inputs
    bool  suspended_ = false;
    bool  external_self_audio_ = false;
    float self_audio_hold_s_ = 0.0f;
    float servo_activity_ = 0.0f;
    float last_mic_rms_ = 0.0f;
    float last_ref_rms_ = 0.0f;

    // Input Digital AGC & adaptive room noise floor (prevents music-off stuck state)
    float agc_rms_ema_ = 0.01f;
    float agc_gain_ = 1.0f;
    float raw_env_ema_ = 1e-4f;
    float noise_floor_rms_ = 0.00055f;
    float subwin_min_[4]{1.0f, 1.0f, 1.0f, 1.0f};
    float cur_subwin_min_ = 1.0f;
    float subwin_timer_s_ = 0.0f;
    uint8_t subwin_idx_ = 0U;
    uint8_t subwin_filled_ = 0U;
    float   subwin_odf_max_ = 0.0f;
    float   subwin_odf_sum_ = 0.0f;
    uint16_t subwin_odf_frames_ = 0U;
    float active_music_rms_ema_ = 0.0f;
    float quiet_drop_s_ = 0.0f;
    float last_speech_pen_ = 0.0f;
    float last_continuity_score_ = 0.0f;
    float last_onset_score_ = 0.0f;

    // Classifier sliding window accumulators
    float feat_tonality_ema_ = 0.0f;
    float feat_continuity_ema_ = 0.0f;
    float feat_bass_ema_ = 0.0f;
    float raw_bass_ema_ = 0.0f;
    float feat_onset_ema_ = 0.0f;
    float mod_lp_ = 0.0f;
    float mod_hp_ = 0.0f;
    float mod_energy_ema_ = 0.0f;
    float env_total_ema_ = 1e-4f;
    float centroid_ema_ = 600.0f;
    float hi_mid_ema_ = 0.0f;
    float flatness_ema_ = 0.3f;

    // State machine timers
    float candidate_timer_s_ = 0.0f;
    float holdover_timer_s_ = 0.0f;
    float prev_meter_bpm_ = 0.0f;
    float cand_bpm_anchor_ = 0.0f;

    // Optional manual test beat override
    bool      manual_test_enabled_ = false;
    float     manual_test_bpm_ = 120.0f;
    MusicVibe manual_test_vibe_ = MusicVibe::kPopGroove;
    float     manual_test_energy_ = 0.78f;
    float     manual_beat_phase_ = 0.0f;
    uint16_t  manual_beat_counter_ = 0U;

    // Pre-allocated FFT scratch buffers (keeps FreeRTOS task stack < 1 KB)
    float fft_re_[kFftSize]{};
    float fft_im_[kFftSize]{};
    float fft_mag_[kFftBins]{};

    MusicFrame frame_{};
};

} // namespace deskbot
