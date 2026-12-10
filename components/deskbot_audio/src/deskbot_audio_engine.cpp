#include "deskbot_audio_engine.h"
#include "deskbot_sound_bank.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace deskbot {

namespace {

inline uint8_t ClampU8(uint8_t v, uint8_t lo, uint8_t hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline uint64_t ElapsedMs(uint64_t now, uint64_t prev) {
    return (now >= prev) ? (now - prev) : 0ULL;
}

} // namespace

void AudioEngine::Init(const AudioConfigNvs& cfg) {
    synth_.Reset();
    q_head_.store(0U, std::memory_order_relaxed);
    q_tail_.store(0U, std::memory_order_relaxed);
    stop_requested_.store(false, std::memory_order_relaxed);
    clock_ms_.store(10000ULL, std::memory_order_relaxed);
    last_emotion_ms_ = 0ULL;
    last_emotion_ = EmotionId::kNeutral;
    last_touch_ms_ = 0ULL;
    last_purr_ms_ = 0ULL;
    touch_was_pressed_ = false;
    sleep_sigh_played_ = false;
    variant_counter_ = 0U;
    current_priority_ = 0U;
    subblock_sample_accum_ = 0U;
    SetConfig(cfg);
}

void AudioEngine::SetConfig(const AudioConfigNvs& cfg) {
    AudioConfigNvs clean = ValidateAudioConfig(cfg) ? cfg : MakeDefaultAudioConfig();
    config_ = clean;
    enabled_.store(clean.enabled != 0U, std::memory_order_release);
    volume_pct_.store(ClampU8(clean.volume_pct, 0U, 100U), std::memory_order_release);
    idle_sfx_enabled_.store(clean.idle_sfx_enabled != 0U, std::memory_order_release);
    idle_volume_pct_.store(ClampU8(clean.idle_volume_pct, 0U, 100U), std::memory_order_release);
    quiet_in_sleep_.store(clean.quiet_in_sleep != 0U, std::memory_order_release);
    if (clean.enabled == 0U) {
        StopAll();
    }
}

AudioConfigNvs AudioEngine::GetConfig() const {
    AudioConfigNvs out = config_;
    out.enabled = enabled_.load(std::memory_order_acquire) ? 1U : 0U;
    out.volume_pct = volume_pct_.load(std::memory_order_acquire);
    out.idle_sfx_enabled = idle_sfx_enabled_.load(std::memory_order_acquire) ? 1U : 0U;
    out.idle_volume_pct = idle_volume_pct_.load(std::memory_order_acquire);
    out.quiet_in_sleep = quiet_in_sleep_.load(std::memory_order_acquire) ? 1U : 0U;
    FinalizeAudioConfig(out);
    return out;
}

void AudioEngine::SetEnabled(bool enabled) {
    enabled_.store(enabled, std::memory_order_release);
    config_.enabled = enabled ? 1U : 0U;
    if (!enabled) {
        StopAll();
    }
}

bool AudioEngine::IsEnabled() const {
    return enabled_.load(std::memory_order_acquire);
}

void AudioEngine::SetVolumePct(uint8_t volume_pct) {
    const uint8_t v = ClampU8(volume_pct, 0U, 100U);
    volume_pct_.store(v, std::memory_order_release);
    config_.volume_pct = v;
}

uint8_t AudioEngine::GetVolumePct() const {
    return volume_pct_.load(std::memory_order_acquire);
}

void AudioEngine::SetIdleSfxEnabled(bool enabled) {
    idle_sfx_enabled_.store(enabled, std::memory_order_release);
    config_.idle_sfx_enabled = enabled ? 1U : 0U;
}

bool AudioEngine::IsIdleSfxEnabled() const {
    return idle_sfx_enabled_.load(std::memory_order_acquire);
}

void AudioEngine::SetDeviceState(DeviceUiState state) {
    const DeviceUiState prev = device_state_.exchange(state, std::memory_order_acq_rel);
    if (prev == state) {
        return;
    }
    if (state == DeviceUiState::kListening || state == DeviceUiState::kSpeaking) {
        // Yield microphone & Xiaozhi TTS speaker immediately without audio clicks
        StopAll();
        sleep_sigh_played_ = false;
        return;
    }
    if (state == DeviceUiState::kSleepy) {
        if (!sleep_sigh_played_) {
            sleep_sigh_played_ = true;
            PlayCue(SoundCueId::kSleepSigh, 65U, 0, false, 18U);
        }
        return;
    }
    sleep_sigh_played_ = false;
    if (state == DeviceUiState::kError) {
        PlayCue(SoundCueId::kError, 90U, 0, false, 24U);
    }
}

DeviceUiState AudioEngine::GetDeviceState() const {
    return device_state_.load(std::memory_order_acquire);
}

void AudioEngine::SetExternalMusicActive(bool active) {
    const bool prev = external_music_active_.exchange(active, std::memory_order_acq_rel);
    if (!prev && active) {
        StopAll();
    }
}

bool AudioEngine::PushRequest(const CueRequest& req) {
    const uint32_t head = q_head_.load(std::memory_order_relaxed);
    const uint32_t tail = q_tail_.load(std::memory_order_acquire);
    const uint32_t next = (head + 1U) % static_cast<uint32_t>(kQueueCapacity);
    if (next == tail) {
        return false;
    }
    queue_[head] = req;
    q_head_.store(next, std::memory_order_release);
    return true;
}

bool AudioEngine::PopRequest(CueRequest& out) {
    const uint32_t tail = q_tail_.load(std::memory_order_relaxed);
    const uint32_t head = q_head_.load(std::memory_order_acquire);
    if (tail == head) {
        return false;
    }
    out = queue_[tail];
    const uint32_t next = (tail + 1U) % static_cast<uint32_t>(kQueueCapacity);
    q_tail_.store(next, std::memory_order_release);
    return true;
}

bool AudioEngine::PlayCue(SoundCueId cue,
                          uint8_t volume_pct,
                          int8_t pitch_semitones,
                          bool is_idle_scenario,
                          uint8_t priority,
                          bool bypass_state_gate) {
    if (cue == SoundCueId::kNone || static_cast<uint8_t>(cue) >= static_cast<uint8_t>(SoundCueId::kCount)) {
        return false;
    }
    if (!enabled_.load(std::memory_order_acquire)) {
        return false;
    }
    if (external_music_active_.load(std::memory_order_acquire)) {
        return false; // Mute all EMO SFX while external music is playing
    }

    const DeviceUiState st = device_state_.load(std::memory_order_acquire);
    if (!bypass_state_gate && (st == DeviceUiState::kListening || st == DeviceUiState::kSpeaking)) {
        return false;
    }
    if (is_idle_scenario) {
        if (!idle_sfx_enabled_.load(std::memory_order_acquire)) {
            return false;
        }
        if (st == DeviceUiState::kSleepy && quiet_in_sleep_.load(std::memory_order_acquire)) {
            return false;
        }
    } else if (!bypass_state_gate && st == DeviceUiState::kSleepy && quiet_in_sleep_.load(std::memory_order_acquire) &&
               cue != SoundCueId::kSleepSigh && cue != SoundCueId::kWakeAck) {
        return false;
    }

    CueRequest req{};
    req.cue = cue;
    req.volume_pct = ClampU8(volume_pct, 0U, 100U);
    req.pitch_semitones = static_cast<int8_t>(std::clamp<int>(pitch_semitones, -12, 12));
    req.is_idle_scenario = is_idle_scenario;
    req.priority = priority;
    return PushRequest(req);
}

bool AudioEngine::PlayEmotion(EmotionId emotion) {
    if (emotion == EmotionId::kNeutral) {
        last_emotion_ = emotion;
        return false; // Neutral resting face stays calm & silent
    }
    const uint64_t now = clock_ms_.load(std::memory_order_acquire);
    if (emotion == last_emotion_ && ElapsedMs(now, last_emotion_ms_) < 450ULL) {
        return false;
    }
    if (ElapsedMs(now, last_emotion_ms_) < 220ULL) {
        return false;
    }
    last_emotion_ = emotion;
    last_emotion_ms_ = now;
    return PlayCue(SoundCueForEmotion(emotion), 92U, 0, false, 18U);
}

void AudioEngine::OnTouch(int32_t x, int32_t y, bool pressed, int32_t screen_size_px) {
    const uint64_t now = clock_ms_.load(std::memory_order_acquire);
    if (!pressed) {
        touch_was_pressed_ = false;
        return;
    }

    const bool is_forehead = (y < (screen_size_px * 31) / 100);
    (void)x;

    if (!touch_was_pressed_) {
        touch_was_pressed_ = true;
        if (ElapsedMs(now, last_touch_ms_) >= 320ULL) {
            last_touch_ms_ = now;
            if (is_forehead) {
                last_purr_ms_ = now;
                PlayCue(SoundCueId::kPetStart, 88U, 0, false, 22U);
            } else {
                PlayCue(SoundCueId::kPokeReact, 90U, 0, false, 22U);
            }
        }
        return;
    }

    // Continuous forehead rubbing triggers affectionate EMO purr cadence
    if (is_forehead && ElapsedMs(now, last_purr_ms_) >= 750ULL) {
        last_purr_ms_ = now;
        PlayCue(SoundCueId::kPetPurr, 85U, 0, false, 20U);
    }
}

void AudioEngine::StopAll() {
    // Only signal the consumer thread (RenderBlock) so q_tail_ remains strictly single-consumer SPSC.
    stop_requested_.store(true, std::memory_order_release);
}

void AudioEngine::AdvanceClockMs(uint32_t dt_ms) {
    clock_ms_.fetch_add(dt_ms, std::memory_order_relaxed);
}

void AudioEngine::RenderBlock(int16_t* out_pcm, size_t frames) {
    if (out_pcm == nullptr || frames == 0U) {
        return;
    }

    // Advance monotonic millisecond counter deterministically from 24 kHz sample count
    subblock_sample_accum_ += static_cast<uint32_t>(frames);
    const uint32_t samples_per_ms = kAudioSampleRateHz / 1000U;
    if (subblock_sample_accum_ >= samples_per_ms) {
        const uint32_t dt_ms = subblock_sample_accum_ / samples_per_ms;
        subblock_sample_accum_ %= samples_per_ms;
        clock_ms_.fetch_add(dt_ms, std::memory_order_relaxed);
    }

    if (stop_requested_.exchange(false, std::memory_order_acq_rel)) {
        CueRequest discard{};
        while (PopRequest(discard)) {
        }
        synth_.RequestStop();
        current_priority_ = 0U;
    }

    const DeviceUiState st = device_state_.load(std::memory_order_acquire);
    if (!enabled_.load(std::memory_order_acquire) ||
        external_music_active_.load(std::memory_order_acquire) ||
        st == DeviceUiState::kListening ||
        st == DeviceUiState::kSpeaking) {
        CueRequest discard{};
        while (PopRequest(discard)) {
        }
        if (synth_.IsActive()) {
            synth_.RequestStop();
        }
        synth_.RenderBlock(out_pcm, frames);
        return;
    }

    CueRequest req{};
    bool has_req = false;
    while (PopRequest(req)) {
        has_req = true; // Keep latest dequeued cue if burst arrives inside 1 audio frame
    }

    if (has_req) {
        if (!synth_.IsActive() || req.priority >= current_priority_) {
            current_priority_ = req.priority;
            variant_counter_++;
            const PhraseDef phrase = SelectPhraseVariant(req.cue, variant_counter_);

            const float master = static_cast<float>(volume_pct_.load(std::memory_order_acquire)) * 0.01f;
            float cue_vol = static_cast<float>(req.volume_pct) * 0.01f;
            if (req.is_idle_scenario) {
                cue_vol *= static_cast<float>(idle_volume_pct_.load(std::memory_order_acquire)) * 0.01f;
            }
            const float gain = master * cue_vol;
            const float pitch_scale = (req.pitch_semitones == 0)
                                          ? 1.0f
                                          : std::pow(2.0f, static_cast<float>(req.pitch_semitones) / 12.0f);
            synth_.StartPhrase(phrase, gain, pitch_scale, 1.0f,
                               variant_counter_ * 2654435761U + static_cast<uint32_t>(req.cue), true);
        }
    }

    synth_.RenderBlock(out_pcm, frames);
    if (!synth_.IsActive()) {
        current_priority_ = 0U;
    }
}

} // namespace deskbot
