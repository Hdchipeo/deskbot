#include "sdl_audio_bridge.h"

#include <cstdio>
#include <cstring>

namespace deskbot_sim {

SdlAudioBridge::~SdlAudioBridge() {
    Shutdown();
}

bool SdlAudioBridge::Init(deskbot::AudioEngine* engine, SdVoiceAudio* voice) {
    if (engine == nullptr) {
        return false;
    }
    Shutdown();
    engine_ = engine; voice_=voice;

    SDL_AudioSpec want{};
    SDL_AudioSpec have{};
    want.freq = static_cast<int>(deskbot::kAudioSampleRateHz);
    want.format = AUDIO_S16SYS;
    want.channels = 1;
    want.samples = 512;
    want.callback = AudioCallback;
    want.userdata = this;

    dev_id_ = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (dev_id_ == 0U) {
        std::fprintf(stderr, "Warning: SDL_OpenAudioDevice failed: %s\n", SDL_GetError());
        return false;
    }
    SDL_PauseAudioDevice(dev_id_, 0);
    return true;
}

void SdlAudioBridge::Shutdown() {
    if (dev_id_ != 0U) {
        SDL_PauseAudioDevice(dev_id_, 1);
        SDL_CloseAudioDevice(dev_id_);
        dev_id_ = 0U;
    }
    engine_ = nullptr;
}

void SDLCALL SdlAudioBridge::AudioCallback(void* userdata, Uint8* stream, int len) {
    if (stream == nullptr || len <= 0) {
        return;
    }
    auto* self = static_cast<SdlAudioBridge*>(userdata);
    const size_t frames = static_cast<size_t>(len) / sizeof(int16_t);
    if (self != nullptr && self->engine_ != nullptr && frames > 0U) {
        self->engine_->RenderBlock(reinterpret_cast<int16_t*>(stream), frames);
        if(self->voice_)self->voice_->Render(reinterpret_cast<int16_t*>(stream),frames,self->engine_->GetVolumePct(),self->engine_->GetConfig().idle_volume_pct);
    } else {
        std::memset(stream, 0, static_cast<size_t>(len));
    }
}

} // namespace deskbot_sim
