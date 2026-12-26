#include "deskbot_scenario_engine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace deskbot {

namespace {

constexpr float kPi = 3.14159265358979323846f;

#ifdef ESP_PLATFORM
constexpr size_t kMaxActiveParticles = 8; // Cap concurrent particle widgets on ESP32-S3 for >45 FPS
#else
constexpr size_t kMaxActiveParticles = 16;
#endif

inline float ClampF(float v, float lo, float hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline int32_t RoundI(float v) {
    return static_cast<int32_t>(std::lround(v));
}

void MakePlainObj(lv_obj_t* obj) {
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
}

void SetVis(lv_obj_t* obj, bool vis) {
    if (obj == nullptr) {
        return;
    }
    if (vis) {
        lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    }
}

} // namespace

bool ScenarioEngine::Init(DeskbotEyes* eyes, MotionCommandFn motion_cb, void* motion_user_data) {
    if (eyes == nullptr || eyes->GetBackgroundLayer() == nullptr || eyes->GetForegroundLayer() == nullptr) {
        return false;
    }

    eyes_ = eyes;
    motion_cb_ = motion_cb;
    motion_user_data_ = motion_user_data;

    lv_obj_t* bg = eyes_->GetBackgroundLayer();
    lv_obj_t* fg = eyes_->GetForegroundLayer();

    for (size_t i = 0; i < kMaxBgProps; ++i) {
        if (!CreateCompositeIcon(bg, bg_props_[i])) {
            return false;
        }
    }
    for (size_t i = 0; i < kMaxFgProps; ++i) {
        if (!CreateCompositeIcon(fg, fg_props_[i])) {
            return false;
        }
    }

    for (size_t i = 0; i < kMaxParticles; ++i) {
        particles_[i].obj = lv_obj_create(fg);
        MakePlainObj(particles_[i].obj);
        lv_obj_set_size(particles_[i].obj, 8, 8);
        SetVis(particles_[i].obj, false);
        particles_[i].active = false;
    }

    // Circular-safe bottom status badge (weather / temperature / Pomodoro timer / music BPM+meter)
    badge_bg_ = lv_obj_create(fg);
    MakePlainObj(badge_bg_);
    lv_obj_set_size(badge_bg_, 184, 28);
    lv_obj_set_pos(badge_bg_, (eyes_->GetConfig().screen_size_px - 184) / 2, 392);
    lv_obj_set_style_radius(badge_bg_, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(badge_bg_, lv_color_hex(0x101824), 0);
    lv_obj_set_style_bg_opa(badge_bg_, LV_OPA_80, 0);
    lv_obj_set_style_border_width(badge_bg_, 1, 0);
    lv_obj_set_style_border_color(badge_bg_, lv_color_hex(0x2E4360), 0);
    SetVis(badge_bg_, false);

    badge_label_ = lv_label_create(badge_bg_);
    lv_obj_clear_flag(badge_label_, LV_OBJ_FLAG_CLICKABLE);
#if defined(LV_FONT_MONTSERRAT_12) && LV_FONT_MONTSERRAT_12
    lv_obj_set_style_text_font(badge_label_, &lv_font_montserrat_12, 0);
#else
    lv_obj_set_style_text_font(badge_label_, LV_FONT_DEFAULT, 0);
#endif
    lv_obj_set_style_text_color(badge_label_, lv_color_hex(0xCBE7FF), 0);
    lv_obj_center(badge_label_);
    lv_label_set_text(badge_label_, "");

    if (!acting_.Init(fg)) return false;
    initialized_ = true;
    return true;
}

void ScenarioEngine::SetAudioCallback(AudioCommandFn audio_cb, void* audio_user_data) {
    audio_cb_ = audio_cb;
    audio_user_data_ = audio_user_data;
}

void ScenarioEngine::SetAudioAssetCallback(AudioAssetCommandFn audio_asset_cb, void* audio_asset_user_data) {
    audio_asset_cb_ = audio_asset_cb;
    audio_asset_user_data_ = audio_asset_user_data;
}

void ScenarioEngine::SetMediaCallback(MediaCommandFn media_cb, void* media_user_data) {
    media_cb_ = media_cb;
    media_user_data_ = media_user_data;
}

void ScenarioEngine::SetBgMediaCallback(BgMediaCommandFn bg_media_cb, void* bg_media_user_data) {
    bg_media_cb_ = bg_media_cb;
    bg_media_user_data_ = bg_media_user_data;
}

uint32_t ScenarioEngine::NextRand() {
    rng_state_ = rng_state_ * 1664525U + 1013904223U;
    return rng_state_;
}

void ScenarioEngine::ResetTimelineState() {
    elapsed_ms_ = 0;
    prev_elapsed_ms_ = 0;
    prop_tick_accum_ms_ = 33U; // Draw initial scenario props immediately on first tick
    active_follow_prop_ = -1;
    last_badge_txt_[0] = '\0';
    controlling_gaze_ = false;
    for (size_t i = 0; i < kMaxEyeKeyframes; ++i) {
        eye_key_fired_[i] = false;
    }
    for (size_t i = 0; i < kMaxMotionKeyframes; ++i) {
        motion_key_fired_[i] = false;
    }
    for (size_t i = 0; i < kMaxAudioKeyframes; ++i) {
        audio_key_fired_[i] = false;
    }
    for (size_t i = 0; i < kMaxPropTracks; ++i) {
        prop_active_[i] = false;
        const auto& tr = active_def_.props[i];
        prop_pos_x_[i] = tr.cx;
        prop_pos_y_[i] = tr.cy;
        bounce_x_[i] = tr.cx;
        bounce_y_[i] = tr.cy;
        bounce_vx_[i] = 105.0f;
        bounce_vy_[i] = 82.0f;
    }
    for (size_t i = 0; i < kMaxParticles; ++i) {
        particles_[i].active = false;
        particles_[i].last_vis = false;
        SetVis(particles_[i].obj, false);
    }
}

bool ScenarioEngine::PlayScenario(ScenarioId id, uint32_t duration_override_ms, uint8_t priority) {
    if (!initialized_ || id == ScenarioId::kNone ||
        static_cast<uint8_t>(id) >= static_cast<uint8_t>(ScenarioId::kCount)) {
        return false;
    }
    if (!LoadBuiltinScenario(id, load_tmp_def_)) {
        return false;
    }
    if (duration_override_ms > 0U) {
        load_tmp_def_.duration_ms = duration_override_ms;
        load_tmp_def_.loop = false;
    }
    return PlayCustomScenario(load_tmp_def_, priority);
}

bool ScenarioEngine::PlayCustomScenario(const ScenarioDef& def, uint8_t priority, uint32_t duration_override_ms) {
    if (!initialized_ || (def.id == ScenarioId::kNone && def.name[0] == '\0')) {
        return false;
    }
    if (active_ && priority < active_priority_) {
        return false;
    }

    if (IsRetiredLibraryName(def.name) && !ResolveLibraryName(def.name)) return false;
    eyes_->StopEyeMotion();
    if (active_ && playback_observer_) playback_observer_(active_def_.name, false, false, active_priority_, playback_observer_user_);
    if (servo_plan_ && servo_cb_) {
        SceneServoReference release{}; release.generation=++servo_generation_; servo_cb_(release,servo_user_);
    }
    CancelVoice("replace");
    acting_.Stop(active_ && active_def_.context_mode==ScenarioContextMode::kListenQuiet ? nullptr : eyes_);
    active_def_ = def;
    if (FindRigRecipe(def.name)) {
        // Ignore old icon/media timelines arriving through an alias or old DBS.
        // Canonical native eye/audio cues and rig metadata come from one registry.
        if (!LoadLibraryScenario(def.name,active_def_)) return false;
        active_def_.id=def.id;
        // Caller overrides (preview/controller) remain explicit, never persisted.
        if(duration_override_ms==0 && def.duration_ms!=0 && std::strcmp(def.name,active_def_.name)==0)
            active_def_.duration_ms=def.duration_ms;
        active_def_.loop=def.loop;
    }
    if (duration_override_ms > 0U) {
        active_def_.duration_ms = duration_override_ms;
        active_def_.loop = false;
    }
    if (active_def_.id == ScenarioId::kNone) {
        active_def_.id = kCustomScenarioId;
    }
    const auto* recipe = FindRigRecipe(active_def_.name);
    eyes_->SetSceneSparklesSuppressed(recipe && recipe->action == RigAction::Music && recipe->variant >= 10);
    // The auto music scene supplies visuals only. Claiming the servo here
    // would cause MotionEngine to reject every live dance command.
    const bool auto_music = external_music_mode_ && priority == 16U &&
                            active_def_.category == ScenarioCategory::kMusic;
    servo_plan_ = recipe && !auto_music ? recipe->servo : nullptr;
    voice_plan_ = recipe ? recipe->voice : nullptr;
    voice_fired_ = 0; voice_inflight_ = voice_blocked_ = false; ++voice_generation_;
    voice_cooldown_ = false;
    if (recipe) {
        for (size_t i=0;i<kPreviewSceneCount;++i) if (&RigRecipeAt(i)==recipe) voice_index_=static_cast<uint8_t>(i);
        voice_cooldown_ = voice_index_<kLibrarySceneCount && (voice_seen_ & (uint64_t{1}<<voice_index_)) && voice_clock_ms_-voice_last_start_[voice_index_]<60000;
    }
    playback_budget_ms_ = 0;
    if (servo_plan_) {
        const uint32_t requested=duration_override_ms ? duration_override_ms :
            (def.duration_ms != servo_plan_->duration_ms ? def.duration_ms : 0U);
        playback_budget_ms_=requested;
        active_def_.duration_ms=servo_plan_->duration_ms;
    }
    CancelVoice("begin"); // Generation barrier also cancels old pending starts before this scene's first cue.
    active_priority_ = priority;
    active_ = true;
    auto_thinking_active_ = (def.id == ScenarioId::kDeepThinking);

    ResetTimelineState();
    ++servo_generation_; servo_loops_=playback_total_ms_=0;
    servo_prepare_elapsed_=servo_prepare_ms_=servo_entry_pan_=servo_entry_tilt_=0;
    servo_beat_accum_=servo_last_beat_=servo_music_tilt_=0; servo_beat_valid_=false;
    if (servo_plan_ && servo_pose_cb_) {
        float pan_velocity=0,tilt_velocity=0;
        servo_pose_cb_(servo_entry_pan_,servo_entry_tilt_,pan_velocity,tilt_velocity,servo_user_);
        const auto first=SampleServoPlan(*servo_plan_,0,servo_generation_);
        if(servo_plan_->mode==SceneServoMode::kTrack)
            servo_prepare_ms_=ServoTransitionMs(first.pan_deg-servo_entry_pan_,first.tilt_deg-servo_entry_tilt_,first.max_vel_dps,first.max_acc_dps2);
        const float speed=std::max(std::fabs(pan_velocity),std::fabs(tilt_velocity));
        if(speed>.5f)servo_prepare_ms_=std::max(servo_prepare_ms_,250.0f+1300.0f*speed/std::max(1.0f,first.max_acc_dps2>0?first.max_acc_dps2:180.0f));
    }
    if (servo_cb_) EmitSceneServo();
    if (acting_.Start(active_def_.name,active_def_.duration_ms)) controlling_gaze_ = true;
    UpdateBadge();

    if (bg_media_active_ && bg_media_cb_ != nullptr) {
        bg_media_cb_("", 255U, false, bg_media_user_data_);
        bg_media_active_ = false;
    }
    if (active_def_.bg_media_asset[0] != '\0' && bg_media_cb_ != nullptr) {
        bg_media_cb_(active_def_.bg_media_asset, active_def_.bg_media_opacity, true, bg_media_user_data_);
        bg_media_active_ = true;
    }
    if (media_active_ && media_cb_ != nullptr) {
        media_cb_("", 0U, false, media_user_data_);
        media_active_ = false;
    }
    if (active_def_.media_asset[0] != '\0' && media_cb_ != nullptr) {
        media_cb_(active_def_.media_asset, active_def_.media_placement, true, media_user_data_);
        media_active_ = true;
    }
    if (playback_observer_) playback_observer_(active_def_.name, true, false, active_priority_, playback_observer_user_);
    return true;
}

void ScenarioEngine::EmitSceneServo() {
    if (!servo_plan_) return;
    const ServoPlan* plan=servo_plan_;
    WeatherCondition weather=rig_inputs_.weather==WeatherCondition::kUnknown ? weather_cond_ : rig_inputs_.weather;
    if(active_def_.id==ScenarioId::kWeatherSnowCold)weather=WeatherCondition::kSnow;
    if(active_def_.id==ScenarioId::kWeatherStorm)weather=WeatherCondition::kStorm;
    if(active_def_.id==ScenarioId::kWeatherCloudy)weather=WeatherCondition::kCloudy;
    if (weather!=WeatherCondition::kUnknown && active_def_.category==ScenarioCategory::kWeather) {
        const bool sunny=weather==WeatherCondition::kSunny || weather==WeatherCondition::kHot;
        const auto* weather=FindRigRecipe(sunny ? "weather_sunny__v1" : "weather_rainy__v1");
        if(weather) plan=weather->servo;
    }
    auto ref=SampleServoPlan(*plan,elapsed_ms_,servo_generation_,servo_loops_);
    if(active_def_.category==ScenarioCategory::kWeather && (weather==WeatherCondition::kCold || weather==WeatherCondition::kSnow)) {
        ref.pan_deg*=.25f;ref.tilt_deg=-std::fabs(ref.tilt_deg)*.6f;
    }
    if (servo_prepare_elapsed_<servo_prepare_ms_) {
        float u=servo_prepare_elapsed_/servo_prepare_ms_;
        u=u*u*u*(10+u*(-15+6*u));
        ref.pan_deg=servo_entry_pan_+(ref.pan_deg-servo_entry_pan_)*u;
        ref.tilt_deg=servo_entry_tilt_+(ref.tilt_deg-servo_entry_tilt_)*u;
    }
    if (plan->music && servo_prepare_elapsed_>=servo_prepare_ms_) {
        const float phase=std::clamp(music_frame_.beat_phase,0.0f,1.0f);
        float desired=0;
        if(music_frame_.external_music_active) {
            if(servo_beat_valid_) {
                float delta=phase-servo_last_beat_; if(delta<-.5f)delta+=1; if(delta>.5f)delta-=1;
                servo_beat_accum_+=std::clamp(delta,0.0f,.25f);
            } else servo_beat_accum_=phase;
            desired=1.2f*std::clamp(music_frame_.energy,0.0f,1.0f)*std::sin(servo_beat_accum_*1.57079633f);
        }
        servo_beat_valid_=music_frame_.external_music_active;servo_last_beat_=phase;
        servo_music_tilt_+=std::clamp(desired-servo_music_tilt_,-.06f,.06f);
        ref.tilt_deg=std::clamp(ref.tilt_deg+servo_music_tilt_,-12.0f,12.0f);
    }
    if(eyes_->GetDeviceState()==DeviceUiState::kSpeaking) {ref.pan_deg*=.35f;ref.tilt_deg*=.35f;}
    if(servo_cb_) servo_cb_(ref,servo_user_);
    else if(ref.mode==SceneServoMode::kTrack && motion_cb_)
        motion_cb_(ref.pan_deg,ref.tilt_deg,20.0f,EaseType::kLinearClamped,motion_user_data_);
}

void ScenarioEngine::CancelVoice(const char* reason) {
    if (voice_cb_ && voice_plan_) {
        VoiceCommand command{};
        command.generation = voice_generation_;
        command.scene_ms = elapsed_ms_;
        command.reason = reason;
        voice_cb_(command, voice_user_);
    }
    voice_inflight_ = false;
}

void ScenarioEngine::TickVoice(DeviceUiState state) {
    if (!voice_plan_ || !voice_cb_)
        return;
    WeatherCondition weather =
        rig_inputs_.weather == WeatherCondition::kUnknown ? weather_cond_ : rig_inputs_.weather;
    if (active_def_.id == ScenarioId::kWeatherSnowCold)
        weather = WeatherCondition::kSnow;
    if (active_def_.id == ScenarioId::kWeatherStorm)
        weather = WeatherCondition::kStorm;
    if (active_def_.id == ScenarioId::kWeatherCloudy)
        weather = WeatherCondition::kCloudy;
    const bool weather_scene = active_def_.category == ScenarioCategory::kWeather;
    const bool weather_unvoiced = weather_scene && (weather == WeatherCondition::kCold ||
                                                    weather == WeatherCondition::kSnow ||
                                                    weather == WeatherCondition::kCloudy);
    if (weather_scene && !voice_fired_ && weather != WeatherCondition::kUnknown &&
        !weather_unvoiced) {
        const bool sun = weather == WeatherCondition::kSunny || weather == WeatherCondition::kHot;
        const auto* effective = FindRigRecipe(sun ? "weather_sunny__v1" : "weather_rainy__v1");
        if (effective)
            voice_plan_ = effective->voice;
    }
    const bool blocked = state != DeviceUiState::kIdle || external_music_mode_ ||
                         weather_unvoiced ||
                         active_def_.context_mode == ScenarioContextMode::kListenQuiet;
    if ((blocked && !voice_blocked_) || (voice_inflight_ && voice_clock_ms_ >= voice_end_ms_))
        CancelVoice(blocked ? "preempt" : "end");
    voice_blocked_ = blocked;
    if (servo_loops_)
        return;  // Voice is intro-only; its fired mask never resets on a visual loop.
    for (uint8_t i = 0; i < voice_plan_->count; ++i) {
        const auto& cue = voice_plan_->cues[i];
        if ((voice_fired_ & (1U << i)) || elapsed_ms_ < cue.at_ms)
            continue;
        voice_fired_ |= static_cast<uint8_t>(1U << i);
        VoiceCommand command{};
        command.cue = &cue;
        command.generation = voice_generation_;
        command.scene_ms = elapsed_ms_;
        command.is_idle = active_priority_ <= 15;
        const bool late = elapsed_ms_ - cue.at_ms > 120;
        command.kind = (blocked || voice_cooldown_ || late) ? VoiceCommand::Kind::kSkip
                                                            : VoiceCommand::Kind::kStart;
        command.reason = blocked ? "busy" : voice_cooldown_ ? "cooldown" : late ? "late" : "cue";
        if (voice_cb_(command, voice_user_) && command.kind == VoiceCommand::Kind::kStart) {
            voice_inflight_ = true;
            voice_end_ms_ = voice_clock_ms_ + cue.duration_ms + 80;
            voice_seen_ |= uint64_t{1} << voice_index_;
            voice_last_start_[voice_index_] = voice_clock_ms_;
        }
    }
}

void ScenarioEngine::StopScenario(bool smooth_return) {
    if (!initialized_) {
        return;
    }
    if (active_ && playback_observer_) {
        const bool completed = !active_def_.loop && elapsed_ms_ >= active_def_.duration_ms;
        playback_observer_(active_def_.name, false, completed, active_priority_, playback_observer_user_);
    }
    CancelVoice("stop");
    voice_plan_=nullptr;
    const bool quiet = active_ && active_def_.context_mode == ScenarioContextMode::kListenQuiet;
    const bool motionless=quiet || acting_.IsMotionless();
    if (servo_plan_ && servo_cb_) {
        SceneServoReference release{}; release.generation=++servo_generation_;
        release.return_to_neutral=smooth_return && !motionless && eyes_->GetDeviceState()==DeviceUiState::kIdle;
        servo_cb_(release,servo_user_);
    }
    const bool had_servo_plan=servo_plan_!=nullptr;
    servo_plan_=nullptr;
    acting_.Stop(quiet ? nullptr : eyes_);
    eyes_->SetSceneSparklesSuppressed(false);
    if (bg_media_active_ && bg_media_cb_ != nullptr) {
        bg_media_cb_("", 255U, false, bg_media_user_data_);
    }
    bg_media_active_ = false;
    if (media_active_ && media_cb_ != nullptr) {
        media_cb_("", 0U, false, media_user_data_);
    }
    media_active_ = false;
    active_ = false;
    active_priority_ = 0;
    auto_thinking_active_ = false;
    active_follow_prop_ = -1;
    prop_tick_accum_ms_ = 33U;

    for (size_t i = 0; i < kMaxBgProps; ++i) {
        SetCompositeIconVisible(bg_props_[i], false);
    }
    for (size_t i = 0; i < kMaxFgProps; ++i) {
        SetCompositeIconVisible(fg_props_[i], false);
    }
    for (size_t i = 0; i < kMaxParticles; ++i) {
        particles_[i].active = false;
        particles_[i].last_vis = false;
        SetVis(particles_[i].obj, false);
    }
    if (badge_visible_) {
        SetVis(badge_bg_, false);
        badge_visible_ = false;
    }
    last_badge_bpm_ = -1;
    last_badge_vibe_ = MusicVibe::kNone;
    last_badge_txt_[0] = '\0';

    if (controlling_gaze_ && eyes_ != nullptr) {
        eyes_->ClearGazeOverride();
    }
    controlling_gaze_ = false;
    if (!quiet && eyes_ != nullptr) {
        eyes_->SetMouthOverride(KawaiiMouthType::kNone, false);
    }

    if (smooth_return && !quiet && eyes_ != nullptr && eyes_->GetDeviceState() == DeviceUiState::kIdle) {
        eyes_->SetEmotion(EmotionId::kNeutral);
        if (!motionless && motion_cb_ != nullptr && !(had_servo_plan && servo_cb_)) {
            motion_cb_(0.0f, 0.0f, 450.0f, EaseType::kMinJerk, motion_user_data_);
        }
    }
}

void ScenarioEngine::SetWeather(WeatherCondition cond, int8_t temp_c) {
    weather_cond_ = cond;
    weather_temp_c_ = static_cast<int8_t>(std::clamp<int>(temp_c, -40, 60));
    if (active_ && active_def_.show_weather_badge) {
        UpdateBadge();
    }
}

void ScenarioEngine::SetAudioRms(float rms) {
    audio_rms_ = ClampF(rms, 0.0f, 1.0f);
}

ScenarioId ScenarioEngine::ScenarioForMusicVibe(MusicVibe vibe) {
    switch (vibe) {
        case MusicVibe::kLofiChill:     return ScenarioId::kMusicLofiChill;
        case MusicVibe::kDiscoFunk:     return ScenarioId::kMusicDiscoRetro;
        case MusicVibe::kRockEnergy:    return ScenarioId::kMusicRockEnergy;
        case MusicVibe::kAcousticDream: return ScenarioId::kMusicAcousticDream;
        case MusicVibe::kWaltz:         return ScenarioId::kMusicWaltzGrace;
        case MusicVibe::kSwingShuffle:  return ScenarioId::kMusicSwingGroove;
        case MusicVibe::kNeonParty:
        case MusicVibe::kPopGroove:
        case MusicVibe::kNone:
        default:                        return ScenarioId::kMusicGroove;
    }
}

void ScenarioEngine::SetMusicFrame(const MusicFrame& frame, bool show_bpm_badge) {
    music_frame_ = frame;
    show_bpm_badge_ = show_bpm_badge;
    external_music_mode_ = frame.external_music_active;
    if (frame.beat_hit) {
        prev_music_beat_hit_ = true;
    }
}

void ScenarioEngine::OnUserActivity() {
    if (!active_) {
        return;
    }
    // Immediately yield IDLE / ambient scenarios so touch, voice or manual controls feel instantaneous
    if (acting_.IsActive() || active_priority_ <= 15U) {
        StopScenario(false);
    }
}

void ScenarioEngine::UpdateBadge() {
    if (!initialized_ || badge_bg_ == nullptr || badge_label_ == nullptr) {
        return;
    }
    if (external_music_mode_ && active_ && active_def_.category == ScenarioCategory::kMusic) {
        if (!show_bpm_badge_) {
            if (badge_visible_) {
                SetVis(badge_bg_, false);
                badge_visible_ = false;
            }
            return;
        }
        const int16_t bpm_i = static_cast<int16_t>(std::lround(music_frame_.bpm));
        const TimeSignature disp_meter =
            (music_frame_.meter_conf >= 0.45f) ? music_frame_.meter : TimeSignature::kUnknown;
        if (!badge_visible_ || std::abs(bpm_i - last_badge_bpm_) >= 2 ||
            music_frame_.vibe != last_badge_vibe_ || disp_meter != last_badge_meter_) {
            const char* meter_str =
                (disp_meter != TimeSignature::kUnknown) ? TimeSignatureToName(disp_meter) : "?";
            char txt[44]{};
            std::snprintf(txt, sizeof(txt), "%d BPM | %s | %s",
                          static_cast<int>(bpm_i), meter_str, MusicVibeToName(music_frame_.vibe));
            lv_label_set_text(badge_label_, txt);
            last_badge_bpm_ = bpm_i;
            last_badge_vibe_ = music_frame_.vibe;
            last_badge_meter_ = disp_meter;
        }
        if (!badge_visible_) {
            SetVis(badge_bg_, true);
            badge_visible_ = true;
        }
        return;
    }
    if (!active_ || !active_def_.show_weather_badge) {
        if (badge_visible_) {
            SetVis(badge_bg_, false);
            badge_visible_ = false;
        }
        return;
    }

    char txt[48]{};
    if (active_def_.badge_text[0] != '\0') {
        std::snprintf(txt, sizeof(txt), "%s", active_def_.badge_text);
    } else if (active_def_.category == ScenarioCategory::kWeather) {
        const WeatherCondition cond = (weather_cond_ != WeatherCondition::kUnknown)
                                          ? weather_cond_
                                          : WeatherCondition::kSunny;
        std::snprintf(txt, sizeof(txt), "%s  %d C", WeatherToName(cond), static_cast<int>(weather_temp_c_));
    } else {
        std::snprintf(txt, sizeof(txt), "%s", active_def_.name);
    }

    if (badge_visible_ && std::strcmp(txt, last_badge_txt_) == 0) {
        return;
    }
    std::strncpy(last_badge_txt_, txt, sizeof(last_badge_txt_) - 1U);
    last_badge_txt_[sizeof(last_badge_txt_) - 1U] = '\0';
    lv_label_set_text(badge_label_, txt);
    SetVis(badge_bg_, true);
    badge_visible_ = true;
}

void ScenarioEngine::Tick(uint32_t dt_ms, DeviceUiState device_state) {
    if (!initialized_) {
        return;
    }
    voice_clock_ms_ += dt_ms;
    const float dt_s = ClampF(static_cast<float>(dt_ms) * 0.001f, 0.001f, 0.050f);
    anim_time_s_ += dt_s;

    // Full performances yield immediately to voice/error regardless of priority.
    if (acting_.IsActive() && active_def_.context_mode == ScenarioContextMode::kFull &&
        device_state != DeviceUiState::kIdle) {
        StopScenario(false);
    }
    // 1. Automatic DeviceUiState coordination & safety preemption
    const bool keep_talking = (device_state == DeviceUiState::kSpeaking && active_ &&
                               active_def_.context_mode == ScenarioContextMode::kTalkOverlay);
    const bool keep_listening = (device_state == DeviceUiState::kListening && active_ &&
                                 active_def_.context_mode == ScenarioContextMode::kListenQuiet);

    if (device_state == DeviceUiState::kError ||
        ((device_state == DeviceUiState::kListening || device_state == DeviceUiState::kSpeaking) &&
         !keep_talking && !keep_listening)) {
        if (active_ && (acting_.IsActive() || active_priority_ <= 20U)) {
            StopScenario(false);
        }
        return;
    }

    if (device_state == DeviceUiState::kThinking &&
        !(active_ && active_def_.context_mode == ScenarioContextMode::kListenQuiet)) {
        if (!active_ || (active_priority_ < 24U)) {
            PlayScenario(ScenarioId::kDeepThinking, 0, 24);
        }
    } else if (auto_thinking_active_) {
        StopScenario(true);
        return;
    }

    // 1b. Autonomous Music-Reactive Scenario coordination in DeviceUiState::kIdle
    if (device_state == DeviceUiState::kIdle) {
        if (external_music_mode_) {
            const ScenarioId target_sc = ScenarioForMusicVibe(music_frame_.vibe);
            if (!active_ ||
                active_priority_ < 16U ||
                (active_priority_ == 16U && active_def_.category == ScenarioCategory::kMusic &&
                 active_def_.id != target_sc)) {
                PlayScenario(target_sc, 0, 16);
            }
            if (active_ && active_def_.category == ScenarioCategory::kMusic) {
                UpdateBadge();
            }
        } else if (active_ && active_priority_ == 16U && active_def_.category == ScenarioCategory::kMusic) {
            StopScenario(true);
            return;
        }
    }

    if (!active_) {
        return;
    }

    // Pre-roll is physical transition time, never compression of the scene story.
    if (servo_plan_ && servo_prepare_elapsed_ < servo_prepare_ms_) {
        servo_prepare_elapsed_=std::min(servo_prepare_ms_,servo_prepare_elapsed_+dt_ms);
        EmitSceneServo();
        return;
    }
    // 2. Advance the authored clock. A short override is a playback budget only.
    playback_total_ms_ += dt_ms;
    if (playback_budget_ms_ && playback_total_ms_ >= playback_budget_ms_) { StopScenario(true); return; }
    elapsed_ms_ += dt_ms;
    const uint32_t dur = std::max<uint32_t>(500U, active_def_.duration_ms);
    if (elapsed_ms_ >= dur) {
        if (active_def_.loop) {
            elapsed_ms_ %= dur;
            ++servo_loops_;
            if(acting_.IsActive()) acting_.Start(active_def_.name,dur);
            for (size_t i = 0; i < kMaxEyeKeyframes; ++i) {
                eye_key_fired_[i] = false;
            }
            for (size_t i = 0; i < kMaxMotionKeyframes; ++i) {
                motion_key_fired_[i] = false;
            }
            for (size_t i = 0; i < kMaxAudioKeyframes; ++i) {
                audio_key_fired_[i] = false;
            }
        } else {
            StopScenario(true);
            return;
        }
    }

    TickVoice(device_state);

    // 3. Fire Eye Keyframes
    const uint8_t ek_cnt = std::min<uint8_t>(active_def_.eye_key_count, kMaxEyeKeyframes);
    for (uint8_t i = 0; i < ek_cnt; ++i) {
        if (!eye_key_fired_[i] && elapsed_ms_ >= active_def_.eye_keys[i].t_ms) {
            eye_key_fired_[i] = true;
            if(active_def_.context_mode==ScenarioContextMode::kListenQuiet)continue;
            const auto& kf = active_def_.eye_keys[i];
            if (active_def_.context_mode != ScenarioContextMode::kListenQuiet && !keep_talking) eyes_->SetEmotion(kf.emotion);
            if (!keep_talking && active_def_.context_mode != ScenarioContextMode::kListenQuiet) {
                eyes_->SetMouthOverride(kf.mouth_override, kf.use_mouth_override);
            }
            active_follow_prop_ = kf.follow_prop_idx;
            if (kf.override_gaze && kf.follow_prop_idx < 0) {
                eyes_->SetGazeTarget(kf.gaze_x, kf.gaze_y, true);
                controlling_gaze_ = true;
            } else if (!kf.override_gaze && kf.follow_prop_idx < 0) {
                if (controlling_gaze_) {
                    eyes_->ClearGazeOverride();
                }
                controlling_gaze_ = false;
            }
        }
    }

    // 4. Fire Motion Keyframes (suppressed during external music & quiet listening so mic stays silent)
    const uint8_t mk_cnt = std::min<uint8_t>(active_def_.motion_key_count, kMaxMotionKeyframes);
    for (uint8_t i = 0; i < mk_cnt; ++i) {
        if (!motion_key_fired_[i] && elapsed_ms_ >= active_def_.motion_keys[i].t_ms) {
            motion_key_fired_[i] = true;
            if (!servo_plan_ && !external_music_mode_ && active_def_.context_mode != ScenarioContextMode::kListenQuiet && !keep_listening && motion_cb_ != nullptr) {
                const auto& mk = active_def_.motion_keys[i];
                motion_cb_(mk.pan_deg, mk.tilt_deg, static_cast<float>(mk.duration_ms), mk.ease, motion_user_data_);
            }
        }
    }

    // 4b. Fire Audio Keyframes (suppressed during external music, active speech, or quiet listening)
    const uint8_t ak_cnt = std::min<uint8_t>(active_def_.audio_key_count, kMaxAudioKeyframes);
    for (uint8_t i = 0; i < ak_cnt; ++i) {
        if (!audio_key_fired_[i] && elapsed_ms_ >= active_def_.audio_keys[i].t_ms) {
            audio_key_fired_[i] = true;
            if (!voice_inflight_ && !external_music_mode_ && active_def_.context_mode != ScenarioContextMode::kListenQuiet && !keep_talking && !keep_listening) {
                const auto& ak = active_def_.audio_keys[i];
                const bool is_idle = (active_priority_ <= 15U);
                if (audio_asset_cb_ != nullptr) {
                    audio_asset_cb_(ak.cue, ak.asset, ak.volume_pct, ak.pitch_semitones, is_idle, audio_asset_user_data_);
                } else if (audio_cb_ != nullptr) {
                    audio_cb_(ak.cue, ak.volume_pct, ak.pitch_semitones, is_idle, audio_user_data_);
                }
            }
        }
    }

    if (servo_plan_) EmitSceneServo();
    if (acting_.IsActive()) {
        ActingRig::Inputs inputs=rig_inputs_;
        if(inputs.weather==WeatherCondition::kUnknown) inputs.weather=weather_cond_;
        switch(active_def_.id) {
            case ScenarioId::kWeatherSnowCold: inputs.weather=WeatherCondition::kSnow;break;
            case ScenarioId::kWeatherStorm: inputs.weather=WeatherCondition::kStorm;break;
            case ScenarioId::kWeatherCloudy: inputs.weather=WeatherCondition::kCloudy;break;
            case ScenarioId::kIdleCatWalk: inputs.pet_kind=0;break;
            case ScenarioId::kIdleButterfly: inputs.pet_kind=2;break;
            case ScenarioId::kIdleDogPlay: inputs.pet_kind=1;break;
            case ScenarioId::kIdleFishSwim: inputs.pet_kind=3;break;
            default:break;
        }
        inputs.beat_phase=music_frame_.beat_phase;inputs.energy=music_frame_.energy; inputs.voice_rms=audio_rms_;
        acting_.SetInputs(inputs);
        const bool quiet=active_def_.context_mode==ScenarioContextMode::kListenQuiet;
        const auto command = acting_.Tick(elapsed_ms_, *eyes_,quiet,keep_talking);
        controlling_gaze_ = !quiet;
        if (!servo_plan_ && command.issue && !external_music_mode_ && motion_cb_ != nullptr) {
            motion_cb_(command.pan, command.tilt, command.duration_ms, EaseType::kMinJerk, motion_user_data_);
        }
    }

#ifdef ESP_PLATFORM
    // 5. Evaluate Prop paths & Particle pool at 20 Hz on ESP32-S3 matching 50 ms display refresh
    prop_tick_accum_ms_ += dt_ms;
    if (prop_tick_accum_ms_ >= 50U) {
        const float prop_dt_s = ClampF(static_cast<float>(prop_tick_accum_ms_) * 0.001f, 0.016f, 0.100f);
        prop_tick_accum_ms_ = 0;
        UpdateProps(anim_time_s_, prop_dt_s);
        UpdateParticles(prop_dt_s);
    }
#else
    // 5. Evaluate Prop paths & update pre-allocated BG/FG icon pools
    UpdateProps(anim_time_s_, dt_s);
#endif

    // 6. Dynamic eye gaze tracking toward active prop
    if (active_follow_prop_ >= 0 &&
        static_cast<uint8_t>(active_follow_prop_) < active_def_.prop_count &&
        prop_active_[active_follow_prop_]) {
        const float half = static_cast<float>(eyes_->GetConfig().screen_size_px) * 0.5f;
        const float gx = ClampF((prop_pos_x_[active_follow_prop_] - half) / 145.0f, -1.0f, 1.0f);
        const float gy = ClampF((prop_pos_y_[active_follow_prop_] - half) / 135.0f, -1.0f, 1.0f);
        eyes_->SetGazeTarget(gx, gy, true);
        controlling_gaze_ = true;
    }

#ifndef ESP_PLATFORM
    // 7. Update 16-slot particle pool
    UpdateParticles(dt_s);
#endif

    prev_elapsed_ms_ = elapsed_ms_;
}

void ScenarioEngine::UpdateProps(float anim_t_s, float dt_s) {
    size_t bg_slot = 0;
    size_t fg_slot = 0;

    const float half = static_cast<float>(eyes_->GetConfig().screen_size_px) * 0.5f;
    const float safe_r = static_cast<float>(eyes_->GetConfig().safe_radius_px) - 34.0f;
    const uint8_t cnt = std::min<uint8_t>(active_def_.prop_count, kMaxPropTracks);

    for (uint8_t i = 0; i < cnt; ++i) {
        const auto& tr = active_def_.props[i];
        const bool in_time = (elapsed_ms_ >= tr.start_ms) && (tr.end_ms == 0U || elapsed_ms_ <= tr.end_ms);

        if (!in_time || tr.icon == IconType::kNone) {
            prop_active_[i] = false;
            continue;
        }

        float px = tr.cx;
        float py = tr.cy;
        float sc = tr.scale;
        const float w = 2.0f * kPi * tr.freq_hz * anim_t_s + tr.phase;

        switch (tr.path) {
            case PropPathType::kStatic:
                break;
            case PropPathType::kBobVertical:
                py += std::sin(w) * tr.amp_y;
                break;
            case PropPathType::kSwayHorizontal:
                px += std::sin(w) * tr.amp_x;
                break;
            case PropPathType::kOrbit:
                px += std::cos(w) * tr.amp_x;
                py += std::sin(w) * tr.amp_y;
                break;
            case PropPathType::kFigure8:
                px += std::sin(w) * tr.amp_x;
                py += std::sin(w * 2.0f) * tr.amp_y;
                break;
            case PropPathType::kTraverseLR: {
                const float u = std::fmod(anim_t_s * std::max(0.05f, tr.freq_hz), 1.0f);
                px = tr.cx - tr.amp_x + u * (2.0f * tr.amp_x);
                py = tr.cy + std::sin(u * kPi * 6.0f) * 4.0f;
                break;
            }
            case PropPathType::kBouncePhysics: {
                bounce_x_[i] += bounce_vx_[i] * dt_s;
                bounce_y_[i] += bounce_vy_[i] * dt_s;
                const float dx = bounce_x_[i] - half;
                const float dy = bounce_y_[i] - half;
                const float dist = std::sqrt(dx * dx + dy * dy);
                if (dist > safe_r && dist > 1.0f) {
                    const float nx = dx / dist;
                    const float ny = dy / dist;
                    const float dot = bounce_vx_[i] * nx + bounce_vy_[i] * ny;
                    if (dot > 0.0f) {
                        bounce_vx_[i] -= 2.0f * dot * nx;
                        bounce_vy_[i] -= 2.0f * dot * ny;
                    }
                    bounce_x_[i] = half + nx * (safe_r - 1.0f);
                    bounce_y_[i] = half + ny * (safe_r - 1.0f);
                }
                px = bounce_x_[i];
                py = bounce_y_[i];
                break;
            }
            case PropPathType::kScanLR:
                px += std::sin(w) * tr.amp_x;
                py += std::cos(w * 2.0f) * tr.amp_y;
                break;
            case PropPathType::kPulseOnly:
                sc = tr.scale * (1.0f + 0.12f * std::sin(w * 2.0f));
                break;
            case PropPathType::kRiseLoop: {
                const float u = std::fmod(anim_t_s * std::max(0.05f, tr.freq_hz), 1.0f);
                py = tr.cy - u * tr.amp_y;
                px = tr.cx + std::sin(u * kPi * 2.0f) * tr.amp_x;
                break;
            }
            case PropPathType::kBeatBounce:
                if (external_music_mode_) {
                    py -= music_frame_.bass_pulse * tr.amp_y * 1.4f;
                    sc = tr.scale * (1.0f + music_frame_.bass_pulse * 0.14f);
                } else {
                    py += std::sin(w) * tr.amp_y;
                }
                break;
            case PropPathType::kBeatSway:
                if (external_music_mode_) {
                    const float bar_ang = (static_cast<float>(music_frame_.bar_beat & 3U) +
                                           music_frame_.beat_phase) * 0.5f * kPi;
                    px += std::sin(bar_ang) * tr.amp_x * 1.3f;
                } else {
                    px += std::sin(w) * tr.amp_x;
                }
                break;
        }

        // Clamp position cleanly inside safe circular display radius
        const float dx = px - half;
        const float dy = py - half;
        const float dist = std::sqrt(dx * dx + dy * dy);
        if (dist > safe_r && dist > 1.0f) {
            px = half + (dx / dist) * safe_r;
            py = half + (dy / dist) * safe_r;
        }

        prop_pos_x_[i] = px;
        prop_pos_y_[i] = py;
        prop_active_[i] = true;

        CompositeIconWidget* slot = nullptr;
        if (tr.foreground && fg_slot < kMaxFgProps) {
            slot = &fg_props_[fg_slot++];
        } else if (!tr.foreground && bg_slot < kMaxBgProps) {
            slot = &bg_props_[bg_slot++];
        }
        if (slot != nullptr) {
            const float* bands_ptr = external_music_mode_ ? music_frame_.bands : nullptr;
            UpdateCompositeIcon(*slot, tr.icon, px, py, tr.color_hex, tr.accent_hex, sc,
                                anim_t_s, audio_rms_, bands_ptr,
                                music_frame_.beat_phase, music_frame_.bass_pulse);
        }
    }

    for (size_t i = bg_slot; i < kMaxBgProps; ++i) {
        SetCompositeIconVisible(bg_props_[i], false);
    }
    for (size_t i = fg_slot; i < kMaxFgProps; ++i) {
        SetCompositeIconVisible(fg_props_[i], false);
    }
}

void ScenarioEngine::SpawnParticle(ParticleSlot& p, const ParticleEmitterDef& em, float origin_x, float origin_y) {
    const float rx = (static_cast<float>(NextRand() & 0xFFFFU) / 32767.5f) - 1.0f;
    const float r01 = static_cast<float>(NextRand() & 0xFFFFU) / 65535.0f;

    p.active = true;
    p.x = origin_x + rx * em.spread_x;
    p.y = origin_y;

    int32_t pw = 8;
    int32_t ph = 8;
    int32_t rad = LV_RADIUS_CIRCLE;
    uint32_t col = ((NextRand() & 1U) == 0U) ? em.color_hex : em.accent_hex;

    switch (em.type) {
        case ParticleType::kRain:
            p.vx = -22.0f;
            p.vy = em.speed_y + r01 * 55.0f;
            p.max_life = 0.85f + r01 * 0.45f;
            pw = 3;
            ph = 14;
            rad = 2;
            break;
        case ParticleType::kSnow:
            p.vx = rx * 18.0f;
            p.vy = em.speed_y + r01 * 22.0f;
            p.max_life = 2.4f + r01 * 1.4f;
            pw = 6 + static_cast<int32_t>(r01 * 5.0f);
            ph = pw;
            break;
        case ParticleType::kMusicNotes:
            p.vx = rx * 20.0f;
            p.vy = em.speed_y - r01 * 20.0f;
            p.max_life = 1.6f + r01 * 0.8f;
            pw = 10;
            ph = 10;
            break;
        case ParticleType::kSteam:
            p.vx = rx * 14.0f;
            p.vy = em.speed_y - r01 * 15.0f;
            p.max_life = 1.1f + r01 * 0.6f;
            pw = 7 + static_cast<int32_t>(r01 * 5.0f);
            ph = pw;
            break;
        case ParticleType::kBubbles:
            p.vx = rx * 16.0f;
            p.vy = em.speed_y - r01 * 20.0f;
            p.max_life = 2.2f + r01 * 1.2f;
#ifdef ESP_PLATFORM
            pw = 8 + static_cast<int32_t>(r01 * 5.0f);
#else
            pw = 10 + static_cast<int32_t>(r01 * 8.0f);
#endif
            ph = pw;
            break;
        case ParticleType::kFireworks: {
            const float ang = r01 * 2.0f * kPi;
            const float spd = 45.0f + static_cast<float>((NextRand() >> 4) & 0x3FU);
            p.vx = std::cos(ang) * spd;
            p.vy = std::sin(ang) * spd;
            p.max_life = 0.9f + r01 * 0.5f;
            pw = 7;
            ph = 7;
            break;
        }
        case ParticleType::kHearts:
            p.vx = rx * 12.0f;
            p.vy = em.speed_y;
            p.max_life = 1.2f + r01 * 0.6f;
            pw = 9;
            ph = 9;
            rad = LV_RADIUS_CIRCLE;
            break;
        case ParticleType::kSweatDrops:
            p.vx = rx * 10.0f;
            p.vy = em.speed_y + r01 * 25.0f;
            p.max_life = 0.9f + r01 * 0.4f;
            pw = 6;
            ph = 10;
            break;
        case ParticleType::kBeatRings:
            p.x = origin_x;
            p.y = origin_y;
            p.vx = 0.0f;
            p.vy = 0.0f;
            p.max_life = 0.72f;
            pw = 72;
            ph = 72;
            rad = LV_RADIUS_CIRCLE;
            break;
        case ParticleType::kDiscoConfetti:
            p.vx = rx * 38.0f;
            p.vy = em.speed_y + r01 * 40.0f;
            p.max_life = 1.4f + r01 * 0.7f;
            pw = 8;
            ph = 5;
            rad = 1;
            break;
        case ParticleType::kSakuraPetals:
            p.vx = rx * 14.0f;
            p.vy = em.speed_y + r01 * 18.0f;
            p.max_life = 2.6f + r01 * 1.2f;
            pw = 8;
            ph = 5;
            rad = LV_RADIUS_CIRCLE;
            break;
        case ParticleType::kEmbers:
            p.vx = rx * 18.0f;
            p.vy = -(std::fabs(em.speed_y) + 25.0f + r01 * 35.0f);
            p.max_life = 1.2f + r01 * 0.7f;
            pw = 5;
            ph = 5;
            rad = LV_RADIUS_CIRCLE;
            break;
        case ParticleType::kStarsDrift:
            p.vx = rx * 12.0f;
            p.vy = (r01 - 0.5f) * 16.0f;
            p.max_life = 2.4f + r01 * 1.2f;
            pw = 5;
            ph = 5;
            rad = 1;
            break;
        case ParticleType::kMatrixRain:
            p.vx = 0.0f;
            p.vy = std::max(110.0f, em.speed_y) + r01 * 65.0f;
            p.max_life = 1.0f + r01 * 0.45f;
            pw = 3;
            ph = 12;
            rad = 1;
            break;
        case ParticleType::kQuestionMarks:
            p.vx = rx * 10.0f;
            p.vy = -(std::fabs(em.speed_y) * 0.5f + 22.0f + r01 * 18.0f);
            p.max_life = 1.4f + r01 * 0.6f;
            pw = 7;
            ph = 9;
            rad = 2;
            break;
        case ParticleType::kZzzFloat:
            p.vx = 14.0f + r01 * 10.0f;
            p.vy = -(std::fabs(em.speed_y) * 0.45f + 24.0f + r01 * 14.0f);
            p.max_life = 1.8f + r01 * 0.8f;
            pw = 8;
            ph = 6;
            rad = 2;
            break;
        case ParticleType::kSparkles:
        default:
            p.vx = rx * 20.0f;
            p.vy = em.speed_y + (r01 - 0.5f) * 20.0f;
            p.max_life = 0.9f + r01 * 0.6f;
            pw = 6;
            ph = 6;
            rad = 1;
            break;
    }

    if (em.type == ParticleType::kBeatRings) {
        p.life = 0.0f;
        p.last_x = -9999;
        p.last_y = -9999;
        p.last_opa = 220;
        p.last_vis = true;
        lv_obj_set_size(p.obj, pw, ph);
        lv_obj_set_style_radius(p.obj, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(p.obj, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(p.obj, 2, 0);
        lv_obj_set_style_border_color(p.obj, lv_color_hex(col), 0);
        lv_obj_set_style_border_opa(p.obj, 220, 0);
        lv_obj_set_style_shadow_width(p.obj, 0, 0);
        lv_obj_set_style_transform_rotation(p.obj, 0, 0);
        SetVis(p.obj, true);
        return;
    }

    p.life = r01 * (p.max_life * 0.4f); // Stagger initial spawn phase
    p.last_x = -9999;
    p.last_y = -9999;
    p.last_opa = 255;
    p.last_vis = true;
#ifdef ESP_PLATFORM
    // Avoid expensive LV_RADIUS_CIRCLE AA masks on tiny particles (keeps corner AA near-zero cost)
    const int32_t eff_rad = (pw <= 8 && ph <= 8) ? 2 : ((rad == LV_RADIUS_CIRCLE) ? 4 : rad);
#else
    const int32_t eff_rad = rad;
#endif
    lv_obj_set_size(p.obj, pw, ph);
    lv_obj_set_style_radius(p.obj, eff_rad, 0);
    lv_obj_set_style_border_width(p.obj, 0, 0);
    lv_obj_set_style_bg_color(p.obj, lv_color_hex(col), 0);
    lv_obj_set_style_bg_opa(p.obj, LV_OPA_COVER, 0);
    lv_obj_set_style_shadow_width(p.obj, 0, 0);
    lv_obj_set_style_transform_rotation(p.obj, (em.type == ParticleType::kDiscoConfetti) ? static_cast<int32_t>((NextRand() % 6U) * 300U) : 0, 0);
    SetVis(p.obj, true);
}

void ScenarioEngine::UpdateParticles(float dt_s) {
    const uint8_t em_cnt = std::min<uint8_t>(active_def_.emitter_count, kMaxEmitters);
    if (em_cnt == 0U || active_def_.emitters[0].type == ParticleType::kNone) {
        for (size_t i = 0; i < kMaxParticles; ++i) {
            if (particles_[i].active || particles_[i].last_vis) {
                particles_[i].active = false;
                particles_[i].last_vis = false;
                SetVis(particles_[i].obj, false);
            }
        }
        return;
    }

    const auto& em = active_def_.emitters[0];
    size_t target_cnt = std::min<size_t>(em.count, kMaxActiveParticles);
    if (em.type == ParticleType::kBeatRings) {
#ifdef ESP_PLATFORM
        // Large beat rings trigger full-tree LVGL layout/border invalidation on QSPI AMOLED; skip on ESP32-S3.
        for (size_t i = 0; i < kMaxParticles; ++i) {
            if (particles_[i].active || particles_[i].last_vis) {
                particles_[i].active = false;
                particles_[i].last_vis = false;
                SetVis(particles_[i].obj, false);
            }
        }
        return;
#else
        target_cnt = std::min<size_t>(target_cnt, 4U);
#endif
    }

    float ox = em.origin_x;
    float oy = em.origin_y;
    if (em.attach_prop_idx >= 0 &&
        static_cast<uint8_t>(em.attach_prop_idx) < active_def_.prop_count &&
        prop_active_[em.attach_prop_idx]) {
        ox = prop_pos_x_[em.attach_prop_idx];
        oy = prop_pos_y_[em.attach_prop_idx];
    }

    const float half = static_cast<float>(eyes_->GetConfig().screen_size_px) * 0.5f;
    const float safe_r = static_cast<float>(eyes_->GetConfig().safe_radius_px) - 8.0f;

    bool ring_spawned_this_tick = false;
    const bool beat_trigger = prev_music_beat_hit_;
    prev_music_beat_hit_ = false;

    for (size_t i = 0; i < kMaxParticles; ++i) {
        auto& p = particles_[i];
        if (i >= target_cnt) {
            if (p.active || p.last_vis) {
                p.active = false;
                p.last_vis = false;
                SetVis(p.obj, false);
            }
            continue;
        }

        if (em.type == ParticleType::kBeatRings) {
            if (!p.active || p.life >= p.max_life) {
                if (p.last_vis) {
                    p.last_vis = false;
                    SetVis(p.obj, false);
                }
                p.active = false;
                const bool fallback_pulse = (!external_music_mode_ && (i == static_cast<size_t>(anim_time_s_ * 1.8f) % target_cnt));
                if (!ring_spawned_this_tick && (beat_trigger || fallback_pulse)) {
                    SpawnParticle(p, em, ox, oy);
                    ring_spawned_this_tick = true;
                } else {
                    continue;
                }
            }
            p.life += dt_s;
            if (p.life >= p.max_life) {
                p.active = false;
                if (p.last_vis) {
                    p.last_vis = false;
                    SetVis(p.obj, false);
                }
                continue;
            }
            const float prog = ClampF(p.life / p.max_life, 0.0f, 1.0f);
#ifdef ESP_PLATFORM
            const int32_t sz = (RoundI(64.0f + prog * 104.0f) & ~7); // Compact ring <= 168 px prevents full-screen redraws
#else
            const int32_t sz = RoundI(74.0f + prog * 330.0f);
#endif
            const int32_t rx = RoundI(p.x) - sz / 2;
            const int32_t ry = RoundI(p.y) - sz / 2;
            const lv_opa_t opa = static_cast<lv_opa_t>((static_cast<uint32_t>((1.0f - prog) * 210.0f) & ~7U));
            if (sz != p.last_x) {
                lv_obj_set_size(p.obj, sz, sz);
                lv_obj_set_pos(p.obj, rx, ry);
                p.last_x = sz;
                p.last_y = ry;
            }
            if (opa != p.last_opa) {
                lv_obj_set_style_border_opa(p.obj, opa, 0);
                p.last_opa = opa;
            }
            if (!p.last_vis) {
                SetVis(p.obj, true);
                p.last_vis = true;
            }
            continue;
        }

        if (!p.active || p.life >= p.max_life) {
            SpawnParticle(p, em, ox, oy);
        }

        p.life += dt_s;
        p.x += p.vx * dt_s;
        p.y += p.vy * dt_s;
        if (em.type == ParticleType::kSnow) {
            p.x += std::sin(anim_time_s_ * 3.0f + static_cast<float>(i)) * 12.0f * dt_s;
        } else if (em.type == ParticleType::kSakuraPetals) {
            p.x += std::sin(anim_time_s_ * 2.6f + static_cast<float>(i)) * 18.0f * dt_s;
        } else if (em.type == ParticleType::kEmbers) {
            p.x += std::sin(anim_time_s_ * 6.0f + static_cast<float>(i) * 1.3f) * 14.0f * dt_s;
        } else if (em.type == ParticleType::kFireworks) {
            p.vy += 40.0f * dt_s; // Gentle gravity
        }

        const float dx = p.x - half;
        const float dy = p.y - half;
        const bool inside = ((dx * dx + dy * dy) <= (safe_r * safe_r));
        if (!inside || p.life >= p.max_life) {
            p.active = false;
            if (p.last_vis) {
                p.last_vis = false;
                SetVis(p.obj, false);
            }
            continue;
        }

        const float ratio = ClampF(1.0f - (p.life / p.max_life), 0.0f, 1.0f);
#ifdef ESP_PLATFORM
        // Fast opaque blit for first 75% of particle life; fade in steps of 32 only near end
        const lv_opa_t opa = (ratio >= 0.25f)
                                 ? static_cast<lv_opa_t>(LV_OPA_COVER)
                                 : static_cast<lv_opa_t>((static_cast<uint32_t>(ratio * 4.0f * 255.0f) & ~31U));
#else
        const lv_opa_t opa = static_cast<lv_opa_t>(static_cast<uint32_t>(ratio * 225.0f) & ~7U);
#endif
        const int32_t ix = RoundI(p.x);
        const int32_t iy = RoundI(p.y);
        if (ix != p.last_x || iy != p.last_y) {
            lv_obj_set_pos(p.obj, ix, iy);
            p.last_x = ix;
            p.last_y = iy;
        }
        if (opa != p.last_opa) {
            lv_obj_set_style_bg_opa(p.obj, opa, 0);
            p.last_opa = opa;
        }
        if (!p.last_vis) {
            SetVis(p.obj, true);
            p.last_vis = true;
        }
    }
}

} // namespace deskbot
