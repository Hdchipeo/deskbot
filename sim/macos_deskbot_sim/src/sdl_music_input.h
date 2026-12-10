#pragma once

#include "deskbot_music_analyzer.h"
#include "deskbot_music_types.h"

#include <SDL.h>
#include <atomic>
#include <cstdint>

namespace deskbot_sim {

enum class MusicInputSource : uint8_t {
    kOff = 0,
    kMacMic,
    kSynthTrack
};

// Provides 24 kHz mono PCM from either macOS live microphone (SDL2 capture) or a realistic
// built-in synthesizer track directly into deskbot::MusicAnalyzer::PushPcm().
class SdlMusicInput {
public:
    SdlMusicInput() = default;
    ~SdlMusicInput();

    SdlMusicInput(const SdlMusicInput&) = delete;
    SdlMusicInput& operator=(const SdlMusicInput&) = delete;

    void Shutdown();

    bool SetSource(MusicInputSource src);
    MusicInputSource GetSource() const { return source_; }
    bool IsMicOpen() const { return cap_dev_ != 0U; }

    void SetSynthPreset(float bpm, deskbot::MusicVibe vibe_hint);
    float GetSynthBpm() const { return synth_bpm_; }

    // Feeds up to `dt_ms` worth of audio into `analyzer`.
    void PumpToAnalyzer(deskbot::MusicAnalyzer& analyzer, uint32_t dt_ms);

private:
    static void SDLCALL CaptureCallback(void* userdata, Uint8* stream, int len);

    static constexpr size_t kRingSize = 16384U;

    MusicInputSource source_ = MusicInputSource::kOff;
    SDL_AudioDeviceID cap_dev_ = 0U;

    int16_t ring_[kRingSize]{};
    std::atomic<uint32_t> write_idx_{0U};
    std::atomic<uint32_t> read_idx_{0U};

    float synth_bpm_ = 120.0f;
    deskbot::MusicVibe synth_vibe_ = deskbot::MusicVibe::kPopGroove;
    double synth_time_s_ = 0.0;
    uint32_t synth_rng_ = 0x51A7BEEFU;
    int16_t temp_buf_[2048]{};
};

} // namespace deskbot_sim
