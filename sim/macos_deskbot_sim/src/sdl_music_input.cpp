#include "sdl_music_input.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace deskbot_sim {

namespace {
constexpr float kTwoPi = 6.28318530718f;
} // namespace

SdlMusicInput::~SdlMusicInput() {
    Shutdown();
}

void SdlMusicInput::Shutdown() {
    if (cap_dev_ != 0U) {
        SDL_PauseAudioDevice(cap_dev_, 1);
        SDL_CloseAudioDevice(cap_dev_);
        cap_dev_ = 0U;
    }
    source_ = MusicInputSource::kOff;
}

bool SdlMusicInput::SetSource(MusicInputSource src) {
    if (src == source_) {
        return true;
    }
    if (cap_dev_ != 0U && src != MusicInputSource::kMacMic) {
        SDL_PauseAudioDevice(cap_dev_, 1);
        SDL_CloseAudioDevice(cap_dev_);
        cap_dev_ = 0U;
    }

    if (src == MusicInputSource::kMacMic) {
        SDL_AudioSpec want{};
        SDL_AudioSpec have{};
        want.freq = 24000;
        want.format = AUDIO_S16SYS;
        want.channels = 1;
        want.samples = 512;
        want.callback = &SdlMusicInput::CaptureCallback;
        want.userdata = this;

        write_idx_.store(0U, std::memory_order_relaxed);
        read_idx_.store(0U, std::memory_order_relaxed);

        cap_dev_ = SDL_OpenAudioDevice(nullptr, 1, &want, &have, 0);
        if (cap_dev_ == 0U) {
            std::fprintf(stderr, "[SdlMusicInput] Failed to open Mac Mic: %s\n", SDL_GetError());
            source_ = MusicInputSource::kOff;
            return false;
        }
        SDL_PauseAudioDevice(cap_dev_, 0);
    }

    source_ = src;
    synth_time_s_ = 0.0;
    return true;
}

void SdlMusicInput::SetSynthPreset(float bpm, deskbot::MusicVibe vibe_hint) {
    synth_bpm_ = std::clamp(bpm, 60.0f, 175.0f);
    synth_vibe_ = vibe_hint;
}

void SDLCALL SdlMusicInput::CaptureCallback(void* userdata, Uint8* stream, int len) {
    auto* self = static_cast<SdlMusicInput*>(userdata);
    if (self == nullptr || stream == nullptr || len <= 0) {
        return;
    }
    const size_t n = static_cast<size_t>(len) / sizeof(int16_t);
    const auto* src = reinterpret_cast<const int16_t*>(stream);

    uint32_t w = self->write_idx_.load(std::memory_order_relaxed);
    const uint32_t r = self->read_idx_.load(std::memory_order_acquire);
    for (size_t i = 0; i < n; ++i) {
        const uint32_t next = (w + 1U) % static_cast<uint32_t>(kRingSize);
        if (next == r) {
            break; // Drop overflow instead of blocking CoreAudio capture
        }
        self->ring_[w] = src[i];
        w = next;
    }
    self->write_idx_.store(w, std::memory_order_release);
}

void SdlMusicInput::PumpToAnalyzer(deskbot::MusicAnalyzer& analyzer, uint32_t dt_ms) {
    if (source_ == MusicInputSource::kOff) {
        return;
    }

    if (source_ == MusicInputSource::kMacMic) {
        uint32_t r = read_idx_.load(std::memory_order_relaxed);
        const uint32_t w = write_idx_.load(std::memory_order_acquire);
        while (r != w) {
            size_t cnt = 0U;
            while (r != w && cnt < 1024U) {
                temp_buf_[cnt++] = ring_[r];
                r = (r + 1U) % static_cast<uint32_t>(kRingSize);
            }
            if (cnt > 0U) {
                analyzer.PushPcm(temp_buf_, cnt, 1U);
            }
        }
        read_idx_.store(r, std::memory_order_release);
        return;
    }

    // Synthetic Beat Generator (feeds real 24 kHz PCM into MusicAnalyzer DSP)
    const size_t n = std::min<size_t>(2048U, std::max<size_t>(1U, (dt_ms * 24000U) / 1000U));
    const double beat_period_s = 60.0 / static_cast<double>(synth_bpm_);
    const float bass_gain = (synth_vibe_ == deskbot::MusicVibe::kAcousticDream) ? 0.25f : 0.60f;
    const float grit_gain = (synth_vibe_ == deskbot::MusicVibe::kRockEnergy ||
                             synth_vibe_ == deskbot::MusicVibe::kDiscoFunk) ? 0.36f : 0.18f;

    for (size_t i = 0; i < n; ++i) {
        const double t = synth_time_s_;
        const double bf = t / beat_period_s;
        const float bph = static_cast<float>(bf - std::floor(bf));
        const float tb = bph * static_cast<float>(beat_period_s);
        const int bidx = static_cast<int>(std::floor(bf));

        const float kick_env = std::exp(-tb * 14.0f);
        const float kick_f = 48.0f + 87.0f * std::exp(-tb * 32.0f);
        const float kick = std::sin(kTwoPi * kick_f * tb) * kick_env * bass_gain;

        float snare = 0.0f;
        if ((bidx & 1) == 1) {
            synth_rng_ = synth_rng_ * 1664525U + 1013904223U;
            const float wn = (static_cast<float>(synth_rng_ & 0xFFFFU) / 32767.5f) - 1.0f;
            snare = (0.4f * std::sin(kTwoPi * 195.0f * tb) + 0.6f * wn) * std::exp(-tb * 18.0f) * grit_gain;
        }

        const float hat_t = static_cast<float>(std::fmod(t, beat_period_s * 0.5));
        synth_rng_ = synth_rng_ * 1664525U + 1013904223U;
        const float hat_wn = (static_cast<float>(synth_rng_ & 0xFFFFU) / 32767.5f) - 1.0f;
        const float hat = hat_wn * std::exp(-hat_t * 45.0f) * (grit_gain * 0.5f);

        const float root = ((bidx / 4) % 2 == 0) ? 110.0f : 130.81f;
        const float tf = static_cast<float>(t);
        const float chord = (0.35f * std::sin(kTwoPi * root * tf) +
                             0.25f * std::sin(kTwoPi * root * 2.0f * tf) +
                             0.20f * std::sin(kTwoPi * root * 2.5f * tf) +
                             0.15f * std::sin(kTwoPi * root * 3.0f * tf)) * 0.35f;

        const float s = std::clamp(kick + snare + hat + chord, -0.95f, 0.95f);
        temp_buf_[i] = static_cast<int16_t>(s * 32767.0f);
        synth_time_s_ += 1.0 / 24000.0;
    }

    analyzer.PushPcm(temp_buf_, n, 1U);
}

} // namespace deskbot_sim
