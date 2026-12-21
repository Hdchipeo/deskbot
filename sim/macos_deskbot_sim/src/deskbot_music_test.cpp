#include "deskbot_dance_engine.h"
#include "deskbot_motion.h"
#include "deskbot_music_analyzer.h"
#include "deskbot_music_types.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace {

constexpr float kTwoPi = 6.28318530718f;
constexpr uint32_t kRate = 24000U;

class NullServoHal : public deskbot::IServoHal {
public:
    uint16_t pulse[2]{1500, 1500};
    bool attached[2]{false, false};
    uint32_t detach_count = 0U;

    void SetPulseUs(deskbot::ServoAxis axis, uint16_t pulse_us) override {
        const size_t i = static_cast<size_t>(axis);
        if (i < 2U) {
            pulse[i] = pulse_us;
            attached[i] = true;
        }
    }
    void Detach(deskbot::ServoAxis axis) override {
        const size_t i = static_cast<size_t>(axis);
        if (i < 2U) {
            attached[i] = false;
            detach_count++;
        }
    }
};

uint32_t LcgRand(uint32_t& state) {
    state = state * 1664525U + 1013904223U;
    return state;
}

// Synthesizes realistic electronic/pop music with kick drum, bassline, chords, and hi-hats.
std::vector<int16_t> SynthMusicTrack(float bpm, float seconds, float gain = 0.65f) {
    const size_t total = static_cast<size_t>(seconds * static_cast<float>(kRate));
    std::vector<int16_t> pcm(total, 0);
    const float beat_period_s = 60.0f / bpm;
    uint32_t rng = 0x12345678U;

    for (size_t i = 0; i < total; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(kRate);
        const float beat_f = t / beat_period_s;
        const float beat_ph = beat_f - std::floor(beat_f);
        const float t_beat = beat_ph * beat_period_s;
        const int beat_idx = static_cast<int>(std::floor(beat_f));

        // Kick drum: pitch drop 135 Hz -> 48 Hz with exponential decay
        const float kick_env = std::exp(-t_beat * 14.0f);
        const float kick_freq = 48.0f + 87.0f * std::exp(-t_beat * 32.0f);
        const float kick = std::sin(kTwoPi * kick_freq * t_beat) * kick_env * 0.60f;

        // Snare on beats 1 and 3
        float snare = 0.0f;
        if ((beat_idx & 1) == 1) {
            const float sn_env = std::exp(-t_beat * 18.0f);
            const float n = (static_cast<float>(LcgRand(rng) & 0xFFFFU) / 32767.5f) - 1.0f;
            snare = (0.5f * std::sin(kTwoPi * 195.0f * t_beat) + 0.5f * n) * sn_env * 0.30f;
        }

        // Eighth-note hi-hat
        const float hat_t = std::fmod(t, beat_period_s * 0.5f);
        const float hat_env = std::exp(-hat_t * 45.0f);
        const float wn = (static_cast<float>(LcgRand(rng) & 0xFFFFU) / 32767.5f) - 1.0f;
        const float hat = wn * hat_env * 0.14f;

        // Warm continuous chord progression (keeps spectral continuity & harmonic tonality)
        const float root = ((beat_idx / 4) % 2 == 0) ? 110.0f : 130.81f;
        const float chord = (0.35f * std::sin(kTwoPi * root * t) +
                             0.25f * std::sin(kTwoPi * root * 2.0f * t) +
                             0.20f * std::sin(kTwoPi * root * 2.5f * t) +
                             0.15f * std::sin(kTwoPi * root * 3.0f * t)) * 0.42f;

        const float s = std::clamp((kick + snare + hat + chord) * gain, -0.95f, 0.95f);
        pcm[i] = static_cast<int16_t>(s * 32767.0f);
    }
    return pcm;
}

// Synthesizes speech-like 4 Hz syllable-modulated signal (mid-band formants + pauses, zero kick).
std::vector<int16_t> SynthSpeechLike(float seconds) {
    const size_t total = static_cast<size_t>(seconds * static_cast<float>(kRate));
    std::vector<int16_t> pcm(total, 0);
    for (size_t i = 0; i < total; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(kRate);
        // 4.1 Hz syllabic burst with brief word pauses every 1.7s
        const float word_gate = (std::fmod(t, 1.7f) < 1.25f) ? 1.0f : 0.04f;
        const float syl_env = std::pow(std::max(0.0f, std::sin(kTwoPi * 4.1f * t)), 1.5f) * word_gate;
        const float f0 = 165.0f + 35.0f * std::sin(kTwoPi * 1.3f * t);
        const float voice = (0.5f * std::sin(kTwoPi * f0 * t) +
                             0.4f * std::sin(kTwoPi * 3.0f * f0 * t) +
                             0.3f * std::sin(kTwoPi * 5.0f * f0 * t)) * syl_env * 0.48f;
        pcm[i] = static_cast<int16_t>(std::clamp(voice, -0.95f, 0.95f) * 32767.0f);
    }
    return pcm;
}

// Synthesizes steady white/fan noise.
std::vector<int16_t> SynthFanNoise(float seconds) {
    const size_t total = static_cast<size_t>(seconds * static_cast<float>(kRate));
    std::vector<int16_t> pcm(total, 0);
    uint32_t rng = 0xCAFEBABEU;
    float lp = 0.0f;
    for (size_t i = 0; i < total; ++i) {
        const float wn = (static_cast<float>(LcgRand(rng) & 0xFFFFU) / 32767.5f) - 1.0f;
        lp += (wn - lp) * 0.35f;
        pcm[i] = static_cast<int16_t>(std::clamp(lp * 0.35f, -0.95f, 0.95f) * 32767.0f);
    }
    return pcm;
}

// Synthesizes isolated random claps separated by irregular long gaps.
std::vector<int16_t> SynthIsolatedClaps(float seconds) {
    const size_t total = static_cast<size_t>(seconds * static_cast<float>(kRate));
    std::vector<int16_t> pcm(total, 0);
    uint32_t rng = 0x99887766U;
    static constexpr float kClapTimes[] = {0.8f, 2.5f, 4.9f, 7.1f, 10.4f, 12.2f};
    for (size_t i = 0; i < total; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(kRate);
        float env = 0.0f;
        for (float ct : kClapTimes) {
            if (t >= ct && t < ct + 0.08f) {
                env = std::max(env, std::exp(-(t - ct) * 55.0f));
            }
        }
        const float wn = (static_cast<float>(LcgRand(rng) & 0xFFFFU) / 32767.5f) - 1.0f;
        pcm[i] = static_cast<int16_t>(std::clamp(wn * env * 0.7f, -0.95f, 0.95f) * 32767.0f);
    }
    return pcm;
}

bool FeedMonoInChunks(deskbot::MusicAnalyzer& az, const std::vector<int16_t>& mono,
                      float& max_score_out, bool& entered_active_out) {
    constexpr size_t kChunk = 240U; // 10 ms @ 24 kHz
    max_score_out = 0.0f;
    entered_active_out = false;
    for (size_t off = 0; off + kChunk <= mono.size(); off += kChunk) {
        if (az.PushPcm(mono.data() + off, kChunk, 1U)) {
            const auto& f = az.GetFrame();
            max_score_out = std::max(max_score_out, f.music_score);
            if (f.external_music_active) {
                entered_active_out = true;
            }
        }
    }
    return entered_active_out;
}

} // namespace

int main(int argc, char** argv) {
    std::printf("[TEST] Starting Deskbot-2 Phase 1 & 2 DSP/Dance verification...\n");

    // 1. NVS Config CRC32 verification
    {
        auto cfg = deskbot::MakeDefaultMusicConfig();
        if (!deskbot::ValidateMusicConfig(cfg)) {
            std::fprintf(stderr, "[FAIL] Default MusicConfigNvs failed validation\n");
            return 1;
        }
        auto bad = cfg;
        bad.sensitivity_pct ^= 0x01U;
        if (deskbot::ValidateMusicConfig(bad)) {
            std::fprintf(stderr, "[FAIL] Corrupted MusicConfigNvs was not rejected\n");
            return 2;
        }
        std::printf("[PASS] MusicConfigNvs CRC32 validation & corruption rejection\n");
    }

    // 2. BPM Accuracy & PLL Beat Lock across 72, 96, 120, 140, 160 BPM
    static constexpr float kTestBpms[] = {72.0f, 96.0f, 120.0f, 140.0f, 160.0f};
    bool all_bpm_ok = true;
    for (float target_bpm : kTestBpms) {
        deskbot::MusicAnalyzer az;
        az.Init(kRate);
        const auto pcm = SynthMusicTrack(target_bpm, 8.0f);

        float max_score = 0.0f;
        bool active = false;
        std::vector<float> phase_err_ms;
        const float beat_period_s = 60.0f / target_bpm;
        constexpr size_t kChunk = 240U;
        for (size_t off = 0; off + kChunk <= pcm.size(); off += kChunk) {
            if (az.PushPcm(pcm.data() + off, kChunk, 1U)) {
                const auto& f = az.GetFrame();
                max_score = std::max(max_score, f.music_score);
                if (f.external_music_active) {
                    active = true;
                }
                const float t_s = static_cast<float>(off + kChunk) / static_cast<float>(kRate);
                if (t_s >= 4.5f && f.beat_hit) {
                    float true_ph = std::fmod(t_s / beat_period_s, 1.0f);
                    if (true_ph > 0.5f) true_ph -= 1.0f;
                    phase_err_ms.push_back(std::fabs(true_ph) * beat_period_s * 1000.0f);
                }
            }
        }
        const auto& end_frame = az.GetFrame();
        const float bpm_err = std::fabs(end_frame.bpm - target_bpm);

        float mean_phase_err_ms = 999.0f;
        if (!phase_err_ms.empty()) {
            float sum = 0.0f;
            for (float e : phase_err_ms) sum += e;
            mean_phase_err_ms = sum / static_cast<float>(phase_err_ms.size());
        }

        std::printf("  [BPM %.0f] active=%d score=%.2f est_bpm=%.2f (err=%.2f) conf=%.2f pll_err=%.1fms vibe=%s\n",
                    static_cast<double>(target_bpm), active ? 1 : 0,
                    static_cast<double>(max_score), static_cast<double>(end_frame.bpm),
                    static_cast<double>(bpm_err), static_cast<double>(end_frame.beat_conf),
                    static_cast<double>(mean_phase_err_ms), deskbot::MusicVibeToName(end_frame.vibe));

        if (!active || bpm_err > 2.5f || mean_phase_err_ms > 30.0f) {
            all_bpm_ok = false;
        }
    }
    if (!all_bpm_ok) {
        std::fprintf(stderr, "[FAIL] One or more BPM tests failed\n");
        return 3;
    }
    std::printf("[PASS] 5-Tempo BPM (<=2.5 BPM) & Beat PLL (<30ms) verified\n");

    // 3. False-Positive Rejection Tests (Speech, Fan Noise, Claps, EchoRef, Suspended)
    {
        deskbot::MusicAnalyzer az;
        az.Init(kRate);
        float max_s = 0.0f;
        bool act = false;

        if (FeedMonoInChunks(az, SynthSpeechLike(15.0f), max_s, act)) {
            std::fprintf(stderr, "[FAIL] Speech-like signal false-triggered music (score=%.2f)\n",
                         static_cast<double>(max_s));
            return 4;
        }
        std::printf("  [Reject Speech]   max_score=%.2f active=%d\n", static_cast<double>(max_s), act ? 1 : 0);

        az.Reset();
        if (FeedMonoInChunks(az, SynthFanNoise(15.0f), max_s, act)) {
            std::fprintf(stderr, "[FAIL] Fan noise false-triggered music (score=%.2f)\n",
                         static_cast<double>(max_s));
            return 5;
        }
        std::printf("  [Reject FanNoise] max_score=%.2f active=%d\n", static_cast<double>(max_s), act ? 1 : 0);

        az.Reset();
        if (FeedMonoInChunks(az, SynthIsolatedClaps(14.0f), max_s, act)) {
            std::fprintf(stderr, "[FAIL] Isolated claps false-triggered music (score=%.2f)\n",
                         static_cast<double>(max_s));
            return 6;
        }
        std::printf("  [Reject Claps]    max_score=%.2f active=%d\n", static_cast<double>(max_s), act ? 1 : 0);

        // Echo-reference gate test: 2-ch [music, strong_ref] must be rejected
        az.Reset();
        const auto music = SynthMusicTrack(120.0f, 6.0f);
        std::vector<int16_t> interleaved(music.size() * 2U, 0);
        for (size_t i = 0; i < music.size(); ++i) {
            interleaved[i * 2U] = music[i];
            interleaved[i * 2U + 1U] = music[i];
        }
        bool ref_triggered = false;
        for (size_t off = 0; off + 480U <= interleaved.size(); off += 480U) {
            az.PushPcm(interleaved.data() + off, 480U, 2U);
            if (az.GetFrame().external_music_active) {
                ref_triggered = true;
            }
        }
        if (ref_triggered) {
            std::fprintf(stderr, "[FAIL] Echo-reference active audio was not gated out\n");
            return 7;
        }
        std::printf("  [Reject EchoRef]  active=0\n");
    }
    std::printf("[PASS] Speech / Fan Noise / Isolated Claps / Echo-Ref 0%% false positive\n");

    FILE* trace = argc == 2 ? std::fopen(argv[1], "w") : nullptr;
    if (argc == 2 && !trace) return 44;
    if (trace) std::fprintf(trace, "bpm,time_ms,pan,tilt\n");
    // End-to-end: compare actual motion commands to the source kick grid,
    // including genre changes and bars where legacy styles would rest.
    for (int bpm : {72, 96, 120, 140, 160}) {
        deskbot::MusicAnalyzer az;
        az.Init(kRate);
        const auto pcm = SynthMusicTrack(bpm, 36.0f);
        deskbot::DanceEngine dance;
        dance.Init();
        NullServoHal hal;
        deskbot::MotionEngine motion;
        motion.Init(&hal);
        motion.SetDeviceState(deskbot::DeviceUiState::kIdle);
        std::vector<float> tilt;
        float left = 0, right = 0;
        for (size_t i = 0; i < pcm.size(); i += 240) {
            az.PushPcm(pcm.data() + i, 240, 1U);
            if (i % 480 == 0) continue;
            const auto pose = dance.Step(az.GetFrame(), motion.GetEstimatedCurrentMa(), 20);
            motion.SetMusicDanceOverride(pose.blend_alpha > 0.001f, pose.pan_deg, pose.tilt_deg,
                                         pose.gaze_x, pose.gaze_y, pose.blend_alpha);
            motion.Tick(20);
            const auto& cmd = motion.GetTelemetry();
            if (!std::isfinite(cmd.tilt_deg) || !std::isfinite(cmd.pan_deg) || std::fabs(pose.pan_deg) > 14.01f || pose.in_phrase_rest) return 40;
            tilt.push_back(cmd.tilt_deg);
            if (trace) std::fprintf(trace, "%d,%zu,%.5f,%.5f\n", bpm, tilt.size()*20, cmd.pan_deg, cmd.tilt_deg);
            if (tilt.size() > 400) {
                left = std::min(left, cmd.pan_deg);
                right = std::max(right, cmd.pan_deg);
            }
        }
        if (left > -3 || right < 3) return 45;
        const float period = 60000.0f / bpm;
        std::vector<float> errors;
        for (int beat = 0; beat * period < 35000; ++beat) {
            const float t = beat * period - deskbot::DanceEngine::kNodLeadMs;
            if (beat * period < 8000) continue;
            const int center = static_cast<int>(std::round(t / 20)) - 1;
            const int radius = static_cast<int>(period / 40);
            const auto first = tilt.begin() + center - radius;
            const auto last = tilt.begin() + center + radius + 1;
            const auto dip = std::min_element(first, last);
            const float err = std::fabs(20.0f * (dip - tilt.begin() + 1) - t);
            if (err > 60 || *std::max_element(first, last) - *dip < 0.5f) {
                std::fprintf(stderr, "[FAIL] Beat Nod %d BPM beat %d error %.1f ms or weak nod\n", bpm, beat, err);
                return 41;
            }
            errors.push_back(err);
        }
        std::sort(errors.begin(), errors.end());
        const float median = errors[errors.size() / 2];
        const float p95 = errors[static_cast<size_t>(0.95f * errors.size())];
        std::printf("[Beat Nod %d BPM, lead compensated] beats=%zu median=%.1f p95=%.1f max=%.1f ms\n",
                    bpm, errors.size(), median, p95, errors.back());
        if (median > 20 || p95 > 40) return 42;
        for (int tick = 0; tick < 22; ++tick) {
            if (dance.Step({}, 0, 20).blend_alpha != 0 && tick == 21) return 43;
        }
    }

    if (trace) std::fclose(trace);

    // A meter change may realign pan but must never interrupt the tilt pulse.
    for (int meter : {2, 3, 4}) {
        deskbot::DanceEngine dance;
        auto cfg = deskbot::MakeDefaultMusicConfig();
        cfg.dance_intensity_pct = 100;
        deskbot::FinalizeMusicConfig(cfg);
        dance.Init(cfg);
        deskbot::MusicFrame f{};
        f.external_music_active = true;
        f.state = deskbot::MusicDetectState::kMusicActive;
        f.bpm = 120;
        f.meter_conf = 1;
        float previous = 0;
        for (int tick = 0; tick < 2000; ++tick) {
            f.beats_per_bar = tick < 900 ? meter : 3;
            f.beat_phase = (tick % 25) / 25.0f;
            f.bar_beat = (tick / 25) % f.beats_per_bar;
            const auto p = dance.Step(f, 100, 20);
            if (std::fabs(p.pan_deg - previous) > 1.6f || !std::isfinite(p.pan_deg)) return 46;
            previous = p.pan_deg;
            if (tick > 100 && tick % 25 == 23 && std::fabs(p.tilt_deg - 0.214f) > 0.02f) return 47;
        }
    }

    // 4. DanceEngine + MotionEngine Quiet-Listen Preemption & Thermal Derating
    {
        deskbot::DanceEngine dance;
        auto cfg = deskbot::MakeDefaultMusicConfig();
        cfg.max_continuous_min = 1U; // 60s continuous limit for fast test
        deskbot::FinalizeMusicConfig(cfg);
        dance.Init(cfg);
        dance.SetStyleOverride(deskbot::DanceStyle::kPartyFigure8);

        NullServoHal hal;
        deskbot::MotionEngine motion;
        motion.Init(&hal);

        deskbot::MusicFrame mf{};
        mf.state = deskbot::MusicDetectState::kMusicActive;
        mf.external_music_active = true;
        mf.vibe = deskbot::MusicVibe::kNeonParty;
        mf.bpm = 152.0f; // Triggers half-time safeguard
        mf.energy = 0.85f;
        mf.bands[0] = 0.8f;
        mf.bands[3] = 0.7f;

        bool saw_rest = false;
        float max_pan = 0.0f;
        float max_tilt = 0.0f;

        // Run 75 seconds simulated @ 50 Hz (3750 ticks) to observe phrase rest + thermal derating
        for (int t = 0; t < 3750; ++t) {
            const float dt_s = 0.02f;
            mf.beat_phase = std::fmod(mf.beat_phase + (mf.bpm / 60.0f) * dt_s, 1.0f);
            mf.lead_phase = std::fmod(mf.beat_phase + 0.045f * (mf.bpm / 60.0f), 1.0f);
            if (mf.beat_phase < 0.05f) {
                mf.beat_counter++;
                mf.bar_beat = static_cast<uint8_t>(mf.beat_counter & 3U);
            }
            const auto out = dance.Step(mf, 380.0f, 20U);
            if (!std::isfinite(out.pan_deg) || !std::isfinite(out.tilt_deg)) {
                std::fprintf(stderr, "[FAIL] DanceEngine emitted NaN\n");
                return 8;
            }
            if (out.in_phrase_rest) {
                saw_rest = true;
            }
            max_pan = std::max(max_pan, std::fabs(out.pan_deg));
            max_tilt = std::max(max_tilt, std::fabs(out.tilt_deg));

            motion.SetMusicDanceOverride(true, out.pan_deg, out.tilt_deg, out.gaze_x, out.gaze_y, out.blend_alpha);
            motion.Tick(20U);
        }

        if (!saw_rest || dance.GetThermalScale() > 0.70f || max_pan < 5.0f || max_tilt < 2.0f) {
            std::fprintf(stderr, "[FAIL] DanceEngine failed rest/thermal checks (rest=%d, therm=%.2f, max_pan=%.1f)\n",
                         saw_rest ? 1 : 0, static_cast<double>(dance.GetThermalScale()), static_cast<double>(max_pan));
            return 9;
        }

        // Verify immediate Quiet-Listen preemption from dancing
        motion.SetDeviceState(deskbot::DeviceUiState::kListening);
        for (int t = 0; t < 60; ++t) {
            motion.Tick(20U);
        }
        if (motion.IsMusicDanceActive() || hal.attached[0] || hal.attached[1] || hal.detach_count == 0U) {
            std::fprintf(stderr, "[FAIL] Listening state failed to preempt dance and detach PWM\n");
            return 10;
        }
        std::printf("[PASS] DanceEngine (phrase rest, thermal derate=%.2f) + Quiet-Listen preemption\n",
                    static_cast<double>(dance.GetThermalScale()));
    }

    // 5. Real-MEMS Low-Level (-54 dBFS) & Phone-Speaker HPF Tests
    {
        // 5a. Low-level MEMS music (~0.002 RMS / -54 dBFS @ 120 BPM)
        deskbot::MusicAnalyzer az;
        az.Init(kRate);
        const auto low_pcm = SynthMusicTrack(120.0f, 8.0f, 0.012f);
        float max_s = 0.0f;
        bool active = false;
        std::vector<float> err_ms;
        const float period_s = 60.0f / 120.0f;
        constexpr size_t kChunk = 240U;
        for (size_t off = 0; off + kChunk <= low_pcm.size(); off += kChunk) {
            if (az.PushPcm(low_pcm.data() + off, kChunk, 1U)) {
                const auto& f = az.GetFrame();
                max_s = std::max(max_s, f.music_score);
                if (f.external_music_active) active = true;
                const float t_s = static_cast<float>(off + kChunk) / static_cast<float>(kRate);
                if (t_s >= 4.5f && f.beat_hit) {
                    float ph = std::fmod(t_s / period_s, 1.0f);
                    if (ph > 0.5f) ph -= 1.0f;
                    err_ms.push_back(std::fabs(ph) * period_s * 1000.0f);
                }
            }
        }
        float mean_err = 999.0f;
        if (!err_ms.empty()) {
            float sum = 0.0f;
            for (float e : err_ms) sum += e;
            mean_err = sum / static_cast<float>(err_ms.size());
        }
        const auto& lf = az.GetFrame();
        const auto dbg = az.GetDebugMetrics();
        std::printf("  [MEMS -54dBFS 120BPM] active=%d sc=%.2f est_bpm=%.2f pll=%.1fms mic=%.4f agc=%.1fx\n",
                    active ? 1 : 0, static_cast<double>(max_s), static_cast<double>(lf.bpm),
                    static_cast<double>(mean_err), static_cast<double>(dbg.raw_rms), static_cast<double>(dbg.agc_gain));
        if (!active || std::fabs(lf.bpm - 120.0f) > 2.5f || mean_err >= 30.0f) {
            std::fprintf(stderr, "[FAIL] Low-level MEMS 120 BPM detection failed\n");
            return 11;
        }

        // 5b. Phone/laptop speaker MEMS music (1st-order HPF @ 160 Hz, ~0.0025 RMS @ 110 BPM)
        az.Reset();
        auto hp_pcm = SynthMusicTrack(110.0f, 8.0f, 0.015f);
        const float rc_alpha = 24000.0f / (24000.0f + kTwoPi * 160.0f);
        float hp_y = 0.0f;
        float hp_prev_x = 0.0f;
        for (size_t i = 0; i < hp_pcm.size(); ++i) {
            const float x = static_cast<float>(hp_pcm[i]);
            hp_y = rc_alpha * (hp_y + x - hp_prev_x);
            hp_prev_x = x;
            hp_pcm[i] = static_cast<int16_t>(std::clamp(hp_y, -32767.0f, 32767.0f));
        }
        max_s = 0.0f;
        active = false;
        FeedMonoInChunks(az, hp_pcm, max_s, active);
        const auto& hpf = az.GetFrame();
        std::printf("  [MEMS PhoneHPF 110BPM] active=%d sc=%.2f est_bpm=%.2f\n",
                    active ? 1 : 0, static_cast<double>(max_s), static_cast<double>(hpf.bpm));
        if (!active || std::fabs(hpf.bpm - 110.0f) > 2.5f) {
            std::fprintf(stderr, "[FAIL] Phone/Laptop HPF 110 BPM detection failed\n");
            return 12;
        }

        // 5c. Quiet MEMS room hiss (~0.0007 RMS) must NOT trigger
        az.Reset();
        std::vector<int16_t> hiss(static_cast<size_t>(12.0f * kRate), 0);
        uint32_t rng = 0x55AA3311U;
        for (size_t i = 0; i < hiss.size(); ++i) {
            const float wn = (static_cast<float>(LcgRand(rng) & 0xFFFFU) / 32767.5f) - 1.0f;
            hiss[i] = static_cast<int16_t>(wn * 40.0f);
        }
        if (FeedMonoInChunks(az, hiss, max_s, active)) {
            std::fprintf(stderr, "[FAIL] Quiet room hiss triggered music (sc=%.2f)\n", static_cast<double>(max_s));
            return 13;
        }
        std::printf("  [Reject MEMS RoomHiss] max_score=%.2f active=0\n", static_cast<double>(max_s));

        // 5d. Quiet MEMS speech & quiet fan noise (~0.003 RMS with AGC up to 160x) must NOT trigger
        az.Reset();
        auto q_speech = SynthSpeechLike(15.0f);
        for (auto& s : q_speech) s = static_cast<int16_t>(static_cast<float>(s) * 0.015f);
        if (FeedMonoInChunks(az, q_speech, max_s, active)) {
            std::fprintf(stderr, "[FAIL] Quiet MEMS speech triggered music (sc=%.2f)\n", static_cast<double>(max_s));
            return 14;
        }
        std::printf("  [Reject MEMS Speech]   max_score=%.2f active=0\n", static_cast<double>(max_s));

        az.Reset();
        auto q_fan = SynthFanNoise(15.0f);
        for (auto& s : q_fan) s = static_cast<int16_t>(static_cast<float>(s) * 0.015f);
        if (FeedMonoInChunks(az, q_fan, max_s, active)) {
            std::fprintf(stderr, "[FAIL] Quiet MEMS fan noise triggered music (sc=%.2f)\n", static_cast<double>(max_s));
            return 15;
        }
        std::printf("  [Reject MEMS FanNoise] max_score=%.2f active=0\n", static_cast<double>(max_s));

        // 5e. High-gain dual-mic room noise + 50/100 Hz hum (~0.0047 decimated RMS, ~8.5x initial 0.00055)
        // must adapt floor and reject, then detect real 120 BPM music played over that elevated noise floor.
        az.Reset();
        std::vector<int16_t> high_gain_noise(static_cast<size_t>(20.0f * kRate), 0);
        uint32_t hg_rng = 0x13572468U;
        for (size_t i = 0; i < high_gain_noise.size(); ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(kRate);
            const float wn = (static_cast<float>(LcgRand(hg_rng) & 0xFFFFU) / 32767.5f) - 1.0f;
            const float hum = std::sin(kTwoPi * 50.0f * t) * 80.0f + std::sin(kTwoPi * 100.0f * t) * 60.0f;
            high_gain_noise[i] = static_cast<int16_t>(std::clamp(wn * 440.0f + hum, -32767.0f, 32767.0f));
        }
        if (FeedMonoInChunks(az, high_gain_noise, max_s, active)) {
            std::fprintf(stderr, "[FAIL] High-gain room noise+hum triggered music (sc=%.2f)\n", static_cast<double>(max_s));
            return 16;
        }
        const auto hg_dbg = az.GetDebugMetrics();
        std::printf("  [Reject HighGainFloor] max_score=%.2f active=0 nf=%.5f\n",
                    static_cast<double>(max_s), static_cast<double>(hg_dbg.noise_floor_rms));
        if (hg_dbg.noise_floor_rms <= 0.0035f) {
            std::fprintf(stderr, "[FAIL] noise_floor_rms locked out at %.5f (expected > 0.0035)\n",
                         static_cast<double>(hg_dbg.noise_floor_rms));
            return 17;
        }

        auto elevated_music = SynthMusicTrack(120.0f, 10.0f, 0.14f);
        for (size_t i = 0; i < elevated_music.size(); ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(kRate);
            const float wn = (static_cast<float>(LcgRand(hg_rng) & 0xFFFFU) / 32767.5f) - 1.0f;
            const float hum = std::sin(kTwoPi * 50.0f * t) * 80.0f + std::sin(kTwoPi * 100.0f * t) * 60.0f;
            const float s = static_cast<float>(elevated_music[i]) + wn * 440.0f + hum;
            elevated_music[i] = static_cast<int16_t>(std::clamp(s, -32767.0f, 32767.0f));
        }
        float em_max_s = 0.0f;
        bool em_active = false;
        FeedMonoInChunks(az, elevated_music, em_max_s, em_active);
        const auto& em_f = az.GetFrame();
        std::printf("  [Music Over HighFloor] active=%d sc=%.2f est_bpm=%.2f\n",
                    em_active ? 1 : 0, static_cast<double>(em_max_s), static_cast<double>(em_f.bpm));
        if (!em_active || std::fabs(em_f.bpm - 120.0f) > 2.5f) {
            std::fprintf(stderr, "[FAIL] Failed to detect 120 BPM music over elevated noise floor\n");
            return 18;
        }

        // 5f. Real-room 141 Hz + 375 Hz tonal hum + irregular click/speech bursts (0.38..0.93 s, 20 s)
        // Must converge noise_floor_rms despite bursts and reject with 0% false triggers.
        az.Reset();
        std::vector<int16_t> room_bursts(static_cast<size_t>(20.0f * kRate), 0);
        uint32_t rb_rng = 0x77665544U;
        float cur_burst_start = 0.45f;
        float next_burst_start = 1.05f;
        for (size_t i = 0; i < room_bursts.size(); ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(kRate);
            if (t >= next_burst_start) {
                cur_burst_start = next_burst_start;
                const float gap = 0.38f + 0.55f * (static_cast<float>(LcgRand(rb_rng) & 0xFFFFU) / 65535.0f);
                next_burst_start = cur_burst_start + gap;
            }
            const float wn = (static_cast<float>(LcgRand(rb_rng) & 0xFFFFU) / 32767.5f) - 1.0f;
            const float tones = std::sin(kTwoPi * 141.0f * t) * 55.0f + std::sin(kTwoPi * 375.0f * t) * 60.0f;
            const float dt_b = t - cur_burst_start;
            float burst = 0.0f;
            if (dt_b >= 0.0f && dt_b < 0.14f) {
                burst = (std::sin(kTwoPi * 220.0f * t) * 280.0f + wn * 220.0f) * std::exp(-dt_b * 14.0f);
            }
            room_bursts[i] = static_cast<int16_t>(std::clamp(wn * 240.0f + tones + burst, -32767.0f, 32767.0f));
        }
        float rb_max_s = 0.0f;
        bool rb_active = false;
        if (FeedMonoInChunks(az, room_bursts, rb_max_s, rb_active)) {
            std::fprintf(stderr, "[FAIL] Real-room 141/375Hz + 0.55s bursts false-triggered music (sc=%.2f)\n",
                         static_cast<double>(rb_max_s));
            return 19;
        }
        const auto rb_dbg = az.GetDebugMetrics();
        std::printf("  [Reject RoomHum+Bursts] max_score=%.2f active=0 nf=%.5f\n",
                    static_cast<double>(rb_max_s), static_cast<double>(rb_dbg.noise_floor_rms));
        if (rb_dbg.noise_floor_rms <= 0.0020f) {
            std::fprintf(stderr, "[FAIL] Outlier-immune floor failed on room_bursts (nf=%.5f)\n",
                         static_cast<double>(rb_dbg.noise_floor_rms));
            return 20;
        }
    }
    std::printf("[PASS] Real-MEMS (-54 dBFS / Phone-HPF / RoomHiss / QuietSpeech / QuietFan) verified\n");

    // 6. Real-World Tempo & Vibe Stability (18-sec 108 BPM MEMS track w/ noise + 1.5s breakdown + hi-hats)
    {
        deskbot::MusicAnalyzer az;
        az.Init(kRate);
        auto song = SynthMusicTrack(108.0f, 18.0f, 0.015f);
        uint32_t rng = 0x99887766U;
        for (size_t i = 0; i < song.size(); ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(kRate);
            float sample = static_cast<float>(song[i]);
            // 1.5s instrumental breakdown at t=[9.0..10.5] where kicks drop out and only faint chords/hats remain
            if (t >= 9.0f && t <= 10.5f) {
                sample *= 0.25f;
            }
            // Add double-time hi-hat burst during t=[11.0..14.0] + ambient noise floor
            if (t >= 11.0f && t <= 14.0f) {
                const float q_t = std::fmod(t, 60.0f / (108.0f * 2.0f));
                const float wn = (static_cast<float>(LcgRand(rng) & 0xFFFFU) / 32767.5f) - 1.0f;
                sample += wn * std::exp(-q_t * 50.0f) * 320.0f;
            }
            const float amb = ((static_cast<float>(LcgRand(rng) & 0xFFFFU) / 32767.5f) - 1.0f) * 28.0f;
            song[i] = static_cast<int16_t>(std::clamp(sample + amb, -32767.0f, 32767.0f));
        }

        float max_excursion = 0.0f;
        int vibe_changes = 0;
        deskbot::MusicVibe last_vibe = deskbot::MusicVibe::kNone;
        bool active = false;
        constexpr size_t kChunk = 240U;
        for (size_t off = 0; off + kChunk <= song.size(); off += kChunk) {
            if (az.PushPcm(song.data() + off, kChunk, 1U)) {
                const auto& f = az.GetFrame();
                const float t_s = static_cast<float>(off + kChunk) / static_cast<float>(kRate);
                if (f.external_music_active) {
                    active = true;
                    if (last_vibe != deskbot::MusicVibe::kNone && f.vibe != last_vibe) {
                        vibe_changes++;
                    }
                    last_vibe = f.vibe;
                }
                if (t_s >= 5.0f) {
                    max_excursion = std::max(max_excursion, std::fabs(f.bpm - 108.0f));
                }
            }
        }
        const auto& end_f = az.GetFrame();
        const float final_err = std::fabs(end_f.bpm - 108.0f);
        std::printf("  [Stability 108BPM 18s] active=%d end_bpm=%.2f (err=%.2f) max_exc=%.2f vibe=%s changes=%d\n",
                    active ? 1 : 0, static_cast<double>(end_f.bpm), static_cast<double>(final_err),
                    static_cast<double>(max_excursion), deskbot::MusicVibeToName(end_f.vibe), vibe_changes);
        if (!active || final_err > 3.0f || max_excursion > 8.0f || vibe_changes > 0) {
            std::fprintf(stderr, "[FAIL] Real-world tempo/vibe stability check failed\n");
            return 16;
        }
    }
    std::printf("[PASS] Real-World 18s Breakdown/Hi-Hat Tempo & Vibe Lock verified\n");

    // 7. Time Signature (3/4 Waltz, Swing), Dembow Guard, Acoustic No-Kick, & Music-Off Exit
    {
        auto make_kick = [](float dt, float amp) -> float {
            if (dt < 0.0f || dt > 0.25f) return 0.0f;
            const float freq = 48.0f + 90.0f * std::exp(-dt * 34.0f);
            return std::sin(kTwoPi * freq * dt) * std::exp(-dt * 15.0f) * amp;
        };
        auto make_snare = [](float dt, float amp, uint32_t& rng) -> float {
            if (dt < 0.0f || dt > 0.18f) return 0.0f;
            const float n = (static_cast<float>(LcgRand(rng) & 0xFFFFU) / 32767.5f) - 1.0f;
            return (0.48f * std::sin(kTwoPi * 195.0f * dt) + 0.52f * n) * std::exp(-dt * 18.0f) * amp;
        };
        auto make_hat = [](float dt, float amp, uint32_t& rng) -> float {
            if (dt < 0.0f || dt > 0.08f) return 0.0f;
            const float n = (static_cast<float>(LcgRand(rng) & 0xFFFFU) / 32767.5f) - 1.0f;
            return n * std::exp(-dt * 48.0f) * amp;
        };

        auto run_case = [&](int mode, float bpm, float seconds, float stop_at_s,
                            deskbot::MusicFrame& end_out, float& exit_lat_out) {
            const size_t total = static_cast<size_t>(seconds * static_cast<float>(kRate));
            std::vector<float> fbuf(total, 0.0f);
            std::vector<int16_t> pcm(total, 0);
            uint32_t rng = 0x51525354U + static_cast<uint32_t>(mode * 97);
            const float period = 60.0f / bpm;
            for (size_t i = 0; i < total; ++i) {
                const float t = static_cast<float>(i) / static_cast<float>(kRate);
                const float bf = t / period;
                const int bidx = static_cast<int>(std::floor(bf));
                const float ph = bf - std::floor(bf);
                const float dt_b = ph * period;
                float sig = 0.0f;
                if (stop_at_s < 0.0f || t < stop_at_s) {
                    if (mode == 0) { // Waltz 3/4 150
                        const int b = bidx % 3;
                        if (b == 0) sig += make_kick(dt_b, 0.85f);
                        else sig += make_hat(dt_b, 0.28f, rng) + 0.16f * std::sin(kTwoPi * 392.0f * dt_b) * std::exp(-dt_b * 12.0f);
                        const float root = ((bidx / 3) % 2 == 0) ? 130.81f : 164.81f;
                        const float benv = (b == 0) ? 0.45f : 0.22f;
                        sig += (0.45f * std::sin(kTwoPi * root * t) + 0.30f * std::sin(kTwoPi * root * 2.0f * t) +
                                0.20f * std::sin(kTwoPi * root * 3.0f * t)) * benv;
                    } else if (mode == 1) { // Swing 4/4 120
                        const int b = bidx & 3;
                        if (b == 0 || b == 2) sig += make_kick(dt_b, (b == 0) ? 0.78f : 0.60f);
                        if (b == 1 || b == 3) sig += make_snare(dt_b, 0.44f, rng);
                        sig += make_hat(dt_b, 0.28f, rng);
                        if (ph >= 0.65f) sig += make_hat(dt_b - 0.65f * period, 0.24f, rng);
                        const float root = ((bidx / 4) % 2 == 0) ? 116.54f : 155.56f;
                        sig += (0.40f * std::sin(kTwoPi * root * t) + 0.30f * std::sin(kTwoPi * root * 2.0f * t)) * 0.34f;
                    } else if (mode == 2) { // Reggaeton Dembow 96
                        const int b = bidx & 3;
                        sig += make_kick(dt_b, 0.85f);
                        if ((b == 0 || b == 2) && ph >= 0.75f) sig += make_snare(dt_b - 0.75f * period, 0.62f, rng);
                        if ((b == 1 || b == 3) && ph >= 0.50f) sig += make_snare(dt_b - 0.50f * period, 0.56f, rng);
                        sig += (0.45f * std::sin(kTwoPi * 98.0f * t) + 0.25f * std::sin(kTwoPi * 196.0f * t)) * 0.35f;
                    } else if (mode == 3) { // Acoustic No-Kick 74
                        const int b = bidx & 3;
                        const float accent = (b == 0) ? 0.80f : ((b == 2) ? 0.55f : 0.40f);
                        const float f0 = ((bidx / 4) % 2 == 0) ? 196.0f : 246.94f;
                        sig += (0.45f * std::sin(kTwoPi * f0 * t) + 0.35f * std::sin(kTwoPi * f0 * 2.0f * t) +
                                0.20f * std::sin(kTwoPi * f0 * 3.0f * t)) * std::exp(-dt_b * 4.2f) * accent;
                    } else { // Pop Backbeat + stop + ambient & servo hum
                        const int b = bidx & 3;
                        if (b == 0 || b == 2) sig += make_kick(dt_b, (b == 0) ? 0.85f : 0.66f);
                        if (b == 1 || b == 3) sig += make_snare(dt_b, 0.48f, rng);
                        sig += make_hat(std::fmod(dt_b, period * 0.5f), 0.16f, rng);
                        const float root = ((bidx / 4) % 2 == 0) ? 130.81f : 146.83f;
                        sig += (0.4f * std::sin(kTwoPi * root * t) + 0.3f * std::sin(kTwoPi * root * 2.0f * t)) * 0.36f;
                    }
                }
                fbuf[i] = sig;
            }
            // Apply 160 Hz MEMS HPF + normalize active RMS to 0.0022 (-53 dBFS) + ambient hum
            const float rc = static_cast<float>(kRate) / (static_cast<float>(kRate) + kTwoPi * 160.0f);
            float hy = 0.0f, hpx = 0.0f;
            for (size_t i = 0; i < total; ++i) {
                const float x = fbuf[i];
                hy = rc * (hy + x - hpx);
                hpx = x;
                fbuf[i] = hy;
            }
            const size_t act_end = (stop_at_s > 0.0f)
                                       ? std::min(total, static_cast<size_t>(stop_at_s * kRate))
                                       : total;
            double sq = 0.0;
            for (size_t i = 0; i < act_end; ++i) {
                sq += static_cast<double>(fbuf[i]) * static_cast<double>(fbuf[i]);
            }
            const float cur_rms = (act_end > 0U) ? static_cast<float>(std::sqrt(sq / static_cast<double>(act_end))) : 1.0f;
            const float scale = (cur_rms > 1e-6f) ? (0.0022f / cur_rms) : 1.0f;
            float pink_b0 = 0.0f;
            for (size_t i = 0; i < total; ++i) {
                const float t = static_cast<float>(i) / static_cast<float>(kRate);
                const bool is_off = (stop_at_s > 0.0f && t >= stop_at_s);
                const float wn = (static_cast<float>(LcgRand(rng) & 0xFFFFU) / 32767.5f) - 1.0f;
                pink_b0 = 0.85f * pink_b0 + 0.15f * wn;
                const float n_amp = is_off ? 0.00118f : 0.00085f;
                const float hum50 = std::sin(kTwoPi * 50.0f * t) * 0.00025f;
                const float servo = is_off
                                        ? (0.65f * std::sin(kTwoPi * 340.0f * t) + 0.35f * std::sin(kTwoPi * 680.0f * t)) * 0.00055f
                                        : 0.0f;
                const float s = (is_off ? 0.0f : fbuf[i] * scale) + pink_b0 * n_amp * 2.2f + hum50 + servo;
                pcm[i] = static_cast<int16_t>(std::clamp(s * 32767.0f, -32767.0f, 32767.0f));
            }
            deskbot::MusicAnalyzer az;
            az.Init(kRate);
            bool was_active = false;
            bool exited = false;
            exit_lat_out = 99.0f;
            constexpr size_t kChunk = 240U;
            for (size_t off = 0; off + kChunk <= pcm.size(); off += kChunk) {
                const float t_s = static_cast<float>(off + kChunk) / static_cast<float>(kRate);
                if (az.PushPcm(pcm.data() + off, kChunk, 1U)) {
                    const auto& mf = az.GetFrame();
                    if (mf.external_music_active) was_active = true;
                    if (stop_at_s > 0.0f && t_s >= stop_at_s && was_active &&
                        !mf.external_music_active && !exited) {
                        exited = true;
                        exit_lat_out = t_s - stop_at_s;
                    }
                }
            }
            end_out = az.GetFrame();
        };

        deskbot::MusicFrame f_waltz{}, f_swing{}, f_reg{}, f_acoust{}, f_stop{};
        float dummy_lat = 0.0f, stop_lat = 99.0f;
        run_case(0, 150.0f, 18.0f, -1.0f, f_waltz, dummy_lat);
        run_case(1, 120.0f, 18.0f, -1.0f, f_swing, dummy_lat);
        run_case(2,  96.0f, 18.0f, -1.0f, f_reg,   dummy_lat);
        run_case(3,  74.0f, 18.0f, -1.0f, f_acoust, dummy_lat);
        run_case(4, 115.0f, 18.0f,  8.0f, f_stop,   stop_lat);

        std::printf("  [Waltz 3/4 150]   meter=%s vibe=%s bpm=%.1f\n",
                    deskbot::TimeSignatureToName(f_waltz.meter), deskbot::MusicVibeToName(f_waltz.vibe),
                    static_cast<double>(f_waltz.bpm));
        std::printf("  [Swing 4/4 120]   sub=%s swing=%.2f vibe=%s bpm=%.1f\n",
                    deskbot::BeatSubdivisionToName(f_swing.subdivision), static_cast<double>(f_swing.swing_ratio),
                    deskbot::MusicVibeToName(f_swing.vibe), static_cast<double>(f_swing.bpm));
        std::printf("  [Dembow 96]       meter=%s (must not be 3/4)\n",
                    deskbot::TimeSignatureToName(f_reg.meter));
        std::printf("  [Acoustic 74]     bpm=%.1f vibe=%s\n",
                    static_cast<double>(f_acoust.bpm), deskbot::MusicVibeToName(f_acoust.vibe));
        std::printf("  [StopExit+Hum]    active=%d exit=%.2fs bpm=%.1f\n",
                    f_stop.external_music_active ? 1 : 0, static_cast<double>(stop_lat),
                    static_cast<double>(f_stop.bpm));

        if (f_waltz.meter != deskbot::TimeSignature::k3_4 || f_waltz.vibe != deskbot::MusicVibe::kWaltz) {
            std::fprintf(stderr, "[FAIL] Waltz 3/4 meter/genre check failed\n");
            return 17;
        }
        if ((f_swing.subdivision != deskbot::BeatSubdivision::kSwing && f_swing.swing_ratio < 0.59f) ||
            f_swing.vibe != deskbot::MusicVibe::kSwingShuffle) {
            std::fprintf(stderr, "[FAIL] Swing 4/4 subdivision/genre check failed\n");
            return 18;
        }
        if (f_reg.meter == deskbot::TimeSignature::k3_4) {
            std::fprintf(stderr, "[FAIL] Reggaeton Dembow false-detected 3/4\n");
            return 19;
        }
        if (std::fabs(f_acoust.bpm - 74.0f) > 0.04f * 74.0f ||
            f_acoust.vibe != deskbot::MusicVibe::kAcousticDream) {
            std::fprintf(stderr, "[FAIL] Acoustic No-Kick BPM/genre check failed\n");
            return 20;
        }
        if (f_stop.external_music_active || stop_lat > 5.5f || f_stop.bpm != 0.0f) {
            std::fprintf(stderr, "[FAIL] MusicOn->Stop+Hum did not exit & zero BPM\n");
            return 21;
        }
    }
    std::printf("[PASS] Meter (3/4, Swing), Dembow Guard, Acoustic No-Kick, & Stop-Exit verified\n");

    // 8. Slow-Envelope Ambient Room Noise / Swells (regression check against 182 BPM left-wall lock)
    {
        constexpr float kSeconds = 16.0f;
        const size_t total = static_cast<size_t>(kSeconds * static_cast<float>(kRate));
        std::vector<int16_t> pcm(total, 0);
        uint32_t rng = 0x77119933U;
        float pink_b0 = 0.0f;
        for (size_t i = 0; i < total; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(kRate);
            const float wn = (static_cast<float>(LcgRand(rng) & 0xFFFFU) / 32767.5f) - 1.0f;
            pink_b0 = 0.85f * pink_b0 + 0.15f * wn;
            // Slow 0.4 Hz room-noise amplitude swell (0.0010 .. 0.0020 RMS) + 50 Hz mains hum
            const float swell = 0.0010f + 0.0005f * (1.0f + std::sin(kTwoPi * 0.40f * t));
            const float hum50 = 0.00025f * std::sin(kTwoPi * 50.0f * t);
            const float s = pink_b0 * swell * 2.2f + hum50;
            pcm[i] = static_cast<int16_t>(std::clamp(s * 32767.0f, -32767.0f, 32767.0f));
        }

        deskbot::MusicAnalyzer az;
        az.Init(kRate);
        bool triggered = false;
        float max_score = 0.0f;
        constexpr size_t kChunk = 240U;
        for (size_t off = 0; off + kChunk <= pcm.size(); off += kChunk) {
            if (az.PushPcm(pcm.data() + off, kChunk, 1U)) {
                const auto& mf = az.GetFrame();
                max_score = std::max(max_score, mf.music_score);
                if (mf.external_music_active) {
                    triggered = true;
                }
            }
        }
        const auto& end_f = az.GetFrame();
        std::printf("  [AmbientSwell] active=%d max_score=%.2f end_bpm=%.1f\n",
                    triggered ? 1 : 0, static_cast<double>(max_score), static_cast<double>(end_f.bpm));
        if (triggered || end_f.bpm != 0.0f) {
            std::fprintf(stderr, "[FAIL] Ambient noise swell falsely triggered music or locked 182 BPM wall\n");
            return 22;
        }
    }
    std::printf("[PASS] Slow-Envelope Ambient Swell 0%% trigger & 0.0 BPM verified\n");

    std::printf("[ALL PASS] Phase 1 & 2 DSP/Dance verification suite succeeded!\n");
    return 0;
}
