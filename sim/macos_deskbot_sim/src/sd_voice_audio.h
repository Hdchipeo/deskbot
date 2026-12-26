#pragma once

#include <atomic>
#include <filesystem>
#include <vector>
#include "deskbot_voice_plan.h"

namespace deskbot_sim {
// Bounded, immutable PCM cache decoded once in Init, before SDL's callback starts.
// Commands and Render do no I/O, decoding, allocation or blocking locks.
class SdVoiceAudio {
public:
    bool Init(const std::filesystem::path& root);
    bool Command(const deskbot::VoiceCommand& command);
    bool Render(int16_t* out, size_t frames, uint8_t master_volume = 75, uint8_t idle_volume = 55);
    void SetAllowed(bool allowed);
    void SetIdleEnabled(bool enabled) {
        idle_enabled_ = enabled;
        if (!enabled && (token_.load() & 256U))
            token_ = 0;
    }
    float Rms() const { return rms_.load(); }
    bool IsPlaying() const { return token_.load() != 0; }
    size_t LoadedCount() const { return loaded_; }
    size_t PcmBytes() const { return pcm_bytes_; }
    uint64_t PlayedSamples() const { return played_samples_.load(); }
    static bool Bridge(const deskbot::VoiceCommand& command, void* user) {
        return static_cast<SdVoiceAudio*>(user)->Command(command);
    }

private:
    struct Clip {
        const deskbot::VoiceCue* cue = nullptr;
        std::vector<int16_t> pcm;
    };
    Clip clips_[97];
    size_t loaded_ = 0, pcm_bytes_ = 0, position_ = 0;
    uint64_t render_token_ = 0;
    std::atomic<uint64_t> token_{0};
    std::atomic<uint32_t> generation_{0};
    std::atomic<bool> allowed_{true};
    std::atomic<bool> idle_enabled_{true};
    std::atomic<float> rms_{0};
    std::atomic<uint64_t> played_samples_{0};
};
}  // namespace deskbot_sim
