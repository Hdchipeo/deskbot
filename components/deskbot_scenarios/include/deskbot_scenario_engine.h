#pragma once

#include "deskbot_eyes.h"
#include "deskbot_icon_atlas.h"
#include "deskbot_music_types.h"
#include "deskbot_scenario_types.h"
#include <array>
#include <cstdint>

namespace deskbot {

// Populates `out` with the built-in ScenarioDef without storing all 35 scenarios in static RAM.
bool LoadBuiltinScenario(ScenarioId id, ScenarioDef& out);
// Returns a single cached built-in ScenarioDef (legacy convenience helper).
const ScenarioDef& GetBuiltinScenario(ScenarioId id);

// Portable timeline scenario & visual effects engine (LVGL 9.5, C++17).
// All widgets (2 background props, 4 foreground props, 16 particles, 1 badge) are
// pre-allocated once in Init(); Tick() performs ZERO dynamic memory allocations.
class ScenarioEngine {
public:
    using MotionCommandFn = void (*)(float pan_deg, float tilt_deg, float duration_ms, EaseType ease, void* user_data);
    using AudioCommandFn = void (*)(SoundCueId cue, uint8_t volume_pct, int8_t pitch_semitones, bool is_idle_scenario, void* user_data);
    using AudioAssetCommandFn = void (*)(SoundCueId fallback_cue,
                                         const char* asset_path,
                                         uint8_t volume_pct,
                                         int8_t pitch_semitones,
                                         bool is_idle_scenario,
                                         void* user_data);
    using MediaCommandFn = void (*)(const char* media_asset, uint8_t placement, bool active, void* user_data);
    using BgMediaCommandFn = void (*)(const char* bg_media_asset, uint8_t opacity, bool active, void* user_data);

    ScenarioEngine() = default;
    ~ScenarioEngine() = default;

    ScenarioEngine(const ScenarioEngine&) = delete;
    ScenarioEngine& operator=(const ScenarioEngine&) = delete;

    bool Init(DeskbotEyes* eyes, MotionCommandFn motion_cb = nullptr, void* motion_user_data = nullptr);
    void SetAudioCallback(AudioCommandFn audio_cb, void* audio_user_data = nullptr);
    void SetAudioAssetCallback(AudioAssetCommandFn audio_asset_cb, void* audio_asset_user_data = nullptr);
    void SetMediaCallback(MediaCommandFn media_cb, void* media_user_data = nullptr);
    void SetBgMediaCallback(BgMediaCommandFn bg_media_cb, void* bg_media_user_data = nullptr);

    bool PlayScenario(ScenarioId id, uint32_t duration_override_ms = 0, uint8_t priority = 20);
    bool PlayCustomScenario(const ScenarioDef& def, uint8_t priority = 30, uint32_t duration_override_ms = 0);
    void StopScenario(bool smooth_return = true);

    void SetWeather(WeatherCondition cond, int8_t temp_c);
    WeatherCondition GetWeatherCondition() const { return weather_cond_; }
    int8_t GetWeatherTempC() const { return weather_temp_c_; }

    void SetAudioRms(float rms);

    // Feeds live MusicFrame from MusicAnalyzer; auto-selects music scenario when external music starts.
    void SetMusicFrame(const MusicFrame& frame, bool show_bpm_badge = true);
    bool IsExternalMusicMode() const { return external_music_mode_; }
    static ScenarioId ScenarioForMusicVibe(MusicVibe vibe);

    // Preempts low-priority IDLE scenarios immediately upon touch, wake word, or explicit user input.
    void OnUserActivity();

    void Tick(uint32_t dt_ms, DeviceUiState device_state);

    bool IsActive() const { return active_; }
    ScenarioId GetActiveScenarioId() const { return active_ ? active_def_.id : ScenarioId::kNone; }
    const char* GetActiveScenarioName() const { return active_ ? active_def_.name : "none"; }
    bool IsControllingGaze() const { return controlling_gaze_; }

private:
    struct ParticleSlot {
        lv_obj_t* obj = nullptr;
        bool      active = false;
        float     x = 0.0f;
        float     y = 0.0f;
        float     vx = 0.0f;
        float     vy = 0.0f;
        float     life = 0.0f;
        float     max_life = 1.0f;
        uint8_t   emitter_idx = 0;
        int32_t   last_x = -9999;
        int32_t   last_y = -9999;
        uint8_t   last_opa = 0;
        bool      last_vis = false;
    };

    static constexpr size_t kMaxBgProps = 2;
    static constexpr size_t kMaxFgProps = 4;
    static constexpr size_t kMaxParticles = 16;

    void ResetTimelineState();
    void UpdateProps(float anim_t_s, float dt_s);
    void UpdateParticles(float dt_s);
    void SpawnParticle(ParticleSlot& p, const ParticleEmitterDef& em, float origin_x, float origin_y);
    void UpdateBadge();
    uint32_t NextRand();

    DeskbotEyes*    eyes_ = nullptr;
    MotionCommandFn motion_cb_ = nullptr;
    void*           motion_user_data_ = nullptr;
    AudioCommandFn      audio_cb_ = nullptr;
    void*               audio_user_data_ = nullptr;
    AudioAssetCommandFn audio_asset_cb_ = nullptr;
    void*               audio_asset_user_data_ = nullptr;
    MediaCommandFn      media_cb_ = nullptr;
    void*               media_user_data_ = nullptr;
    bool                media_active_ = false;
    BgMediaCommandFn    bg_media_cb_ = nullptr;
    void*               bg_media_user_data_ = nullptr;
    bool                bg_media_active_ = false;
    bool                initialized_ = false;

    std::array<CompositeIconWidget, kMaxBgProps> bg_props_{};
    std::array<CompositeIconWidget, kMaxFgProps> fg_props_{};
    std::array<ParticleSlot, kMaxParticles>      particles_{};

    lv_obj_t* badge_bg_ = nullptr;
    lv_obj_t* badge_label_ = nullptr;
    bool      badge_visible_ = false;

    bool        active_ = false;
    ScenarioDef active_def_{};
    ScenarioDef load_tmp_def_{};
    uint8_t     active_priority_ = 0;
    uint32_t    elapsed_ms_ = 0;
    uint32_t    prev_elapsed_ms_ = 0;
    uint32_t    prop_tick_accum_ms_ = 0;
    bool        eye_key_fired_[kMaxEyeKeyframes]{};
    bool        motion_key_fired_[kMaxMotionKeyframes]{};
    bool        audio_key_fired_[kMaxAudioKeyframes]{};
    int8_t      active_follow_prop_ = -1;
    bool        controlling_gaze_ = false;
    bool        auto_thinking_active_ = false;

    float prop_pos_x_[kMaxPropTracks]{};
    float prop_pos_y_[kMaxPropTracks]{};
    bool  prop_active_[kMaxPropTracks]{};
    float bounce_x_[kMaxPropTracks]{};
    float bounce_y_[kMaxPropTracks]{};
    float bounce_vx_[kMaxPropTracks]{};
    float bounce_vy_[kMaxPropTracks]{};

    WeatherCondition weather_cond_ = WeatherCondition::kUnknown;
    int8_t           weather_temp_c_ = 26;
    float            audio_rms_ = 0.0f;
    float            anim_time_s_ = 0.0f;
    uint32_t         rng_state_ = 0x13579BDFU;

    MusicFrame       music_frame_{};
    bool             external_music_mode_ = false;
    bool             show_bpm_badge_ = true;
    int16_t          last_badge_bpm_ = -1;
    MusicVibe        last_badge_vibe_ = MusicVibe::kNone;
    TimeSignature    last_badge_meter_ = TimeSignature::kUnknown;
    char             last_badge_txt_[48]{};
    bool             prev_music_beat_hit_ = false;
};

} // namespace deskbot
