#pragma once

#include "deskbot_audio_engine.h"
#include "sd_voice_audio.h"

#include <SDL.h>
#include <cstdint>

namespace deskbot_sim {

// Streams real-time 24 kHz mono PCM from deskbot::AudioEngine directly to macOS CoreAudio via SDL2.
class SdlAudioBridge {
public:
    SdlAudioBridge() = default;
    ~SdlAudioBridge();

    SdlAudioBridge(const SdlAudioBridge&) = delete;
    SdlAudioBridge& operator=(const SdlAudioBridge&) = delete;

    bool Init(deskbot::AudioEngine* engine, SdVoiceAudio* voice = nullptr);
    void Shutdown();

    bool IsOpen() const { return dev_id_ != 0U; }

private:
    static void SDLCALL AudioCallback(void* userdata, Uint8* stream, int len);

    SdVoiceAudio* voice_ = nullptr;
    deskbot::AudioEngine* engine_ = nullptr;
    SDL_AudioDeviceID     dev_id_ = 0U;
};

} // namespace deskbot_sim
