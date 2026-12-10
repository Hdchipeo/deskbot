#pragma once

#include "deskbot_audio_types.h"
#include "deskbot_eyes_types.h"
#include "deskbot_motion_types.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace deskbot {

enum class ScenarioCategory : uint8_t {
    kHoliday = 0,
    kMusic,
    kFood,
    kRelax,
    kWorkSearch,
    kWeather,
    kIdlePlay,
    kUtility
};

enum class ScenarioId : uint8_t {
    kNone = 0,
    // Holidays
    kChristmas,
    kTetNewYear,
    kBirthday,
    // Music
    kMusicGroove,
    // Food & Drink
    kCoffeeBreak,
    kYummyFood,
    // Relax / Chill
    kBeachChill,
    kMovieNight,
    kSpaMassage,
    // Search & Thinking
    kWebSearch,
    kCodingPc,
    kDeepThinking,
    // Weather
    kWeatherRain,
    kWeatherHotSun,
    kWeatherSnowCold,
    kWeatherStorm,
    kWeatherCloudy,
    // Idle Play & Fun
    kIdleButterfly,
    kIdleCatWalk,
    kIdleBouncingBall,
    kIdlePeekaboo,
    kIdleYawnStretch,
    kIdleDogPlay,
    kIdleFishSwim,
    kIdleGaming,
    // Utility & Hardware
    kPomodoroFocus,
    kBatteryCharging,
    kImuDizzy,
    // Music Vibe Modes (Phase 3 Music-Reactive)
    kMusicLofiChill,
    kMusicDiscoRetro,
    kMusicRockEnergy,
    kMusicAcousticDream,
    kMusicWaltzGrace,
    kMusicSwingGroove,
    kCount
};

static constexpr ScenarioId kCustomScenarioId = static_cast<ScenarioId>(254);

enum class IconType : uint8_t {
    kNone = 0,
    // Vector & Glowing Neon Icons
    kChristmasTree,
    kSantaHat,
    kLantern,
    kBirthdayCake,
    kMusicNote,
    kEqualizer,
    kHeadphones,
    kCoffeeCup,
    kFoodBowl,
    kSun,
    kCloud,
    kLightning,
    kUmbrella,
    kFan,
    kWave,
    kPopcorn,
    kMagnifier,
    kLaptop,
    kThoughtBubbles,
    kLightbulb,
    kButterfly,
    kMiniCat,
    kToyBall,
    kHourglass,
    kBatteryBolt,
    kDizzyStars,
    kNeonHeart,
    kNeonBolt,
    kNeonStar,
    kNeonWifi,
    kNeonMoon,
    kKawaiiAnger,
    // 16x16 2-Frame Pixel Art Sprites
    kPixSanta,
    kPixCat,
    kPixDog,
    kPixButterfly,
    kPixGhost,
    kPixCoffee,
    kPixRamen,
    kPixMusicNote,
    kPixMagnifier,
    kPixLaptop,
    kPixSun,
    kPixRainCloud,
    kPixCake,
    kPixGamePad,
    kPixFish,
    kPixHeart,
    // Music-Reactive Vector & Glowing Neon Icons
    kVinylDisc,
    kDiscoBall,
    kSpeakerSub,
    kSoundWave,
    kNeonSpotlight,
    // Music-Reactive 16x16 2-Frame Pixel Art Sprites
    kPixVinyl,
    kPixBoombox,
    kPixGuitar,
    kPixDiscoBall,
    kPixDjDeck,
    kCount
};

enum class PropPathType : uint8_t {
    kStatic = 0,
    kBobVertical,
    kSwayHorizontal,
    kOrbit,
    kFigure8,
    kTraverseLR,
    kBouncePhysics,
    kScanLR,
    kPulseOnly,
    kRiseLoop,
    kBeatBounce,
    kBeatSway
};

enum class ParticleType : uint8_t {
    kNone = 0,
    kSnow,
    kRain,
    kMusicNotes,
    kSteam,
    kBubbles,
    kSparkles,
    kSweatDrops,
    kHearts,
    kFireworks,
    kBeatRings,
    kDiscoConfetti,
    kSakuraPetals,
    kEmbers,
    kStarsDrift,
    kMatrixRain,
    kQuestionMarks,
    kZzzFloat
};

enum class ScenarioContextMode : uint8_t {
    kFull = 0,        // Idle / end of speech: full eyes + props + servo + SFX
    kTalkOverlay = 1, // During Speaking: preserves lip-sync RMS & suppresses SFX, light motion
    kListenQuiet = 2  // During Listening/Thinking: visual props/particles only (no servo, no SFX)
};

inline void ExtractScenarioFamily(const char* name, char* out_family, size_t out_sz) {
    if (out_family == nullptr || out_sz == 0U) {
        return;
    }
    out_family[0] = '\0';
    if (name == nullptr || name[0] == '\0') {
        return;
    }
    const size_t nlen = std::strlen(name);
    size_t copy_len = nlen;
    const char* marker = std::strstr(name, "__v");
    while (marker != nullptr) {
        const char* next = std::strstr(marker + 3, "__v");
        if (next == nullptr) {
            break;
        }
        marker = next;
    }
    if (marker != nullptr && marker > name && marker[3] != '\0') {
        bool all_digits = true;
        for (const char* p = marker + 3; *p != '\0'; ++p) {
            if (*p < '0' || *p > '9') {
                all_digits = false;
                break;
            }
        }
        if (all_digits) {
            copy_len = static_cast<size_t>(marker - name);
        }
    }
    if (copy_len >= out_sz) {
        copy_len = out_sz - 1U;
    }
    std::memcpy(out_family, name, copy_len);
    out_family[copy_len] = '\0';
}

enum class WeatherCondition : uint8_t {
    kUnknown = 0,
    kSunny,
    kHot,
    kCloudy,
    kRain,
    kStorm,
    kSnow,
    kCold,
    kCount
};

// Persisted in NVS namespace "deskbot_scen" with CRC32 integrity verification.
struct WeatherStateNvs {
    uint32_t magic;         // 0x44425754 ("DBWT")
    uint16_t version;       // 1
    uint8_t  condition;     // WeatherCondition
    int8_t   temp_c;        // -40..+60 deg C
    uint32_t updated_epoch; // Unix timestamp (0 in simulator)
    uint32_t crc32;
};

static constexpr uint32_t kWeatherNvsMagic   = 0x44425754U;
static constexpr uint16_t kWeatherNvsVersion = 1U;

inline uint32_t ComputeScenarioCrc32(const uint8_t* data, size_t len) {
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

inline WeatherStateNvs MakeDefaultWeatherState() {
    WeatherStateNvs w{};
    w.magic = kWeatherNvsMagic;
    w.version = kWeatherNvsVersion;
    w.condition = static_cast<uint8_t>(WeatherCondition::kUnknown);
    w.temp_c = 26;
    w.updated_epoch = 0;
    w.crc32 = ComputeScenarioCrc32(reinterpret_cast<const uint8_t*>(&w), offsetof(WeatherStateNvs, crc32));
    return w;
}

inline void FinalizeWeatherState(WeatherStateNvs& w) {
    w.magic = kWeatherNvsMagic;
    w.version = kWeatherNvsVersion;
    w.crc32 = ComputeScenarioCrc32(reinterpret_cast<const uint8_t*>(&w), offsetof(WeatherStateNvs, crc32));
}

inline bool ValidateWeatherState(const WeatherStateNvs& w) {
    if (w.magic != kWeatherNvsMagic || w.version != kWeatherNvsVersion) {
        return false;
    }
    if (w.condition >= static_cast<uint8_t>(WeatherCondition::kCount)) {
        return false;
    }
    if (w.temp_c < -50 || w.temp_c > 70) {
        return false;
    }
    const uint32_t expected =
        ComputeScenarioCrc32(reinterpret_cast<const uint8_t*>(&w), offsetof(WeatherStateNvs, crc32));
    return expected == w.crc32;
}

inline ScenarioId ScenarioIdForWeather(WeatherCondition cond, int8_t temp_c) {
    switch (cond) {
        case WeatherCondition::kRain:
            return ScenarioId::kWeatherRain;
        case WeatherCondition::kStorm:
            return ScenarioId::kWeatherStorm;
        case WeatherCondition::kSnow:
        case WeatherCondition::kCold:
            return ScenarioId::kWeatherSnowCold;
        case WeatherCondition::kHot:
            return ScenarioId::kWeatherHotSun;
        case WeatherCondition::kSunny:
            return (temp_c >= 33) ? ScenarioId::kWeatherHotSun : ScenarioId::kWeatherHotSun;
        case WeatherCondition::kCloudy:
            return (temp_c <= 14) ? ScenarioId::kWeatherSnowCold : ScenarioId::kWeatherCloudy;
        case WeatherCondition::kUnknown:
        case WeatherCondition::kCount:
        default:
            return ScenarioId::kNone;
    }
}

// Data-driven Scenario Intermediate Representation (POD, zero heap pointers).
// Compatible with Phase 2 JSON/binary macOS Scenario Studio authoring tool.
struct EyeKeyframe {
    uint32_t        t_ms = 0;
    EmotionId       emotion = EmotionId::kNeutral;
    bool            override_gaze = false;
    float           gaze_x = 0.0f;
    float           gaze_y = 0.0f;
    int8_t          follow_prop_idx = -1; // -1: none, 0..5: dynamically gaze-track prop[idx]
    bool            use_mouth_override = false;
    KawaiiMouthType mouth_override = KawaiiMouthType::kNone;
};

struct ScenarioMotionKey {
    uint32_t t_ms = 0;
    float    pan_deg = 0.0f;
    float    tilt_deg = 0.0f;
    uint16_t duration_ms = 400;
    EaseType ease = EaseType::kMinJerk;
};

struct ScenarioAudioKey {
    uint32_t   t_ms = 0;
    SoundCueId cue = SoundCueId::kNone;
    uint8_t    volume_pct = 90U;
    int8_t     pitch_semitones = 0;
    char       asset[32]{}; // Optional SD audio asset relative path (e.g. "sfx/jingle.ogg")
};

struct PropTrack {
    IconType     icon = IconType::kNone;
    bool         foreground = true;
    uint32_t     color_hex = 0xFFFFFFU;
    uint32_t     accent_hex = 0x4CF2FFU;
    PropPathType path = PropPathType::kStatic;
    float        cx = 233.0f;
    float        cy = 233.0f;
    float        amp_x = 0.0f;
    float        amp_y = 0.0f;
    float        freq_hz = 0.5f;
    float        phase = 0.0f;
    float        scale = 1.0f;
    uint32_t     start_ms = 0;
    uint32_t     end_ms = 0; // 0 = active through full scenario duration
};

struct ParticleEmitterDef {
    ParticleType type = ParticleType::kNone;
    uint32_t     color_hex = 0xFFFFFFU;
    uint32_t     accent_hex = 0x4CF2FFU;
    float        origin_x = 233.0f;
    float        origin_y = 120.0f;
    float        spread_x = 180.0f;
    float        speed_y = 70.0f;
    uint8_t      count = 8;
    int8_t       attach_prop_idx = -1; // -1: fixed origin, 0..5: follow prop[idx]
};

static constexpr size_t kMaxEyeKeyframes    = 8;
static constexpr size_t kMaxMotionKeyframes = 8;
static constexpr size_t kMaxAudioKeyframes  = 8;
static constexpr size_t kMaxPropTracks      = 6;
static constexpr size_t kMaxEmitters        = 2;

struct ScenarioDef {
    ScenarioId       id = ScenarioId::kNone;
    char             name[32]{};
    ScenarioCategory category = ScenarioCategory::kIdlePlay;
    uint32_t         duration_ms = 7000;
    bool             loop = false;
    uint8_t          priority = 10;
    uint8_t          idle_weight = 10;
    bool             show_weather_badge = false;
    char             badge_text[32]{};

    EyeKeyframe        eye_keys[kMaxEyeKeyframes]{};
    uint8_t            eye_key_count = 0;

    ScenarioMotionKey  motion_keys[kMaxMotionKeyframes]{};
    uint8_t            motion_key_count = 0;

    ScenarioAudioKey   audio_keys[kMaxAudioKeyframes]{};
    uint8_t            audio_key_count = 0;

    PropTrack          props[kMaxPropTracks]{};
    uint8_t            prop_count = 0;

    ParticleEmitterDef emitters[kMaxEmitters]{};
    uint8_t            emitter_count = 0;

    char                tags[32]{}; // Optional comma-separated tags for SD catalog filtering
    char                media_asset[32]{}; // Optional SD media path (e.g. "gifs/santa.gif", "sprites/heart.png")
    uint8_t             media_placement = 0U; // 0=top, 1=center, 2=bottom
    char                family[24]{}; // Scenario family for variant pooling (e.g. "celebrate_win")
    ScenarioContextMode context_mode = ScenarioContextMode::kFull;
    char                bg_media_asset[40]{}; // Optional SD background media path placed behind eyes
    uint8_t             bg_media_opacity = 255U; // 0..255 opacity for background layer
};

inline const char* ScenarioToName(ScenarioId id) {
    static constexpr const char* kNames[static_cast<uint8_t>(ScenarioId::kCount)] = {
        "none",
        "christmas",
        "tet_new_year",
        "birthday",
        "music_groove",
        "coffee_break",
        "yummy_food",
        "beach_chill",
        "movie_night",
        "spa_massage",
        "web_search",
        "coding_pc",
        "deep_thinking",
        "weather_rain",
        "weather_hot_sun",
        "weather_snow_cold",
        "weather_storm",
        "weather_cloudy",
        "idle_butterfly",
        "idle_cat_walk",
        "idle_bouncing_ball",
        "idle_peekaboo",
        "idle_yawn_stretch",
        "idle_dog_play",
        "idle_fish_swim",
        "idle_gaming",
        "pomodoro_focus",
        "battery_charging",
        "imu_dizzy",
        "music_lofi_chill",
        "music_disco_retro",
        "music_rock_energy",
        "music_acoustic_dream",
        "music_waltz_grace",
        "music_swing_groove"
    };
    const uint8_t idx = static_cast<uint8_t>(id);
    return (idx < static_cast<uint8_t>(ScenarioId::kCount)) ? kNames[idx] : "none";
}

inline ScenarioId ScenarioFromName(const char* name) {
    if (name == nullptr) {
        return ScenarioId::kNone;
    }
    for (uint8_t i = 0; i < static_cast<uint8_t>(ScenarioId::kCount); ++i) {
        const auto id = static_cast<ScenarioId>(i);
        if (std::strcmp(name, ScenarioToName(id)) == 0) {
            return id;
        }
    }
    return ScenarioId::kNone;
}

inline const char* WeatherToName(WeatherCondition cond) {
    static constexpr const char* kNames[static_cast<uint8_t>(WeatherCondition::kCount)] = {
        "unknown", "sunny", "hot", "cloudy", "rain", "storm", "snow", "cold"
    };
    const uint8_t idx = static_cast<uint8_t>(cond);
    return (idx < static_cast<uint8_t>(WeatherCondition::kCount)) ? kNames[idx] : "unknown";
}

inline WeatherCondition WeatherFromName(const char* name) {
    if (name == nullptr) {
        return WeatherCondition::kUnknown;
    }
    for (uint8_t i = 0; i < static_cast<uint8_t>(WeatherCondition::kCount); ++i) {
        const auto c = static_cast<WeatherCondition>(i);
        if (std::strcmp(name, WeatherToName(c)) == 0) {
            return c;
        }
    }
    return WeatherCondition::kUnknown;
}

} // namespace deskbot
