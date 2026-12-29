#include "deskbot_audio_manager.h"
#include "deskbot_rig_registry.h"

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/idf_additions.h>
#include <nvs.h>

#include <algorithm>
#include <cstring>

namespace deskbot_fw {

namespace {
constexpr const char* kTag = "DeskbotAudioMgr";
constexpr const char* kNvsNs = "deskbot_audio";
constexpr const char* kNvsKey = "cfg_v1";
constexpr const char* kNvsPackKey = "sd_pack_v1";
constexpr int64_t kWakeAckGraceUs = 380000LL;
constexpr int64_t kTtsPreemptWindowUs = 250000LL;
// 24 KB matches Xiaozhi opus_codec task: libopus CELT/SILK decode requires >14 KB stack.
constexpr uint32_t kSfxTaskStackBytes = 24576U;
} // namespace

bool DeskbotAudioManager::Init(DeskbotAudioCodec* codec, DeskbotLcdDisplay* display, DeskbotSdStorage* sd) {
    if (initialized_.load(std::memory_order_acquire)) {
        return true;
    }
    codec_ = codec;
    voice_sd_=sd;
    display_ = display;
    api_mutex_ = xSemaphoreCreateMutex();
    if (api_mutex_ == nullptr) {
        ESP_LOGE(kTag, "Failed to create audio API mutex");
        return false;
    }

    const deskbot::AudioConfigNvs cfg = LoadConfigFromNvs();
    engine_.Init(cfg);

    if (sd != nullptr) {
        sd_audio_ready_ = sd_audio_.Init(sd);
        if (sd_audio_ready_) {
            char saved_pack[32]{};
            if (LoadSoundPackFromNvs(saved_pack, sizeof(saved_pack))) {
                sd_audio_.SetSoundPack(saved_pack);
            } else if ((!sd_audio_.SetSoundPack("nemo_cyber_future") || sd_audio_.GetPackCueCount() == 0U) &&
                       (!sd_audio_.SetSoundPack("deskbot_core") || sd_audio_.GetPackCueCount() == 0U)) {
                // First boot with SD mounted but no NVS pack choice yet: prefer nemo_cyber_future, then deskbot_core, else synth.
                sd_audio_.SetSoundPack("synth");
            }
        }
    }

    // U3.4 v5: Core 1 prio 3 matches taskLVGL(3) so display/V2 never starves Jukebox or Foley
    // audio decode, while staying below deskbot_motion(4), audio_output(4), and audio_input(8).
    // RunTaskLoop never writes to SPI flash/NVS, so PSRAM stack avoids 24 KB internal SRAM cost.
    BaseType_t ok = pdFAIL;
    sfx_stack_in_psram_ = false;
#if CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY
    ok = xTaskCreatePinnedToCoreWithCaps(
        TaskEntry,
        "deskbot_sfx",
        kSfxTaskStackBytes,
        this,
        3,
        &sfx_task_,
        1,
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (ok == pdPASS && sfx_task_ != nullptr) {
        sfx_stack_in_psram_ = true;
    }
#endif
    if (ok != pdPASS || sfx_task_ == nullptr) {
        ok = xTaskCreatePinnedToCore(
            TaskEntry, "deskbot_sfx", kSfxTaskStackBytes, this, 3, &sfx_task_, 1);
    }
    if (ok != pdPASS || sfx_task_ == nullptr) {
        ESP_LOGE(kTag, "Failed to create deskbot_sfx task");
        return false;
    }

    initialized_.store(true, std::memory_order_release);
    ESP_LOGI(kTag,
             "Deskbot EMO Voice Audio initialized (enabled=%u, vol=%u%%, idle_sfx=%u, idle_vol=%u%%, quiet_sleep=%u, sd_pack=%s, stack=%lu(%s))",
             static_cast<unsigned>(cfg.enabled),
             static_cast<unsigned>(cfg.volume_pct),
             static_cast<unsigned>(cfg.idle_sfx_enabled),
             static_cast<unsigned>(cfg.idle_volume_pct),
             static_cast<unsigned>(cfg.quiet_in_sleep),
             sd_audio_.GetSoundPackName(),
             static_cast<unsigned long>(kSfxTaskStackBytes),
             sfx_stack_in_psram_ ? "psram" : "sram");
    return true;
}

void DeskbotAudioManager::WakeTask() {
    if (sfx_task_ != nullptr) {
        xTaskNotifyGive(sfx_task_);
    }
}

bool DeskbotAudioManager::IsAudioAllowedLocked(bool is_idle_scenario, bool bypass_state_gate) const {
    const auto cfg = engine_.GetConfig();
    if (cfg.enabled == 0U || cfg.volume_pct == 0U) {
        return false;
    }
    if (engine_.IsExternalMusicActive()) {
        return false;
    }
    const auto dev_state = engine_.GetDeviceState();
    if (!bypass_state_gate &&
        (dev_state == deskbot::DeviceUiState::kListening ||
         dev_state == deskbot::DeviceUiState::kSpeaking)) {
        return false;
    }
    if (is_idle_scenario) {
        if (cfg.idle_sfx_enabled == 0U) {
            return false;
        }
        if (cfg.quiet_in_sleep != 0U && dev_state == deskbot::DeviceUiState::kSleepy) {
            return false;
        }
    }
    return true;
}

bool DeskbotAudioManager::TryStartSdCueLocked(deskbot::SoundCueId cue,
                                              uint8_t volume_pct,
                                              bool is_idle_scenario,
                                              uint8_t priority,
                                              bool bypass_state_gate) {
    if (!sd_audio_ready_ || !IsAudioAllowedLocked(is_idle_scenario, bypass_state_gate)) {
        return false;
    }
    char rel_path[96]{};
    if (!sd_audio_.ResolveCuePath(cue, rel_path, sizeof(rel_path))) {
        return false;
    }
    const auto cfg = engine_.GetConfig();
    uint32_t eff_vol = std::min<uint32_t>(volume_pct, 100U);
    if (is_idle_scenario) {
        eff_vol = (eff_vol * cfg.idle_volume_pct) / 100U;
    }
    if (!sd_audio_.StartFile(rel_path, static_cast<uint8_t>(eff_vol), priority)) {
        return false;
    }
    v2_sfx_owner_gen_.store(0U, std::memory_order_release);
    engine_.StopAll();
    sd_playing_.store(true, std::memory_order_release);
    return true;
}

bool DeskbotAudioManager::PlayCue(deskbot::SoundCueId cue,
                                  uint8_t volume_pct,
                                  int8_t pitch_semitones,
                                  bool is_idle_scenario,
                                  uint8_t priority) {
    if (!initialized_.load(std::memory_order_acquire) || api_mutex_ == nullptr) {
        return false;
    }
    if (voice_owner_.load()!=0) return false;
    if (codec_ != nullptr && codec_->HasRecentTts(kTtsPreemptWindowUs)) {
        return false;
    }
    bool queued = false;
    if (xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(15)) == pdTRUE) {
        if (TryStartSdCueLocked(cue, volume_pct, is_idle_scenario, priority)) {
            queued = true;
        } else {
            if (sd_audio_.IsPlaying() && priority >= sd_audio_.CurrentPriority()) {
                sd_audio_.Stop();
                sd_playing_.store(false, std::memory_order_release);
                v2_sfx_owner_gen_.store(0U, std::memory_order_release);
            }
            if (!sd_audio_.IsPlaying()) {
                queued = engine_.PlayCue(cue, volume_pct, pitch_semitones, is_idle_scenario, priority);
            }
        }
        xSemaphoreGive(api_mutex_);
    }
    if (queued) {
        WakeTask();
    }
    return queued;
}

bool DeskbotAudioManager::PlayCueByName(const char* name, uint8_t volume_pct, int8_t pitch_semitones) {
    const auto cue = deskbot::SoundCueFromName(name);
    if (cue == deskbot::SoundCueId::kNone) {
        return false;
    }
    return PlayCue(cue, volume_pct, pitch_semitones, false, 24U);
}

bool DeskbotAudioManager::PlayExplicitCueByName(const char* name,
                                                uint8_t volume_pct,
                                                int8_t pitch_semitones,
                                                bool& out_deferred) {
    out_deferred = false;
    if (!initialized_.load(std::memory_order_acquire) || api_mutex_ == nullptr) {
        return false;
    }
    const auto cue = deskbot::SoundCueFromName(name);
    if (cue == deskbot::SoundCueId::kNone) {
        return false;
    }
    if (xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(25)) != pdTRUE) {
        return false;
    }
    CancelSceneVoiceLocked();
    if (!IsAudioAllowedLocked(false, true)) {
        xSemaphoreGive(api_mutex_);
        return false;
    }

    const bool tts_busy = (codec_ != nullptr && codec_->HasRecentTts(300000LL)) ||
                          (latest_device_state_ == deskbot::DeviceUiState::kSpeaking);
    bool ok = false;
    if (tts_busy) {
        pending_explicit_ = PendingExplicitAudio{};
        pending_explicit_.kind = PendingExplicitAudio::Kind::kCue;
        pending_explicit_.cue = cue;
        pending_explicit_.volume_pct = std::min<uint8_t>(volume_pct, 100U);
        pending_explicit_.pitch_semitones = std::clamp<int8_t>(pitch_semitones, -12, 12);
        pending_explicit_.armed_at_us = esp_timer_get_time();
        out_deferred = true;
        ok = true;
        ESP_LOGI(kTag, "Deferred explicit cue '%s' until TTS finishes (state=%d)",
                 name, static_cast<int>(latest_device_state_));
    } else {
        pending_explicit_.kind = PendingExplicitAudio::Kind::kNone;
        if (TryStartSdCueLocked(cue, volume_pct, false, 28U, true)) {
            explicit_playing_.store(true, std::memory_order_release);
            ok = true;
            ESP_LOGI(kTag, "Playing explicit SD pack cue '%s' immediately", name);
        } else {
            sd_audio_.Stop();
            sd_playing_.store(false, std::memory_order_release);
            v2_sfx_owner_gen_.store(0U, std::memory_order_release);
            if (engine_.PlayCue(cue, volume_pct, pitch_semitones, false, 28U, true)) {
                explicit_playing_.store(true, std::memory_order_release);
                ok = true;
                ESP_LOGI(kTag, "Playing explicit synth cue '%s' immediately", name);
            }
        }
    }
    xSemaphoreGive(api_mutex_);
    if (ok) {
        WakeTask();
    }
    return ok;
}

bool DeskbotAudioManager::PlayExplicitSdFile(const char* rel_path,
                                             uint8_t volume_pct,
                                             bool& out_deferred) {
    out_deferred = false;
    if (!initialized_.load(std::memory_order_acquire) || api_mutex_ == nullptr || !sd_audio_ready_) {
        return false;
    }
    if (xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(25)) != pdTRUE) {
        return false;
    }
    CancelSceneVoiceLocked();
    if (!IsAudioAllowedLocked(false, true)) {
        xSemaphoreGive(api_mutex_);
        return false;
    }
    char resolved[112]{};
    if (!sd_audio_.ResolveAssetPath(rel_path, resolved, sizeof(resolved))) {
        xSemaphoreGive(api_mutex_);
        return false;
    }

    const bool tts_busy = (codec_ != nullptr && codec_->HasRecentTts(300000LL)) ||
                          (latest_device_state_ == deskbot::DeviceUiState::kSpeaking);
    bool ok = false;
    if (tts_busy) {
        pending_explicit_ = PendingExplicitAudio{};
        pending_explicit_.kind = PendingExplicitAudio::Kind::kSdFile;
        pending_explicit_.volume_pct = std::min<uint8_t>(volume_pct, 100U);
        pending_explicit_.armed_at_us = esp_timer_get_time();
        std::snprintf(pending_explicit_.rel_path, sizeof(pending_explicit_.rel_path), "%s", resolved);
        out_deferred = true;
        ok = true;
        ESP_LOGI(kTag, "Deferred explicit SD audio '%s' until TTS finishes (state=%d)",
                 resolved, static_cast<int>(latest_device_state_));
    } else {
        pending_explicit_.kind = PendingExplicitAudio::Kind::kNone;
        if (sd_audio_.StartFile(resolved, std::min<uint8_t>(volume_pct, 100U), 28U)) {
            v2_sfx_owner_gen_.store(0U, std::memory_order_release);
            engine_.StopAll();
            sd_playing_.store(true, std::memory_order_release);
            explicit_playing_.store(true, std::memory_order_release);
            ok = true;
            ESP_LOGI(kTag, "Playing explicit SD audio '%s' immediately", resolved);
        }
    }
    xSemaphoreGive(api_mutex_);
    if (ok) {
        WakeTask();
    }
    return ok;
}

bool DeskbotAudioManager::PlaySdFile(const char* rel_path,
                                     uint8_t volume_pct,
                                     bool is_idle_scenario,
                                     uint8_t priority) {
    if (!initialized_.load(std::memory_order_acquire) || api_mutex_ == nullptr || !sd_audio_ready_) {
        return false;
    }
    if (codec_ != nullptr && codec_->HasRecentTts(kTtsPreemptWindowUs)) {
        return false;
    }
    if(voice_owner_.load()!=0 && priority<=24U)return false;
    bool started = false;
    if (xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(25)) == pdTRUE) {
        if(priority>24U)CancelSceneVoiceLocked();
        if (IsAudioAllowedLocked(is_idle_scenario)) {
            char resolved[112]{};
            if (sd_audio_.ResolveAssetPath(rel_path, resolved, sizeof(resolved))) {
                const auto cfg = engine_.GetConfig();
                uint32_t eff_vol = std::min<uint32_t>(volume_pct, 100U);
                if (is_idle_scenario) {
                    eff_vol = (eff_vol * cfg.idle_volume_pct) / 100U;
                }
                if (sd_audio_.StartFile(resolved, static_cast<uint8_t>(eff_vol), priority)) {
                    v2_sfx_owner_gen_.store(0U, std::memory_order_release);
                    engine_.StopAll();
                    sd_playing_.store(true, std::memory_order_release);
                    started = true;
                }
            }
        }
        xSemaphoreGive(api_mutex_);
    }
    if (started) {
        WakeTask();
    }
    return started;
}

bool DeskbotAudioManager::SubmitSceneVoice(const deskbot::VoiceCommand& command) {
    if (command.kind == deskbot::VoiceCommand::Kind::kSkip)
        return true;
    if (!initialized_.load() || !sd_audio_ready_)
        return false;
    taskENTER_CRITICAL(&voice_mux_);
    if (command.generation < voice_latest_generation_) {
        taskEXIT_CRITICAL(&voice_mux_);
        return false;
    }
    voice_latest_generation_ = command.generation;
    pending_voice_ = command;
    voice_pending_ = true;
    voice_submitted_us_ = esp_timer_get_time();
    voice_serial_.fetch_add(1);
    taskEXIT_CRITICAL(&voice_mux_);
    WakeTask();
    return true;
}

void DeskbotAudioManager::CancelSceneVoiceLocked() {
    taskENTER_CRITICAL(&voice_mux_);
    voice_pending_ = false;
    voice_serial_.fetch_add(1);
    taskEXIT_CRITICAL(&voice_mux_);
    if (voice_owner_.exchange(0)) {
        sd_audio_.Stop();
        sd_playing_.store(false);
        v2_sfx_owner_gen_.store(0U, std::memory_order_release);
    }
    sd_audio_.SetBgmDucking(latest_device_state_ == deskbot::DeviceUiState::kIdle &&
                                    !engine_.IsExternalMusicActive()
                                ? 1.0f
                                : 0.0f);
}

bool DeskbotAudioManager::ValidateSceneVoiceAsset(const deskbot::VoiceCue& cue, char* resolved,
                                                  size_t capacity) {
    if (!voice_sd_ || !voice_sd_->IsMounted())
        return false;
    char identity[100]{};
    size_t identity_bytes = 0;
    char expected[100]{};
    std::snprintf(expected, sizeof(expected), "%u %s", deskbot::kRigRegistryVersion,
                  deskbot::kRigRegistrySha256);
    if (!voice_sd_->ReadFile("config/rig-registry.txt", reinterpret_cast<uint8_t*>(identity),
                             sizeof(identity) - 1, identity_bytes))
        return false;
    while (identity_bytes &&
           (identity[identity_bytes - 1] == '\n' || identity[identity_bytes - 1] == '\r'))
        identity[--identity_bytes] = 0;
    if (std::strcmp(identity, expected) != 0 ||
        !sd_audio_.ResolveAssetPath(cue.asset, resolved, capacity))
        return false;
    char absolute[160]{};
    if (!DeskbotSdStorage::BuildSafePath(resolved, absolute, sizeof(absolute)))
        return false;
    if (xSemaphoreTake(voice_sd_->GetIoMutex(), pdMS_TO_TICKS(10)) != pdTRUE)
        return false;
    FILE* file = std::fopen(absolute, "rb");
    uint32_t crc = 0xFFFFFFFFU;
    size_t bytes = 0;
    bool ok = file != nullptr;
    if (file) {
        size_t count;
        while ((count = std::fread(voice_verify_buffer_, 1, sizeof(voice_verify_buffer_), file)) >
               0) {
            bytes += count;
            if (bytes > cue.bytes) {
                ok = false;
                break;
            }
            crc = deskbot::VoiceCrc32Update(crc, voice_verify_buffer_, count);
        }
        ok = ok && !std::ferror(file);
        std::fclose(file);
    }
    xSemaphoreGive(voice_sd_->GetIoMutex());
    return ok && bytes == cue.bytes && (crc ^ 0xFFFFFFFFU) == cue.crc32;
}

void DeskbotAudioManager::ServiceSceneVoiceLocked() {
    if (voice_owner_.load() &&
        (!sd_audio_.IsPlaying() || esp_timer_get_time() >= voice_deadline_us_)) {
        if (sd_audio_.IsPlaying()) {
            sd_audio_.Stop();
            sd_playing_.store(false);
            v2_sfx_owner_gen_.store(0U, std::memory_order_release);
        }
        voice_owner_ = 0;
        sd_audio_.SetBgmDucking(latest_device_state_ == deskbot::DeviceUiState::kIdle &&
                                        !engine_.IsExternalMusicActive()
                                    ? 1.0f
                                    : 0.0f);
    }
    deskbot::VoiceCommand command{};
    uint32_t serial = 0;
    int64_t submitted = 0;
    bool pending = false;
    taskENTER_CRITICAL(&voice_mux_);
    if (voice_pending_) {
        command = pending_voice_;
        submitted = voice_submitted_us_;
        serial = voice_serial_.load();
        voice_pending_ = false;
        pending = true;
    }
    taskEXIT_CRITICAL(&voice_mux_);
    if (!pending)
        return;
    if (command.kind == deskbot::VoiceCommand::Kind::kCancel) {
        if (voice_owner_.load() != 0 && voice_owner_.load() <= command.generation) {
            sd_audio_.Stop();
            sd_playing_.store(false);
            v2_sfx_owner_gen_.store(0U, std::memory_order_release);
            voice_owner_ = 0;
            sd_audio_.SetBgmDucking(latest_device_state_ == deskbot::DeviceUiState::kIdle ? 1.0f
                                                                                          : 0.0f);
        }
        return;
    }
    // A new start is a complete desired state. It may have coalesced a replace/cancel
    // in the mailbox, so retire our previous voice even if the new asset fails validation.
    if (voice_owner_.exchange(0) != 0) {
        sd_audio_.Stop();
        sd_playing_.store(false);
        v2_sfx_owner_gen_.store(0U, std::memory_order_release);
        sd_audio_.SetBgmDucking(latest_device_state_ == deskbot::DeviceUiState::kIdle ? 1.0f : 0.0f);
    }
    if (!command.cue || !IsAudioAllowedLocked(command.is_idle) ||
        latest_device_state_ != deskbot::DeviceUiState::kIdle ||
        (codec_ && codec_->HasRecentTts(kTtsPreemptWindowUs)))
        return;
    char path[112]{};
    const int64_t queue_age_us = esp_timer_get_time() - submitted;
    if (serial != voice_serial_.load() || queue_age_us > 120000LL ||
        (codec_ && codec_->HasRecentTts(kTtsPreemptWindowUs))) {
        ESP_LOGW(kTag, "Scene voice skipped before verify (%s): age=%lldms serial_ok=%d",
                 command.cue->asset, static_cast<long long>(queue_age_us / 1000LL),
                 serial == voice_serial_.load() ? 1 : 0);
        return;
    }
    const int64_t verify_start_us = esp_timer_get_time();
    if (!ValidateSceneVoiceAsset(*command.cue, path, sizeof(path))) {
        ESP_LOGW(kTag, "Scene voice skipped: invalid/crc asset %s (bytes=%lu)",
                 command.cue->asset, static_cast<unsigned long>(command.cue->bytes));
        return;
    }
    const int64_t verify_ms = (esp_timer_get_time() - verify_start_us) / 1000LL;
    const int64_t total_age_us = esp_timer_get_time() - submitted;
    if (serial != voice_serial_.load() || total_age_us > 1500000LL ||
        (codec_ && codec_->HasRecentTts(kTtsPreemptWindowUs))) {
        ESP_LOGW(kTag, "Scene voice skipped after verify (%s): verify=%lldms age=%lldms serial_ok=%d",
                 command.cue->asset, static_cast<long long>(verify_ms),
                 static_cast<long long>(total_age_us / 1000LL),
                 serial == voice_serial_.load() ? 1 : 0);
        return;
    }
    const auto cfg = engine_.GetConfig();
    uint8_t volume = command.cue->volume_pct;
    if (command.is_idle)
        volume = static_cast<uint8_t>(volume * cfg.idle_volume_pct / 100U);
    if (sd_audio_.StartFile(path, volume, 24U)) {
        v2_sfx_owner_gen_.store(0U, std::memory_order_release);
        engine_.StopAll();
        voice_owner_ = command.generation;
        sd_playing_ = true;
        explicit_playing_ = false;
        voice_deadline_us_ = esp_timer_get_time() + int64_t(command.cue->duration_ms + 80) * 1000;
        sd_audio_.SetBgmDucking(.25f);
        ESP_LOGI(kTag, "Scene voice start gen=%lu %s",
                 static_cast<unsigned long>(command.generation), command.cue->asset);
    }
}

bool DeskbotAudioManager::PlayScenarioAudio(deskbot::SoundCueId fallback_cue,
                                            const char* asset_path,
                                            uint8_t volume_pct,
                                            int8_t pitch_semitones,
                                            bool is_idle_scenario) {
    if (asset_path != nullptr && asset_path[0] != '\0') {
        const uint8_t prio = is_idle_scenario ? 14U : 22U;
        if (PlaySdFile(asset_path, volume_pct, is_idle_scenario, prio)) {
            return true;
        }
    }
    if (fallback_cue != deskbot::SoundCueId::kNone) {
        return PlayCue(fallback_cue, volume_pct, pitch_semitones, is_idle_scenario, is_idle_scenario ? 14U : 20U);
    }
    return false;
}

bool DeskbotAudioManager::PlayEmotion(deskbot::EmotionId emotion) {
    if(voice_owner_.load()!=0)return false;
    if (!initialized_.load(std::memory_order_acquire) || api_mutex_ == nullptr) {
        return false;
    }
    if (codec_ != nullptr && codec_->HasRecentTts(kTtsPreemptWindowUs)) {
        return false;
    }
    bool queued = false;
    if (xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(15)) == pdTRUE) {
        const auto cue = deskbot::SoundCueForEmotion(emotion);
        if (TryStartSdCueLocked(cue, 85U, false, 16U)) {
            queued = true;
        } else if (!sd_audio_.IsPlaying()) {
            queued = engine_.PlayEmotion(emotion);
        }
        xSemaphoreGive(api_mutex_);
    }
    if (queued) {
        WakeTask();
    }
    return queued;
}

bool DeskbotAudioManager::PlayWakeAck() {
    if (!initialized_.load(std::memory_order_acquire)) {
        return false;
    }
    wake_ack_us_.store(esp_timer_get_time(), std::memory_order_release);
    if (api_mutex_ == nullptr) {
        return false;
    }
    bool queued = false;
    if (xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(15)) == pdTRUE) {
        CancelSceneVoiceLocked();
        // Wakeup acknowledgement stays concise & warm right after wake-word fires
        if (engine_.GetDeviceState() != deskbot::DeviceUiState::kListening &&
            engine_.GetDeviceState() != deskbot::DeviceUiState::kSpeaking) {
            if (TryStartSdCueLocked(deskbot::SoundCueId::kWakeAck, 58U, false, 28U)) {
                queued = true;
            } else {
                sd_audio_.Stop();
                sd_playing_.store(false, std::memory_order_release);
                v2_sfx_owner_gen_.store(0U, std::memory_order_release);
                queued = engine_.PlayCue(deskbot::SoundCueId::kWakeAck, 58U, 0, false, 28U);
            }
        }
        xSemaphoreGive(api_mutex_);
    }
    if (queued) {
        WakeTask();
    }
    return queued;
}

void DeskbotAudioManager::SetBlinkSoundConfig(bool enabled, uint8_t vol_pct) {
    blink_sound_enabled_.store(enabled, std::memory_order_release);
    blink_vol_pct_.store(std::min<uint8_t>(vol_pct, 45U), std::memory_order_release);
}

void DeskbotAudioManager::SetSleepMode(bool sleeping) {
    sleeping_.store(sleeping, std::memory_order_release);
}

void DeskbotAudioManager::OnEyeBlink(deskbot::BlinkKind kind) {
    if (!initialized_.load(std::memory_order_acquire) ||
        !blink_sound_enabled_.load(std::memory_order_acquire) ||
        sleeping_.load(std::memory_order_acquire) ||
        api_mutex_ == nullptr) {
        return;
    }
    if (engine_.IsExternalMusicActive() || latest_device_state_ != deskbot::DeviceUiState::kIdle) {
        return;
    }
    if (codec_ != nullptr && codec_->HasRecentTts(kTtsPreemptWindowUs)) {
        return;
    }
    const int64_t now_us = esp_timer_get_time();
    if ((now_us - last_blink_sound_us_) < 2500000LL) {
        return;
    }

    bool queued = false;
    if (xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(5)) == pdTRUE) {
        // A voice start may be queued before the foreground stream has opened.
        taskENTER_CRITICAL(&voice_mux_);
        const bool voice_start_pending = voice_pending_ &&
            pending_voice_.kind == deskbot::VoiceCommand::Kind::kStart;
        taskEXIT_CRITICAL(&voice_mux_);
        if (voice_start_pending || voice_owner_.load(std::memory_order_acquire) != 0U) {
            xSemaphoreGive(api_mutex_);
            return;
        }
        const auto cfg = engine_.GetConfig();
        if (cfg.enabled != 0U && cfg.idle_sfx_enabled != 0U && cfg.volume_pct > 0U &&
            !sd_audio_.IsPlaying() && !engine_.IsPlaying()) {
            const auto cue = (kind == deskbot::BlinkKind::kWinkLeft || kind == deskbot::BlinkKind::kWinkRight)
                                 ? deskbot::SoundCueId::kEyeWink
                                 : deskbot::SoundCueId::kEyeBlink;
            const uint8_t vol = std::min<uint8_t>(blink_vol_pct_.load(std::memory_order_acquire), 35U);
            if (TryStartSdCueLocked(cue, vol, false, 8U, false)) {
                queued = true;
            } else {
                queued = engine_.PlayCue(cue, vol, 0, false, 8U, false);
            }
            if (queued) {
                last_blink_sound_us_ = now_us;
            }
        }
        xSemaphoreGive(api_mutex_);
    }
    if (queued) {
        WakeTask();
    }
}

bool DeskbotAudioManager::StartBgm(const char* rel_path,
                                   uint8_t volume_pct,
                                   bool loop,
                                   uint32_t sleep_timer_ms) {
    if (!initialized_.load(std::memory_order_acquire) || api_mutex_ == nullptr || !sd_audio_ready_) {
        return false;
    }
    stop_bgm_req_.store(false, std::memory_order_release);
    stop_all_req_.store(false, std::memory_order_release);
    bool ok = false;
    if (xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(150)) == pdTRUE) {
        char resolved[112]{};
        if (sd_audio_.ResolveAssetPath(rel_path, resolved, sizeof(resolved))) {
            ok = sd_audio_.StartBgm(resolved, volume_pct, loop, sleep_timer_ms);
            bgm_playing_.store(ok, std::memory_order_release);
            if (ok) {
                v2_bgm_owner_gen_.store(0U, std::memory_order_release);
            }
            if (ok && (latest_device_state_ == deskbot::DeviceUiState::kListening ||
                       latest_device_state_ == deskbot::DeviceUiState::kSpeaking)) {
                sd_audio_.SetBgmDucking(0.0f);
            }
        }
        xSemaphoreGive(api_mutex_);
    }
    if (ok) {
        WakeTask();
    }
    return ok;
}

void DeskbotAudioManager::StopBgm() {
    if (!initialized_.load(std::memory_order_acquire) || api_mutex_ == nullptr) {
        return;
    }
    stop_bgm_req_.store(true, std::memory_order_release);
    if (xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(150)) == pdTRUE) {
        sd_audio_.StopBgm();
        bgm_playing_.store(false, std::memory_order_release);
        v2_bgm_owner_gen_.store(0U, std::memory_order_release);
        stop_bgm_req_.store(false, std::memory_order_release);
        xSemaphoreGive(api_mutex_);
    }
    WakeTask();
}

void DeskbotAudioManager::PauseBgm() {
    if (!initialized_.load(std::memory_order_acquire) || api_mutex_ == nullptr) {
        return;
    }
    if (xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(20)) == pdTRUE) {
        sd_audio_.PauseBgm();
        xSemaphoreGive(api_mutex_);
    }
}

void DeskbotAudioManager::ResumeBgm() {
    if (!initialized_.load(std::memory_order_acquire) || api_mutex_ == nullptr) {
        return;
    }
    if (xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(20)) == pdTRUE) {
        sd_audio_.ResumeBgm();
        xSemaphoreGive(api_mutex_);
    }
    WakeTask();
}

void DeskbotAudioManager::SetBgmVolume(uint8_t volume_pct) {
    if (!initialized_.load(std::memory_order_acquire) || api_mutex_ == nullptr) {
        return;
    }
    if (xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(15)) == pdTRUE) {
        sd_audio_.SetBgmVolume(volume_pct);
        xSemaphoreGive(api_mutex_);
    }
}

bool DeskbotAudioManager::PlayV2Sfx(uint32_t generation,
                                    const char* rel_path,
                                    uint8_t volume_pct,
                                    uint8_t priority) {
    if (generation == 0U || rel_path == nullptr || rel_path[0] == '\0' ||
        !initialized_.load(std::memory_order_acquire) || api_mutex_ == nullptr || !sd_audio_ready_) {
        return false;
    }
    if (codec_ != nullptr && codec_->HasRecentTts(kTtsPreemptWindowUs)) {
        return false;
    }
    if (voice_owner_.load(std::memory_order_acquire) != 0U ||
        explicit_playing_.load(std::memory_order_acquire)) {
        return false;
    }
    bool started = false;
    if (xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(25)) == pdTRUE) {
        // Never interrupt active voice, synth alarms, wake ack, or explicit playback.
        if (latest_device_state_ == deskbot::DeviceUiState::kIdle &&
            voice_owner_.load(std::memory_order_acquire) == 0U &&
            !explicit_playing_.load(std::memory_order_acquire) &&
            !engine_.IsPlaying() &&
            IsAudioAllowedLocked(true)) {
            char resolved[112]{};
            if (sd_audio_.ResolveAssetPath(rel_path, resolved, sizeof(resolved))) {
                const auto cfg = engine_.GetConfig();
                const uint32_t eff_vol =
                    (static_cast<uint32_t>(std::min<uint8_t>(volume_pct, 100U)) * cfg.idle_volume_pct) / 100U;
                if (sd_audio_.StartFile(resolved, static_cast<uint8_t>(eff_vol), priority)) {
                    sd_playing_.store(true, std::memory_order_release);
                    v2_sfx_owner_gen_.store(generation, std::memory_order_release);
                    started = true;
                }
            }
        }
        xSemaphoreGive(api_mutex_);
    }
    if (started) {
        WakeTask();
    }
    return started;
}

bool DeskbotAudioManager::StopV2Sfx(uint32_t generation) {
    if (generation == 0U || !initialized_.load(std::memory_order_acquire) || api_mutex_ == nullptr) {
        return false;
    }
    if (v2_sfx_owner_gen_.load(std::memory_order_acquire) != generation) {
        return false;
    }
    bool stopped = false;
    if (xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(25)) == pdTRUE) {
        if (v2_sfx_owner_gen_.load(std::memory_order_acquire) == generation) {
            sd_audio_.Stop();
            sd_playing_.store(false, std::memory_order_release);
            v2_sfx_owner_gen_.store(0U, std::memory_order_release);
            stopped = true;
        }
        xSemaphoreGive(api_mutex_);
    }
    if (stopped) {
        WakeTask();
    }
    return stopped;
}

bool DeskbotAudioManager::StartV2Ambience(uint32_t generation,
                                          const char* rel_path,
                                          uint8_t volume_pct,
                                          bool loop,
                                          uint32_t sleep_timer_ms) {
    if (generation == 0U || rel_path == nullptr || rel_path[0] == '\0' ||
        !initialized_.load(std::memory_order_acquire) || api_mutex_ == nullptr || !sd_audio_ready_) {
        return false;
    }
    if (codec_ != nullptr && codec_->HasRecentTts(kTtsPreemptWindowUs)) {
        return false;
    }
    bool ok = false;
    if (xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(150)) == pdTRUE) {
        // Never steal Channel A from Jukebox, Alarm, or manual BGM.
        const bool non_v2_bgm = sd_audio_.IsBgmPlaying() &&
                                (v2_bgm_owner_gen_.load(std::memory_order_acquire) == 0U);
        if (latest_device_state_ == deskbot::DeviceUiState::kIdle &&
            !engine_.IsExternalMusicActive() &&
            !non_v2_bgm) {
            char resolved[112]{};
            if (sd_audio_.ResolveAssetPath(rel_path, resolved, sizeof(resolved))) {
                ok = sd_audio_.StartBgm(resolved, std::min<uint8_t>(volume_pct, 100U), loop, sleep_timer_ms);
                bgm_playing_.store(ok, std::memory_order_release);
                if (ok) {
                    v2_bgm_owner_gen_.store(generation, std::memory_order_release);
                }
            }
        }
        xSemaphoreGive(api_mutex_);
    }
    if (ok) {
        WakeTask();
    }
    return ok;
}

bool DeskbotAudioManager::SetV2AmbienceVolume(uint32_t generation, uint8_t volume_pct) {
    if (generation == 0U || !initialized_.load(std::memory_order_acquire) || api_mutex_ == nullptr) {
        return false;
    }
    if (v2_bgm_owner_gen_.load(std::memory_order_acquire) != generation) {
        return false;
    }
    bool applied = false;
    if (xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(15)) == pdTRUE) {
        if (v2_bgm_owner_gen_.load(std::memory_order_acquire) == generation) {
            if (sd_audio_.IsBgmPlaying()) {
                sd_audio_.SetBgmVolume(std::min<uint8_t>(volume_pct, 100U));
                applied = true;
            } else {
                v2_bgm_owner_gen_.store(0U, std::memory_order_release);
            }
        }
        xSemaphoreGive(api_mutex_);
    }
    return applied;
}

bool DeskbotAudioManager::StopV2Ambience(uint32_t generation) {
    if (generation == 0U || !initialized_.load(std::memory_order_acquire) || api_mutex_ == nullptr) {
        return false;
    }
    if (v2_bgm_owner_gen_.load(std::memory_order_acquire) != generation) {
        return false;
    }
    bool stopped = false;
    if (xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(150)) == pdTRUE) {
        if (v2_bgm_owner_gen_.load(std::memory_order_acquire) == generation) {
            sd_audio_.StopBgm();
            bgm_playing_.store(false, std::memory_order_release);
            v2_bgm_owner_gen_.store(0U, std::memory_order_release);
            stopped = true;
        }
        xSemaphoreGive(api_mutex_);
    }
    if (stopped) {
        WakeTask();
    }
    return stopped;
}

std::string DeskbotAudioManager::GetBgmStatusJson() const {
    if (!initialized_.load(std::memory_order_acquire) || api_mutex_ == nullptr) {
        return "{\"playing\":false}";
    }
    std::string out = "{\"playing\":false}";
    if (xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(20)) == pdTRUE) {
        char buf[224]{};
        std::snprintf(buf, sizeof(buf),
                      "{\"playing\":%s,\"paused\":%s,\"volume_pct\":%u,\"path\":\"%s\"}",
                      sd_audio_.IsBgmPlaying() ? "true" : "false",
                      sd_audio_.IsBgmPaused() ? "true" : "false",
                      static_cast<unsigned>(sd_audio_.GetBgmVolume()),
                      sd_audio_.GetBgmPath());
        out = buf;
        xSemaphoreGive(api_mutex_);
    }
    return out;
}

void DeskbotAudioManager::OnTouch(int32_t x, int32_t y, bool pressed, int32_t screen_size_px) {
    if (!initialized_.load(std::memory_order_acquire) || api_mutex_ == nullptr) {
        return;
    }
    if (codec_ != nullptr && codec_->HasRecentTts(kTtsPreemptWindowUs)) {
        return;
    }
    if (xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(8)) == pdTRUE) {
        if(pressed)CancelSceneVoiceLocked();
        engine_.OnTouch(x, y, pressed, screen_size_px);
        xSemaphoreGive(api_mutex_);
    }
    if (pressed) {
        WakeTask();
    }
}

void DeskbotAudioManager::SetDeviceState(deskbot::DeviceUiState state) {
    if (!initialized_.load(std::memory_order_acquire) || api_mutex_ == nullptr) {
        return;
    }
    if (xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(10)) == pdTRUE) {
        latest_device_state_ = state;
        if(state!=deskbot::DeviceUiState::kIdle)CancelSceneVoiceLocked();
        const bool keep_explicit =
            (state == deskbot::DeviceUiState::kListening && explicit_playing_.load(std::memory_order_acquire));
        if (!keep_explicit) {
            engine_.SetDeviceState(state);
            if (state == deskbot::DeviceUiState::kListening || state == deskbot::DeviceUiState::kSpeaking) {
                sd_audio_.Stop();
                sd_playing_.store(false, std::memory_order_release);
                v2_sfx_owner_gen_.store(0U, std::memory_order_release);
                sd_audio_.SetBgmDucking(0.0f);
                if (state == deskbot::DeviceUiState::kSpeaking) {
                    explicit_playing_.store(false, std::memory_order_release);
                }
            } else {
                sd_audio_.SetBgmDucking(1.0f);
            }
        }
        xSemaphoreGive(api_mutex_);
    }
    WakeTask();
}

void DeskbotAudioManager::SetExternalMusicActive(bool active) {
    if (!initialized_.load(std::memory_order_acquire) || api_mutex_ == nullptr) {
        return;
    }
    if (engine_.IsExternalMusicActive() == active) {
        return;
    }
    if (xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(10)) == pdTRUE) {
        if(active)CancelSceneVoiceLocked();
        engine_.SetExternalMusicActive(active);
        if (active) {
            pending_explicit_.kind = PendingExplicitAudio::Kind::kNone;
            explicit_playing_.store(false, std::memory_order_release);
            sd_audio_.Stop();
            sd_playing_.store(false, std::memory_order_release);
            v2_sfx_owner_gen_.store(0U, std::memory_order_release);
            sd_audio_.SetBgmDucking(0.0f);
        } else if (latest_device_state_ == deskbot::DeviceUiState::kIdle) {
            sd_audio_.SetBgmDucking(1.0f);
        }
        xSemaphoreGive(api_mutex_);
    } else {
        engine_.SetExternalMusicActive(active);
    }
    if (active) {
        WakeTask();
    }
}

void DeskbotAudioManager::StopAll() {
    if (!initialized_.load(std::memory_order_acquire) || api_mutex_ == nullptr) {
        return;
    }
    stop_all_req_.store(true, std::memory_order_release);
    if (xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(150)) == pdTRUE) {
        CancelSceneVoiceLocked();
        pending_explicit_.kind = PendingExplicitAudio::Kind::kNone;
        explicit_playing_.store(false, std::memory_order_release);
        sd_audio_.Stop();
        sd_audio_.StopBgm();
        sd_playing_.store(false, std::memory_order_release);
        bgm_playing_.store(false, std::memory_order_release);
        v2_sfx_owner_gen_.store(0U, std::memory_order_release);
        v2_bgm_owner_gen_.store(0U, std::memory_order_release);
        engine_.StopAll();
        stop_bgm_req_.store(false, std::memory_order_release);
        stop_all_req_.store(false, std::memory_order_release);
        xSemaphoreGive(api_mutex_);
    }
    WakeTask();
}

bool DeskbotAudioManager::SetSoundPack(const char* pack_name, bool persist_nvs) {
    if (!sd_audio_ready_) {
        return false;
    }
    bool ok = false;
    if (api_mutex_ != nullptr && xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(200)) == pdTRUE) {
        sd_audio_.Stop();
        sd_playing_.store(false, std::memory_order_release);
        v2_sfx_owner_gen_.store(0U, std::memory_order_release);
        ok = sd_audio_.SetSoundPack(pack_name);
        xSemaphoreGive(api_mutex_);
    } else {
        v2_sfx_owner_gen_.store(0U, std::memory_order_release);
        ok = sd_audio_.SetSoundPack(pack_name);
    }
    if (ok && persist_nvs) {
        SaveSoundPackToNvs(sd_audio_.GetSoundPackName());
    }
    return ok;
}

void DeskbotAudioManager::ApplyConfig(const deskbot::AudioConfigNvs& cfg, bool persist_nvs) {
    deskbot::AudioConfigNvs clean = cfg;
    deskbot::FinalizeAudioConfig(clean);
    if (!deskbot::ValidateAudioConfig(clean)) {
        clean = deskbot::MakeDefaultAudioConfig();
    }
    if (api_mutex_ != nullptr && xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(15)) == pdTRUE) {
        engine_.SetConfig(clean);
        xSemaphoreGive(api_mutex_);
    } else {
        engine_.SetConfig(clean);
    }
    if (persist_nvs) {
        SaveConfigToNvs(clean);
    }
    WakeTask();
}

deskbot::AudioConfigNvs DeskbotAudioManager::GetConfig() const {
    if (api_mutex_ != nullptr && xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(15)) == pdTRUE) {
        const auto cfg = engine_.GetConfig();
        xSemaphoreGive(api_mutex_);
        return cfg;
    }
    return engine_.GetConfig();
}

bool DeskbotAudioManager::IsWakeAckInGrace() const {
    const int64_t t_us = wake_ack_us_.load(std::memory_order_acquire);
    if (t_us <= 0) {
        return false;
    }
    if ((esp_timer_get_time() - t_us) >= kWakeAckGraceUs) {
        return false;
    }
    if (codec_ != nullptr && codec_->HasRecentTts(kTtsPreemptWindowUs)) {
        return false;
    }
    return IsPlaying();
}

void DeskbotAudioManager::TaskEntry(void* arg) {
    auto* self = static_cast<DeskbotAudioManager*>(arg);
    const bool psram_stack = (self != nullptr && self->sfx_stack_in_psram_);
    if (self != nullptr) {
        self->RunTaskLoop();
    }
    if (psram_stack) {
        vTaskDeleteWithCaps(nullptr);
    } else {
        vTaskDelete(nullptr);
    }
}

bool DeskbotAudioManager::TryDispatchPendingExplicitLocked() {
    if (pending_explicit_.kind == PendingExplicitAudio::Kind::kNone) {
        return false;
    }
    const int64_t now_us = esp_timer_get_time();
    if ((now_us - pending_explicit_.armed_at_us) > 30000000LL) {
        ESP_LOGW(kTag, "Deferred explicit audio expired after 30s");
        pending_explicit_.kind = PendingExplicitAudio::Kind::kNone;
        return false;
    }
    if (latest_device_state_ == deskbot::DeviceUiState::kSpeaking) {
        return false;
    }
    if (codec_ != nullptr && codec_->HasRecentTts(350000LL)) {
        return false;
    }
    if (!IsAudioAllowedLocked(false, true)) {
        pending_explicit_.kind = PendingExplicitAudio::Kind::kNone;
        return false;
    }

    const PendingExplicitAudio req = pending_explicit_;
    pending_explicit_.kind = PendingExplicitAudio::Kind::kNone;

    if (req.kind == PendingExplicitAudio::Kind::kSdFile) {
        ESP_LOGI(kTag, "Dispatching deferred explicit SD audio: %s (vol=%u%%)",
                 req.rel_path, static_cast<unsigned>(req.volume_pct));
        if (sd_audio_.StartFile(req.rel_path, req.volume_pct, 28U)) {
            v2_sfx_owner_gen_.store(0U, std::memory_order_release);
            engine_.StopAll();
            sd_playing_.store(true, std::memory_order_release);
            explicit_playing_.store(true, std::memory_order_release);
            return true;
        }
        ESP_LOGW(kTag, "Failed to start deferred SD audio: %s", req.rel_path);
        return false;
    }
    if (req.kind == PendingExplicitAudio::Kind::kCue) {
        ESP_LOGI(kTag, "Dispatching deferred explicit cue: %s (vol=%u%%)",
                 deskbot::SoundCueToName(req.cue), static_cast<unsigned>(req.volume_pct));
        if (TryStartSdCueLocked(req.cue, req.volume_pct, false, 28U, true)) {
            explicit_playing_.store(true, std::memory_order_release);
            return true;
        }
        sd_audio_.Stop();
        sd_playing_.store(false, std::memory_order_release);
        v2_sfx_owner_gen_.store(0U, std::memory_order_release);
        if (engine_.PlayCue(req.cue, req.volume_pct, req.pitch_semitones, false, 28U, true)) {
            explicit_playing_.store(true, std::memory_order_release);
            return true;
        }
        ESP_LOGW(kTag, "Failed to start deferred cue: %s", deskbot::SoundCueToName(req.cue));
    }
    return false;
}

void DeskbotAudioManager::RunTaskLoop() {
    // Allow boot power rail, display & codec initialization to settle before first greeting
    vTaskDelay(pdMS_TO_TICKS(1200));

    if (api_mutex_ != nullptr && xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(20)) == pdTRUE) {
        if (engine_.GetDeviceState() == deskbot::DeviceUiState::kIdle &&
            (codec_ == nullptr || !codec_->HasRecentTts(kTtsPreemptWindowUs))) {
            if (!TryStartSdCueLocked(deskbot::SoundCueId::kBootGreeting, 88U, false, 24U)) {
                engine_.PlayCue(deskbot::SoundCueId::kBootGreeting, 88U, 0, false, 24U);
            }
        }
        xSemaphoreGive(api_mutex_);
    }

    int64_t last_clock_us = esp_timer_get_time();
    int64_t last_idle_check_us = last_clock_us;
    float last_rms_sent = -1.0f;
    uint32_t loop_counter = 0U;
    bool woken_with_cue = true;
    bool logged_first_sd_hwm = false;

    auto push_rms = [&](float rms) {
        if (display_ == nullptr) {
            return;
        }
        display_->SetSceneVoiceActive(voice_owner_.load()!=0);
        if (std::abs(rms - last_rms_sent) > 0.008f || (rms == 0.0f && last_rms_sent != 0.0f)) {
            display_->SetAudioRms(rms);
            last_rms_sent = rms;
        }
    };

    while (true) {
        loop_counter++;
        if ((loop_counter % 64U) == 0U) {
            stack_hwm_.store(static_cast<uint32_t>(uxTaskGetStackHighWaterMark(nullptr)),
                             std::memory_order_release);
        }

        if (api_mutex_ != nullptr && xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(5)) == pdTRUE) {
            if (stop_all_req_.exchange(false, std::memory_order_acq_rel)) {
                CancelSceneVoiceLocked();
                pending_explicit_.kind = PendingExplicitAudio::Kind::kNone;
                explicit_playing_.store(false, std::memory_order_release);
                sd_audio_.Stop();
                sd_audio_.StopBgm();
                sd_playing_.store(false, std::memory_order_release);
                bgm_playing_.store(false, std::memory_order_release);
                engine_.StopAll();
                stop_bgm_req_.store(false, std::memory_order_release);
                sd_live_rms_ = 0.0f;
            } else if (stop_bgm_req_.exchange(false, std::memory_order_acq_rel)) {
                sd_audio_.StopBgm();
                bgm_playing_.store(false, std::memory_order_release);
                v2_bgm_owner_gen_.store(0U, std::memory_order_release);
            }
            ServiceSceneVoiceLocked();
            if (TryDispatchPendingExplicitLocked()) {
                woken_with_cue = true;
            }
            xSemaphoreGive(api_mutex_);
        }

        if (!IsPlaying() && !woken_with_cue) {
            if (codec_ != nullptr) {
                codec_->SetSfxActive(false);
            }

            // Sleep until notified or 40 ms housekeeping cadence (zero CPU spin when silent)
            const uint32_t notified = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(40));
            const int64_t now_us = esp_timer_get_time();
            const int64_t dt_us = now_us - last_clock_us;
            if (dt_us >= 1000LL) {
                const uint32_t dt_ms = static_cast<uint32_t>(std::min<int64_t>(dt_us / 1000LL, 250LL));
                engine_.AdvanceClockMs(dt_ms);
                last_clock_us = now_us;
            }

            const float tts_rms = (codec_ != nullptr) ? codec_->GetTtsRms() : 0.0f;
            push_rms(tts_rms);

            if (codec_ != nullptr && (now_us - last_idle_check_us) >= 250000LL) {
                codec_->ReleaseSfxOutputIfIdle();
                last_idle_check_us = now_us;
            }

            if (notified == 0U || (codec_ != nullptr && codec_->HasRecentTts(kTtsPreemptWindowUs))) {
                continue;
            }
            woken_with_cue = true;
            continue;
        }

        woken_with_cue = false;

        if (codec_ != nullptr && codec_->HasRecentTts(kTtsPreemptWindowUs)) {
            // Xiaozhi TTS or OGG popup takes speaker priority immediately without popping
            if (xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(10)) == pdTRUE) {
                sd_audio_.Stop();
                sd_playing_.store(false, std::memory_order_release);
                v2_sfx_owner_gen_.store(0U, std::memory_order_release);
                sd_audio_.SetBgmDucking(0.0f);
                explicit_playing_.store(false, std::memory_order_release);
                engine_.StopAll();
                xSemaphoreGive(api_mutex_);
            }
            engine_.RenderBlock(pcm_buf_, DeskbotAudioCodec::kSfxBlockFrames);
            sd_live_rms_ = 0.0f;
            codec_->SetSfxActive(false);
            push_rms(codec_->GetTtsRms());
            last_clock_us = esp_timer_get_time();
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }

        bool sd_produced = false;
        bool sd_active_now = false;
        bool bgm_active_now = false;
        if ((sd_playing_.load(std::memory_order_acquire) || bgm_playing_.load(std::memory_order_acquire)) &&
            xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(15)) == pdTRUE) {
            if (sd_audio_.IsAnyPlaying()) {
                const uint8_t master_vol = engine_.GetConfig().volume_pct;
                sd_produced = sd_audio_.RenderBlock(
                    pcm_buf_, DeskbotAudioCodec::kSfxBlockFrames, master_vol, sd_live_rms_);
                sd_active_now = sd_audio_.IsPlaying();
                bgm_active_now = sd_audio_.IsBgmPlaying();
                sd_playing_.store(sd_active_now, std::memory_order_release);
                bgm_playing_.store(bgm_active_now, std::memory_order_release);
                if (!sd_active_now) {
                    v2_sfx_owner_gen_.store(0U, std::memory_order_release);
                }
                if (!bgm_active_now) {
                    v2_bgm_owner_gen_.store(0U, std::memory_order_release);
                }
            } else {
                sd_playing_.store(false, std::memory_order_release);
                bgm_playing_.store(false, std::memory_order_release);
                v2_sfx_owner_gen_.store(0U, std::memory_order_release);
                v2_bgm_owner_gen_.store(0U, std::memory_order_release);
                sd_live_rms_ = 0.0f;
            }
            xSemaphoreGive(api_mutex_);
        }
        if (sd_produced && !logged_first_sd_hwm) {
            logged_first_sd_hwm = true;
            const uint32_t hwm = static_cast<uint32_t>(uxTaskGetStackHighWaterMark(nullptr));
            stack_hwm_.store(hwm, std::memory_order_release);
            ESP_LOGI(kTag, "First SD Opus/WAV block decoded (sfx_stack_hwm=%lu B)",
                     static_cast<unsigned long>(hwm));
        }

        bool still_active = sd_active_now || bgm_active_now;
        const bool synth_playing = engine_.IsPlaying();
        if (synth_playing || !sd_produced) {
            engine_.RenderBlock(synth_mix_buf_, DeskbotAudioCodec::kSfxBlockFrames);
            if (!sd_produced) {
                std::memcpy(pcm_buf_, synth_mix_buf_, sizeof(pcm_buf_));
                sd_live_rms_ = 0.0f;
            } else {
                for (size_t i = 0; i < DeskbotAudioCodec::kSfxBlockFrames; ++i) {
                    const int32_t mixed = static_cast<int32_t>(pcm_buf_[i]) +
                                          static_cast<int32_t>(synth_mix_buf_[i]);
                    pcm_buf_[i] = static_cast<int16_t>(std::clamp<int32_t>(mixed, -32768, 32767));
                }
            }
            still_active = still_active || engine_.IsPlaying();
        }
        last_clock_us = esp_timer_get_time();

        bool has_energy = sd_produced || synth_playing || engine_.IsPlaying();
        if (!has_energy) {
            for (size_t i = 0; i < DeskbotAudioCodec::kSfxBlockFrames; i += 8U) {
                if (pcm_buf_[i] != 0) {
                    has_energy = true;
                    break;
                }
            }
        }

        if (has_energy && codec_ != nullptr) {
            codec_->SetSfxActive(true);
            if (!codec_->WriteSfxBlock(pcm_buf_, DeskbotAudioCodec::kSfxBlockFrames)) {
                codec_->SetSfxActive(false);
                vTaskDelay(pdMS_TO_TICKS(20));
            }
        } else {
            if (codec_ != nullptr) {
                codec_->SetSfxActive(false);
            }
            // If BGM is paused or ducked to silence, yield 25 ms so Core 1 never busy-spins
            if (bgm_active_now) {
                vTaskDelay(pdMS_TO_TICKS(25));
            }
        }

        const float tts_rms = (codec_ != nullptr) ? codec_->GetTtsRms() : 0.0f;
        const float sfx_rms = std::max(engine_.GetLiveRms(), sd_live_rms_);
        const float combined_rms = std::max(sfx_rms, tts_rms);
        push_rms(combined_rms);

        if (!still_active && !has_energy) {
            if (explicit_playing_.exchange(false, std::memory_order_acq_rel) &&
                api_mutex_ != nullptr && xSemaphoreTake(api_mutex_, pdMS_TO_TICKS(10)) == pdTRUE) {
                engine_.SetDeviceState(latest_device_state_);
                xSemaphoreGive(api_mutex_);
            }
            if (codec_ != nullptr) {
                codec_->SetSfxActive(false);
            }
            woken_with_cue = false;
        }
    }
}

deskbot::AudioConfigNvs DeskbotAudioManager::LoadConfigFromNvs() {
    nvs_handle_t handle = 0;
    if (nvs_open(kNvsNs, NVS_READONLY, &handle) != ESP_OK) {
        return deskbot::MakeDefaultAudioConfig();
    }
    deskbot::AudioConfigNvs cfg{};
    size_t len = sizeof(cfg);
    const esp_err_t err = nvs_get_blob(handle, kNvsKey, &cfg, &len);
    nvs_close(handle);
    if (err != ESP_OK || len != sizeof(cfg) || !deskbot::ValidateAudioConfig(cfg)) {
        ESP_LOGW(kTag, "NVS audio config missing or corrupt; restoring defaults");
        return deskbot::MakeDefaultAudioConfig();
    }
    return cfg;
}

void DeskbotAudioManager::SaveConfigToNvs(const deskbot::AudioConfigNvs& cfg) {
    if (!deskbot::ValidateAudioConfig(cfg)) {
        return;
    }
    nvs_handle_t handle = 0;
    if (nvs_open(kNvsNs, NVS_READWRITE, &handle) != ESP_OK) {
        return;
    }
    if (nvs_set_blob(handle, kNvsKey, &cfg, sizeof(cfg)) == ESP_OK) {
        nvs_commit(handle);
    }
    nvs_close(handle);
}

bool DeskbotAudioManager::LoadSoundPackFromNvs(char* out_name, size_t out_sz) {
    if (out_name == nullptr || out_sz == 0U) {
        return false;
    }
    std::snprintf(out_name, out_sz, "%s", "synth");
    nvs_handle_t handle = 0;
    if (nvs_open(kNvsNs, NVS_READONLY, &handle) != ESP_OK) {
        return false;
    }
    size_t len = out_sz;
    const bool found = (nvs_get_str(handle, kNvsPackKey, out_name, &len) == ESP_OK && out_name[0] != '\0');
    if (!found) {
        std::snprintf(out_name, out_sz, "%s", "synth");
    }
    nvs_close(handle);
    return found;
}

void DeskbotAudioManager::SaveSoundPackToNvs(const char* name) {
    if (name == nullptr || name[0] == '\0') {
        return;
    }
    nvs_handle_t handle = 0;
    if (nvs_open(kNvsNs, NVS_READWRITE, &handle) != ESP_OK) {
        return;
    }
    if (nvs_set_str(handle, kNvsPackKey, name) == ESP_OK) {
        nvs_commit(handle);
    }
    nvs_close(handle);
}

} // namespace deskbot_fw
