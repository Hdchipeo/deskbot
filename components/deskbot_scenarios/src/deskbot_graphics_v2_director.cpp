#include "deskbot_graphics_v2_director.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace deskbot {

namespace {

bool IsVoiceEvent(V2EventType t) {
    return t == V2EventType::kWake ||
           t == V2EventType::kListening ||
           t == V2EventType::kThinking ||
           t == V2EventType::kSpeaking ||
           t == V2EventType::kBargeIn;
}

bool IsPreemptingEvent(V2EventType t) {
    switch (t) {
        case V2EventType::kStop:
        case V2EventType::kTouch:
        case V2EventType::kImu:
        case V2EventType::kLegacyScenario:
        case V2EventType::kWake:
        case V2EventType::kListening:
        case V2EventType::kThinking:
        case V2EventType::kSpeaking:
        case V2EventType::kBargeIn:
        case V2EventType::kSleep:
        case V2EventType::kError:
            return true;
        default:
            return false;
    }
}

const char* EventReason(V2EventType t) {
    switch (t) {
        case V2EventType::kStop:           return "stop";
        case V2EventType::kTouch:          return "touch";
        case V2EventType::kImu:            return "imu";
        case V2EventType::kLegacyScenario: return "legacy_scenario";
        case V2EventType::kWake:           return "wake";
        case V2EventType::kListening:      return "listening";
        case V2EventType::kThinking:       return "thinking";
        case V2EventType::kSpeaking:       return "speaking";
        case V2EventType::kBargeIn:        return "barge_in";
        case V2EventType::kSleep:          return "sleep";
        case V2EventType::kError:          return "error";
        default:                           return "preempt";
    }
}

} // namespace

void GraphicsV2Director::Init(DeskbotEyes* eyes, IPropLayerAdapter* prop_adapter) {
    eyes_ = eyes;
    prop_ = prop_adapter;
    enabled_ = false;
    state_ = V2DirectorState::kIdle;
    active_scene_idx_ = -1;
    active_loop_ = false;
    q_head_ = 0;
    q_count_ = 0;
    waiting_prop_recovery_ = false;
    status_ = GraphicsV2Status{};
    SyncStatus();
}

void GraphicsV2Director::SetEnabled(bool enabled, uint32_t now_ms) {
    if (enabled_ == enabled) return;
    enabled_ = enabled;
    if (!enabled_) {
        q_head_ = 0;
        q_count_ = 0;
        if (IsActive() || state_ == V2DirectorState::kFallback || state_ == V2DirectorState::kInterrupted) {
            CancelActive(now_ms, V2DirectorState::kIdle, "disabled", true);
        }
        status_.source_mode = V2SourceMode::kLegacy;
    }
    SyncStatus();
}

void GraphicsV2Director::SetSceneCatalog(const V2SceneTimeline* scenes, size_t count) {
    scene_count_ = std::min(count, kMaxScenes);
    for (size_t i = 0; i < scene_count_; ++i) {
        scenes_[i] = scenes[i];
    }
    SyncStatus();
}

bool GraphicsV2Director::RegisterBuiltinPilotTimelines() {
    // Populate member scenes_ in-place to avoid an 8.3 KiB stack array on ESP32-S3's 8 KiB main_task stack.
    std::memset(scenes_.data(), 0, sizeof(scenes_));
    auto& catalog = scenes_;

    // 1. Art Studio / Sketch (approved — s06_sketch)
    catalog[0].id = V2SceneId::kArtStudio;
    catalog[0].duration_ms = 4800;
    catalog[0].l2 = {"art_l2.nga", "art_l2.bin", 204, 326, 333, 733, 4200, 4600, 533, -8, 10, 0, 0, true};
    catalog[0].l3 = {"art_l3.nga", "art_l3.bin", 204, 326, 533, 733, 2400, 2667, 533, 8, -6, 0, 0, true};
    catalog[0].eye_cue_count = 8;
    catalog[0].eye_cues[0] = {0,    EmotionId::kNeutral,  0,  0.00f, 0.00f, 0, 0.00f, 0.00f};
    catalog[0].eye_cues[1] = {267,  EmotionId::kNeutral,  0, -0.38f, 0.34f, 0, 0.00f, 0.00f};
    catalog[0].eye_cues[2] = {800,  EmotionId::kThinking, 0, -0.26f, 0.30f, 0, 0.08f, 0.04f};
    catalog[0].eye_cues[3] = {1400, EmotionId::kThinking, 0, -0.14f, 0.24f, 0, 0.10f, 0.06f};
    catalog[0].eye_cues[4] = {2000, EmotionId::kThinking, 0, -0.24f, 0.28f, 0, 0.08f, 0.04f};
    catalog[0].eye_cues[5] = {2667, EmotionId::kHappy,    1, -0.18f, 0.20f, 0, 0.12f, 0.00f};
    catalog[0].eye_cues[6] = {3333, EmotionId::kHappy,    2, -0.06f, 0.26f, 0, 0.16f, 0.00f};
    catalog[0].eye_cues[7] = {4200, EmotionId::kNeutral,  0,  0.00f, 0.00f, 1, 0.00f, 0.00f};
    catalog[0].servo_cue_count = 3;
    catalog[0].servo_cues[0] = {320, -0.18f, -0.20f, 450};
    catalog[0].servo_cues[1] = {2600, 0.10f, 0.12f, 420};
    catalog[0].servo_cues[2] = {4100, 0.00f, 0.00f, 480};
    catalog[0].audio_cue_count = 2;
    catalog[0].audio_cues[0] = {600, 0, V2AudioBus::kFoley, 70, false, "sfx/fx_brush_stroke.ogg"};
    catalog[0].audio_cues[1] = {3100, 0, V2AudioBus::kCharacterSfx, 68, false, "sfx/fx_nemo_happy.ogg"};

    // 2. Morning Coffee (approved — s01_morning_coffee)
    catalog[1].id = V2SceneId::kCoffee;
    catalog[1].duration_ms = 4200;
    catalog[1].l2 = {"cof_l2.nga", "cof_l2.bin", 233, 318, 467, 800, 3467, 3867, 533, 0, 14, 0, 0, true};
    catalog[1].l3 = {"cof_l3.nga", "cof_l3.bin", 233, 318, 600, 933, 3267, 3667, 533, 0, 10, 0, 0, true};
    catalog[1].eye_cue_count = 6;
    catalog[1].eye_cues[0] = {0,    EmotionId::kNeutral, 0, 0.00f, 0.00f, 0, 0.00f, 0.00f};
    catalog[1].eye_cues[1] = {333,  EmotionId::kNeutral, 0, 0.04f, 0.32f, 0, 0.00f, 0.00f};
    catalog[1].eye_cues[2] = {933,  EmotionId::kHappy,   0, 0.02f, 0.22f, 0, 0.10f, 0.00f};
    catalog[1].eye_cues[3] = {1800, EmotionId::kHappy,   2, 0.00f, 0.10f, 0, 0.18f, 0.06f};
    catalog[1].eye_cues[4] = {2667, EmotionId::kHappy,   1, 0.00f, 0.16f, 0, 0.14f, 0.00f};
    catalog[1].eye_cues[5] = {3600, EmotionId::kNeutral, 0, 0.00f, 0.00f, 1, 0.00f, 0.00f};
    catalog[1].servo_cue_count = 3;
    catalog[1].servo_cues[0] = {420, 0.04f, -0.22f, 450};
    catalog[1].servo_cues[1] = {2400, 0.00f, -0.10f, 420};
    catalog[1].servo_cues[2] = {3550, 0.00f, 0.00f, 460};
    catalog[1].audio_cue_count = 3;
    catalog[1].audio_cues[0] = {0, 4100, V2AudioBus::kAmbience, 35, true, "relax/amb_morning_room.ogg"};
    catalog[1].audio_cues[1] = {500, 0, V2AudioBus::kFoley, 72, false, "sfx/fx_ceramic_lift.ogg"};
    catalog[1].audio_cues[2] = {1760, 0, V2AudioBus::kFoley, 74, false, "sfx/fx_sip.ogg"};

    // 3. Mini Workout (approved — s17_workout, single hand center grip)
    catalog[2].id = V2SceneId::kWorkout;
    catalog[2].duration_ms = 4600;
    catalog[2].l2 = {"wrk_l2.nga", "wrk_l2.bin", 233, 336, 400, 733, 3800, 4333, 533, 0, 18, 0, 0, true};
    catalog[2].l3.present = false;
    catalog[2].eye_cue_count = 7;
    catalog[2].eye_cues[0] = {0,    EmotionId::kNeutral,  0, 0.00f, 0.00f, 0, 0.00f, 0.00f};
    catalog[2].eye_cues[1] = {333,  EmotionId::kThinking, 0, 0.00f, 0.28f, 0, 0.04f, 0.04f};
    catalog[2].eye_cues[2] = {1133, EmotionId::kThinking, 1, 0.00f, 0.22f, 0, 0.14f, 0.10f};
    catalog[2].eye_cues[3] = {1867, EmotionId::kThinking, 1, 0.00f, 0.04f, 0, 0.24f, 0.16f};
    catalog[2].eye_cues[4] = {2933, EmotionId::kThinking, 0, 0.00f, 0.18f, 0, 0.08f, 0.04f};
    catalog[2].eye_cues[5] = {3600, EmotionId::kHappy,    1, 0.00f, 0.00f, 0, 0.12f, 0.00f};
    catalog[2].eye_cues[6] = {4067, EmotionId::kNeutral,  0, 0.00f, 0.00f, 1, 0.00f, 0.00f};
    catalog[2].servo_cue_count = 3;
    catalog[2].servo_cues[0] = {1000, 0.00f, 0.30f, 520};
    catalog[2].servo_cues[1] = {2700, 0.00f, -0.18f, 520};
    catalog[2].servo_cues[2] = {3900, 0.00f, 0.00f, 450};
    catalog[2].audio_cue_count = 2;
    catalog[2].audio_cues[0] = {1100, 0, V2AudioBus::kFoley, 72, false, "sfx/fx_dumbbell_lift.ogg"};
    catalog[2].audio_cues[1] = {3550, 0, V2AudioBus::kCharacterSfx, 68, false, "sfx/fx_nemo_happy.ogg"};

    // 4. Drinking Water (approved — s02_drink_water)
    catalog[3].id = V2SceneId::kWater;
    catalog[3].duration_ms = 3600;
    catalog[3].l2 = {"wat_pair.ngp", "p002.bin", 233, 322, 360, 680, 3020, 3420, 360, 0, 14, 0, 0, true};
    std::snprintf(catalog[3].pair_nga, sizeof(catalog[3].pair_nga), "%s", "wat_pair.ngp");
    catalog[3].eye_cue_count = 4;
    catalog[3].eye_cues[0] = {0,    EmotionId::kNeutral, 0, 0.00f, 0.00f, 0, 0.00f, 0.00f};
    catalog[3].eye_cues[1] = {360,  EmotionId::kNeutral, 0, 0.02f, 0.30f, 0, 0.00f, 0.00f};
    catalog[3].eye_cues[2] = {2120, EmotionId::kHappy,   1, 0.00f, 0.08f, 0, 0.14f, 0.00f};
    catalog[3].eye_cues[3] = {3200, EmotionId::kNeutral, 0, 0.00f, 0.00f, 1, 0.00f, 0.00f};
    catalog[3].servo_cue_count = 2;
    catalog[3].servo_cues[0] = {900, 0.00f, 0.18f, 450};
    catalog[3].servo_cues[1] = {3000, 0.00f, 0.00f, 450};
    catalog[3].audio_cue_count = 3;
    catalog[3].audio_cues[0] = {360, 0, V2AudioBus::kFoley, 70, false, "sfx/fx_glass_lift.ogg"};
    catalog[3].audio_cues[1] = {1440, 0, V2AudioBus::kFoley, 74, false, "sfx/fx_gulp.ogg"};
    catalog[3].audio_cues[2] = {3020, 0, V2AudioBus::kFoley, 70, false, "sfx/fx_glass_set.ogg"};

    // 5. Coding (approved — s03_coding)
    catalog[4].id = V2SceneId::kCoding;
    catalog[4].duration_ms = 6000;
    catalog[4].l2 = {"cod_pair.ngp", "p011.bin", 233, 326, 400, 750, 5300, 5750, 400, 0, 12, 0, 0, true};
    catalog[4].l3 = {"cod_pair.ngp", "p015.bin", 250, 290, 1800, 2050, 4500, 4750, 1800, 6, -4, 0, 0, true};
    std::snprintf(catalog[4].pair_nga, sizeof(catalog[4].pair_nga), "%s", "cod_pair.ngp");
    catalog[4].eye_cue_count = 4;
    catalog[4].eye_cues[0] = {0,    EmotionId::kNeutral,   0, 0.00f, 0.00f, 0, 0.00f, 0.00f};
    catalog[4].eye_cues[1] = {400,  EmotionId::kThinking,  0, 0.00f, 0.28f, 0, 0.06f, 0.04f};
    catalog[4].eye_cues[2] = {2200, EmotionId::kSurprised, 0, 0.14f, 0.22f, 0, 0.00f, 0.00f};
    catalog[4].eye_cues[3] = {4700, EmotionId::kHappy,     1, 0.00f, 0.10f, 1, 0.12f, 0.00f};
    catalog[4].servo_cue_count = 3;
    catalog[4].servo_cues[0] = {450, 0.00f, -0.25f, 450};
    catalog[4].servo_cues[1] = {2250, 0.12f, -0.15f, 380};
    catalog[4].servo_cues[2] = {5200, 0.00f, 0.00f, 460};
    catalog[4].audio_cue_count = 2;
    catalog[4].audio_cues[0] = {650, 0, V2AudioBus::kFoley, 68, false, "sfx/fx_key_tap.ogg"};
    catalog[4].audio_cues[1] = {4650, 0, V2AudioBus::kCharacterSfx, 70, false, "sfx/fx_chime_ok.ogg"};

    // 6. Bedtime (approved — s08_bedtime; strictly NO bed/pillow/blanket props, Zzz p080 only)
    catalog[5].id = V2SceneId::kBedtime;
    catalog[5].duration_ms = 5500;
    catalog[5].l2 = {"bed_pair.ngp", "p080.bin", 310, 150, 2600, 3000, 4900, 5300, 2600, 4, -8, 0, 0, true};
    std::snprintf(catalog[5].pair_nga, sizeof(catalog[5].pair_nga), "%s", "bed_pair.ngp");
    catalog[5].eye_cue_count = 3;
    catalog[5].eye_cues[0] = {0,    EmotionId::kNeutral, 0, 0.00f, 0.00f, 0, 0.00f, 0.00f};
    catalog[5].eye_cues[1] = {1100, EmotionId::kSleepy,  0, 0.00f, 0.08f, 2, 0.20f, 0.20f};
    catalog[5].eye_cues[2] = {2800, EmotionId::kSleepy,  1, 0.00f, 0.14f, 2, 0.30f, 0.30f};
    catalog[5].servo_cue_count = 2;
    catalog[5].servo_cues[0] = {1300, 0.00f, -0.30f, 800};
    catalog[5].servo_cues[1] = {4900, 0.00f, 0.00f, 700};
    catalog[5].audio_cue_count = 1;
    catalog[5].audio_cues[0] = {1200, 0, V2AudioBus::kCharacterSfx, 62, false, "sfx/fx_yawn.ogg"};

    scene_count_ = 6U;
    SyncStatus();
    return true;
}

int GraphicsV2Director::FindSceneIndex(V2SceneId id) const {
    for (size_t i = 0; i < scene_count_; ++i) {
        if (scenes_[i].id == id) return static_cast<int>(i);
    }
    return -1;
}

bool GraphicsV2Director::EnqueueEvent(V2EventType type, V2SceneId scene, uint32_t now_ms, bool loop) {
    if (type == V2EventType::kNone) return false;

    // Preempting events take effect immediately so stop/wake/barge-in never wait in a queue.
    if (IsPreemptingEvent(type)) {
        if (IsActive() || state_ == V2DirectorState::kFallback) {
            status_.preemptions++;
            CancelActive(now_ms, V2DirectorState::kInterrupted, EventReason(type), true, IsVoiceEvent(type));
        }
        SyncStatus();
        return true;
    }

    if (!enabled_) return false;

    // Coalesce decorative idle triggers if one is already queued or running.
    if (type == V2EventType::kIdleDecorTrigger) {
        if (IsActive()) return false;
        for (size_t i = 0; i < q_count_; ++i) {
            const auto& existing = queue_[(q_head_ + i) % kQueueCap];
            if (existing.type == V2EventType::kIdleDecorTrigger) return false;
        }
    }

    if (q_count_ >= kQueueCap) {
        // Bounded queue: drop oldest decorative event to prevent memory growth or lockup.
        q_head_ = (q_head_ + 1) % kQueueCap;
        q_count_--;
    }
    queue_[(q_head_ + q_count_) % kQueueCap] = QueuedEvent{type, scene, now_ms, loop};
    q_count_++;
    return true;
}

bool GraphicsV2Director::RequestPlay(V2SceneId scene, uint32_t now_ms, bool loop, bool is_idle_decor, bool steady_mode) {
    if (!enabled_) {
        std::snprintf(status_.last_error, sizeof(status_.last_error), "%s", "graphics_v2_disabled");
        return false;
    }
    if (FindSceneIndex(scene) < 0) {
        std::snprintf(status_.last_error, sizeof(status_.last_error), "%s", "unknown_scene");
        return false;
    }
    // Duplicate play of same already-active scene is ignored cleanly unless mode changed.
    if (IsActive() && active_scene_idx_ >= 0 && scenes_[active_scene_idx_].id == scene &&
        steady_mode_ == steady_mode && active_loop_ == (loop || steady_mode)) {
        return true;
    }
    if (is_idle_decor) {
        return EnqueueEvent(V2EventType::kIdleDecorTrigger, scene, now_ms, loop);
    }
    EnterScene(scene, now_ms, loop || steady_mode, steady_mode);
    // Rev.12.1: steady benchmark calls must fail fast when PSRAM admission or clip open fails.
    return steady_mode ? IsActive() : (IsActive() || state_ == V2DirectorState::kFallback);
}

void GraphicsV2Director::RequestStop(uint32_t now_ms, const char* reason) {
    if (IsActive() || state_ == V2DirectorState::kFallback) {
        CancelActive(now_ms, V2DirectorState::kIdle, reason ? reason : "stop", true);
    }
    SyncStatus();
}

void GraphicsV2Director::EnterScene(V2SceneId scene, uint32_t now_ms, bool loop, bool steady_mode) {
    const int idx = FindSceneIndex(scene);
    if (idx < 0 || !enabled_) return;

    // Synchronously invalidate prior scene generation before starting the new scene.
    if (IsActive()) {
        CancelActive(now_ms, V2DirectorState::kIdle, "switch", true);
    }

    generation_++;
    active_scene_idx_ = idx;
    active_loop_ = loop;
    steady_mode_ = steady_mode;
    last_cue_wrap_ = 0U;
    scene_start_ms_ = now_ms;
    exit_start_ms_ = 0;
    next_cue_idx_ = 0;
    next_servo_cue_idx_ = 0;
    next_audio_cue_idx_ = 0;
    waiting_prop_recovery_ = false;
    status_.last_error[0] = '\0';

    V2SourceMode mode = V2SourceMode::kLegacy;
    bool prop_ok = true;
    if (prop_) {
        prop_ok = prop_->BeginScene(scenes_[idx], generation_, mode);
    }

    if (!prop_ok) {
        status_.source_mode = V2SourceMode::kLegacy;
        std::snprintf(status_.last_error, sizeof(status_.last_error), "%s",
                      (prop_ && prop_->LastError()[0] != '\0') ? prop_->LastError() : "prop_open_failed");
        state_ = V2DirectorState::kFallback;
        waiting_prop_recovery_ = true;
        if (eyes_) {
            eyes_->ClearPoseOverlayV2(180U);
        }
        SyncStatus();
        return;
    }

    status_.source_mode = mode;
    state_ = V2DirectorState::kEntering;
    ApplyDueEyeCues(0U);
    ApplyDueServoAndAudioCues(0U);
    SyncStatus();
}

void GraphicsV2Director::CancelActive(uint32_t /*now_ms*/, V2DirectorState target_state, const char* reason, bool hard_hide, bool voice_preempt) {
    const uint32_t cancelled_gen = generation_;
    generation_++; // Invalidate any in-flight async callbacks immediately.
    if (prop_) {
        prop_->CancelScene(cancelled_gen, hard_hide);
    }
    if (cue_sink_) {
        cue_sink_->OnAudioCancel(cancelled_gen, voice_preempt);
        cue_sink_->OnServoCancel(cancelled_gen, voice_preempt);
    }
    if (eyes_) {
        eyes_->ClearPoseOverlayV2(hard_hide ? 140U : 200U);
        eyes_->ClearGazeOverride();
    }
    active_scene_idx_ = -1;
    active_loop_ = false;
    steady_mode_ = false;
    last_cue_wrap_ = 0U;
    next_cue_idx_ = 0;
    next_servo_cue_idx_ = 0;
    next_audio_cue_idx_ = 0;
    waiting_prop_recovery_ = false;
    state_ = target_state;
    if (reason && reason[0] != '\0') {
        std::snprintf(status_.last_error, sizeof(status_.last_error), "%s", reason);
    }
    SyncStatus();
}

bool GraphicsV2Director::OnAsyncPropReady(uint32_t generation, bool ok, const char* err) {
    if (generation != generation_ || !IsActive()) {
        status_.stale_callbacks_ignored++;
        return false;
    }
    if (!ok) {
        std::snprintf(status_.last_error, sizeof(status_.last_error), "%s", err ? err : "async_prop_error");
        CancelActive(0U, V2DirectorState::kFallback, status_.last_error, true);
        return false;
    }
    if (state_ == V2DirectorState::kEntering) {
        state_ = V2DirectorState::kPlaying;
        SyncStatus();
    }
    return true;
}

void GraphicsV2Director::ApplyDueEyeCues(uint32_t elapsed_ms) {
    if (!eyes_ || active_scene_idx_ < 0) return;
    const auto& sc = scenes_[active_scene_idx_];
    while (next_cue_idx_ < sc.eye_cue_count && sc.eye_cues[next_cue_idx_].t_ms <= elapsed_ms) {
        const auto& c = sc.eye_cues[next_cue_idx_++];
        eyes_->SetEmotionVariant(c.emotion, c.variant);
        eyes_->SetGazeTarget(c.gaze_x, c.gaze_y, true);
        EyePoseOverlayV2 ov{};
        ov.active = (c.lower_lid_bias != 0.0f || c.upper_lid_bias != 0.0f);
        ov.weight = ov.active ? 1.0f : 0.0f;
        ov.lower_lid_bias = c.lower_lid_bias;
        ov.upper_lid_bias = c.upper_lid_bias;
        if (ov.active) {
            eyes_->SetPoseOverlayV2(ov, 140U);
        } else {
            eyes_->ClearPoseOverlayV2(160U);
        }
        if (c.blink == 1U) eyes_->TriggerBlink(BlinkKind::kNormal);
        else if (c.blink == 2U) eyes_->TriggerBlink(BlinkKind::kSlowSleepy);
    }
}

void GraphicsV2Director::ApplyDueServoAndAudioCues(uint32_t elapsed_ms) {
    if (!cue_sink_ || active_scene_idx_ < 0) return;
    const auto& sc = scenes_[active_scene_idx_];
    while (next_servo_cue_idx_ < sc.servo_cue_count && sc.servo_cues[next_servo_cue_idx_].t_ms <= elapsed_ms) {
        cue_sink_->OnServoCue(generation_, sc.servo_cues[next_servo_cue_idx_++]);
    }
    while (next_audio_cue_idx_ < sc.audio_cue_count && sc.audio_cues[next_audio_cue_idx_].t_ms <= elapsed_ms) {
        cue_sink_->OnAudioCue(generation_, sc.audio_cues[next_audio_cue_idx_++]);
    }
}

void GraphicsV2Director::ProcessEvent(const QueuedEvent& ev) {
    if (ev.type == V2EventType::kPlayExplicit || ev.type == V2EventType::kIdleDecorTrigger) {
        if (ev.type == V2EventType::kIdleDecorTrigger && IsActive()) return;
        EnterScene(ev.scene, ev.now_ms, ev.loop);
    }
}

void GraphicsV2Director::Tick(uint32_t now_ms) {
    if (!enabled_) return;

    while (q_count_ > 0) {
        QueuedEvent ev = queue_[q_head_];
        q_head_ = (q_head_ + 1) % kQueueCap;
        q_count_--;
        ProcessEvent(ev);
    }

    if (state_ == V2DirectorState::kInterrupted || state_ == V2DirectorState::kFallback) {
        state_ = V2DirectorState::kIdle;
        SyncStatus();
        return;
    }

    if (!IsActive() || active_scene_idx_ < 0) return;

    const auto& sc = scenes_[active_scene_idx_];
    const uint32_t elapsed_ms = now_ms - scene_start_ms_;

    if (state_ == V2DirectorState::kEntering) {
        if (elapsed_ms >= 100U) {
            state_ = V2DirectorState::kPlaying;
        }
    }

    if (steady_mode_ && sc.duration_ms > 0U) {
        // Keep elapsed_ms strictly monotonic in steady-state mode so continuous loop has no reset discontinuity.
        const uint32_t wrap = elapsed_ms / sc.duration_ms;
        if (wrap != last_cue_wrap_) {
            last_cue_wrap_ = wrap;
            next_cue_idx_ = 0;
            next_servo_cue_idx_ = 0;
            next_audio_cue_idx_ = 0;
        }
        ApplyDueEyeCues(elapsed_ms % sc.duration_ms);
        ApplyDueServoAndAudioCues(elapsed_ms % sc.duration_ms);
    } else {
        ApplyDueEyeCues(elapsed_ms);
        ApplyDueServoAndAudioCues(elapsed_ms);
    }

    if (prop_) {
        uint32_t drops = 0;
        prop_->UpdateScene(elapsed_ms, generation_, drops);
        status_.dropped_frames += drops;
    }

    if (!steady_mode_ && elapsed_ms >= sc.duration_ms) {
        if (active_loop_) {
            scene_start_ms_ = now_ms;
            next_cue_idx_ = 0;
            next_servo_cue_idx_ = 0;
            next_audio_cue_idx_ = 0;
            ApplyDueEyeCues(0U);
            ApplyDueServoAndAudioCues(0U);
            if (prop_) {
                prop_->RewindScene(generation_);
            }
        } else {
            state_ = V2DirectorState::kExiting;
            exit_start_ms_ = now_ms;
            status_.transitions_completed++;
            CancelActive(now_ms, V2DirectorState::kIdle, "", true);
        }
    }
    SyncStatus();
}

void GraphicsV2Director::SyncStatus() {
    status_.enabled = enabled_;
    status_.state = state_;
    status_.active_scene = (active_scene_idx_ >= 0) ? scenes_[active_scene_idx_].id : V2SceneId::kNone;
    status_.scene_generation = generation_;
    if (prop_) {
        const char* rev = prop_->PackRevision();
        std::snprintf(status_.pack_revision, sizeof(status_.pack_revision), "%s", rev ? rev : "none");
    }
}

} // namespace deskbot
