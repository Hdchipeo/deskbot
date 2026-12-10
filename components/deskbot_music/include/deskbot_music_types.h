#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

#define DESKBOT_HAVE_METER_API 1

namespace deskbot {

enum class MusicDetectState : uint8_t {
    kIdleSilence = 0,
    kCandidate,
    kMusicActive,
    kHoldover,
    kSuspended
};

enum class TimeSignature : uint8_t {
    kUnknown = 0,
    k2_4,
    k3_4,
    k4_4,
    k6_8
};

enum class BeatSubdivision : uint8_t {
    kUnknown = 0,
    kBinary,
    kTernary,
    kSwing
};

enum class MusicVibe : uint8_t {
    kNone = 0,
    kLofiChill,      // 60..95 BPM, half-time / laid-back sub-bass
    kPopGroove,      // 88..128 BPM, balanced backbeat
    kNeonParty,      // 118..145 BPM, 4-on-the-floor EDM/House
    kDiscoFunk,      // 100..126 BPM, crisp bright 4-on-the-floor funk
    kRockEnergy,     // Backbeat crunch + bright hi-mid grit
    kAcousticDream,  // Slow/tonal acoustic/ballad, sparse kick
    kWaltz,          // 3/4 triple-meter waltz
    kSwingShuffle    // 6/8 or 4/4 swung/shuffle feel
};

enum class DanceStyle : uint8_t {
    kAuto = 0,
    kLofiSway,
    kPopBounce,
    kPartyFigure8,
    kFunkDoubleTap,
    kAcousticDrift,
    kWaltzGlide,
    kSwingSway,
    kCount
};

// Lock-free POD snapshot published at ~93.75 Hz from MusicAnalyzer -> Motion (50 Hz) & UI (60 Hz).
struct MusicFrame {
    uint32_t         seq = 0U;          // Monotonic counter for seqlock / change detection
    MusicDetectState state = MusicDetectState::kIdleSilence;
    MusicVibe        vibe = MusicVibe::kNone;
    TimeSignature    meter = TimeSignature::kUnknown;
    BeatSubdivision  subdivision = BeatSubdivision::kUnknown;
    float            music_score = 0.0f;// [0..1] fused classifier score
    float            bpm = 0.0f;        // Smoothed BPM (60..180), 0 when idle
    float            beat_conf = 0.0f;  // [0..1] tempo periodicity confidence
    float            beat_phase = 0.0f; // [0..1) continuous beat phase
    float            lead_phase = 0.0f; // [0..1) phase advanced by mechanical lead_ms
    float            bar_phase = 0.0f;  // [0..1) phase within current bar
    uint8_t          beats_per_bar = 4U;// Detected beats per bar (2, 3, or 4)
    uint8_t          bar_beat = 0U;     // 0..(beats_per_bar-1) locked to true downbeat
    uint16_t         beat_counter = 0U; // Running beat count (drives bar & phrase breathing)
    bool             beat_hit = false;  // True for 1 frame on downbeat crossing
    bool             is_downbeat = false; // True on beat 0 of bar
    float            bass_pulse = 0.0f; // [0..1] fast-attack / medium-decay kick envelope
    float            energy = 0.0f;     // [0..1] overall AGC-normalized music energy
    float            bands[5]{};        // [0..1] Sub, Bass, Mid, HiMid, High
    float            meter_conf = 0.0f; // [0..1] time-signature confidence
    float            swing_ratio = 0.50f; // ~0.50 straight, ~0.64..0.70 swing
    float            four_on_floor = 0.0f; // [0..1] steady kick on every beat
    float            backbeat = 0.0f;   // [0..1] beats 2 & 4 snare/mid accent strength
    float            genre_conf = 0.0f; // [0..1] margin of winning genre score
    bool             external_music_active = false; // True when kMusicActive or kHoldover
};

// Output pose from DanceEngine consumed by MotionEngine at 50 Hz.
struct DancePoseOut {
    float      pan_deg = 0.0f;
    float      tilt_deg = 0.0f;
    float      gaze_x = 0.0f;
    float      gaze_y = 0.0f;
    float      blend_alpha = 0.0f;   // 0 = no control, 1 = full control
    float      thermal_scale = 1.0f; // 1.0 nominal, attenuated down to 0.55 on thermal guard
    DanceStyle active_style = DanceStyle::kAuto;
    bool       in_phrase_rest = false;
};

// Persisted in NVS namespace "deskbot_music" (key "cfg_v1") with CRC32 integrity protection.
struct __attribute__((packed)) MusicConfigNvs {
    static constexpr uint32_t kMagic   = 0x44424D55U; // "DBMU"
    static constexpr uint16_t kVersion = 1U;

    uint32_t magic;
    uint16_t version;
    uint8_t  enabled;             // 1 = feature enabled
    uint8_t  auto_detect;         // 1 = auto-trigger from ambient mic in Idle
    uint8_t  sensitivity_pct;     // 0..100 (default 60)
    uint8_t  dance_intensity_pct; // 0..100 (default 80)
    uint8_t  preferred_style;     // DanceStyle (0 = Auto)
    uint8_t  show_bpm_badge;      // 1 = show circular-safe BPM pill
    uint8_t  max_continuous_min;  // 1..30 min before thermal chill derating (default 10)
    uint8_t  quiet_in_sleep;      // 1 = disable mic music detection in Power Save Sleep
    uint32_t crc32;
};

inline uint32_t ComputeMusicCrc32(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFU;
    for (size_t i = 0; i < len; ++i) {
        crc ^= static_cast<uint32_t>(data[i]);
        for (int bit = 0; bit < 8; ++bit) {
            const uint32_t mask = (crc & 1U) ? 0xEDB88320U : 0U;
            crc = (crc >> 1U) ^ mask;
        }
    }
    return ~crc;
}

inline MusicConfigNvs MakeDefaultMusicConfig() {
    MusicConfigNvs cfg{};
    cfg.magic = MusicConfigNvs::kMagic;
    cfg.version = MusicConfigNvs::kVersion;
    cfg.enabled = 1U;
    cfg.auto_detect = 1U;
    cfg.sensitivity_pct = 60U;
    cfg.dance_intensity_pct = 80U;
    cfg.preferred_style = static_cast<uint8_t>(DanceStyle::kAuto);
    cfg.show_bpm_badge = 1U;
    cfg.max_continuous_min = 10U;
    cfg.quiet_in_sleep = 1U;
    cfg.crc32 = ComputeMusicCrc32(reinterpret_cast<const uint8_t*>(&cfg),
                                  offsetof(MusicConfigNvs, crc32));
    return cfg;
}

inline void FinalizeMusicConfig(MusicConfigNvs& cfg) {
    cfg.magic = MusicConfigNvs::kMagic;
    cfg.version = MusicConfigNvs::kVersion;
    if (cfg.sensitivity_pct > 100U) cfg.sensitivity_pct = 100U;
    if (cfg.dance_intensity_pct > 100U) cfg.dance_intensity_pct = 100U;
    if (cfg.preferred_style >= static_cast<uint8_t>(DanceStyle::kCount)) {
        cfg.preferred_style = static_cast<uint8_t>(DanceStyle::kAuto);
    }
    if (cfg.max_continuous_min < 1U) cfg.max_continuous_min = 1U;
    if (cfg.max_continuous_min > 30U) cfg.max_continuous_min = 30U;
    cfg.enabled = (cfg.enabled != 0U) ? 1U : 0U;
    cfg.auto_detect = (cfg.auto_detect != 0U) ? 1U : 0U;
    cfg.show_bpm_badge = (cfg.show_bpm_badge != 0U) ? 1U : 0U;
    cfg.quiet_in_sleep = (cfg.quiet_in_sleep != 0U) ? 1U : 0U;
    cfg.crc32 = ComputeMusicCrc32(reinterpret_cast<const uint8_t*>(&cfg),
                                  offsetof(MusicConfigNvs, crc32));
}

inline bool ValidateMusicConfig(const MusicConfigNvs& cfg) {
    if (cfg.magic != MusicConfigNvs::kMagic || cfg.version != MusicConfigNvs::kVersion) {
        return false;
    }
    if (cfg.enabled > 1U || cfg.auto_detect > 1U || cfg.show_bpm_badge > 1U || cfg.quiet_in_sleep > 1U) {
        return false;
    }
    if (cfg.sensitivity_pct > 100U || cfg.dance_intensity_pct > 100U) {
        return false;
    }
    if (cfg.preferred_style >= static_cast<uint8_t>(DanceStyle::kCount)) {
        return false;
    }
    if (cfg.max_continuous_min < 1U || cfg.max_continuous_min > 30U) {
        return false;
    }
    const uint32_t expected =
        ComputeMusicCrc32(reinterpret_cast<const uint8_t*>(&cfg), offsetof(MusicConfigNvs, crc32));
    return expected == cfg.crc32;
}

inline const char* MusicDetectStateToName(MusicDetectState st) {
    switch (st) {
        case MusicDetectState::kIdleSilence: return "idle_silence";
        case MusicDetectState::kCandidate:   return "candidate";
        case MusicDetectState::kMusicActive: return "music_active";
        case MusicDetectState::kHoldover:    return "holdover";
        case MusicDetectState::kSuspended:   return "suspended";
    }
    return "idle_silence";
}

inline const char* TimeSignatureToName(TimeSignature m) {
    switch (m) {
        case TimeSignature::k2_4: return "2/4";
        case TimeSignature::k3_4: return "3/4";
        case TimeSignature::k4_4: return "4/4";
        case TimeSignature::k6_8: return "6/8";
        case TimeSignature::kUnknown:
        default: return "--";
    }
}

inline const char* BeatSubdivisionToName(BeatSubdivision s) {
    switch (s) {
        case BeatSubdivision::kBinary:  return "binary";
        case BeatSubdivision::kTernary: return "ternary";
        case BeatSubdivision::kSwing:   return "swing";
        case BeatSubdivision::kUnknown:
        default: return "unk";
    }
}

inline const char* MusicVibeToName(MusicVibe vibe) {
    switch (vibe) {
        case MusicVibe::kNone:          return "none";
        case MusicVibe::kLofiChill:     return "lofi";
        case MusicVibe::kPopGroove:     return "pop";
        case MusicVibe::kNeonParty:     return "party";
        case MusicVibe::kDiscoFunk:     return "disco";
        case MusicVibe::kRockEnergy:    return "rock";
        case MusicVibe::kAcousticDream: return "acoustic";
        case MusicVibe::kWaltz:         return "waltz";
        case MusicVibe::kSwingShuffle:  return "swing";
    }
    return "none";
}

inline const char* DanceStyleToName(DanceStyle style) {
    static constexpr const char* kNames[static_cast<uint8_t>(DanceStyle::kCount)] = {
        "auto", "lofi", "pop", "party", "funk", "acoustic", "waltz", "swing"
    };
    const uint8_t idx = static_cast<uint8_t>(style);
    return (idx < static_cast<uint8_t>(DanceStyle::kCount)) ? kNames[idx] : "auto";
}

inline DanceStyle DanceStyleFromName(const char* name) {
    if (name == nullptr) {
        return DanceStyle::kAuto;
    }
    if (std::strcmp(name, "lofi") == 0 || std::strcmp(name, "lofi_sway") == 0) {
        return DanceStyle::kLofiSway;
    }
    if (std::strcmp(name, "pop") == 0 || std::strcmp(name, "pop_bounce") == 0) {
        return DanceStyle::kPopBounce;
    }
    if (std::strcmp(name, "party") == 0 || std::strcmp(name, "party_figure8") == 0) {
        return DanceStyle::kPartyFigure8;
    }
    if (std::strcmp(name, "funk") == 0 || std::strcmp(name, "disco") == 0 ||
        std::strcmp(name, "funk_double_tap") == 0) {
        return DanceStyle::kFunkDoubleTap;
    }
    if (std::strcmp(name, "acoustic") == 0 || std::strcmp(name, "acoustic_drift") == 0) {
        return DanceStyle::kAcousticDrift;
    }
    if (std::strcmp(name, "waltz") == 0 || std::strcmp(name, "waltz_glide") == 0) {
        return DanceStyle::kWaltzGlide;
    }
    if (std::strcmp(name, "swing") == 0 || std::strcmp(name, "swing_sway") == 0) {
        return DanceStyle::kSwingSway;
    }
    return DanceStyle::kAuto;
}

} // namespace deskbot
