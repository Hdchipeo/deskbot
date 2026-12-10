#pragma once

#include "deskbot_eyes_types.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace deskbot {

// Native 24 kHz mono sample rate matching ESP32-S3 BoxAudioCodec (ES8311 + ES7210) 1:1.
static constexpr uint32_t kAudioSampleRateHz = 24000U;

// Expressive sound cues blending 70% Living.AI EMO warmth + 30% R2-D2 playful chirps.
enum class SoundCueId : uint8_t {
    kNone = 0,

    // 21 Xiaozhi Protocol Emotions (mapped 1:1 with EmotionId)
    kEmoNeutral,
    kEmoHappy,
    kEmoLaughing,
    kEmoFunny,
    kEmoSad,
    kEmoAngry,
    kEmoCrying,
    kEmoLoving,
    kEmoEmbarrassed,
    kEmoSurprised,
    kEmoShocked,
    kEmoThinking,
    kEmoWinking,
    kEmoCool,
    kEmoRelaxed,
    kEmoDelicious,
    kEmoKissy,
    kEmoConfident,
    kEmoSleepy,
    kEmoSilly,
    kEmoConfused,

    // Living.AI EMO Petting, Touch & System Cues
    kBootGreeting,
    kWakeAck,
    kPetStart,
    kPetPurr,
    kPokeReact,
    kAckYes,
    kAckNo,
    kCurious,
    kError,
    kPowerUp,
    kSleepSigh,

    // Scenario-Synchronized Expressive Cues
    kHolidayJingle,
    kFireworkPop,
    kBirthdayTune,
    kGrooveBeat,
    kSteamSip,
    kYummyMunch,
    kOceanWave,
    kPopcornPop,
    kDataScan,
    kRainPlink,
    kThunderRumble,
    kShiverBrrr,
    kHotPant,
    kBounceBoing,
    kPeekabooHide,
    kPeekabooBoo,
    kYawnStretch,
    kCatMeow,
    kDogBark,
    kBubbleBlip,
    kArcadeBeep,
    kZenChime,
    kDizzySpin,

    // Micro-Interactions, Blink & Utility Cues (Phase 1)
    kEyeBlink,
    kEyeWink,
    kEyeLook,
    kSneeze,
    kGiggle,
    kSighRelief,
    kGaspWow,
    kIdeaDing,
    kDrumroll,
    kTaDa,
    kFailTrombone,
    kNotifyChime,
    kAlarmGentle,
    kWaterRemind,

    kCount
};

enum class PitchCurve : uint8_t {
    kLinear = 0,
    kExp,
    kArch,
    kDip,
    kSCurve
};

enum class FilterMode : uint8_t {
    kLowPass = 0,
    kBandPass
};

enum class ChirpWave : uint8_t {
    kSine = 0,
    kTriangle,
    kSoftSaw
};

enum class SynthMode : uint8_t {
    kEmoChirp = 0,
    kVoiceFormant
};

// Tiny-robot vocal-tract vowel targets (modeled after Living.AI EMO voice).
enum class VowelId : uint8_t {
    kAh = 0, // "ah"  (open warm /a/)
    kEe,     // "ee"  (bright cute /i/)
    kOo,     // "oo"  (rounded /u/, also /w/ glide start)
    kEh,     // "eh"  (mid front /e/, "yeah")
    kOh,     // "oh"  (rounded open /o/, "whoa")
    kUh,     // "uh"  (neutral "huh?" / "uh-oh")
    kMm      // "mm"  (nasal closed /m/, "mm-hmm")
};

// POD description of a single synthesized syllable (zero heap pointers).
struct SyllableDef {
    uint16_t   delay_ms;
    uint16_t   duration_ms;
    float      f_start_hz;
    float      f_mid_hz;
    float      f_end_hz;
    PitchCurve pitch_curve;
    float      fm_ratio;
    float      fm_index_start;
    float      fm_index_end;
    float      vib_hz;
    float      vib_depth_semi;
    float      am_hz;
    float      am_depth;
    float      noise_mix;
    float      filter_hz;
    float      filter_q;
    FilterMode filter_mode;
    uint16_t   attack_ms;
    uint16_t   release_ms;
    float      gain;

    // Klatt/Rosenberg vocal-tract formant parameters (used when synth_mode == kVoiceFormant)
    SynthMode  synth_mode;
    VowelId    vowel_start;
    VowelId    vowel_end;
    uint16_t   aspiration_ms;   // Pre-voicing /h/ breath burst before glottal cords engage
    float      formant_scale;   // ~1.20..1.30 (+20% EMO vocal-tract shift)
    float      robot_sheen;     // 0.0..0.35 subtle harmonic shimmer
    float      breathiness;     // 0.0..0.60 continuous soft breath mixed into vocal tract
    float      consonant_tail;  // 0.0..0.50 optional crisp breath release (/t/, /p/) at end

    // EMO Chirp ADSR + Comb Filter modulation scaling
    ChirpWave  wave;
    uint16_t   decay_ms;
    float      sustain_level;
    float      comb_wet_scale;  // 0.0..1.0 scales master 12.5 ms comb delay wet mix
};

struct PhraseDef {
    const SyllableDef* syllables;
    uint8_t            count;
};

// Persisted in NVS namespace "deskbot_audio" with CRC32 integrity verification.
struct AudioConfigNvs {
    uint32_t magic;            // 0x44424155 ("DBAU")
    uint16_t version;          // 1
    uint8_t  enabled;          // 1 = SFX active, 0 = muted
    uint8_t  volume_pct;       // 0..100 (default 75)
    uint8_t  idle_sfx_enabled; // 1 = soft IdleDirector SFX allowed
    uint8_t  idle_volume_pct;  // 0..100 relative idle scaling (default 55)
    uint8_t  quiet_in_sleep;   // 1 = mute idle SFX in Power Save Sleep (default 1)
    uint8_t  reserved;         // 0
    uint32_t crc32;
};

static constexpr uint32_t kAudioNvsMagic   = 0x44424155U;
static constexpr uint16_t kAudioNvsVersion = 1U;

inline uint32_t ComputeAudioCrc32(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFU;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            const uint32_t mask = (crc & 1U) ? 0xEDB88320U : 0U;
            crc = (crc >> 1) ^ mask;
        }
    }
    return ~crc;
}

inline AudioConfigNvs MakeDefaultAudioConfig() {
    AudioConfigNvs cfg{};
    cfg.magic = kAudioNvsMagic;
    cfg.version = kAudioNvsVersion;
    cfg.enabled = 1U;
    cfg.volume_pct = 75U;
    cfg.idle_sfx_enabled = 1U;
    cfg.idle_volume_pct = 55U;
    cfg.quiet_in_sleep = 1U;
    cfg.reserved = 0U;
    cfg.crc32 = ComputeAudioCrc32(reinterpret_cast<const uint8_t*>(&cfg), offsetof(AudioConfigNvs, crc32));
    return cfg;
}

inline void FinalizeAudioConfig(AudioConfigNvs& cfg) {
    cfg.magic = kAudioNvsMagic;
    cfg.version = kAudioNvsVersion;
    cfg.reserved = 0U;
    cfg.crc32 = ComputeAudioCrc32(reinterpret_cast<const uint8_t*>(&cfg), offsetof(AudioConfigNvs, crc32));
}

inline bool ValidateAudioConfig(const AudioConfigNvs& cfg) {
    if (cfg.magic != kAudioNvsMagic || cfg.version != kAudioNvsVersion) {
        return false;
    }
    if (cfg.volume_pct > 100U || cfg.idle_volume_pct > 100U) {
        return false;
    }
    if (cfg.enabled > 1U || cfg.idle_sfx_enabled > 1U || cfg.quiet_in_sleep > 1U) {
        return false;
    }
    const uint32_t expected =
        ComputeAudioCrc32(reinterpret_cast<const uint8_t*>(&cfg), offsetof(AudioConfigNvs, crc32));
    return expected == cfg.crc32;
}

inline SoundCueId SoundCueForEmotion(EmotionId emotion) {
    switch (emotion) {
        case EmotionId::kNeutral:     return SoundCueId::kEmoNeutral;
        case EmotionId::kHappy:       return SoundCueId::kEmoHappy;
        case EmotionId::kLaughing:    return SoundCueId::kEmoLaughing;
        case EmotionId::kFunny:       return SoundCueId::kEmoFunny;
        case EmotionId::kSad:         return SoundCueId::kEmoSad;
        case EmotionId::kAngry:       return SoundCueId::kEmoAngry;
        case EmotionId::kCrying:      return SoundCueId::kEmoCrying;
        case EmotionId::kLoving:      return SoundCueId::kEmoLoving;
        case EmotionId::kEmbarrassed: return SoundCueId::kEmoEmbarrassed;
        case EmotionId::kSurprised:   return SoundCueId::kEmoSurprised;
        case EmotionId::kShocked:     return SoundCueId::kEmoShocked;
        case EmotionId::kThinking:    return SoundCueId::kEmoThinking;
        case EmotionId::kWinking:     return SoundCueId::kEmoWinking;
        case EmotionId::kCool:        return SoundCueId::kEmoCool;
        case EmotionId::kRelaxed:     return SoundCueId::kEmoRelaxed;
        case EmotionId::kDelicious:   return SoundCueId::kEmoDelicious;
        case EmotionId::kKissy:       return SoundCueId::kEmoKissy;
        case EmotionId::kConfident:   return SoundCueId::kEmoConfident;
        case EmotionId::kSleepy:      return SoundCueId::kEmoSleepy;
        case EmotionId::kSilly:       return SoundCueId::kEmoSilly;
        case EmotionId::kConfused:    return SoundCueId::kEmoConfused;
        case EmotionId::kCount:
        default:                      return SoundCueId::kEmoNeutral;
    }
}

inline const char* SoundCueToName(SoundCueId id) {
    static constexpr const char* kNames[static_cast<uint8_t>(SoundCueId::kCount)] = {
        "none",
        "emo_neutral", "emo_happy", "emo_laughing", "emo_funny", "emo_sad", "emo_angry", "emo_crying",
        "emo_loving", "emo_embarrassed", "emo_surprised", "emo_shocked", "emo_thinking", "emo_winking",
        "emo_cool", "emo_relaxed", "emo_delicious", "emo_kissy", "emo_confident", "emo_sleepy",
        "emo_silly", "emo_confused",
        "boot_greeting", "wake_ack", "pet_start", "pet_purr", "poke_react",
        "ack_yes", "ack_no", "curious", "error", "power_up", "sleep_sigh",
        "holiday_jingle", "firework_pop", "birthday_tune", "groove_beat", "steam_sip", "yummy_munch",
        "ocean_wave", "popcorn_pop", "data_scan", "rain_plink", "thunder_rumble", "shiver_brrr",
        "hot_pant", "bounce_boing", "peekaboo_hide", "peekaboo_boo", "yawn_stretch", "cat_meow",
        "dog_bark", "bubble_blip", "arcade_beep", "zen_chime", "dizzy_spin",
        "eye_blink", "eye_wink", "eye_look", "sneeze", "giggle", "sigh_relief",
        "gasp_wow", "idea_ding", "drumroll", "ta_da", "fail_trombone",
        "notify_chime", "alarm_gentle", "water_remind"
    };
    const uint8_t idx = static_cast<uint8_t>(id);
    return (idx < static_cast<uint8_t>(SoundCueId::kCount)) ? kNames[idx] : "none";
}

inline SoundCueId SoundCueFromName(const char* name) {
    if (name == nullptr) {
        return SoundCueId::kNone;
    }
    for (uint8_t i = 0; i < static_cast<uint8_t>(SoundCueId::kCount); ++i) {
        const auto id = static_cast<SoundCueId>(i);
        if (std::strcmp(name, SoundCueToName(id)) == 0) {
            return id;
        }
    }
    return SoundCueId::kNone;
}

} // namespace deskbot
