#include "deskbot_graphics_v2_director.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace deskbot {

namespace {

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
    std::array<V2SceneTimeline, 3> pilot{};

    // Scene 01 — Art Studio
    pilot[0].id = V2SceneId::kArtStudio;
    pilot[0].duration_ms = 4800;
    pilot[0].l2 = {"art_l2.nga", "art_l2.bin", 204, 326, 333, 733, 4200, 4600, 533, -8, 10, 0, 0, true};
    pilot[0].l3 = {"art_l3.nga", "art_l3.bin", 204, 326, 533, 733, 2400, 2667, 533, 8, -6, 0, 0, true};
    pilot[0].eye_cue_count = 8;
    pilot[0].eye_cues[0] = {0,    EmotionId::kNeutral,  0,  0.00f, 0.00f, 0, 0.00f, 0.00f};
    pilot[0].eye_cues[1] = {267,  EmotionId::kNeutral,  0, -0.38f, 0.34f, 0, 0.00f, 0.00f};
    pilot[0].eye_cues[2] = {800,  EmotionId::kThinking, 0, -0.26f, 0.30f, 0, 0.08f, 0.04f};
    pilot[0].eye_cues[3] = {1400, EmotionId::kThinking, 0, -0.14f, 0.24f, 0, 0.10f, 0.06f};
    pilot[0].eye_cues[4] = {2000, EmotionId::kThinking, 0, -0.24f, 0.28f, 0, 0.08f, 0.04f};
    pilot[0].eye_cues[5] = {2667, EmotionId::kHappy,    1, -0.18f, 0.20f, 0, 0.12f, 0.00f};
    pilot[0].eye_cues[6] = {3333, EmotionId::kHappy,    2, -0.06f, 0.26f, 0, 0.16f, 0.00f};
    pilot[0].eye_cues[7] = {4200, EmotionId::kNeutral,  0,  0.00f, 0.00f, 1, 0.00f, 0.00f};

    // Scene 02 — Morning Coffee
    pilot[1].id = V2SceneId::kCoffee;
    pilot[1].duration_ms = 4200;
    pilot[1].l2 = {"cof_l2.nga", "cof_l2.bin", 233, 318, 467, 800, 3467, 3867, 533, 0, 14, 0, 0, true};
    pilot[1].l3 = {"cof_l3.nga", "cof_l3.bin", 233, 318, 600, 933, 3267, 3667, 533, 0, 10, 0, 0, true};
    pilot[1].eye_cue_count = 6;
    pilot[1].eye_cues[0] = {0,    EmotionId::kNeutral, 0, 0.00f, 0.00f, 0, 0.00f, 0.00f};
    pilot[1].eye_cues[1] = {333,  EmotionId::kNeutral, 0, 0.04f, 0.32f, 0, 0.00f, 0.00f};
    pilot[1].eye_cues[2] = {933,  EmotionId::kHappy,   0, 0.02f, 0.22f, 0, 0.10f, 0.00f};
    pilot[1].eye_cues[3] = {1800, EmotionId::kHappy,   2, 0.00f, 0.10f, 0, 0.18f, 0.06f};
    pilot[1].eye_cues[4] = {2667, EmotionId::kHappy,   1, 0.00f, 0.16f, 0, 0.14f, 0.00f};
    pilot[1].eye_cues[5] = {3600, EmotionId::kNeutral, 0, 0.00f, 0.00f, 1, 0.00f, 0.00f};

    // Scene 03 — Mini Workout
    pilot[2].id = V2SceneId::kWorkout;
    pilot[2].duration_ms = 4600;
    pilot[2].l2 = {"wrk_l2.nga", "wrk_l2.bin", 233, 336, 400, 733, 3800, 4333, 533, 0, 18, 0, 0, true};
    pilot[2].l3.present = false;
    pilot[2].eye_cue_count = 7;
    pilot[2].eye_cues[0] = {0,    EmotionId::kNeutral,  0, 0.00f, 0.00f, 0, 0.00f, 0.00f};
    pilot[2].eye_cues[1] = {333,  EmotionId::kThinking, 0, 0.00f, 0.28f, 0, 0.04f, 0.04f};
    pilot[2].eye_cues[2] = {1133, EmotionId::kThinking, 1, 0.00f, 0.22f, 0, 0.14f, 0.10f};
    pilot[2].eye_cues[3] = {1867, EmotionId::kThinking, 1, 0.00f, 0.04f, 0, 0.24f, 0.16f};
    pilot[2].eye_cues[4] = {2933, EmotionId::kThinking, 0, 0.00f, 0.18f, 0, 0.08f, 0.04f};
    pilot[2].eye_cues[5] = {3600, EmotionId::kHappy,    1, 0.00f, 0.00f, 0, 0.12f, 0.00f};
    pilot[2].eye_cues[6] = {4067, EmotionId::kNeutral,  0, 0.00f, 0.00f, 1, 0.00f, 0.00f};

    SetSceneCatalog(pilot.data(), pilot.size());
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
            CancelActive(now_ms, V2DirectorState::kInterrupted, EventReason(type), true);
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
    SyncStatus();
}

void GraphicsV2Director::CancelActive(uint32_t /*now_ms*/, V2DirectorState target_state, const char* reason, bool hard_hide) {
    const uint32_t cancelled_gen = generation_;
    generation_++; // Invalidate any in-flight async callbacks immediately.
    if (prop_) {
        prop_->CancelScene(cancelled_gen, hard_hide);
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
        }
        ApplyDueEyeCues(elapsed_ms % sc.duration_ms);
    } else {
        ApplyDueEyeCues(elapsed_ms);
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
            ApplyDueEyeCues(0U);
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
