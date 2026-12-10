#pragma once

#include "deskbot_audio_types.h"
#include "deskbot_r2d2_synth.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace deskbot {

// Thread-safe, zero-allocation audio coordinator between UI/Scenario thread and Audio thread.
// Enforces acoustic arbitration (Listening/Speaking preemption, Sleep quietness, anti-spam cooldowns).
class AudioEngine {
public:
    AudioEngine() = default;
    ~AudioEngine() = default;

    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    void Init(const AudioConfigNvs& cfg = MakeDefaultAudioConfig());

    void SetConfig(const AudioConfigNvs& cfg);
    AudioConfigNvs GetConfig() const;
    void SetEnabled(bool enabled);
    bool IsEnabled() const;
    void SetVolumePct(uint8_t volume_pct);
    uint8_t GetVolumePct() const;
    void SetIdleSfxEnabled(bool enabled);
    bool IsIdleSfxEnabled() const;

    // Coordinates SFX behavior with high-level Xiaozhi device state.
    void SetDeviceState(DeviceUiState state);
    DeviceUiState GetDeviceState() const;

    // Suppresses all EMO SFX when external ambient music mode is active.
    void SetExternalMusicActive(bool active);
    bool IsExternalMusicActive() const { return external_music_active_.load(std::memory_order_acquire); }

    // Enqueues a cue safely from UI / Scenario / Touch threads (zero heap allocation).
    bool PlayCue(SoundCueId cue,
                 uint8_t volume_pct = 100U,
                 int8_t pitch_semitones = 0,
                 bool is_idle_scenario = false,
                 uint8_t priority = 15U,
                 bool bypass_state_gate = false);

    bool PlayEmotion(EmotionId emotion);
    void OnTouch(int32_t x, int32_t y, bool pressed, int32_t screen_size_px = 466);
    void StopAll();

    // Renders mono 24 kHz PCM into `out_pcm` (called from SDL2 callback or ESP32 I2S task).
    void RenderBlock(int16_t* out_pcm, size_t frames);

    bool IsPlaying() const { return synth_.IsActive(); }
    float GetLiveRms() const { return synth_.GetLiveRms(); }

    // Monotonic audio clock helper (auto-advanced inside RenderBlock; can also be stepped in tests).
    void AdvanceClockMs(uint32_t dt_ms);

private:
    struct CueRequest {
        SoundCueId cue = SoundCueId::kNone;
        uint8_t    volume_pct = 100U;
        int8_t     pitch_semitones = 0;
        bool       is_idle_scenario = false;
        uint8_t    priority = 15U;
    };

    static constexpr size_t kQueueCapacity = 16U;

    bool PushRequest(const CueRequest& req);
    bool PopRequest(CueRequest& out);

    R2D2Synth synth_{};

    AudioConfigNvs config_ = MakeDefaultAudioConfig();
    std::atomic<bool>          enabled_{true};
    std::atomic<uint8_t>       volume_pct_{75U};
    std::atomic<bool>          idle_sfx_enabled_{true};
    std::atomic<uint8_t>       idle_volume_pct_{55U};
    std::atomic<bool>          quiet_in_sleep_{true};
    std::atomic<bool>          external_music_active_{false};
    std::atomic<DeviceUiState> device_state_{DeviceUiState::kIdle};
    std::atomic<bool>          stop_requested_{false};

    CueRequest             queue_[kQueueCapacity]{};
    std::atomic<uint32_t>  q_head_{0U};
    std::atomic<uint32_t>  q_tail_{0U};

    // Producer-side debounce / cooldown state
    std::atomic<uint64_t>  clock_ms_{0ULL};
    uint64_t               last_emotion_ms_ = 0ULL;
    EmotionId              last_emotion_ = EmotionId::kNeutral;
    uint64_t               last_touch_ms_ = 0ULL;
    uint64_t               last_purr_ms_ = 0ULL;
    bool                   touch_was_pressed_ = false;
    bool                   sleep_sigh_played_ = false;

    uint32_t               variant_counter_ = 0U;
    uint8_t                current_priority_ = 0U;
    uint32_t               subblock_sample_accum_ = 0U;
};

} // namespace deskbot
