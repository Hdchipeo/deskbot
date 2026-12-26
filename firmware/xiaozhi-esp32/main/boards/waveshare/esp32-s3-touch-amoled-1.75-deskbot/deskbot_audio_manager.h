#pragma once

#include "deskbot_audio_codec.h"
#include "deskbot_audio_engine.h"
#include "deskbot_audio_types.h"
#include "deskbot_display.h"
#include "deskbot_sd_audio.h"
#include "deskbot_sd_storage.h"

#include <atomic>
#include <cstdint>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <string>

namespace deskbot_fw {

// Coordinates NVS audio settings ("deskbot_audio"), multi-core cue scheduling, and the dedicated
// 24 kHz FreeRTOS synthesizer task ("deskbot_sfx") on Core 1 for ESP32-S3 hardware.
class DeskbotAudioManager {
public:
    DeskbotAudioManager() = default;
    ~DeskbotAudioManager() = default;

    DeskbotAudioManager(const DeskbotAudioManager&) = delete;
    DeskbotAudioManager& operator=(const DeskbotAudioManager&) = delete;

    bool Init(DeskbotAudioCodec* codec, DeskbotLcdDisplay* display, DeskbotSdStorage* sd = nullptr);

    bool PlayCue(deskbot::SoundCueId cue,
                 uint8_t volume_pct = 90U,
                 int8_t pitch_semitones = 0,
                 bool is_idle_scenario = false,
                 uint8_t priority = 18U);
    bool PlayCueByName(const char* name, uint8_t volume_pct = 90U, int8_t pitch_semitones = 0);
    bool PlayExplicitCueByName(const char* name,
                               uint8_t volume_pct,
                               int8_t pitch_semitones,
                               bool& out_deferred);
    bool PlaySdFile(const char* rel_path,
                    uint8_t volume_pct = 90U,
                    bool is_idle_scenario = false,
                    uint8_t priority = 24U);
    bool PlayExplicitSdFile(const char* rel_path,
                            uint8_t volume_pct,
                            bool& out_deferred);
    std::string ListSdAudioFilesJson(const char* folder_filter = "all") const {
        return sd_audio_.ListAudioFilesJson(folder_filter);
    }
    bool PlayScenarioAudio(deskbot::SoundCueId fallback_cue,
                           const char* asset_path,
                           uint8_t volume_pct = 90U,
                           int8_t pitch_semitones = 0,
                           bool is_idle_scenario = false);
    bool PlayEmotion(deskbot::EmotionId emotion);
    bool PlayWakeAck();
    void OnEyeBlink(deskbot::BlinkKind kind);
    void SetBlinkSoundConfig(bool enabled, uint8_t vol_pct);
    void SetSleepMode(bool sleeping);
    void OnTouch(int32_t x, int32_t y, bool pressed, int32_t screen_size_px = 466);
    void SetDeviceState(deskbot::DeviceUiState state);
    void SetExternalMusicActive(bool active);
    bool IsExternalMusicActive() const { return engine_.IsExternalMusicActive(); }
    void StopAll();
    bool SubmitSceneVoice(const deskbot::VoiceCommand& command);

    // Owner/generation-scoped V2 scene audio APIs (never touch Jukebox/Alarm/Legacy/TTS).
    bool PlayV2Sfx(uint32_t generation,
                   const char* rel_path,
                   uint8_t volume_pct = 75U,
                   uint8_t priority = 20U);
    bool StopV2Sfx(uint32_t generation);
    bool StartV2Ambience(uint32_t generation,
                         const char* rel_path,
                         uint8_t volume_pct = 35U,
                         bool loop = true,
                         uint32_t sleep_timer_ms = 0U);
    bool SetV2AmbienceVolume(uint32_t generation, uint8_t volume_pct);
    bool StopV2Ambience(uint32_t generation);
    bool IsNonV2BgmActive() const {
        return bgm_playing_.load(std::memory_order_acquire) &&
               v2_bgm_owner_gen_.load(std::memory_order_acquire) == 0U;
    }

    // Channel A (BGM / Relax / Music / Alarm) controls
    bool StartBgm(const char* rel_path,
                  uint8_t volume_pct = 75U,
                  bool loop = true,
                  uint32_t sleep_timer_ms = 0U);
    void StopBgm();
    void PauseBgm();
    void ResumeBgm();
    void SetBgmVolume(uint8_t volume_pct);
    bool IsBgmPlaying() const { return bgm_playing_.load(std::memory_order_acquire); }
    std::string GetBgmStatusJson() const;

    bool SetSoundPack(const char* pack_name, bool persist_nvs = true);
    const char* GetSoundPackName() const { return sd_audio_.GetSoundPackName(); }
    size_t GetSoundPackCueCount() const { return sd_audio_.GetPackCueCount(); }
    std::string ListSoundPacksJson() const { return sd_audio_.ListAvailablePacksJson(); }

    void ApplyConfig(const deskbot::AudioConfigNvs& cfg, bool persist_nvs = true);
    deskbot::AudioConfigNvs GetConfig() const;

    bool IsWakeAckInGrace() const;
    bool IsPlaying() const {
        return engine_.IsPlaying() ||
               sd_playing_.load(std::memory_order_acquire) ||
               bgm_playing_.load(std::memory_order_acquire);
    }
    uint32_t GetStackHighWaterMark() const { return stack_hwm_.load(std::memory_order_acquire); }

private:
    struct PendingExplicitAudio {
        enum class Kind : uint8_t {
            kNone = 0,
            kCue,
            kSdFile
        };
        Kind                kind = Kind::kNone;
        deskbot::SoundCueId cue = deskbot::SoundCueId::kNone;
        uint8_t             volume_pct = 90U;
        int8_t              pitch_semitones = 0;
        int64_t             armed_at_us = 0;
        char                rel_path[112]{};
    };

    static void TaskEntry(void* arg);
    void RunTaskLoop();
    void WakeTask();
    bool TryStartSdCueLocked(deskbot::SoundCueId cue,
                             uint8_t volume_pct,
                             bool is_idle_scenario,
                             uint8_t priority,
                             bool bypass_state_gate = false);
    bool IsAudioAllowedLocked(bool is_idle_scenario, bool bypass_state_gate = false) const;
    bool TryDispatchPendingExplicitLocked();
    void ServiceSceneVoiceLocked();
    void CancelSceneVoiceLocked();
    bool ValidateSceneVoiceAsset(const deskbot::VoiceCue& cue, char* resolved, size_t capacity);
    DeskbotSdStorage* voice_sd_ = nullptr;
    portMUX_TYPE voice_mux_ = portMUX_INITIALIZER_UNLOCKED;
    deskbot::VoiceCommand pending_voice_{};
    bool voice_pending_ = false;
    int64_t voice_submitted_us_ = 0, voice_deadline_us_ = 0;
    uint32_t voice_latest_generation_ = 0;
    std::atomic<uint32_t> voice_serial_{0}, voice_owner_{0};
    uint8_t voice_verify_buffer_[2048]{};

    static deskbot::AudioConfigNvs LoadConfigFromNvs();
    static void SaveConfigToNvs(const deskbot::AudioConfigNvs& cfg);
    static bool LoadSoundPackFromNvs(char* out_name, size_t out_sz);
    static void SaveSoundPackToNvs(const char* name);

    DeskbotAudioCodec* codec_ = nullptr;
    DeskbotLcdDisplay* display_ = nullptr;
    deskbot::AudioEngine engine_{};
    DeskbotSdAudioStreamer sd_audio_{};
    bool sd_audio_ready_ = false;
    std::atomic<bool> sd_playing_{false};
    std::atomic<bool> bgm_playing_{false};
    std::atomic<uint32_t> v2_sfx_owner_gen_{0U};
    std::atomic<uint32_t> v2_bgm_owner_gen_{0U};
    std::atomic<bool> stop_bgm_req_{false};
    std::atomic<bool> stop_all_req_{false};
    std::atomic<bool> explicit_playing_{false};
    std::atomic<bool> blink_sound_enabled_{true};
    std::atomic<uint8_t> blink_vol_pct_{32U};
    std::atomic<bool> sleeping_{false};
    int64_t last_blink_sound_us_ = 0LL;
    deskbot::DeviceUiState latest_device_state_ = deskbot::DeviceUiState::kIdle;
    PendingExplicitAudio pending_explicit_{};
    float sd_live_rms_ = 0.0f;

    SemaphoreHandle_t api_mutex_ = nullptr;
    TaskHandle_t sfx_task_ = nullptr;
    bool sfx_stack_in_psram_{false};
    int16_t pcm_buf_[DeskbotAudioCodec::kSfxBlockFrames]{};
    int16_t synth_mix_buf_[DeskbotAudioCodec::kSfxBlockFrames]{};

    std::atomic<int64_t> wake_ack_us_{0};
    std::atomic<uint32_t> stack_hwm_{0};
    std::atomic<bool> initialized_{false};
};

} // namespace deskbot_fw
