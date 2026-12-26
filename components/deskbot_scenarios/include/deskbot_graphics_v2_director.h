#pragma once

#include "deskbot_eyes.h"
#include "deskbot_graphics_v2_types.h"
#include <array>
#include <cstdint>

namespace deskbot {

// Single monotonic-clock Animation Director for Nemo Graphics V2 pilot scenes.
// Strictly preserves precedence: Error/Sleep/Stop > Voice > Touch/IMU/Legacy > Explicit V2 > Coalesced Idle.
// Default feature flag is OFF (`false`); toggling OFF cancels cleanly with zero stale pose restoration.
class GraphicsV2Director {
public:
    GraphicsV2Director() = default;

    void Init(DeskbotEyes* eyes, IPropLayerAdapter* prop_adapter);
    void SetCueSink(IV2CueSink* sink) { cue_sink_ = sink; }

    void SetEnabled(bool enabled, uint32_t now_ms);
    bool IsEnabled() const { return enabled_; }

    void SetSceneCatalog(const V2SceneTimeline* scenes, size_t count);
    bool RegisterBuiltinPilotTimelines();

    // Thread-safe or UI-thread bounded event submission (coalesces decorative idle events).
    bool EnqueueEvent(V2EventType type, V2SceneId scene, uint32_t now_ms, bool loop = false);
    bool RequestPlay(V2SceneId scene, uint32_t now_ms, bool loop = false, bool is_idle_decor = false, bool steady_mode = false);
    void RequestStop(uint32_t now_ms, const char* reason = "stop");

    // Notifies director of an async completion; stale generation tokens are strictly ignored.
    bool OnAsyncPropReady(uint32_t generation, bool ok, const char* err = nullptr);

    void Tick(uint32_t now_ms);

    bool IsActive() const {
        return state_ == V2DirectorState::kEntering ||
               state_ == V2DirectorState::kPlaying ||
               state_ == V2DirectorState::kExiting;
    }
    uint32_t Generation() const { return generation_; }
    uint32_t SceneStartMs() const { return scene_start_ms_; }
    const GraphicsV2Status& Status() const { return status_; }
    const V2SceneTimeline* ActiveTimeline() const { return active_scene_idx_ >= 0 ? &scenes_[active_scene_idx_] : nullptr; }

private:
    struct QueuedEvent {
        V2EventType type = V2EventType::kNone;
        V2SceneId   scene = V2SceneId::kNone;
        uint32_t    now_ms = 0;
        bool        loop = false;
    };

    static constexpr size_t kQueueCap = 8;
    static constexpr size_t kMaxScenes = 6;

    void ProcessEvent(const QueuedEvent& ev);
    void EnterScene(V2SceneId scene, uint32_t now_ms, bool loop, bool steady_mode = false);
    void CancelActive(uint32_t now_ms, V2DirectorState target_state, const char* reason, bool hard_hide, bool voice_preempt = false);
    void ApplyDueEyeCues(uint32_t elapsed_ms);
    void ApplyDueServoAndAudioCues(uint32_t elapsed_ms);
    void SyncStatus();
    int FindSceneIndex(V2SceneId id) const;

    DeskbotEyes*       eyes_ = nullptr;
    IPropLayerAdapter* prop_ = nullptr;
    IV2CueSink*        cue_sink_ = nullptr;

    std::array<V2SceneTimeline, kMaxScenes> scenes_{};
    size_t scene_count_ = 0;

    std::array<QueuedEvent, kQueueCap> queue_{};
    size_t q_head_ = 0;
    size_t q_count_ = 0;

    bool            enabled_ = false;
    V2DirectorState state_ = V2DirectorState::kIdle;
    int             active_scene_idx_ = -1;
    bool            active_loop_ = false;
    bool            steady_mode_ = false;
    uint32_t        last_cue_wrap_ = 0;
    uint32_t        generation_ = 0;
    uint32_t        scene_start_ms_ = 0;
    uint32_t        exit_start_ms_ = 0;
    uint8_t         next_cue_idx_ = 0;
    uint8_t         next_servo_cue_idx_ = 0;
    uint8_t         next_audio_cue_idx_ = 0;
    bool            waiting_prop_recovery_ = false;

    GraphicsV2Status status_{};
};

} // namespace deskbot
