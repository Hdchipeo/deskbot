#include "deskbot_scenario_engine.h"

#include <cstdio>
#include <cstring>

namespace deskbot {

namespace {

void CopyStr(char* dst, size_t dst_size, const char* src) {
    if (dst == nullptr || dst_size == 0) {
        return;
    }
    if (src == nullptr) {
        dst[0] = '\0';
        return;
    }
    std::snprintf(dst, dst_size, "%s", src);
}

void PopulateBuiltinScenario(ScenarioId id, ScenarioDef& s) {
    s = ScenarioDef{};
    switch (id) {
        // 0: None
        case ScenarioId::kNone: {
            s.id = ScenarioId::kNone;
            CopyStr(s.name, sizeof(s.name), "none");
            break;
        }

        // 1: Christmas (Pixel Santa + Glowing Neon Tree + Neon Star + Falling Snow)
        case ScenarioId::kChristmas: {
            s.id = ScenarioId::kChristmas;
            CopyStr(s.name, sizeof(s.name), "christmas");
            s.category = ScenarioCategory::kHoliday;
            s.duration_ms = 9000;
            s.loop = true;
            s.priority = 12;
            s.idle_weight = 14;
            s.eye_keys[0] = {0, EmotionId::kHappy, false, 0.0f, 0.0f, -1};
            s.eye_keys[1] = {4500, EmotionId::kLoving, false, 0.0f, 0.0f, -1};
            s.eye_key_count = 2;
            s.motion_keys[0] = {0, -10.0f, 5.0f, 700, EaseType::kMinJerk};
            s.motion_keys[1] = {3000, 10.0f, 8.0f, 900, EaseType::kMinJerk};
            s.motion_keys[2] = {6000, 0.0f, 2.0f, 700, EaseType::kMinJerk};
            s.motion_key_count = 3;
            s.props[0] = {IconType::kChristmasTree, true, 0x26D07CU, 0xFFE66DU, PropPathType::kSwayHorizontal, 355.0f, 330.0f, 5.0f, 0.0f, 0.45f, 0.0f, 1.0f, 0, 0};
            s.props[1] = {IconType::kPixSanta, true, 0xFF4757U, 0xFFFFFFU, PropPathType::kBobVertical, 128.0f, 102.0f, 0.0f, 6.0f, 0.7f, 0.0f, 1.05f, 0, 0};
            s.props[2] = {IconType::kNeonStar, true, 0xFFE66DU, 0xFFF6A8U, PropPathType::kPulseOnly, 344.0f, 102.0f, 0.0f, 0.0f, 0.6f, 0.0f, 0.85f, 0, 0};
            s.prop_count = 3;
            s.emitters[0] = {ParticleType::kSnow, 0xEAF6FFU, 0x9AD9FFU, 233.0f, 45.0f, 195.0f, 58.0f, 12, -1};
            s.emitter_count = 1;
            s.audio_keys[0] = {150,  SoundCueId::kHolidayJingle, 90U, 0};
            s.audio_keys[1] = {3000, SoundCueId::kEmoHappy,      82U, 2};
            s.audio_keys[2] = {4600, SoundCueId::kEmoLoving,     84U, 0};
            s.audio_keys[3] = {6500, SoundCueId::kHolidayJingle, 84U, -2};
            s.audio_key_count = 4;
            break;
        }

        // 2: Tet / Lunar New Year (Glowing Lanterns + Neon Star + Fireworks)
        case ScenarioId::kTetNewYear: {
            s.id = ScenarioId::kTetNewYear;
            CopyStr(s.name, sizeof(s.name), "tet_new_year");
            s.category = ScenarioCategory::kHoliday;
            s.duration_ms = 9000;
            s.loop = true;
            s.priority = 12;
            s.idle_weight = 10;
            s.eye_keys[0] = {0, EmotionId::kLaughing, false, 0.0f, 0.0f, -1};
            s.eye_keys[1] = {4500, EmotionId::kHappy, false, 0.0f, 0.0f, -1};
            s.eye_key_count = 2;
            s.motion_keys[0] = {0, -8.0f, 8.0f, 550, EaseType::kMinJerk};
            s.motion_keys[1] = {2500, 8.0f, 8.0f, 650, EaseType::kMinJerk};
            s.motion_keys[2] = {5500, 0.0f, 4.0f, 650, EaseType::kMinJerk};
            s.motion_key_count = 3;
            s.props[0] = {IconType::kLantern, true, 0xFF3B4EU, 0xFFD166U, PropPathType::kSwayHorizontal, 102.0f, 118.0f, 5.0f, 0.0f, 0.45f, 0.0f, 0.95f, 0, 0};
            s.props[1] = {IconType::kLantern, true, 0xFF3B4EU, 0xFFD166U, PropPathType::kSwayHorizontal, 364.0f, 118.0f, 5.0f, 0.0f, 0.45f, 1.5f, 0.95f, 0, 0};
            s.props[2] = {IconType::kNeonStar, true, 0xFFE66DU, 0xFF5E7EU, PropPathType::kPulseOnly, 233.0f, 88.0f, 0.0f, 0.0f, 0.7f, 0.0f, 0.85f, 0, 0};
            s.prop_count = 3;
            s.emitters[0] = {ParticleType::kFireworks, 0xFFD166U, 0xFF5E7EU, 233.0f, 100.0f, 120.0f, 45.0f, 12, -1};
            s.emitter_count = 1;
            s.audio_keys[0] = {120,  SoundCueId::kFireworkPop,   92U, 0};
            s.audio_keys[1] = {2600, SoundCueId::kFireworkPop,   86U, 2};
            s.audio_keys[2] = {4800, SoundCueId::kEmoLaughing,   84U, 0};
            s.audio_keys[3] = {6800, SoundCueId::kEmoHappy,      82U, 0};
            s.audio_key_count = 4;
            break;
        }

        // 3: Birthday Party (Pixel Cake + Neon Heart + Neon Star + Confetti)
        case ScenarioId::kBirthday: {
            s.id = ScenarioId::kBirthday;
            CopyStr(s.name, sizeof(s.name), "birthday");
            s.category = ScenarioCategory::kHoliday;
            s.duration_ms = 8500;
            s.loop = true;
            s.priority = 12;
            s.idle_weight = 8;
            s.eye_keys[0] = {0, EmotionId::kLaughing, false, 0.0f, 0.0f, -1};
            s.eye_keys[1] = {3800, EmotionId::kLoving, false, 0.0f, 0.0f, -1};
            s.eye_key_count = 2;
            s.motion_keys[0] = {0, 0.0f, 10.0f, 450, EaseType::kMinJerk};
            s.motion_keys[1] = {2000, -12.0f, 6.0f, 600, EaseType::kMinJerk};
            s.motion_keys[2] = {4500, 12.0f, 6.0f, 600, EaseType::kMinJerk};
            s.motion_key_count = 3;
            s.props[0] = {IconType::kPixCake, true, 0xFFB5D8U, 0xFF6B9DU, PropPathType::kBobVertical, 233.0f, 350.0f, 0.0f, 5.0f, 0.8f, 0.0f, 1.15f, 0, 0};
            s.props[1] = {IconType::kNeonHeart, true, 0xFF6BB5U, 0xFFE0F0U, PropPathType::kBobVertical, 122.0f, 108.0f, 0.0f, 7.0f, 0.7f, 0.0f, 0.85f, 0, 0};
            s.props[2] = {IconType::kNeonStar, true, 0xFFE66DU, 0xFFFFFFU, PropPathType::kPulseOnly, 344.0f, 108.0f, 0.0f, 0.0f, 0.8f, 0.0f, 0.85f, 0, 0};
            s.prop_count = 3;
            s.emitters[0] = {ParticleType::kFireworks, 0x4CF2FFU, 0xFFE66DU, 233.0f, 95.0f, 140.0f, 55.0f, 12, -1};
            s.emitter_count = 1;
            s.audio_keys[0] = {150,  SoundCueId::kBirthdayTune,  92U, 0};
            s.audio_keys[1] = {3850, SoundCueId::kEmoLoving,     84U, 0};
            s.audio_keys[2] = {5900, SoundCueId::kFireworkPop,   84U, 2};
            s.audio_key_count = 3;
            break;
        }

        // 4: Music Groove / Neon Party (Beat-Bounce Headphones + Live 5-Band EQ + Subwoofer + Beat Rings)
        case ScenarioId::kMusicGroove: {
            s.id = ScenarioId::kMusicGroove;
            CopyStr(s.name, sizeof(s.name), "music_groove");
            s.category = ScenarioCategory::kMusic;
            s.duration_ms = 9000;
            s.loop = true;
            s.priority = 12;
            s.idle_weight = 22;
            s.eye_keys[0] = {0, EmotionId::kHappy, false, 0.0f, 0.0f, -1, true, KawaiiMouthType::kOpenLaugh};
            s.eye_keys[1] = {3000, EmotionId::kCool, false, 0.0f, 0.0f, -1, true, KawaiiMouthType::kSmileArc};
            s.eye_keys[2] = {6000, EmotionId::kLaughing, false, 0.0f, 0.0f, -1, true, KawaiiMouthType::kOpenLaugh};
            s.eye_key_count = 3;
            s.motion_keys[0] = {0, -10.0f, 6.0f, 450, EaseType::kMinJerk};
            s.motion_keys[1] = {1500, 10.0f, 2.0f, 450, EaseType::kMinJerk};
            s.motion_keys[2] = {3000, -10.0f, 7.0f, 450, EaseType::kMinJerk};
            s.motion_keys[3] = {4500, 10.0f, 2.0f, 450, EaseType::kMinJerk};
            s.motion_keys[4] = {6000, 0.0f, 5.0f, 500, EaseType::kMinJerk};
            s.motion_key_count = 5;
            s.props[0] = {IconType::kHeadphones, true, 0x3CE8B5U, 0x4CF2FFU, PropPathType::kBeatBounce, 233.0f, 84.0f, 0.0f, 7.0f, 1.4f, 0.0f, 0.92f, 0, 0};
            s.props[1] = {IconType::kEqualizer, true, 0x4CF2FFU, 0xFF4FD8U, PropPathType::kStatic, 233.0f, 354.0f, 0.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0, 0};
            s.props[2] = {IconType::kSpeakerSub, true, 0xFF4FD8U, 0x4CF2FFU, PropPathType::kBeatBounce, 366.0f, 134.0f, 0.0f, 6.0f, 1.2f, 0.0f, 0.78f, 0, 0};
            s.props[3] = {IconType::kPixDjDeck, true, 0x3CE8B5U, 0xFFE66DU, PropPathType::kBeatSway, 100.0f, 134.0f, 6.0f, 0.0f, 0.8f, 0.0f, 0.95f, 0, 0};
            s.prop_count = 4;
            s.emitters[0] = {ParticleType::kBeatRings, 0x4CF2FFU, 0xFF4FD8U, 233.0f, 233.0f, 120.0f, 0.0f, 4, -1};
            s.emitter_count = 1;
            s.audio_keys[0] = {120,  SoundCueId::kGrooveBeat,    88U, 0};
            s.audio_keys[1] = {2600, SoundCueId::kGrooveBeat,    84U, 2};
            s.audio_keys[2] = {4900, SoundCueId::kEmoRelaxed,    78U, 0};
            s.audio_keys[3] = {6600, SoundCueId::kEmoCool,       86U, 0};
            s.audio_key_count = 4;
            break;
        }

        // 5: Coffee Break (Pixel Coffee Cup + Steam)
        case ScenarioId::kCoffeeBreak: {
            s.id = ScenarioId::kCoffeeBreak;
            CopyStr(s.name, sizeof(s.name), "coffee_break");
            s.category = ScenarioCategory::kFood;
            s.duration_ms = 8000;
            s.loop = true;
            s.priority = 11;
            s.idle_weight = 18;
            s.eye_keys[0] = {0, EmotionId::kDelicious, true, 0.35f, 0.35f, 0};
            s.eye_keys[1] = {4000, EmotionId::kRelaxed, false, 0.0f, 0.0f, -1};
            s.eye_key_count = 2;
            s.motion_keys[0] = {0, 12.0f, -4.0f, 700, EaseType::kMinJerk};
            s.motion_keys[1] = {4000, 4.0f, 3.0f, 800, EaseType::kMinJerk};
            s.motion_key_count = 2;
            s.props[0] = {IconType::kPixCoffee, true, 0xD4A373U, 0xFFF3E0U, PropPathType::kBobVertical, 344.0f, 336.0f, 0.0f, 4.0f, 0.5f, 0.0f, 1.15f, 0, 0};
            s.prop_count = 1;
            s.emitters[0] = {ParticleType::kSteam, 0xFFFFFFU, 0xFFE8D6U, 344.0f, 295.0f, 24.0f, -42.0f, 8, 0};
            s.emitter_count = 1;
            s.audio_keys[0] = {200,  SoundCueId::kSteamSip,      84U, 0};
            s.audio_keys[1] = {2500, SoundCueId::kEmoDelicious,  80U, 0};
            s.audio_keys[2] = {4300, SoundCueId::kEmoRelaxed,    78U, 0};
            s.audio_keys[3] = {6100, SoundCueId::kSteamSip,      76U, -2};
            s.audio_key_count = 4;
            break;
        }

        // 6: Yummy Food (Pixel Ramen Bowl + Steam + Kawaii Delicious Eyes)
        case ScenarioId::kYummyFood: {
            s.id = ScenarioId::kYummyFood;
            CopyStr(s.name, sizeof(s.name), "yummy_food");
            s.category = ScenarioCategory::kFood;
            s.duration_ms = 8000;
            s.loop = true;
            s.priority = 11;
            s.idle_weight = 14;
            s.eye_keys[0] = {0, EmotionId::kDelicious, true, 0.0f, 0.35f, 0};
            s.eye_keys[1] = {4500, EmotionId::kHappy, false, 0.0f, 0.0f, -1};
            s.eye_key_count = 2;
            s.motion_keys[0] = {0, -8.0f, -6.0f, 500, EaseType::kMinJerk};
            s.motion_keys[1] = {2000, 8.0f, -4.0f, 500, EaseType::kMinJerk};
            s.motion_keys[2] = {4500, 0.0f, 4.0f, 600, EaseType::kMinJerk};
            s.motion_key_count = 3;
            s.props[0] = {IconType::kPixRamen, true, 0xFF5E7EU, 0xFFE66DU, PropPathType::kBobVertical, 233.0f, 352.0f, 0.0f, 4.0f, 0.7f, 0.0f, 1.15f, 0, 0};
            s.prop_count = 1;
            s.emitters[0] = {ParticleType::kSteam, 0xFFF3E0U, 0xFFD166U, 233.0f, 305.0f, 30.0f, -40.0f, 8, 0};
            s.emitter_count = 1;
            s.audio_keys[0] = {180,  SoundCueId::kYummyMunch,    88U, 0};
            s.audio_keys[1] = {2300, SoundCueId::kEmoDelicious,  84U, 0};
            s.audio_keys[2] = {4500, SoundCueId::kEmoHappy,      82U, 0};
            s.audio_keys[3] = {6100, SoundCueId::kYummyMunch,    82U, 2};
            s.audio_key_count = 4;
            break;
        }

        // 7: Beach Chill (Neon Ocean Waves + Pixel Sun + Cool Shades)
        case ScenarioId::kBeachChill: {
            s.id = ScenarioId::kBeachChill;
            CopyStr(s.name, sizeof(s.name), "beach_chill");
            s.category = ScenarioCategory::kRelax;
            s.duration_ms = 9000;
            s.loop = true;
            s.priority = 11;
            s.idle_weight = 15;
            s.eye_keys[0] = {0, EmotionId::kCool, false, 0.0f, 0.0f, -1};
            s.eye_keys[1] = {4500, EmotionId::kRelaxed, false, 0.0f, 0.0f, -1};
            s.eye_key_count = 2;
            s.motion_keys[0] = {0, -14.0f, 6.0f, 900, EaseType::kMinJerk};
            s.motion_keys[1] = {4500, 14.0f, 6.0f, 900, EaseType::kMinJerk};
            s.motion_key_count = 2;
            s.props[0] = {IconType::kWave, false, 0x1CA8E8U, 0x70E4FFU, PropPathType::kSwayHorizontal, 233.0f, 368.0f, 18.0f, 0.0f, 0.35f, 0.0f, 1.35f, 0, 0};
            s.props[1] = {IconType::kPixSun, true, 0xFF9F1CU, 0xFFE66DU, PropPathType::kPulseOnly, 356.0f, 102.0f, 0.0f, 0.0f, 0.4f, 0.0f, 1.05f, 0, 0};
            s.prop_count = 2;
            s.audio_keys[0] = {150,  SoundCueId::kOceanWave,     82U, 0};
            s.audio_keys[1] = {2800, SoundCueId::kEmoCool,       80U, 0};
            s.audio_keys[2] = {4600, SoundCueId::kEmoRelaxed,    78U, 0};
            s.audio_keys[3] = {6500, SoundCueId::kOceanWave,     76U, -2};
            s.audio_key_count = 4;
            break;
        }

        // 8: Movie Night (Popcorn + Neon Star + Focused Eyes)
        case ScenarioId::kMovieNight: {
            s.id = ScenarioId::kMovieNight;
            CopyStr(s.name, sizeof(s.name), "movie_night");
            s.category = ScenarioCategory::kRelax;
            s.duration_ms = 9000;
            s.loop = true;
            s.priority = 11;
            s.idle_weight = 14;
            s.eye_keys[0] = {0, EmotionId::kSurprised, true, 0.0f, -0.15f, -1};
            s.eye_keys[1] = {3000, EmotionId::kLaughing, true, 0.1f, -0.1f, -1};
            s.eye_keys[2] = {6200, EmotionId::kHappy, true, -0.1f, -0.1f, -1};
            s.eye_key_count = 3;
            s.motion_keys[0] = {0, 0.0f, 4.0f, 600, EaseType::kMinJerk};
            s.motion_keys[1] = {3000, -6.0f, 8.0f, 500, EaseType::kMinJerk};
            s.motion_keys[2] = {6200, 6.0f, 3.0f, 600, EaseType::kMinJerk};
            s.motion_key_count = 3;
            s.props[0] = {IconType::kPopcorn, true, 0xFF4757U, 0xFFFFFFU, PropPathType::kBobVertical, 118.0f, 340.0f, 0.0f, 5.0f, 0.9f, 0.0f, 0.95f, 0, 0};
            s.prop_count = 1;
            s.emitters[0] = {ParticleType::kSparkles, 0x8CE8FFU, 0xFFF6A8U, 233.0f, 85.0f, 150.0f, 18.0f, 8, -1};
            s.emitter_count = 1;
            s.audio_keys[0] = {150,  SoundCueId::kPopcornPop,    86U, 0};
            s.audio_keys[1] = {3050, SoundCueId::kEmoLaughing,   84U, 0};
            s.audio_keys[2] = {6250, SoundCueId::kEmoHappy,      80U, 0};
            s.audio_key_count = 3;
            break;
        }

        // 9: Spa / Massage (Relaxed Kawaii Eyes + Glowing Bubbles + Neon Heart)
        case ScenarioId::kSpaMassage: {
            s.id = ScenarioId::kSpaMassage;
            CopyStr(s.name, sizeof(s.name), "spa_massage");
            s.category = ScenarioCategory::kRelax;
            s.duration_ms = 9000;
            s.loop = true;
            s.priority = 11;
            s.idle_weight = 14;
            s.eye_keys[0] = {0, EmotionId::kRelaxed, false, 0.0f, 0.0f, -1};
            s.eye_keys[1] = {5000, EmotionId::kLoving, false, 0.0f, 0.0f, -1};
            s.eye_key_count = 2;
            s.motion_keys[0] = {0, -10.0f, -3.0f, 1100, EaseType::kMinJerk};
            s.motion_keys[1] = {4500, 10.0f, -3.0f, 1100, EaseType::kMinJerk};
            s.motion_key_count = 2;
            s.props[0] = {IconType::kNeonHeart, true, 0xFF7AC6U, 0xFFE0F0U, PropPathType::kBobVertical, 356.0f, 112.0f, 0.0f, 5.0f, 0.5f, 0.0f, 0.78f, 0, 0};
            s.prop_count = 1;
            s.emitters[0] = {ParticleType::kBubbles, 0x70E4FFU, 0xFF9ED2U, 233.0f, 355.0f, 175.0f, -45.0f, 12, -1};
            s.emitter_count = 1;
            s.audio_keys[0] = {200,  SoundCueId::kEmoRelaxed,    78U, 0};
            s.audio_keys[1] = {2400, SoundCueId::kPetPurr,       82U, 0};
            s.audio_keys[2] = {5000, SoundCueId::kEmoLoving,     80U, 0};
            s.audio_keys[3] = {6900, SoundCueId::kPetPurr,       82U, -2};
            s.audio_key_count = 4;
            break;
        }

        // 10: Web Search (Pixel Magnifier Tracked by Eyes + Neon Wi-Fi Signal)
        case ScenarioId::kWebSearch: {
            s.id = ScenarioId::kWebSearch;
            CopyStr(s.name, sizeof(s.name), "web_search");
            s.category = ScenarioCategory::kWorkSearch;
            s.duration_ms = 6500;
            s.loop = true;
            s.priority = 22;
            s.idle_weight = 0;
            s.eye_keys[0] = {0, EmotionId::kThinking, true, 0.0f, 0.0f, 0};
            s.eye_keys[1] = {4800, EmotionId::kConfident, false, 0.0f, 0.0f, -1};
            s.eye_key_count = 2;
            s.motion_keys[0] = {0, -18.0f, 4.0f, 650, EaseType::kMinJerk};
            s.motion_keys[1] = {2400, 18.0f, 6.0f, 750, EaseType::kMinJerk};
            s.motion_keys[2] = {4800, 0.0f, 2.0f, 500, EaseType::kMinJerk};
            s.motion_key_count = 3;
            s.props[0] = {IconType::kPixMagnifier, true, 0x4CF2FFU, 0xFFE66DU, PropPathType::kScanLR, 233.0f, 110.0f, 125.0f, 18.0f, 0.55f, 0.0f, 1.1f, 0, 0};
            s.props[1] = {IconType::kNeonWifi, true, 0x3CE8B5U, 0x4CF2FFU, PropPathType::kPulseOnly, 233.0f, 358.0f, 0.0f, 0.0f, 0.6f, 0.0f, 0.85f, 0, 0};
            s.prop_count = 2;
            s.emitters[0] = {ParticleType::kSparkles, 0x4CF2FFU, 0xFFFFFFU, 233.0f, 110.0f, 35.0f, -20.0f, 6, 0};
            s.emitter_count = 1;
            s.audio_keys[0] = {100,  SoundCueId::kDataScan,      78U, 0};
            s.audio_keys[1] = {2400, SoundCueId::kDataScan,      76U, 3};
            s.audio_keys[2] = {4800, SoundCueId::kEmoConfident,  84U, 0};
            s.audio_key_count = 3;
            break;
        }

        // 11: Coding / Surfing PC (Pixel Laptop + Neon Wi-Fi + Focused Eyes)
        case ScenarioId::kCodingPc: {
            s.id = ScenarioId::kCodingPc;
            CopyStr(s.name, sizeof(s.name), "coding_pc");
            s.category = ScenarioCategory::kWorkSearch;
            s.duration_ms = 8000;
            s.loop = true;
            s.priority = 20;
            s.idle_weight = 8;
            s.eye_keys[0] = {0, EmotionId::kConfident, true, 0.0f, 0.35f, 0};
            s.eye_keys[1] = {4200, EmotionId::kThinking, true, 0.1f, 0.3f, 0};
            s.eye_key_count = 2;
            s.motion_keys[0] = {0, 0.0f, -8.0f, 500, EaseType::kMinJerk};
            s.motion_keys[1] = {3500, -10.0f, -6.0f, 600, EaseType::kMinJerk};
            s.motion_keys[2] = {6000, 10.0f, -6.0f, 600, EaseType::kMinJerk};
            s.motion_key_count = 3;
            s.props[0] = {IconType::kPixLaptop, true, 0x4CF2FFU, 0x3CE8B5U, PropPathType::kBobVertical, 233.0f, 355.0f, 0.0f, 3.0f, 0.8f, 0.0f, 1.15f, 0, 0};
            s.props[1] = {IconType::kNeonWifi, true, 0x4CF2FFU, 0xFFFFFFU, PropPathType::kPulseOnly, 233.0f, 96.0f, 0.0f, 0.0f, 0.7f, 0.0f, 0.85f, 0, 0};
            s.prop_count = 2;
            s.audio_keys[0] = {150,  SoundCueId::kDataScan,      74U, -2};
            s.audio_keys[1] = {2400, SoundCueId::kEmoConfident,  74U, 0};
            s.audio_keys[2] = {4250, SoundCueId::kEmoThinking,   76U, 0};
            s.audio_keys[3] = {6000, SoundCueId::kDataScan,      74U, 2};
            s.audio_key_count = 4;
            break;
        }

        // 12: Deep Thinking (Neon Thought Bubbles -> Glowing Lightbulb Aha!)
        case ScenarioId::kDeepThinking: {
            s.id = ScenarioId::kDeepThinking;
            CopyStr(s.name, sizeof(s.name), "deep_thinking");
            s.category = ScenarioCategory::kWorkSearch;
            s.duration_ms = 6500;
            s.loop = true;
            s.priority = 24;
            s.idle_weight = 0;
            s.eye_keys[0] = {0, EmotionId::kThinking, true, 0.45f, -0.45f, -1};
            s.eye_keys[1] = {4600, EmotionId::kSurprised, true, 0.0f, -0.35f, -1};
            s.eye_key_count = 2;
            s.motion_keys[0] = {0, 18.0f, 12.0f, 650, EaseType::kMinJerk};
            s.motion_keys[1] = {4600, 0.0f, 14.0f, 400, EaseType::kMinJerk};
            s.motion_key_count = 2;
            s.props[0] = {IconType::kThoughtBubbles, true, 0x7C9BFFU, 0xB8C8FFU, PropPathType::kBobVertical, 356.0f, 114.0f, 0.0f, 6.0f, 0.7f, 0.0f, 0.95f, 0, 4500};
            s.props[1] = {IconType::kLightbulb, true, 0xFFE66DU, 0xFF9F1CU, PropPathType::kPulseOnly, 233.0f, 94.0f, 0.0f, 0.0f, 1.4f, 0.0f, 1.0f, 4550, 6500};
            s.prop_count = 2;
            s.audio_keys[0] = {180,  SoundCueId::kEmoThinking,   76U, 0};
            s.audio_keys[1] = {2300, SoundCueId::kDataScan,      74U, 0};
            s.audio_keys[2] = {4600, SoundCueId::kEmoSurprised,  88U, 2};
            s.audio_key_count = 3;
            break;
        }

        // 13: Weather Rain (Pixel RainCloud + Glowing Umbrella + Rain Streaks + Temp Badge)
        case ScenarioId::kWeatherRain: {
            s.id = ScenarioId::kWeatherRain;
            CopyStr(s.name, sizeof(s.name), "weather_rain");
            s.category = ScenarioCategory::kWeather;
            s.duration_ms = 9000;
            s.loop = true;
            s.priority = 15;
            s.idle_weight = 0;
            s.show_weather_badge = true;
            s.eye_keys[0] = {0, EmotionId::kSad, true, 0.0f, 0.15f, -1};
            s.eye_keys[1] = {4500, EmotionId::kRelaxed, false, 0.0f, 0.0f, -1};
            s.eye_key_count = 2;
            s.motion_keys[0] = {0, -8.0f, -6.0f, 800, EaseType::kMinJerk};
            s.motion_keys[1] = {4500, 8.0f, -4.0f, 800, EaseType::kMinJerk};
            s.motion_key_count = 2;
            s.props[0] = {IconType::kPixRainCloud, false, 0x7B9EB8U, 0x4CF2FFU, PropPathType::kSwayHorizontal, 160.0f, 98.0f, 16.0f, 0.0f, 0.25f, 0.0f, 1.15f, 0, 0};
            s.props[1] = {IconType::kUmbrella, true, 0x4CF2FFU, 0xA8E6FFU, PropPathType::kBobVertical, 352.0f, 115.0f, 0.0f, 5.0f, 0.5f, 0.0f, 0.90f, 0, 0};
            s.prop_count = 2;
            s.emitters[0] = {ParticleType::kRain, 0x5EC8FFU, 0x99E0FFU, 233.0f, 35.0f, 190.0f, 240.0f, 14, -1};
            s.emitter_count = 1;
            s.audio_keys[0] = {180,  SoundCueId::kRainPlink,     80U, 0};
            s.audio_keys[1] = {2500, SoundCueId::kRainPlink,     74U, 3};
            s.audio_keys[2] = {4600, SoundCueId::kEmoRelaxed,    76U, 0};
            s.audio_keys[3] = {6700, SoundCueId::kRainPlink,     72U, -2};
            s.audio_key_count = 4;
            break;
        }

        // 14: Weather Hot Sun (Pixel Sun + Spinning Neon Fan + Sweat Drops)
        case ScenarioId::kWeatherHotSun: {
            s.id = ScenarioId::kWeatherHotSun;
            CopyStr(s.name, sizeof(s.name), "weather_hot_sun");
            s.category = ScenarioCategory::kWeather;
            s.duration_ms = 9000;
            s.loop = true;
            s.priority = 15;
            s.idle_weight = 0;
            s.show_weather_badge = true;
            s.eye_keys[0] = {0, EmotionId::kEmbarrassed, true, 0.35f, -0.35f, -1};
            s.eye_keys[1] = {4500, EmotionId::kSleepy, false, 0.0f, 0.0f, -1};
            s.eye_key_count = 2;
            s.motion_keys[0] = {0, 12.0f, 10.0f, 700, EaseType::kMinJerk};
            s.motion_keys[1] = {4500, -10.0f, -5.0f, 800, EaseType::kMinJerk};
            s.motion_key_count = 2;
            s.props[0] = {IconType::kPixSun, true, 0xFF9F1CU, 0xFFE66DU, PropPathType::kPulseOnly, 352.0f, 104.0f, 0.0f, 0.0f, 0.6f, 0.0f, 1.15f, 0, 0};
            s.props[1] = {IconType::kFan, true, 0x4CF2FFU, 0xFFFFFFU, PropPathType::kStatic, 112.0f, 336.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.90f, 0, 0};
            s.prop_count = 2;
            s.emitters[0] = {ParticleType::kSweatDrops, 0x70E4FFU, 0xFFFFFFU, 120.0f, 150.0f, 22.0f, 65.0f, 6, -1};
            s.emitter_count = 1;
            s.audio_keys[0] = {200,  SoundCueId::kHotPant,       82U, 0};
            s.audio_keys[1] = {2450, SoundCueId::kEmoEmbarrassed,76U, 0};
            s.audio_keys[2] = {4600, SoundCueId::kSleepSigh,     76U, 0};
            s.audio_keys[3] = {6700, SoundCueId::kHotPant,       76U, -2};
            s.audio_key_count = 4;
            break;
        }

        // 15: Weather Snow / Cold (Cloud + Glowing Snowflakes)
        case ScenarioId::kWeatherSnowCold: {
            s.id = ScenarioId::kWeatherSnowCold;
            CopyStr(s.name, sizeof(s.name), "weather_snow_cold");
            s.category = ScenarioCategory::kWeather;
            s.duration_ms = 9000;
            s.loop = true;
            s.priority = 15;
            s.idle_weight = 0;
            s.show_weather_badge = true;
            s.eye_keys[0] = {0, EmotionId::kSad, false, 0.0f, 0.0f, -1};
            s.eye_keys[1] = {4500, EmotionId::kSleepy, false, 0.0f, 0.0f, -1};
            s.eye_key_count = 2;
            s.motion_keys[0] = {0, -6.0f, -8.0f, 500, EaseType::kMinJerk};
            s.motion_keys[1] = {2000, 6.0f, -8.0f, 500, EaseType::kMinJerk};
            s.motion_keys[2] = {4500, 0.0f, -6.0f, 600, EaseType::kMinJerk};
            s.motion_key_count = 3;
            s.props[0] = {IconType::kCloud, false, 0x8CB8E8U, 0xCFE8FFU, PropPathType::kSwayHorizontal, 233.0f, 88.0f, 24.0f, 0.0f, 0.25f, 0.0f, 1.05f, 0, 0};
            s.prop_count = 1;
            s.emitters[0] = {ParticleType::kSnow, 0xFFFFFFU, 0xB8E6FFU, 233.0f, 45.0f, 195.0f, 62.0f, 14, -1};
            s.emitter_count = 1;
            s.audio_keys[0] = {180,  SoundCueId::kShiverBrrr,    84U, 0};
            s.audio_keys[1] = {2400, SoundCueId::kEmoSad,        76U, 0};
            s.audio_keys[2] = {4600, SoundCueId::kSleepSigh,     76U, 0};
            s.audio_keys[3] = {6600, SoundCueId::kShiverBrrr,    80U, -2};
            s.audio_key_count = 4;
            break;
        }

        // 16: Weather Storm (Pixel RainCloud + Neon Bolt + Heavy Rain)
        case ScenarioId::kWeatherStorm: {
            s.id = ScenarioId::kWeatherStorm;
            CopyStr(s.name, sizeof(s.name), "weather_storm");
            s.category = ScenarioCategory::kWeather;
            s.duration_ms = 8000;
            s.loop = true;
            s.priority = 15;
            s.idle_weight = 0;
            s.show_weather_badge = true;
            s.eye_keys[0] = {0, EmotionId::kSad, false, 0.0f, 0.0f, -1};
            s.eye_keys[1] = {2200, EmotionId::kShocked, true, 0.2f, -0.45f, -1};
            s.eye_keys[2] = {3800, EmotionId::kEmbarrassed, false, 0.0f, 0.0f, -1};
            s.eye_key_count = 3;
            s.motion_keys[0] = {0, 0.0f, -4.0f, 600, EaseType::kMinJerk};
            s.motion_keys[1] = {2200, 12.0f, 15.0f, 220, EaseType::kMinJerk};
            s.motion_keys[2] = {3800, -6.0f, -6.0f, 700, EaseType::kMinJerk};
            s.motion_key_count = 3;
            s.props[0] = {IconType::kPixRainCloud, false, 0x486581U, 0x5EC8FFU, PropPathType::kSwayHorizontal, 233.0f, 92.0f, 20.0f, 0.0f, 0.35f, 0.0f, 1.2f, 0, 0};
            s.props[1] = {IconType::kNeonBolt, true, 0xFFE66DU, 0xFFFFFFU, PropPathType::kBobVertical, 336.0f, 118.0f, 0.0f, 4.0f, 1.5f, 0.0f, 0.95f, 1600, 4200};
            s.prop_count = 2;
            s.emitters[0] = {ParticleType::kRain, 0x5EC8FFU, 0xFFFFFFU, 233.0f, 35.0f, 195.0f, 275.0f, 14, -1};
            s.emitter_count = 1;
            s.audio_keys[0] = {150,  SoundCueId::kRainPlink,     76U, -2};
            s.audio_keys[1] = {2150, SoundCueId::kThunderRumble, 95U, 0};
            s.audio_keys[2] = {3850, SoundCueId::kEmoEmbarrassed,78U, 0};
            s.audio_key_count = 3;
            break;
        }

        // 17: Weather Cloudy (Drifting Soft Clouds + Calm Gaze)
        case ScenarioId::kWeatherCloudy: {
            s.id = ScenarioId::kWeatherCloudy;
            CopyStr(s.name, sizeof(s.name), "weather_cloudy");
            s.category = ScenarioCategory::kWeather;
            s.duration_ms = 9000;
            s.loop = true;
            s.priority = 14;
            s.idle_weight = 0;
            s.show_weather_badge = true;
            s.eye_keys[0] = {0, EmotionId::kNeutral, false, 0.0f, 0.0f, -1};
            s.eye_keys[1] = {4500, EmotionId::kRelaxed, false, 0.0f, 0.0f, -1};
            s.eye_key_count = 2;
            s.motion_keys[0] = {0, -10.0f, 6.0f, 900, EaseType::kMinJerk};
            s.motion_keys[1] = {4500, 10.0f, 4.0f, 900, EaseType::kMinJerk};
            s.motion_key_count = 2;
            s.props[0] = {IconType::kCloud, false, 0x7B93ABU, 0xA8BED6U, PropPathType::kSwayHorizontal, 140.0f, 102.0f, 34.0f, 0.0f, 0.20f, 0.0f, 1.0f, 0, 0};
            s.props[1] = {IconType::kCloud, false, 0x627D98U, 0x9BB3CCU, PropPathType::kSwayHorizontal, 326.0f, 114.0f, 28.0f, 0.0f, 0.18f, 2.0f, 0.85f, 0, 0};
            s.prop_count = 2;
            s.audio_keys[0] = {220,  SoundCueId::kEmoRelaxed,    74U, 0};
            s.audio_keys[1] = {2600, SoundCueId::kEmoNeutral,    70U, 0};
            s.audio_keys[2] = {4600, SoundCueId::kZenChime,      76U, 0};
            s.audio_keys[3] = {6800, SoundCueId::kEmoRelaxed,    72U, 0};
            s.audio_key_count = 4;
            break;
        }

        // 18: IDLE Play - Pixel Butterfly Chase (Figure-8 + Curious Eye & Head Tracking)
        case ScenarioId::kIdleButterfly: {
            s.id = ScenarioId::kIdleButterfly;
            CopyStr(s.name, sizeof(s.name), "idle_butterfly");
            s.category = ScenarioCategory::kIdlePlay;
            s.duration_ms = 8500;
            s.loop = false;
            s.priority = 10;
            s.idle_weight = 28;
            s.eye_keys[0] = {0, EmotionId::kSurprised, true, 0.0f, 0.0f, 0};
            s.eye_keys[1] = {3500, EmotionId::kHappy, true, 0.0f, 0.0f, 0};
            s.eye_keys[2] = {6800, EmotionId::kLaughing, false, 0.0f, 0.0f, -1};
            s.eye_key_count = 3;
            s.motion_keys[0] = {0, -18.0f, 10.0f, 650, EaseType::kMinJerk};
            s.motion_keys[1] = {2500, 20.0f, 12.0f, 900, EaseType::kMinJerk};
            s.motion_keys[2] = {5200, -14.0f, 6.0f, 800, EaseType::kMinJerk};
            s.motion_keys[3] = {7200, 0.0f, 2.0f, 600, EaseType::kMinJerk};
            s.motion_key_count = 4;
            s.props[0] = {IconType::kPixButterfly, true, 0xFFB84DU, 0xFF6BB5U, PropPathType::kFigure8, 233.0f, 118.0f, 132.0f, 34.0f, 0.34f, 0.0f, 1.10f, 0, 0};
            s.prop_count = 1;
            s.emitters[0] = {ParticleType::kSparkles, 0xFFF6A8U, 0xFFB84DU, 233.0f, 118.0f, 18.0f, 14.0f, 7, 0};
            s.emitter_count = 1;
            s.audio_keys[0] = {150,  SoundCueId::kCurious,       86U, 0};
            s.audio_keys[1] = {3550, SoundCueId::kEmoHappy,      82U, 2};
            s.audio_keys[2] = {6800, SoundCueId::kEmoLaughing,   86U, 0};
            s.audio_key_count = 3;
            break;
        }

        // 19: IDLE Play - Pixel Cat Trotting Across Bottom (Eyes Watch Cat)
        case ScenarioId::kIdleCatWalk: {
            s.id = ScenarioId::kIdleCatWalk;
            CopyStr(s.name, sizeof(s.name), "idle_cat_walk");
            s.category = ScenarioCategory::kIdlePlay;
            s.duration_ms = 7500;
            s.loop = false;
            s.priority = 10;
            s.idle_weight = 26;
            s.eye_keys[0] = {0, EmotionId::kSurprised, true, -0.5f, 0.45f, 0};
            s.eye_keys[1] = {2200, EmotionId::kLoving, true, 0.0f, 0.45f, 0};
            s.eye_keys[2] = {6000, EmotionId::kHappy, false, 0.0f, 0.0f, -1};
            s.eye_key_count = 3;
            s.motion_keys[0] = {0, -24.0f, -10.0f, 550, EaseType::kMinJerk};
            s.motion_keys[1] = {3000, 0.0f, -12.0f, 800, EaseType::kMinJerk};
            s.motion_keys[2] = {5500, 24.0f, -10.0f, 800, EaseType::kMinJerk};
            s.motion_keys[3] = {6800, 0.0f, 0.0f, 500, EaseType::kMinJerk};
            s.motion_key_count = 4;
            s.props[0] = {IconType::kPixCat, true, 0xFF9F68U, 0xFFE8D6U, PropPathType::kTraverseLR, 233.0f, 355.0f, 155.0f, 0.0f, 0.14f, 0.0f, 1.15f, 0, 0};
            s.prop_count = 1;
            s.emitters[0] = {ParticleType::kHearts, 0xFF6BB5U, 0xFFB5D8U, 233.0f, 330.0f, 20.0f, -38.0f, 5, 0};
            s.emitter_count = 1;
            s.audio_keys[0] = {200,  SoundCueId::kCatMeow,       88U, 0};
            s.audio_keys[1] = {2300, SoundCueId::kEmoLoving,     82U, 0};
            s.audio_keys[2] = {6050, SoundCueId::kEmoHappy,      80U, 1};
            s.audio_key_count = 3;
            break;
        }

        // 20: IDLE Play - Bouncing Toy Ball (Physics Bounce + Eye Tracking)
        case ScenarioId::kIdleBouncingBall: {
            s.id = ScenarioId::kIdleBouncingBall;
            CopyStr(s.name, sizeof(s.name), "idle_bouncing_ball");
            s.category = ScenarioCategory::kIdlePlay;
            s.duration_ms = 8500;
            s.loop = false;
            s.priority = 10;
            s.idle_weight = 24;
            s.eye_keys[0] = {0, EmotionId::kFunny, true, 0.0f, 0.0f, 0};
            s.eye_keys[1] = {4500, EmotionId::kHappy, true, 0.0f, 0.0f, 0};
            s.eye_keys[2] = {7200, EmotionId::kWinking, false, 0.0f, 0.0f, -1};
            s.eye_key_count = 3;
            s.motion_keys[0] = {0, -15.0f, 8.0f, 500, EaseType::kMinJerk};
            s.motion_keys[1] = {2800, 18.0f, -8.0f, 650, EaseType::kMinJerk};
            s.motion_keys[2] = {5500, -12.0f, 10.0f, 650, EaseType::kMinJerk};
            s.motion_keys[3] = {7400, 0.0f, 0.0f, 500, EaseType::kMinJerk};
            s.motion_key_count = 4;
            s.props[0] = {IconType::kToyBall, true, 0xFF5E7EU, 0xFFE66DU, PropPathType::kBouncePhysics, 140.0f, 120.0f, 145.0f, 115.0f, 1.0f, 0.0f, 0.90f, 0, 0};
            s.prop_count = 1;
            s.audio_keys[0] = {150,  SoundCueId::kBounceBoing,   86U, 0};
            s.audio_keys[1] = {2850, SoundCueId::kBounceBoing,   82U, 3};
            s.audio_keys[2] = {5550, SoundCueId::kBounceBoing,   82U, -2};
            s.audio_keys[3] = {7200, SoundCueId::kEmoWinking,    84U, 0};
            s.audio_key_count = 4;
            break;
        }

        // 21: IDLE Play - Peek-a-boo (Pixel Ghost / Hide & Surprise)
        case ScenarioId::kIdlePeekaboo: {
            s.id = ScenarioId::kIdlePeekaboo;
            CopyStr(s.name, sizeof(s.name), "idle_peekaboo");
            s.category = ScenarioCategory::kIdlePlay;
            s.duration_ms = 6500;
            s.loop = false;
            s.priority = 10;
            s.idle_weight = 22;
            s.eye_keys[0] = {0, EmotionId::kSleepy, true, 0.0f, 0.65f, -1};
            s.eye_keys[1] = {1800, EmotionId::kSurprised, true, -0.4f, -0.2f, 0};
            s.eye_keys[2] = {3300, EmotionId::kWinking, true, 0.4f, 0.0f, -1};
            s.eye_keys[3] = {4800, EmotionId::kLaughing, false, 0.0f, 0.0f, -1};
            s.eye_key_count = 4;
            s.motion_keys[0] = {0, 0.0f, -16.0f, 450, EaseType::kMinJerk};
            s.motion_keys[1] = {1800, -28.0f, 14.0f, 260, EaseType::kMinJerk};
            s.motion_keys[2] = {3300, 28.0f, 10.0f, 380, EaseType::kMinJerk};
            s.motion_keys[3] = {5000, 0.0f, 2.0f, 500, EaseType::kMinJerk};
            s.motion_key_count = 4;
            s.props[0] = {IconType::kPixGhost, true, 0xB8E6FFU, 0x4CF2FFU, PropPathType::kBobVertical, 122.0f, 114.0f, 0.0f, 8.0f, 1.1f, 0.0f, 1.0f, 1400, 4600};
            s.prop_count = 1;
            s.emitters[0] = {ParticleType::kSparkles, 0xFFF6A8U, 0x4CF2FFU, 233.0f, 145.0f, 160.0f, -25.0f, 8, -1};
            s.emitter_count = 1;
            s.audio_keys[0] = {120,  SoundCueId::kPeekabooHide,  78U, 0};
            s.audio_keys[1] = {1800, SoundCueId::kPeekabooBoo,   94U, 0};
            s.audio_keys[2] = {3350, SoundCueId::kEmoWinking,    82U, 0};
            s.audio_keys[3] = {4850, SoundCueId::kEmoLaughing,   86U, 0};
            s.audio_key_count = 4;
            break;
        }

        // 22: IDLE Play - Big Yawn & Stretch (Neon Crescent Moon)
        case ScenarioId::kIdleYawnStretch: {
            s.id = ScenarioId::kIdleYawnStretch;
            CopyStr(s.name, sizeof(s.name), "idle_yawn_stretch");
            s.category = ScenarioCategory::kIdlePlay;
            s.duration_ms = 6500;
            s.loop = false;
            s.priority = 10;
            s.idle_weight = 18;
            s.eye_keys[0] = {0, EmotionId::kSleepy, true, 0.0f, 0.25f, -1};
            s.eye_keys[1] = {2000, EmotionId::kCrying, true, 0.0f, -0.25f, -1};
            s.eye_keys[2] = {4500, EmotionId::kRelaxed, false, 0.0f, 0.0f, -1};
            s.eye_key_count = 3;
            s.motion_keys[0] = {0, 0.0f, -8.0f, 700, EaseType::kMinJerk};
            s.motion_keys[1] = {2000, 12.0f, 20.0f, 900, EaseType::kMinJerk};
            s.motion_keys[2] = {4500, 0.0f, 0.0f, 800, EaseType::kMinJerk};
            s.motion_key_count = 3;
            s.props[0] = {IconType::kNeonMoon, true, 0x7CA8FFU, 0xFFE66DU, PropPathType::kBobVertical, 354.0f, 102.0f, 0.0f, 5.0f, 0.4f, 0.0f, 0.85f, 0, 0};
            s.prop_count = 1;
            s.audio_keys[0] = {200,  SoundCueId::kSleepSigh,     74U, 0};
            s.audio_keys[1] = {2000, SoundCueId::kYawnStretch,   86U, 0};
            s.audio_keys[2] = {4550, SoundCueId::kEmoRelaxed,    72U, 0};
            s.audio_key_count = 3;
            break;
        }

        // 23: IDLE Play - Playful Pixel Puppy Running Across & Wagging Tail
        case ScenarioId::kIdleDogPlay: {
            s.id = ScenarioId::kIdleDogPlay;
            CopyStr(s.name, sizeof(s.name), "idle_dog_play");
            s.category = ScenarioCategory::kIdlePlay;
            s.duration_ms = 7500;
            s.loop = false;
            s.priority = 10;
            s.idle_weight = 26;
            s.eye_keys[0] = {0, EmotionId::kHappy, true, -0.5f, 0.45f, 0};
            s.eye_keys[1] = {2400, EmotionId::kLaughing, true, 0.0f, 0.45f, 0};
            s.eye_keys[2] = {6000, EmotionId::kLoving, false, 0.0f, 0.0f, -1};
            s.eye_key_count = 3;
            s.motion_keys[0] = {0, -20.0f, -8.0f, 550, EaseType::kMinJerk};
            s.motion_keys[1] = {2800, 0.0f, -12.0f, 700, EaseType::kMinJerk};
            s.motion_keys[2] = {5400, 22.0f, -8.0f, 700, EaseType::kMinJerk};
            s.motion_key_count = 3;
            s.props[0] = {IconType::kPixDog, true, 0xE0A96DU, 0xFFE66DU, PropPathType::kTraverseLR, 233.0f, 354.0f, 150.0f, 0.0f, 0.15f, 0.0f, 1.15f, 0, 0};
            s.prop_count = 1;
            s.emitters[0] = {ParticleType::kHearts, 0xFF6BB5U, 0xFFE0F0U, 233.0f, 330.0f, 20.0f, -38.0f, 5, 0};
            s.emitter_count = 1;
            s.audio_keys[0] = {180,  SoundCueId::kDogBark,       86U, 0};
            s.audio_keys[1] = {2450, SoundCueId::kEmoLaughing,   82U, 0};
            s.audio_keys[2] = {6050, SoundCueId::kEmoLoving,     82U, 0};
            s.audio_key_count = 3;
            break;
        }

        // 24: IDLE Play - Pixel Fish Swimming Through Glowing Bubbles
        case ScenarioId::kIdleFishSwim: {
            s.id = ScenarioId::kIdleFishSwim;
            CopyStr(s.name, sizeof(s.name), "idle_fish_swim");
            s.category = ScenarioCategory::kIdlePlay;
            s.duration_ms = 8000;
            s.loop = false;
            s.priority = 10;
            s.idle_weight = 22;
            s.eye_keys[0] = {0, EmotionId::kSurprised, true, 0.0f, -0.3f, 0};
            s.eye_keys[1] = {3800, EmotionId::kHappy, true, 0.0f, -0.3f, 0};
            s.eye_keys[2] = {6500, EmotionId::kRelaxed, false, 0.0f, 0.0f, -1};
            s.eye_key_count = 3;
            s.motion_keys[0] = {0, -16.0f, 8.0f, 600, EaseType::kMinJerk};
            s.motion_keys[1] = {3600, 16.0f, 10.0f, 800, EaseType::kMinJerk};
            s.motion_keys[2] = {6500, 0.0f, 2.0f, 600, EaseType::kMinJerk};
            s.motion_key_count = 3;
            s.props[0] = {IconType::kPixFish, true, 0xFF9F1CU, 0xFFE66DU, PropPathType::kTraverseLR, 233.0f, 114.0f, 145.0f, 0.0f, 0.14f, 0.0f, 1.15f, 0, 0};
            s.props[1] = {IconType::kWave, false, 0x1CA8E8U, 0x70E4FFU, PropPathType::kSwayHorizontal, 233.0f, 372.0f, 16.0f, 0.0f, 0.35f, 0.0f, 1.25f, 0, 0};
            s.prop_count = 2;
            s.emitters[0] = {ParticleType::kBubbles, 0x70E4FFU, 0xFFFFFFU, 233.0f, 114.0f, 18.0f, -40.0f, 8, 0};
            s.emitter_count = 1;
            s.audio_keys[0] = {180,  SoundCueId::kBubbleBlip,    84U, 0};
            s.audio_keys[1] = {3850, SoundCueId::kBubbleBlip,    80U, 3};
            s.audio_keys[2] = {6550, SoundCueId::kEmoRelaxed,    74U, 0};
            s.audio_key_count = 3;
            break;
        }

        // 25: IDLE Play - Retro Pixel Gaming (Gamepad + Neon Star)
        case ScenarioId::kIdleGaming: {
            s.id = ScenarioId::kIdleGaming;
            CopyStr(s.name, sizeof(s.name), "idle_gaming");
            s.category = ScenarioCategory::kIdlePlay;
            s.duration_ms = 8000;
            s.loop = false;
            s.priority = 10;
            s.idle_weight = 22;
            s.eye_keys[0] = {0, EmotionId::kConfident, true, 0.0f, 0.35f, 0};
            s.eye_keys[1] = {3500, EmotionId::kLaughing, true, 0.0f, 0.3f, 0};
            s.eye_keys[2] = {6400, EmotionId::kHappy, false, 0.0f, 0.0f, -1};
            s.eye_key_count = 3;
            s.motion_keys[0] = {0, -10.0f, -6.0f, 450, EaseType::kMinJerk};
            s.motion_keys[1] = {2200, 10.0f, -6.0f, 450, EaseType::kMinJerk};
            s.motion_keys[2] = {4500, 0.0f, 4.0f, 500, EaseType::kMinJerk};
            s.motion_key_count = 3;
            s.props[0] = {IconType::kPixGamePad, true, 0x9F7BFFU, 0x4CF2FFU, PropPathType::kBobVertical, 233.0f, 352.0f, 0.0f, 6.0f, 1.2f, 0.0f, 1.15f, 0, 0};
            s.props[1] = {IconType::kNeonStar, true, 0xFFE66DU, 0x4CF2FFU, PropPathType::kPulseOnly, 356.0f, 106.0f, 0.0f, 0.0f, 0.9f, 0.0f, 0.85f, 0, 0};
            s.prop_count = 2;
            s.emitters[0] = {ParticleType::kSparkles, 0x4CF2FFU, 0xFFE66DU, 233.0f, 110.0f, 150.0f, 15.0f, 8, -1};
            s.emitter_count = 1;
            s.audio_keys[0] = {120,  SoundCueId::kArcadeBeep,    84U, 0};
            s.audio_keys[1] = {3550, SoundCueId::kEmoLaughing,   84U, 0};
            s.audio_keys[2] = {6450, SoundCueId::kArcadeBeep,    78U, 4};
            s.audio_key_count = 3;
            break;
        }

        // 26: Pomodoro Focus (Neon Hourglass + Focus Badge)
        case ScenarioId::kPomodoroFocus: {
            s.id = ScenarioId::kPomodoroFocus;
            CopyStr(s.name, sizeof(s.name), "pomodoro_focus");
            s.category = ScenarioCategory::kUtility;
            s.duration_ms = 9000;
            s.loop = true;
            s.priority = 18;
            s.idle_weight = 0;
            s.show_weather_badge = true;
            CopyStr(s.badge_text, sizeof(s.badge_text), "FOCUS 25:00");
            s.eye_keys[0] = {0, EmotionId::kConfident, false, 0.0f, 0.0f, -1};
            s.eye_key_count = 1;
            s.motion_keys[0] = {0, 0.0f, 2.0f, 600, EaseType::kMinJerk};
            s.motion_key_count = 1;
            s.props[0] = {IconType::kHourglass, true, 0x3CE8B5U, 0xFFE66DU, PropPathType::kPulseOnly, 360.0f, 114.0f, 0.0f, 0.0f, 0.5f, 0.0f, 0.85f, 0, 0};
            s.prop_count = 1;
            s.audio_keys[0] = {120,  SoundCueId::kZenChime,      82U, 0};
            s.audio_keys[1] = {3200, SoundCueId::kEmoConfident,  74U, 0};
            s.audio_keys[2] = {6200, SoundCueId::kZenChime,      76U, 0};
            s.audio_key_count = 3;
            break;
        }

        // 27: Battery Charging (Neon Battery + Neon Bolt + Glowing Energy)
        case ScenarioId::kBatteryCharging: {
            s.id = ScenarioId::kBatteryCharging;
            CopyStr(s.name, sizeof(s.name), "battery_charging");
            s.category = ScenarioCategory::kUtility;
            s.duration_ms = 7000;
            s.loop = true;
            s.priority = 18;
            s.idle_weight = 0;
            s.show_weather_badge = true;
            CopyStr(s.badge_text, sizeof(s.badge_text), "CHARGING");
            s.eye_keys[0] = {0, EmotionId::kHappy, false, 0.0f, 0.0f, -1};
            s.eye_keys[1] = {3500, EmotionId::kRelaxed, false, 0.0f, 0.0f, -1};
            s.eye_key_count = 2;
            s.motion_keys[0] = {0, 0.0f, 4.0f, 500, EaseType::kMinJerk};
            s.motion_key_count = 1;
            s.props[0] = {IconType::kBatteryBolt, true, 0x2EE89AU, 0xFFE66DU, PropPathType::kBobVertical, 233.0f, 102.0f, 0.0f, 4.0f, 0.8f, 0.0f, 0.95f, 0, 0};
            s.props[1] = {IconType::kNeonBolt, true, 0xFFE66DU, 0xFFFFFFU, PropPathType::kPulseOnly, 352.0f, 108.0f, 0.0f, 0.0f, 1.2f, 0.0f, 0.78f, 0, 0};
            s.prop_count = 2;
            s.emitters[0] = {ParticleType::kSparkles, 0x2EE89AU, 0xA6F4C5U, 233.0f, 102.0f, 65.0f, -30.0f, 8, -1};
            s.emitter_count = 1;
            s.audio_keys[0] = {100,  SoundCueId::kPowerUp,       88U, 0};
            s.audio_keys[1] = {2400, SoundCueId::kEmoHappy,      80U, 0};
            s.audio_keys[2] = {3800, SoundCueId::kZenChime,      78U, 0};
            s.audio_key_count = 3;
            break;
        }

        // 28: IMU Dizzy (Orbiting Neon Stars + Kawaii Anger + Silly Eyes)
        case ScenarioId::kImuDizzy: {
            s.id = ScenarioId::kImuDizzy;
            CopyStr(s.name, sizeof(s.name), "imu_dizzy");
            s.category = ScenarioCategory::kUtility;
            s.duration_ms = 5500;
            s.loop = false;
            s.priority = 25;
            s.idle_weight = 0;
            s.eye_keys[0] = {0, EmotionId::kSilly, true, -0.55f, -0.35f, -1};
            s.eye_keys[1] = {1500, EmotionId::kFunny, true, 0.55f, 0.35f, -1};
            s.eye_keys[2] = {3200, EmotionId::kConfused, true, -0.3f, 0.2f, -1};
            s.eye_keys[3] = {4500, EmotionId::kEmbarrassed, false, 0.0f, 0.0f, -1};
            s.eye_key_count = 4;
            s.motion_keys[0] = {0, -24.0f, 8.0f, 350, EaseType::kMinJerk};
            s.motion_keys[1] = {1200, 24.0f, -8.0f, 420, EaseType::kMinJerk};
            s.motion_keys[2] = {2600, -16.0f, 6.0f, 450, EaseType::kMinJerk};
            s.motion_keys[3] = {4200, 0.0f, 0.0f, 550, EaseType::kMinJerk};
            s.motion_key_count = 4;
            s.props[0] = {IconType::kDizzyStars, true, 0xFFE66DU, 0x4CF2FFU, PropPathType::kBobVertical, 233.0f, 102.0f, 0.0f, 5.0f, 1.2f, 0.0f, 1.1f, 0, 0};
            s.props[1] = {IconType::kKawaiiAnger, true, 0xFF5E7EU, 0xFFFFFFU, PropPathType::kPulseOnly, 356.0f, 114.0f, 0.0f, 0.0f, 1.4f, 0.0f, 0.85f, 0, 3200};
            s.prop_count = 2;
            s.audio_keys[0] = {80,   SoundCueId::kDizzySpin,     90U, 0};
            s.audio_keys[1] = {1850, SoundCueId::kDizzySpin,     84U, 2};
            s.audio_keys[2] = {3500, SoundCueId::kEmoConfused,   80U, 0};
            s.audio_keys[3] = {4550, SoundCueId::kEmoEmbarrassed,74U, 0};
            s.audio_key_count = 4;
            break;
        }

        // 29: Music Lo-Fi Chill (Spinning Vinyl + Cozy Headphones + Coffee + Warm Floating Notes)
        case ScenarioId::kMusicLofiChill: {
            s.id = ScenarioId::kMusicLofiChill;
            CopyStr(s.name, sizeof(s.name), "music_lofi_chill");
            s.category = ScenarioCategory::kMusic;
            s.duration_ms = 10000;
            s.loop = true;
            s.priority = 12;
            s.idle_weight = 14;
            s.eye_keys[0] = {0, EmotionId::kRelaxed, false, 0.0f, 0.0f, -1, true, KawaiiMouthType::kCatW};
            s.eye_keys[1] = {5000, EmotionId::kHappy, false, 0.0f, 0.0f, -1, true, KawaiiMouthType::kSmileArc};
            s.eye_key_count = 2;
            s.motion_keys[0] = {0, -12.0f, 5.0f, 900, EaseType::kMinJerk};
            s.motion_keys[1] = {3300, 12.0f, 4.0f, 900, EaseType::kMinJerk};
            s.motion_keys[2] = {6600, 0.0f, 6.0f, 900, EaseType::kMinJerk};
            s.motion_key_count = 3;
            s.props[0] = {IconType::kVinylDisc, true, 0xFFB86CU, 0x72EFDDU, PropPathType::kBeatSway, 118.0f, 118.0f, 6.0f, 0.0f, 0.6f, 0.0f, 0.90f, 0, 0};
            s.props[1] = {IconType::kHeadphones, true, 0x72EFDDU, 0xFFB86CU, PropPathType::kBeatBounce, 233.0f, 84.0f, 0.0f, 4.0f, 0.8f, 0.0f, 0.90f, 0, 0};
            s.props[2] = {IconType::kPixCoffee, true, 0xD4A373U, 0xFF9EBBU, PropPathType::kBobVertical, 356.0f, 338.0f, 0.0f, 4.0f, 0.5f, 0.0f, 1.0f, 0, 0};
            s.props[3] = {IconType::kEqualizer, true, 0xFFB86CU, 0x72EFDDU, PropPathType::kStatic, 233.0f, 356.0f, 0.0f, 0.0f, 0.8f, 0.0f, 0.88f, 0, 0};
            s.prop_count = 4;
            s.emitters[0] = {ParticleType::kMusicNotes, 0xFFB86CU, 0xFF9EBBU, 120.0f, 140.0f, 80.0f, -36.0f, 6, -1};
            s.emitter_count = 1;
            s.audio_keys[0] = {150, SoundCueId::kEmoRelaxed, 76U, 0};
            s.audio_keys[1] = {4500, SoundCueId::kGrooveBeat, 72U, -3};
            s.audio_key_count = 2;
            break;
        }

        // 30: Music Disco Retro (Disco Ball + BG Spotlights + Pixel Boombox + Disco Confetti)
        case ScenarioId::kMusicDiscoRetro: {
            s.id = ScenarioId::kMusicDiscoRetro;
            CopyStr(s.name, sizeof(s.name), "music_disco_retro");
            s.category = ScenarioCategory::kMusic;
            s.duration_ms = 8000;
            s.loop = true;
            s.priority = 12;
            s.idle_weight = 12;
            s.eye_keys[0] = {0, EmotionId::kCool, false, 0.0f, 0.0f, -1, true, KawaiiMouthType::kSmileArc};
            s.eye_keys[1] = {3500, EmotionId::kWinking, false, 0.0f, 0.0f, -1, true, KawaiiMouthType::kCatW};
            s.eye_keys[2] = {5200, EmotionId::kCool, false, 0.0f, 0.0f, -1, true, KawaiiMouthType::kOpenLaugh};
            s.eye_key_count = 3;
            s.motion_keys[0] = {0, -16.0f, 7.0f, 380, EaseType::kEaseOutBack};
            s.motion_keys[1] = {2000, 16.0f, 4.0f, 380, EaseType::kEaseOutBack};
            s.motion_keys[2] = {4000, -14.0f, 8.0f, 380, EaseType::kEaseOutBack};
            s.motion_keys[3] = {6000, 14.0f, 3.0f, 380, EaseType::kEaseOutBack};
            s.motion_key_count = 4;
            s.props[0] = {IconType::kNeonSpotlight, false, 0xB56BFFU, 0xFFE66DU, PropPathType::kStatic, 145.0f, 145.0f, 0.0f, 0.0f, 1.0f, 0.0f, 1.45f, 0, 0};
            s.props[1] = {IconType::kNeonSpotlight, false, 0xFF5E9CU, 0x4CF2FFU, PropPathType::kStatic, 321.0f, 145.0f, 0.0f, 0.0f, 1.0f, 1.5f, 1.45f, 0, 0};
            s.props[2] = {IconType::kDiscoBall, true, 0xFFE66DU, 0xB56BFFU, PropPathType::kBeatBounce, 233.0f, 86.0f, 0.0f, 5.0f, 1.5f, 0.0f, 0.95f, 0, 0};
            s.props[3] = {IconType::kPixBoombox, true, 0xFF5E9CU, 0xFFE66DU, PropPathType::kBeatSway, 360.0f, 342.0f, 8.0f, 0.0f, 1.0f, 0.0f, 1.05f, 0, 0};
            s.props[4] = {IconType::kEqualizer, true, 0xFFE66DU, 0xB56BFFU, PropPathType::kStatic, 180.0f, 354.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.90f, 0, 0};
            s.prop_count = 5;
            s.emitters[0] = {ParticleType::kDiscoConfetti, 0xFFE66DU, 0xFF5E9CU, 233.0f, 110.0f, 160.0f, 52.0f, 10, -1};
            s.emitter_count = 1;
            s.audio_keys[0] = {100, SoundCueId::kGrooveBeat, 88U, 3};
            s.audio_keys[1] = {3600, SoundCueId::kEmoWinking, 82U, 0};
            s.audio_key_count = 2;
            break;
        }

        // 31: Music Rock Energy (Electric Guitar + SoundWave + Subwoofer + Beat Rings)
        case ScenarioId::kMusicRockEnergy: {
            s.id = ScenarioId::kMusicRockEnergy;
            CopyStr(s.name, sizeof(s.name), "music_rock_energy");
            s.category = ScenarioCategory::kMusic;
            s.duration_ms = 8000;
            s.loop = true;
            s.priority = 12;
            s.idle_weight = 10;
            s.eye_keys[0] = {0, EmotionId::kConfident, false, 0.0f, 0.0f, -1, true, KawaiiMouthType::kOpenLaugh};
            s.eye_keys[1] = {4000, EmotionId::kLaughing, false, 0.0f, 0.0f, -1, true, KawaiiMouthType::kOpenLaugh};
            s.eye_key_count = 2;
            s.motion_keys[0] = {0, -16.0f, 9.0f, 320, EaseType::kEaseOutBack};
            s.motion_keys[1] = {2000, 16.0f, -4.0f, 320, EaseType::kEaseOutBack};
            s.motion_keys[2] = {4000, -14.0f, 10.0f, 320, EaseType::kEaseOutBack};
            s.motion_keys[3] = {6000, 14.0f, -3.0f, 320, EaseType::kEaseOutBack};
            s.motion_key_count = 4;
            s.props[0] = {IconType::kPixGuitar, true, 0xFF3B5CU, 0xFFE600U, PropPathType::kBeatBounce, 114.0f, 126.0f, 0.0f, 8.0f, 1.6f, 0.0f, 1.05f, 0, 0};
            s.props[1] = {IconType::kNeonBolt, true, 0xFFE600U, 0xFF3B5CU, PropPathType::kPulseOnly, 233.0f, 84.0f, 0.0f, 0.0f, 1.8f, 0.0f, 0.85f, 0, 0};
            s.props[2] = {IconType::kSpeakerSub, true, 0xFF3B5CU, 0xFFE600U, PropPathType::kBeatBounce, 356.0f, 126.0f, 0.0f, 6.0f, 1.6f, 0.0f, 0.85f, 0, 0};
            s.props[3] = {IconType::kSoundWave, true, 0xFF3B5CU, 0xFFE600U, PropPathType::kStatic, 233.0f, 356.0f, 0.0f, 0.0f, 1.0f, 0.0f, 1.05f, 0, 0};
            s.prop_count = 4;
            s.emitters[0] = {ParticleType::kBeatRings, 0xFF3B5CU, 0xFFE600U, 233.0f, 233.0f, 120.0f, 0.0f, 4, -1};
            s.emitter_count = 1;
            s.audio_keys[0] = {100, SoundCueId::kGrooveBeat, 92U, -2};
            s.audio_keys[1] = {4100, SoundCueId::kEmoConfident, 84U, 0};
            s.audio_key_count = 2;
            break;
        }

        // 32: Music Acoustic Dream (Neon Moon BG + Orbiting Music Note + Pixel Heart + Sparkles)
        case ScenarioId::kMusicAcousticDream: {
            s.id = ScenarioId::kMusicAcousticDream;
            CopyStr(s.name, sizeof(s.name), "music_acoustic_dream");
            s.category = ScenarioCategory::kMusic;
            s.duration_ms = 10000;
            s.loop = true;
            s.priority = 12;
            s.idle_weight = 10;
            s.eye_keys[0] = {0, EmotionId::kLoving, false, 0.0f, 0.0f, -1, true, KawaiiMouthType::kSmileArc};
            s.eye_keys[1] = {5000, EmotionId::kRelaxed, false, 0.0f, 0.0f, -1, true, KawaiiMouthType::kCatW};
            s.eye_key_count = 2;
            s.motion_keys[0] = {0, -10.0f, 8.0f, 950, EaseType::kMinJerk};
            s.motion_keys[1] = {5000, 10.0f, 6.0f, 950, EaseType::kMinJerk};
            s.motion_key_count = 2;
            s.props[0] = {IconType::kNeonMoon, false, 0xC792EAU, 0x82AAFFU, PropPathType::kBobVertical, 128.0f, 106.0f, 0.0f, 5.0f, 0.4f, 0.0f, 0.95f, 0, 0};
            s.props[1] = {IconType::kMusicNote, true, 0x82AAFFU, 0xFFB3C6U, PropPathType::kBeatSway, 344.0f, 118.0f, 12.0f, 6.0f, 0.5f, 0.0f, 0.90f, 0, 0};
            s.props[2] = {IconType::kPixHeart, true, 0xFFB3C6U, 0xC792EAU, PropPathType::kBeatBounce, 233.0f, 352.0f, 0.0f, 5.0f, 0.6f, 0.0f, 0.95f, 0, 0};
            s.prop_count = 3;
            s.emitters[0] = {ParticleType::kHearts, 0xFFB3C6U, 0xC792EAU, 233.0f, 310.0f, 140.0f, -34.0f, 6, -1};
            s.emitter_count = 1;
            s.audio_keys[0] = {150, SoundCueId::kZenChime, 80U, 0};
            s.audio_keys[1] = {5000, SoundCueId::kEmoLoving, 78U, 0};
            s.audio_key_count = 2;
            break;
        }

        // 33: Music Waltz Grace (3/4 Time — Gold/Lavender Ballroom Sparkles)
        case ScenarioId::kMusicWaltzGrace: {
            s.id = ScenarioId::kMusicWaltzGrace;
            CopyStr(s.name, sizeof(s.name), "music_waltz_grace");
            s.category = ScenarioCategory::kMusic;
            s.duration_ms = 9000;
            s.loop = true;
            s.priority = 12;
            s.idle_weight = 10;
            s.eye_keys[0] = {0, EmotionId::kLoving, false, 0.0f, 0.0f, -1, true, KawaiiMouthType::kSmileArc};
            s.eye_keys[1] = {4500, EmotionId::kRelaxed, false, 0.0f, 0.0f, -1, true, KawaiiMouthType::kCatW};
            s.eye_key_count = 2;
            s.motion_keys[0] = {0, -14.0f, 9.0f, 700, EaseType::kMinJerk};
            s.motion_keys[1] = {3000, 0.0f, 3.0f, 700, EaseType::kMinJerk};
            s.motion_keys[2] = {6000, 14.0f, 9.0f, 700, EaseType::kMinJerk};
            s.motion_key_count = 3;
            s.props[0] = {IconType::kNeonStar, false, 0xF5D061U, 0xB388FFU, PropPathType::kOrbit, 122.0f, 110.0f, 10.0f, 6.0f, 0.35f, 0.0f, 0.90f, 0, 0};
            s.props[1] = {IconType::kMusicNote, true, 0xB388FFU, 0xF5D061U, PropPathType::kBeatSway, 344.0f, 118.0f, 12.0f, 6.0f, 0.45f, 0.0f, 0.95f, 0, 0};
            s.props[2] = {IconType::kHeadphones, true, 0xF5D061U, 0xB388FFU, PropPathType::kBeatBounce, 233.0f, 354.0f, 0.0f, 5.0f, 0.55f, 0.0f, 0.90f, 0, 0};
            s.prop_count = 3;
            s.emitters[0] = {ParticleType::kSparkles, 0xF5D061U, 0xB388FFU, 233.0f, 220.0f, 150.0f, -24.0f, 7, -1};
            s.emitter_count = 1;
            s.audio_keys[0] = {120, SoundCueId::kZenChime, 82U, 2};
            s.audio_key_count = 1;
            break;
        }

        // 34: Music Swing Groove (Swing / 6/8 — Amber/Teal Jazz Vinyl & Notes)
        case ScenarioId::kMusicSwingGroove: {
            s.id = ScenarioId::kMusicSwingGroove;
            CopyStr(s.name, sizeof(s.name), "music_swing_groove");
            s.category = ScenarioCategory::kMusic;
            s.duration_ms = 8000;
            s.loop = true;
            s.priority = 12;
            s.idle_weight = 10;
            s.eye_keys[0] = {0, EmotionId::kHappy, false, 0.0f, 0.0f, -1, true, KawaiiMouthType::kSmileArc};
            s.eye_keys[1] = {4000, EmotionId::kCool, false, 0.0f, 0.0f, -1, true, KawaiiMouthType::kCatW};
            s.eye_key_count = 2;
            s.motion_keys[0] = {0, -13.0f, 7.0f, 520, EaseType::kMinJerk};
            s.motion_keys[1] = {4000, 13.0f, 5.0f, 520, EaseType::kMinJerk};
            s.motion_key_count = 2;
            s.props[0] = {IconType::kVinylDisc, true, 0xFFB84DU, 0x38E8D0U, PropPathType::kBeatBounce, 118.0f, 118.0f, 0.0f, 6.0f, 0.8f, 0.0f, 0.95f, 0, 0};
            s.props[1] = {IconType::kMusicNote, true, 0x38E8D0U, 0xFFB84DU, PropPathType::kBeatSway, 346.0f, 116.0f, 14.0f, 5.0f, 0.7f, 0.0f, 0.95f, 0, 0};
            s.props[2] = {IconType::kPixVinyl, true, 0xFFB84DU, 0x38E8D0U, PropPathType::kBeatSway, 233.0f, 354.0f, 8.0f, 4.0f, 0.7f, 0.0f, 0.95f, 0, 0};
            s.prop_count = 3;
            s.emitters[0] = {ParticleType::kMusicNotes, 0xFFB84DU, 0x38E8D0U, 233.0f, 320.0f, 150.0f, -38.0f, 6, -1};
            s.emitter_count = 1;
            s.audio_keys[0] = {100, SoundCueId::kGrooveBeat, 84U, 1};
            s.audio_key_count = 1;
            break;
        }

        default:
            s.id = ScenarioId::kNone;
            CopyStr(s.name, sizeof(s.name), "none");
            break;
    }
}

} // namespace

bool LoadBuiltinScenario(ScenarioId id, ScenarioDef& out) {
    const size_t idx = static_cast<size_t>(id);
    if (idx >= static_cast<size_t>(ScenarioId::kCount)) {
        PopulateBuiltinScenario(ScenarioId::kNone, out);
        return false;
    }
    PopulateBuiltinScenario(id, out);
    return true;
}

const ScenarioDef& GetBuiltinScenario(ScenarioId id) {
    static ScenarioDef s_cached{};
    static ScenarioId s_last_id = ScenarioId::kCount;
    static bool s_valid = false;
    const ScenarioId norm_id =
        (static_cast<size_t>(id) < static_cast<size_t>(ScenarioId::kCount)) ? id : ScenarioId::kNone;
    if (!s_valid || norm_id != s_last_id) {
        PopulateBuiltinScenario(norm_id, s_cached);
        s_last_id = norm_id;
        s_valid = true;
    }
    return s_cached;
}

} // namespace deskbot
