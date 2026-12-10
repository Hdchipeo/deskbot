#include "deskbot_music_analyzer.h"
#include "deskbot_music_types.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

constexpr float kTwoPi = 6.28318530718f;
constexpr uint32_t kRate = 24000U;

uint32_t LcgRand(uint32_t& state) {
    state = state * 1664525U + 1013904223U;
    return state;
}

float RandUniform(uint32_t& rng) {
    return (static_cast<float>(LcgRand(rng) & 0xFFFFU) / 32767.5f) - 1.0f;
}

struct SynthSpec {
    const char* name;
    const char* meter_gt;
    const char* vibe_gt;
    float bpm_gt;
    float duration_s;
    float stop_at_s; // >0 for music-on -> music-off test
};

// Track types for our 16-track MEMS-degraded realistic benchmark
enum class TrackKind : uint8_t {
    kWaltz34 = 0,
    kCompound68,
    kSwing44,
    kEdm4OnFloor,
    kDiscoFunk,
    kPopBackbeat,
    kRockBackbeat,
    kHipHopHalfTime,
    kAcousticNoKick,
    kReggaetonDembow,
    kMarch24,
    kTempoMedley,
    kMusicThenStop
};

struct GeneratedTrack {
    SynthSpec spec{};
    std::vector<int16_t> pcm{};
    std::vector<float> beat_times_s{};
};

void ApplyMemsDegradation(std::vector<float>& buf,
                          float target_rms,
                          float room_noise_rms,
                          float hum_50hz_amp,
                          float hpf_cutoff_hz,
                          float music_stop_s,
                          float post_stop_servo_hum,
                          uint32_t seed) {
    // 1. 1st-order high-pass filter simulating small speaker + MEMS port rolloff
    if (hpf_cutoff_hz > 1.0f) {
        const float rc = static_cast<float>(kRate) / (static_cast<float>(kRate) + kTwoPi * hpf_cutoff_hz);
        float y = 0.0f;
        float prev_x = 0.0f;
        for (size_t i = 0; i < buf.size(); ++i) {
            const float x = buf[i];
            y = rc * (y + x - prev_x);
            prev_x = x;
            buf[i] = y;
        }
    }

    // 2. Measure active music RMS before stop time and scale to target MEMS RMS (-54 dBFS ~ 0.0020)
    const size_t active_end = (music_stop_s > 0.0f)
                                  ? std::min(buf.size(), static_cast<size_t>(music_stop_s * kRate))
                                  : buf.size();
    double sq = 0.0;
    for (size_t i = 0; i < active_end; ++i) {
        sq += static_cast<double>(buf[i]) * static_cast<double>(buf[i]);
    }
    const float cur_rms = (active_end > 0U) ? static_cast<float>(std::sqrt(sq / static_cast<double>(active_end))) : 1.0f;
    const float scale = (cur_rms > 1e-6f) ? (target_rms / cur_rms) : 1.0f;

    uint32_t rng = seed;
    float pink_b0 = 0.0f;
    for (size_t i = 0; i < buf.size(); ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(kRate);
        const bool is_off = (music_stop_s > 0.0f && t >= music_stop_s);
        float s = is_off ? 0.0f : (buf[i] * scale);

        // 50 Hz mains hum
        s += hum_50hz_amp * std::sin(kTwoPi * 50.0f * t);

        // Ambient room noise (slightly pink-filtered)
        const float wn = RandUniform(rng);
        pink_b0 = 0.85f * pink_b0 + 0.15f * wn;
        const float noise_amp = is_off ? (room_noise_rms * 1.25f) : room_noise_rms;
        s += pink_b0 * noise_amp * 2.2f;

        // Post-stop simulated servo mechanical hum (e.g. head returning/settling at 340 Hz + 680 Hz)
        if (is_off && post_stop_servo_hum > 0.0f) {
            s += post_stop_servo_hum * (0.65f * std::sin(kTwoPi * 340.0f * t) +
                                        0.35f * std::sin(kTwoPi * 680.0f * t));
        }
        buf[i] = s;
    }
}

GeneratedTrack SynthesizeBenchTrack(const SynthSpec& spec, TrackKind kind, uint32_t seed) {
    GeneratedTrack out{};
    out.spec = spec;
    const size_t total = static_cast<size_t>(spec.duration_s * static_cast<float>(kRate));
    std::vector<float> fbuf(total, 0.0f);
    uint32_t rng = seed;

    // Precompute exact beat timestamps
    if (kind == TrackKind::kTempoMedley) {
        float t = 0.0f;
        while (t < spec.duration_s) {
            out.beat_times_s.push_back(t);
            const float cur_bpm = (t < 11.0f) ? 88.0f : 128.0f;
            t += 60.0f / cur_bpm;
        }
    } else {
        const float period = 60.0f / spec.bpm_gt;
        for (float t = 0.0f; t < ((spec.stop_at_s > 0.0f) ? spec.stop_at_s : spec.duration_s); t += period) {
            out.beat_times_s.push_back(t);
        }
    }

    auto kick_at = [](float dt, float amp) -> float {
        if (dt < 0.0f || dt > 0.30f) return 0.0f;
        const float f = 48.0f + 90.0f * std::exp(-dt * 34.0f);
        return std::sin(kTwoPi * f * dt) * std::exp(-dt * 15.0f) * amp;
    };
    auto snare_at = [&](float dt, float amp) -> float {
        if (dt < 0.0f || dt > 0.22f) return 0.0f;
        return (0.55f * RandUniform(rng) + 0.45f * std::sin(kTwoPi * 198.0f * dt)) *
               std::exp(-dt * 19.0f) * amp;
    };
    auto hat_at = [&](float dt, float amp) -> float {
        if (dt < 0.0f || dt > 0.08f) return 0.0f;
        return RandUniform(rng) * std::exp(-dt * 48.0f) * amp;
    };

    size_t beat_cursor = 0;
    for (size_t i = 0; i < total; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(kRate);
        while (beat_cursor + 1U < out.beat_times_s.size() && t >= out.beat_times_s[beat_cursor + 1U]) {
            beat_cursor++;
        }
        const float beat_t0 = out.beat_times_s.empty() ? 0.0f : out.beat_times_s[beat_cursor];
        const float next_beat_t = (beat_cursor + 1U < out.beat_times_s.size())
                                      ? out.beat_times_s[beat_cursor + 1U]
                                      : (beat_t0 + 60.0f / spec.bpm_gt);
        const float period = std::max(0.25f, next_beat_t - beat_t0);
        const float dt_beat = std::max(0.0f, t - beat_t0);
        const float ph = dt_beat / period;

        float sig = 0.0f;
        switch (kind) {
            case TrackKind::kWaltz34: {
                const int b = static_cast<int>(beat_cursor % 3U);
                if (b == 0) {
                    sig += kick_at(dt_beat, 0.85f);
                } else {
                    sig += hat_at(dt_beat, 0.28f) + 0.16f * std::sin(kTwoPi * 392.0f * dt_beat) * std::exp(-dt_beat * 12.0f);
                }
                const float root = ((beat_cursor / 3U) % 2U == 0U) ? 130.81f : 164.81f;
                const float bar_env = (b == 0) ? 0.45f : 0.22f;
                sig += (0.45f * std::sin(kTwoPi * root * t) + 0.30f * std::sin(kTwoPi * root * 2.0f * t) +
                        0.20f * std::sin(kTwoPi * root * 3.0f * t)) * bar_env;
                break;
            }
            case TrackKind::kCompound68: {
                const int b = static_cast<int>(beat_cursor % 2U); // Dotted-quarter pulse (2 compound beats/bar)
                if (b == 0) sig += kick_at(dt_beat, 0.80f);
                else sig += snare_at(dt_beat, 0.45f) + kick_at(dt_beat, 0.28f);
                // Strict ternary 1/3, 2/3 eighth-note subdivisions
                for (int s = 0; s < 3; ++s) {
                    const float dt_sub = dt_beat - static_cast<float>(s) * (period / 3.0f);
                    sig += hat_at(dt_sub, (s == 0) ? 0.26f : 0.18f);
                }
                const float root = ((beat_cursor / 2U) % 2U == 0U) ? 146.83f : 110.0f;
                sig += (0.42f * std::sin(kTwoPi * root * t) + 0.28f * std::sin(kTwoPi * root * 1.5f * t)) * 0.35f;
                break;
            }
            case TrackKind::kSwing44: {
                const int b = static_cast<int>(beat_cursor & 3U);
                if (b == 0 || b == 2) sig += kick_at(dt_beat, (b == 0) ? 0.78f : 0.60f);
                if (b == 1 || b == 3) sig += snare_at(dt_beat, 0.44f);
                // Shuffle ride pattern: beat + swung off-beat at 0.66 phase
                sig += hat_at(dt_beat, 0.28f);
                if (ph >= 0.65f) {
                    sig += hat_at(dt_beat - 0.65f * period, 0.24f);
                }
                const float root = ((beat_cursor / 4U) % 2U == 0U) ? 116.54f : 155.56f;
                sig += (0.40f * std::sin(kTwoPi * root * t) + 0.30f * std::sin(kTwoPi * root * 2.0f * t)) * 0.34f;
                break;
            }
            case TrackKind::kEdm4OnFloor: {
                const int b = static_cast<int>(beat_cursor & 3U);
                sig += kick_at(dt_beat, (b == 0) ? 0.95f : 0.85f);
                if (b == 1 || b == 3) sig += snare_at(dt_beat, 0.28f);
                if (ph >= 0.50f) sig += hat_at(dt_beat - 0.50f * period, 0.30f);
                const float f = 55.0f;
                sig += (0.45f * std::sin(kTwoPi * f * t) + 0.25f * std::sin(kTwoPi * 220.0f * t)) * 0.35f;
                break;
            }
            case TrackKind::kDiscoFunk: {
                const int b = static_cast<int>(beat_cursor & 3U);
                sig += kick_at(dt_beat, (b == 0) ? 0.82f : 0.72f);
                if (b == 1 || b == 3) sig += snare_at(dt_beat, 0.42f);
                sig += hat_at(dt_beat, 0.24f);
                if (ph >= 0.50f) sig += hat_at(dt_beat - 0.50f * period, 0.34f);
                // Bright funk guitar stabs
                const float stab = std::sin(kTwoPi * 880.0f * t) + 0.6f * std::sin(kTwoPi * 1320.0f * t);
                sig += stab * std::exp(-std::fmod(dt_beat, period * 0.5f) * 22.0f) * 0.28f;
                break;
            }
            case TrackKind::kPopBackbeat:
            case TrackKind::kTempoMedley:
            case TrackKind::kMusicThenStop: {
                const int b = static_cast<int>(beat_cursor & 3U);
                if (b == 0 || b == 2) sig += kick_at(dt_beat, (b == 0) ? 0.85f : 0.66f);
                if (b == 1 || b == 3) sig += snare_at(dt_beat, 0.48f);
                sig += hat_at(std::fmod(dt_beat, period * 0.5f), 0.16f);
                const float root = ((beat_cursor / 4U) % 2U == 0U) ? 130.81f : 146.83f;
                sig += (0.4f * std::sin(kTwoPi * root * t) + 0.3f * std::sin(kTwoPi * root * 2.0f * t)) * 0.36f;
                break;
            }
            case TrackKind::kRockBackbeat: {
                const int b = static_cast<int>(beat_cursor & 3U);
                if (b == 0 || b == 2) sig += kick_at(dt_beat, 0.76f);
                if (b == 1 || b == 3) sig += snare_at(dt_beat, 0.68f);
                sig += hat_at(std::fmod(dt_beat, period * 0.5f), 0.28f);
                // Crunch distorted guitar midrange (900..2200 Hz)
                const float gtr = std::tanh(2.5f * (std::sin(kTwoPi * 330.0f * t) + 0.8f * std::sin(kTwoPi * 660.0f * t) +
                                                    0.5f * std::sin(kTwoPi * 990.0f * t)));
                sig += gtr * 0.36f;
                break;
            }
            case TrackKind::kHipHopHalfTime: {
                const int b = static_cast<int>(beat_cursor & 3U);
                if (b == 0 || (b == 2 && ph < 0.2f)) sig += kick_at(dt_beat, (b == 0) ? 0.90f : 0.50f);
                if (b == 2) sig += snare_at(dt_beat, 0.55f); // Heavy half-time snare on beat 3 (plus ghost on 1/3)
                sig += hat_at(std::fmod(dt_beat, period * 0.25f), 0.14f); // 16th-note trap hats
                sig += (0.55f * std::sin(kTwoPi * 58.27f * t) + 0.3f * std::sin(kTwoPi * 116.54f * t)) * 0.42f;
                break;
            }
            case TrackKind::kAcousticNoKick: {
                const int b = static_cast<int>(beat_cursor & 3U);
                // Plucked acoustic guitar strums on every beat (NO kick drum at all!)
                const float accent = (b == 0) ? 0.80f : ((b == 2) ? 0.55f : 0.40f);
                const float f0 = ((beat_cursor / 4U) % 2U == 0U) ? 196.0f : 246.94f;
                const float strum = (0.45f * std::sin(kTwoPi * f0 * t) +
                                     0.35f * std::sin(kTwoPi * f0 * 2.0f * t) +
                                     0.20f * std::sin(kTwoPi * f0 * 3.0f * t)) *
                                    std::exp(-dt_beat * 4.2f) * accent;
                sig += strum;
                break;
            }
            case TrackKind::kReggaetonDembow: {
                const int b = static_cast<int>(beat_cursor & 3U);
                sig += kick_at(dt_beat, 0.85f); // Steady 4-on-floor reggaeton kick
                // Classic 3-3-2 dembow snare syncopation: on ph=0.75 of beats 0 and 2, and ph=0.5 of beats 1 and 3
                if ((b == 0 || b == 2) && ph >= 0.75f) sig += snare_at(dt_beat - 0.75f * period, 0.62f);
                if ((b == 1 || b == 3) && ph >= 0.50f) sig += snare_at(dt_beat - 0.50f * period, 0.56f);
                sig += (0.45f * std::sin(kTwoPi * 98.0f * t) + 0.25f * std::sin(kTwoPi * 196.0f * t)) * 0.35f;
                break;
            }
            case TrackKind::kMarch24: {
                const int b = static_cast<int>(beat_cursor & 1U); // Strict 2-beat "oom-pah" pattern
                if (b == 0) sig += kick_at(dt_beat, 0.90f);
                else sig += snare_at(dt_beat, 0.52f) + hat_at(dt_beat, 0.24f);
                sig += (0.45f * std::sin(kTwoPi * 261.63f * t) + 0.25f * std::sin(kTwoPi * 523.25f * t)) *
                       ((b == 0) ? 0.38f : 0.25f);
                break;
            }
        }
        fbuf[i] = sig;
    }

    const float noise_level = (kind == TrackKind::kMusicThenStop) ? 0.00095f : 0.00080f;
    const float post_servo = (kind == TrackKind::kMusicThenStop) ? 0.00055f : 0.0f;
    ApplyMemsDegradation(fbuf, 0.0022f, noise_level, 0.00025f, 160.0f,
                         spec.stop_at_s, post_servo, seed ^ 0xA5A5U);

    out.pcm.resize(total);
    for (size_t i = 0; i < total; ++i) {
        out.pcm[i] = static_cast<int16_t>(std::clamp(fbuf[i] * 32767.0f, -32767.0f, 32767.0f));
    }
    return out;
}

bool MatchesAcc1(float est, float gt) {
    return std::fabs(est - gt) <= 0.04f * gt;
}

bool MatchesAcc2(float est, float gt) {
    static constexpr float kMults[] = {1.0f, 2.0f, 0.5f, 3.0f, 1.0f / 3.0f};
    for (float m : kMults) {
        if (std::fabs(est - gt * m) <= 0.04f * (gt * m)) {
            return true;
        }
    }
    return false;
}

float ComputeBeatFMeasure(const std::vector<float>& det, const std::vector<float>& gt, float start_s = 5.0f) {
    std::vector<float> d, g;
    for (float t : det) if (t >= start_s) d.push_back(t);
    for (float t : gt) if (t >= start_s) g.push_back(t);
    if (d.empty() || g.empty()) return 0.0f;

    std::vector<bool> matched(g.size(), false);
    int tp = 0;
    for (float dt : d) {
        float best_err = 0.070f;
        int best_idx = -1;
        for (size_t j = 0; j < g.size(); ++j) {
            if (!matched[j]) {
                const float err = std::fabs(dt - g[j]);
                if (err <= best_err) {
                    best_err = err;
                    best_idx = static_cast<int>(j);
                }
            }
        }
        if (best_idx >= 0) {
            matched[static_cast<size_t>(best_idx)] = true;
            tp++;
        }
    }
    const float p = static_cast<float>(tp) / static_cast<float>(d.size());
    const float r = static_cast<float>(tp) / static_cast<float>(g.size());
    return (p + r > 1e-6f) ? (2.0f * p * r / (p + r)) : 0.0f;
}

const char* MapVibeToEvalLabel(deskbot::MusicVibe v) {
    return deskbot::MusicVibeToName(v);
}

#ifdef DESKBOT_HAVE_METER_API
const char* MapMeterToEvalLabel(deskbot::TimeSignature m) {
    return deskbot::TimeSignatureToName(m);
}
#else
const char* MapMeterToEvalLabel(const deskbot::MusicFrame&) {
    return "4/4"; // Baseline analyzer hardcodes 4 beats/bar
}
#endif

bool ReadWavFileMono24k(const char* path, std::vector<int16_t>& out_pcm) {
    FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    uint8_t hdr[44]{};
    if (std::fread(hdr, 1, 44, f) != 44 || std::memcmp(hdr, "RIFF", 4) != 0 ||
        std::memcmp(hdr + 8, "WAVE", 4) != 0) {
        std::fclose(f);
        return false;
    }
    const uint16_t ch = static_cast<uint16_t>(hdr[22] | (hdr[23] << 8));
    const uint32_t sr = static_cast<uint32_t>(hdr[24] | (hdr[25] << 8) | (hdr[26] << 16) | (hdr[27] << 24));
    const uint16_t bps = static_cast<uint16_t>(hdr[34] | (hdr[35] << 8));
    if (bps != 16 || ch == 0 || sr == 0) {
        std::fclose(f);
        return false;
    }

    std::vector<int16_t> raw;
    int16_t tmp[512];
    size_t n = 0;
    while ((n = std::fread(tmp, sizeof(int16_t), 512, f)) > 0) {
        raw.insert(raw.end(), tmp, tmp + n);
    }
    std::fclose(f);

    const size_t frames = raw.size() / ch;
    std::vector<int16_t> mono(frames, 0);
    for (size_t i = 0; i < frames; ++i) {
        int32_t acc = 0;
        for (uint16_t c = 0; c < ch; ++c) acc += raw[i * ch + c];
        mono[i] = static_cast<int16_t>(acc / ch);
    }

    if (sr == kRate) {
        out_pcm = std::move(mono);
        return true;
    }
    const size_t out_n = static_cast<size_t>(static_cast<double>(frames) * kRate / sr);
    out_pcm.resize(out_n);
    for (size_t i = 0; i < out_n; ++i) {
        const double src = static_cast<double>(i) * sr / kRate;
        const size_t idx = std::min(frames - 1U, static_cast<size_t>(src));
        out_pcm[i] = mono[idx];
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    if (argc >= 3 && std::strcmp(argv[1], "--wav") == 0) {
        const char* wav_path = argv[2];
        float gt_bpm = 0.0f;
        std::string gt_meter = "unknown";
        bool sim_mems = false;
        for (int a = 3; a < argc; ++a) {
            if (std::strcmp(argv[a], "--bpm") == 0 && a + 1 < argc) gt_bpm = std::strtof(argv[++a], nullptr);
            else if (std::strcmp(argv[a], "--meter") == 0 && a + 1 < argc) gt_meter = argv[++a];
            else if (std::strcmp(argv[a], "--mems") == 0) sim_mems = true;
        }
        std::vector<int16_t> pcm;
        if (!ReadWavFileMono24k(wav_path, pcm)) {
            std::fprintf(stderr, "Failed to load 16-bit WAV: %s\n", wav_path);
            return 1;
        }
        if (sim_mems) {
            std::vector<float> fbuf(pcm.size());
            for (size_t i = 0; i < pcm.size(); ++i) fbuf[i] = static_cast<float>(pcm[i]) / 32768.0f;
            ApplyMemsDegradation(fbuf, 0.0022f, 0.0008f, 0.00025f, 160.0f, -1.0f, 0.0f, 0x1234U);
            for (size_t i = 0; i < pcm.size(); ++i) {
                pcm[i] = static_cast<int16_t>(std::clamp(fbuf[i] * 32767.0f, -32767.0f, 32767.0f));
            }
        }
        deskbot::MusicAnalyzer az;
        az.Init(kRate);
        for (size_t off = 0; off + 240U <= pcm.size(); off += 240U) {
            az.PushPcm(pcm.data() + off, 240U, 1U);
        }
        const auto& mf = az.GetFrame();
#ifdef DESKBOT_HAVE_METER_API
        const char* det_meter = MapMeterToEvalLabel(mf.meter);
#else
        const char* det_meter = MapMeterToEvalLabel(mf);
#endif
        std::printf("WAV Eval | active=%d bpm=%.2f (gt=%.2f) meter=%s (gt=%s) vibe=%s score=%.2f\n",
                    mf.external_music_active ? 1 : 0, static_cast<double>(mf.bpm),
                    static_cast<double>(gt_bpm), det_meter, gt_meter.c_str(),
                    MapVibeToEvalLabel(mf.vibe), static_cast<double>(mf.music_score));
        return 0;
    }

    struct BenchCase {
        SynthSpec spec;
        TrackKind kind;
        uint32_t seed;
    };
    const BenchCase cases[] = {
        {{"Waltz 3/4 90",       "3/4", "waltz",    90.0f,  18.0f, -1.0f}, TrackKind::kWaltz34,        0x101U},
        {{"Waltz 3/4 150",      "3/4", "waltz",    150.0f, 18.0f, -1.0f}, TrackKind::kWaltz34,        0x102U},
        {{"Waltz 3/4 180",      "3/4", "waltz",    180.0f, 18.0f, -1.0f}, TrackKind::kWaltz34,        0x103U},
        {{"6/8 Ballad 72",      "6/8", "swing",    72.0f,  18.0f, -1.0f}, TrackKind::kCompound68,     0x104U},
        {{"6/8 Groove 112",     "6/8", "swing",    112.0f, 18.0f, -1.0f}, TrackKind::kCompound68,     0x105U},
        {{"4/4 Swing 120",      "4/4", "swing",    120.0f, 18.0f, -1.0f}, TrackKind::kSwing44,        0x106U},
        {{"EDM 4-on-floor 128", "4/4", "party",    128.0f, 18.0f, -1.0f}, TrackKind::kEdm4OnFloor,    0x107U},
        {{"Disco/Funk 116",     "4/4", "disco",    116.0f, 18.0f, -1.0f}, TrackKind::kDiscoFunk,      0x108U},
        {{"Pop Backbeat 105",   "4/4", "pop",      105.0f, 18.0f, -1.0f}, TrackKind::kPopBackbeat,    0x109U},
        {{"Rock Backbeat 142",  "4/4", "rock",     142.0f, 18.0f, -1.0f}, TrackKind::kRockBackbeat,   0x10AU},
        {{"HipHop/Lofi 80",     "4/4", "lofi",     80.0f,  18.0f, -1.0f}, TrackKind::kHipHopHalfTime, 0x10BU},
        {{"Acoustic NoKick 74", "4/4", "acoustic", 74.0f,  18.0f, -1.0f}, TrackKind::kAcousticNoKick, 0x10CU},
        {{"Reggaeton Dembow96", "4/4", "pop",      96.0f,  18.0f, -1.0f}, TrackKind::kReggaetonDembow,0x10DU},
        {{"March 2/4 136",      "2/4", "pop",      136.0f, 18.0f, -1.0f}, TrackKind::kMarch24,        0x10EU},
        {{"Medley 88->128",     "4/4", "pop",      128.0f, 24.0f, -1.0f}, TrackKind::kTempoMedley,    0x10FU},
        {{"MusicOn->Stop+Hum",  "4/4", "none",     115.0f, 16.0f,  8.0f}, TrackKind::kMusicThenStop,  0x110U},
    };

    int n_music = 0;
    int acc1_cnt = 0;
    int acc2_cnt = 0;
    int meter_cnt = 0;
    int genre_cnt = 0;
    float f1_sum = 0.0f;
    bool stop_ok = false;
    float stop_exit_s = 99.0f;

    std::printf("%-20s | %3s | %6s (%6s) | %4s %4s | %6s | %-5s(%-5s) | %-8s(%-8s) | %s\n",
                "Track", "Act", "EstBPM", "GT_BPM", "Acc1", "Acc2", "BeatF1", "Meter", "GT", "Vibe", "GT", "Note");
    std::printf("--------------------------------------------------------------------------------------------------------------\n");

    for (const auto& c : cases) {
        const auto tr = SynthesizeBenchTrack(c.spec, c.kind, c.seed);
        deskbot::MusicAnalyzer az;
        az.Init(kRate);

        std::vector<float> det_beats;
        bool was_active = false;
        bool exited_after_stop = false;
        float exit_lat = 99.0f;
        float end_bpm = 0.0f;
        std::string end_meter = "unknown";
        std::string end_vibe = "none";

        constexpr size_t kChunk = 240U;
        for (size_t off = 0; off + kChunk <= tr.pcm.size(); off += kChunk) {
            const float t_s = static_cast<float>(off + kChunk) / static_cast<float>(kRate);
            if (az.PushPcm(tr.pcm.data() + off, kChunk, 1U)) {
                const auto& mf = az.GetFrame();
                if (mf.external_music_active) was_active = true;
                if (mf.beat_hit && (c.spec.stop_at_s < 0.0f || t_s < c.spec.stop_at_s)) {
                    det_beats.push_back(t_s);
                }
                if (c.spec.stop_at_s > 0.0f && t_s >= c.spec.stop_at_s && was_active &&
                    !mf.external_music_active && !exited_after_stop) {
                    exited_after_stop = true;
                    exit_lat = t_s - c.spec.stop_at_s;
                }
            }
        }

        const auto& end_mf = az.GetFrame();
        end_bpm = end_mf.bpm;
        end_vibe = MapVibeToEvalLabel(end_mf.vibe);
#ifdef DESKBOT_HAVE_METER_API
        end_meter = MapMeterToEvalLabel(end_mf.meter);
#else
        end_meter = MapMeterToEvalLabel(end_mf);
#endif

        if (c.kind == TrackKind::kMusicThenStop) {
            stop_ok = (was_active && !end_mf.external_music_active && end_mf.bpm < 1.0f && exit_lat <= 5.5f);
            stop_exit_s = exit_lat;
            std::printf("%-20s | %3d | %6.1f (%6.1f) | %4s %4s | %6s | %-5s(%-5s) | %-8s(%-8s) | exit=%.2fs %s\n",
                        c.spec.name, end_mf.external_music_active ? 1 : 0,
                        static_cast<double>(end_bpm), static_cast<double>(c.spec.bpm_gt),
                        "-", "-", "-", end_meter.c_str(), c.spec.meter_gt,
                        end_vibe.c_str(), c.spec.vibe_gt,
                        static_cast<double>(exit_lat), stop_ok ? "PASS" : "STUCK!");
            continue;
        }

        n_music++;
        const bool a1 = was_active && MatchesAcc1(end_bpm, c.spec.bpm_gt);
        const bool a2 = was_active && MatchesAcc2(end_bpm, c.spec.bpm_gt);
        const float f1 = ComputeBeatFMeasure(det_beats, tr.beat_times_s,
                                             (c.kind == TrackKind::kTempoMedley) ? 14.0f : 5.0f);
        // For 2/4 March, accept either "2/4" or duple "4/4" only? Require exact "2/4" or note! Check exact:
        const bool mok = was_active && (end_meter == c.spec.meter_gt);
        const bool gok = was_active && (end_vibe == c.spec.vibe_gt);

        if (a1) acc1_cnt++;
        if (a2) acc2_cnt++;
        if (mok) meter_cnt++;
        if (gok) genre_cnt++;
        f1_sum += f1;

        std::printf("%-20s | %3d | %6.1f (%6.1f) | %4s %4s | %6.2f | %-5s(%-5s) | %-8s(%-8s) | score=%.2f\n",
                    c.spec.name, was_active ? 1 : 0,
                    static_cast<double>(end_bpm), static_cast<double>(c.spec.bpm_gt),
                    a1 ? "OK" : "NO", a2 ? "OK" : "NO",
                    static_cast<double>(f1),
                    end_meter.c_str(), c.spec.meter_gt,
                    end_vibe.c_str(), c.spec.vibe_gt,
                    static_cast<double>(end_mf.music_score));
    }

    std::printf("--------------------------------------------------------------------------------------------------------------\n");
    std::printf("SUMMARY (%d tracks + stop test): Acc1=%d/%d (%.1f%%), Acc2=%d/%d (%.1f%%), MeanBeatF1=%.3f, Meter=%d/%d (%.1f%%), Genre=%d/%d (%.1f%%), StopExit=%s (%.2fs)\n",
                n_music,
                acc1_cnt, n_music, 100.0 * acc1_cnt / std::max(1, n_music),
                acc2_cnt, n_music, 100.0 * acc2_cnt / std::max(1, n_music),
                static_cast<double>(f1_sum / std::max(1, n_music)),
                meter_cnt, n_music, 100.0 * meter_cnt / std::max(1, n_music),
                genre_cnt, n_music, 100.0 * genre_cnt / std::max(1, n_music),
                stop_ok ? "PASS" : "FAIL", static_cast<double>(stop_exit_s));
    return 0;
}
