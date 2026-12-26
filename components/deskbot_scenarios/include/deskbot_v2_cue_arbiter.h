#pragma once

#include "deskbot_graphics_v2_types.h"

#include <algorithm>
#include <cstdint>

namespace deskbot {

struct V2CueArbiterStats {
    uint32_t stale_cues_ignored = 0U;
    uint32_t stale_cancels_ignored = 0U;
    uint32_t audio_cues_accepted = 0U;
    uint32_t audio_cues_blocked = 0U;
    uint32_t audio_cancels_applied = 0U;
    uint32_t audio_cancels_noop = 0U;
    uint32_t servo_cues_accepted = 0U;
    uint32_t servo_cues_blocked = 0U;
    uint32_t servo_cancels_applied = 0U;
    uint32_t servo_cancels_noop = 0U;
    uint32_t duck_applied = 0U;
    uint32_t duck_ignored = 0U;
};

// Hardware/test backend for owner- and generation-scoped V2 audio & servo cues.
// Implementations MUST enforce priority and ownership inside their own mutexes
// and NEVER stop Jukebox, Alarm, Legacy/Library50 audio, or TTS from V2 paths.
class IV2CueBackend {
public:
    virtual ~IV2CueBackend() = default;

    virtual bool IsVoiceOrTtsBusy() const = 0;
    virtual bool IsAlarmRinging() const = 0;
    virtual bool IsNonV2BgmActive() const = 0;

    virtual bool StartV2Ambience(uint32_t generation,
                                 const char* rel_path,
                                 uint8_t volume_pct,
                                 bool loop,
                                 uint32_t stop_ms) = 0;
    virtual bool SetV2AmbienceVolume(uint32_t generation, uint8_t volume_pct) = 0;
    virtual bool StopV2Ambience(uint32_t generation) = 0;

    virtual bool PlayV2Sfx(uint32_t generation,
                           V2AudioBus bus,
                           const char* rel_path,
                           uint8_t volume_pct,
                           uint8_t priority) = 0;
    virtual bool StopV2Sfx(uint32_t generation) = 0;

    virtual bool ApplyV2ServoCue(uint32_t generation, const V2ServoCue& cue) = 0;
    virtual bool ReleaseV2Servo(uint32_t generation, bool return_to_neutral) = 0;
};

// Portable, allocation-free owner/generation arbiter bridging GraphicsV2Director
// to platform audio/servo backends. Keeps SEPARATE watermarks for audio and servo
// because CancelActive() invokes OnAudioCancel(gen) and OnServoCancel(gen) with
// the same generation token.
class V2CueArbiter final : public IV2CueSink {
public:
    explicit V2CueArbiter(IV2CueBackend* backend = nullptr) : backend_(backend) {}

    void SetBackend(IV2CueBackend* backend) { backend_ = backend; }

    void Reset() {
        audio_high_gen_ = 0U;
        audio_cancelled_gen_ = 0U;
        servo_high_gen_ = 0U;
        servo_cancelled_gen_ = 0U;
        ambience_owner_gen_ = 0U;
        ambience_base_vol_pct_ = 0U;
        ambience_duck_scale_ = 1.0f;
        sfx_owner_gen_ = 0U;
        servo_owner_gen_ = 0U;
        stats_ = V2CueArbiterStats{};
    }

    void OnAudioCue(uint32_t generation, const V2AudioCue& cue) override {
        if (generation == 0U || generation < audio_high_gen_ || generation <= audio_cancelled_gen_) {
            stats_.stale_cues_ignored++;
            return;
        }
        if (generation > audio_high_gen_) {
            // Defensively retire any audio still owned by an earlier generation before advancing.
            if (backend_ != nullptr) {
                if (sfx_owner_gen_ != 0U && sfx_owner_gen_ < generation) {
                    (void)backend_->StopV2Sfx(sfx_owner_gen_);
                    sfx_owner_gen_ = 0U;
                }
                if (ambience_owner_gen_ != 0U && ambience_owner_gen_ < generation) {
                    (void)backend_->StopV2Ambience(ambience_owner_gen_);
                    ambience_owner_gen_ = 0U;
                    ambience_base_vol_pct_ = 0U;
                    ambience_duck_scale_ = 1.0f;
                }
            }
            if (audio_high_gen_ > audio_cancelled_gen_) {
                audio_cancelled_gen_ = audio_high_gen_;
            }
            audio_high_gen_ = generation;
        }

        if (backend_ == nullptr || cue.asset_path[0] == '\0') {
            stats_.audio_cues_blocked++;
            return;
        }
        if (backend_->IsVoiceOrTtsBusy() || backend_->IsAlarmRinging()) {
            stats_.audio_cues_blocked++;
            return;
        }

        if (cue.bus == V2AudioBus::kAmbience) {
            if (backend_->IsNonV2BgmActive()) {
                stats_.audio_cues_blocked++;
                return;
            }
            const uint8_t vol = std::min<uint8_t>(cue.volume_pct, 100U);
            if (backend_->StartV2Ambience(generation, cue.asset_path, vol, cue.loop, cue.stop_ms)) {
                ambience_owner_gen_ = generation;
                ambience_base_vol_pct_ = vol;
                ambience_duck_scale_ = 1.0f;
                stats_.audio_cues_accepted++;
            } else {
                stats_.audio_cues_blocked++;
            }
            return;
        }

        const uint8_t prio = (cue.bus == V2AudioBus::kFoley) ? 20U : 16U;
        const uint8_t vol = std::min<uint8_t>(cue.volume_pct, 100U);
        if (backend_->PlayV2Sfx(generation, cue.bus, cue.asset_path, vol, prio)) {
            sfx_owner_gen_ = generation;
            stats_.audio_cues_accepted++;
        } else {
            stats_.audio_cues_blocked++;
        }
    }

    void OnAudioDuck(uint32_t generation, float scale) override {
        if (generation == 0U || generation < audio_high_gen_ || generation <= audio_cancelled_gen_) {
            stats_.stale_cues_ignored++;
            return;
        }
        if (backend_ == nullptr || ambience_owner_gen_ != generation) {
            stats_.duck_ignored++;
            return;
        }
        const float s = std::clamp(scale, 0.0f, 1.0f);
        const uint8_t vol = static_cast<uint8_t>(
            std::min<int>(100, static_cast<int>(ambience_base_vol_pct_ * s + 0.5f)));
        if (backend_->SetV2AmbienceVolume(generation, vol)) {
            ambience_duck_scale_ = s;
            stats_.duck_applied++;
        } else {
            // Backend indicates V2 no longer owns Channel A (e.g. Jukebox/Alarm took over).
            ambience_owner_gen_ = 0U;
            ambience_base_vol_pct_ = 0U;
            ambience_duck_scale_ = 1.0f;
            stats_.duck_ignored++;
        }
    }

    void OnAudioCancel(uint32_t generation, bool /*voice_preempt*/) override {
        if (generation == 0U || generation < audio_high_gen_ || generation <= audio_cancelled_gen_) {
            stats_.stale_cancels_ignored++;
            return;
        }
        if (generation > audio_high_gen_) {
            audio_high_gen_ = generation;
        }
        audio_cancelled_gen_ = generation;

        bool stopped_any = false;
        if (backend_ != nullptr) {
            if (ambience_owner_gen_ == generation) {
                stopped_any = backend_->StopV2Ambience(generation) || stopped_any;
                ambience_owner_gen_ = 0U;
                ambience_base_vol_pct_ = 0U;
                ambience_duck_scale_ = 1.0f;
            }
            if (sfx_owner_gen_ == generation) {
                stopped_any = backend_->StopV2Sfx(generation) || stopped_any;
                sfx_owner_gen_ = 0U;
            }
        } else {
            if (ambience_owner_gen_ == generation) {
                ambience_owner_gen_ = 0U;
                ambience_base_vol_pct_ = 0U;
                ambience_duck_scale_ = 1.0f;
            }
            if (sfx_owner_gen_ == generation) {
                sfx_owner_gen_ = 0U;
            }
        }
        if (stopped_any) {
            stats_.audio_cancels_applied++;
        } else {
            stats_.audio_cancels_noop++;
        }
    }

    void OnServoCue(uint32_t generation, const V2ServoCue& cue) override {
        if (generation == 0U || generation < servo_high_gen_ || generation <= servo_cancelled_gen_) {
            stats_.stale_cues_ignored++;
            return;
        }
        if (generation > servo_high_gen_) {
            if (servo_owner_gen_ != 0U && servo_owner_gen_ < generation) {
                servo_owner_gen_ = 0U;
            }
            if (servo_high_gen_ > servo_cancelled_gen_) {
                servo_cancelled_gen_ = servo_high_gen_;
            }
            servo_high_gen_ = generation;
        }
        if (backend_ == nullptr || backend_->IsVoiceOrTtsBusy() || backend_->IsAlarmRinging()) {
            stats_.servo_cues_blocked++;
            return;
        }
        if (backend_->ApplyV2ServoCue(generation, cue)) {
            servo_owner_gen_ = generation;
            stats_.servo_cues_accepted++;
        } else {
            stats_.servo_cues_blocked++;
        }
    }

    void OnServoCancel(uint32_t generation, bool voice_preempt) override {
        if (generation == 0U || generation < servo_high_gen_ || generation <= servo_cancelled_gen_) {
            stats_.stale_cancels_ignored++;
            return;
        }
        if (generation > servo_high_gen_) {
            servo_high_gen_ = generation;
        }
        servo_cancelled_gen_ = generation;

        if (backend_ == nullptr || servo_owner_gen_ != generation) {
            stats_.servo_cancels_noop++;
            return;
        }
        servo_owner_gen_ = 0U;
        const bool return_to_neutral =
            !voice_preempt && !backend_->IsVoiceOrTtsBusy() && !backend_->IsAlarmRinging();
        if (backend_->ReleaseV2Servo(generation, return_to_neutral)) {
            stats_.servo_cancels_applied++;
        } else {
            stats_.servo_cancels_noop++;
        }
    }

    const V2CueArbiterStats& Stats() const { return stats_; }
    uint32_t AmbienceOwnerGen() const { return ambience_owner_gen_; }
    uint32_t SfxOwnerGen() const { return sfx_owner_gen_; }
    uint32_t ServoOwnerGen() const { return servo_owner_gen_; }
    uint8_t AmbienceBaseVolumePct() const { return ambience_base_vol_pct_; }
    float AmbienceDuckScale() const { return ambience_duck_scale_; }

private:
    IV2CueBackend* backend_ = nullptr;

    uint32_t audio_high_gen_ = 0U;
    uint32_t audio_cancelled_gen_ = 0U;
    uint32_t servo_high_gen_ = 0U;
    uint32_t servo_cancelled_gen_ = 0U;

    uint32_t ambience_owner_gen_ = 0U;
    uint8_t  ambience_base_vol_pct_ = 0U;
    float    ambience_duck_scale_ = 1.0f;
    uint32_t sfx_owner_gen_ = 0U;
    uint32_t servo_owner_gen_ = 0U;

    V2CueArbiterStats stats_{};
};

} // namespace deskbot
