#include "sd_voice_audio.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include "deskbot_rig_registry.h"
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswresample/swresample.h>
}

namespace deskbot_sim {
namespace {
bool Decode(const std::filesystem::path& path, const deskbot::VoiceCue& cue,
            std::vector<int16_t>& pcm) {
    std::ifstream file(path, std::ios::binary);
    uint8_t bytes[2048];
    uint32_t crc = 0xFFFFFFFFU;
    size_t size = 0;
    while (file.read(reinterpret_cast<char*>(bytes), sizeof(bytes)) || file.gcount()) {
        const size_t count = static_cast<size_t>(file.gcount());
        size += count;
        if (size > (cue.duration_ms > 5000 ? 512 : 128) * 1024)
            return false;
        crc = deskbot::VoiceCrc32Update(crc, bytes, count);
    }
    if (size != cue.bytes || (crc ^ 0xFFFFFFFFU) != cue.crc32)
        return false;
    AVFormatContext* format = nullptr;
    AVCodecContext* decoder = nullptr;
    SwrContext* resampler = nullptr;
    AVPacket* packet = av_packet_alloc();
    AVFrame* frame = av_frame_alloc();
    bool ok = false;
    do {
        if (!packet || !frame || avformat_open_input(&format, path.c_str(), nullptr, nullptr) < 0 ||
            avformat_find_stream_info(format, nullptr) < 0)
            break;
        const int stream = av_find_best_stream(format, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
        if (stream < 0)
            break;
        const auto* params = format->streams[stream]->codecpar;
        if (params->codec_id != AV_CODEC_ID_OPUS || params->ch_layout.nb_channels != 1)
            break;
        decoder = avcodec_alloc_context3(avcodec_find_decoder(params->codec_id));
        if (!decoder || avcodec_parameters_to_context(decoder, params) < 0 ||
            avcodec_open2(decoder, decoder->codec, nullptr) < 0)
            break;
        AVChannelLayout mono = AV_CHANNEL_LAYOUT_MONO;
        if (swr_alloc_set_opts2(&resampler, &mono, AV_SAMPLE_FMT_S16, 24000, &decoder->ch_layout,
                                decoder->sample_fmt, decoder->sample_rate, 0, nullptr) < 0 ||
            swr_init(resampler) < 0)
            break;
        const size_t max_samples = (std::min<uint32_t>(cue.duration_ms, 60000U) + 100U) * 24U;
        pcm.reserve(max_samples);
        bool failed = false;
        auto receive = [&]() {
            int status;
            while ((status = avcodec_receive_frame(decoder, frame)) >= 0) {
                int16_t output[6000];
                uint8_t* dst = reinterpret_cast<uint8_t*>(output);
                const int n = swr_convert(resampler, &dst, 6000,
                                          const_cast<const uint8_t**>(frame->extended_data),
                                          frame->nb_samples);
                if (n < 0 || pcm.size() + static_cast<size_t>(n) > max_samples) {
                    failed = true;
                    break;
                }
                pcm.insert(pcm.end(), output, output + n);
                av_frame_unref(frame);
            }
            if (status != AVERROR(EAGAIN) && status != AVERROR_EOF && status < 0)
                failed = true;
        };
        int read = 0;
        while ((read = av_read_frame(format, packet)) >= 0 && !failed) {
            if (packet->stream_index == stream) {
                if (avcodec_send_packet(decoder, packet) < 0)
                    failed = true;
                else
                    receive();
            }
            av_packet_unref(packet);
        }
        if (read != AVERROR_EOF)
            failed = true;
        if (!failed) {
            avcodec_send_packet(decoder, nullptr);
            receive();
        }
        if (!failed) {
            int16_t output[6000];
            uint8_t* dst = reinterpret_cast<uint8_t*>(output);
            const int n = swr_convert(resampler, &dst, 6000, nullptr, 0);
            if (n > 0 && pcm.size() + n <= max_samples)
                pcm.insert(pcm.end(), output, output + n);
            ok = !pcm.empty() && std::abs(static_cast<int64_t>(pcm.size()) -
                                          static_cast<int64_t>(cue.duration_ms) * 24) <= 48;
        }
    } while (false);
    swr_free(&resampler);
    avcodec_free_context(&decoder);
    avformat_close_input(&format);
    av_packet_free(&packet);
    av_frame_free(&frame);
    if (!ok)
        pcm.clear();
    return ok;
}
}  // namespace

bool SdVoiceAudio::Init(const std::filesystem::path& root) {
    av_log_set_level(AV_LOG_ERROR);
    loaded_ = pcm_bytes_ = 0;
    token_ = 0;
    const auto safe_root = std::filesystem::weakly_canonical(root);
    std::ifstream marker(safe_root / "config/rig-registry.txt");
    std::string identity;
    std::getline(marker, identity);
    if (identity !=
        std::to_string(deskbot::kRigRegistryVersion) + " " + deskbot::kRigRegistrySha256)
        return false;
    for (size_t i = 0; i < deskbot::kPreviewSceneCount; ++i) {
        const auto* plan = deskbot::RigRecipeAt(i).voice;
        if (!plan)
            continue;
        for (uint8_t k = 0; k < plan->count; ++k) {
            const auto* cue = &plan->cues[k];
            if (loaded_ >= 97 || std::strlen(cue->asset) > 31 || std::strstr(cue->asset, "..") ||
                cue->asset[0] == '/')
                return false;
            const auto path = std::filesystem::weakly_canonical(safe_root / "sounds" / cue->asset);
            const auto rel = path.lexically_relative(safe_root);
            if (rel.empty() || *rel.begin() == "..")
                return false;
            if(i>=deskbot::kLibrarySceneCount && !std::filesystem::is_regular_file(path))continue;
            auto& clip = clips_[loaded_];
            clip.cue = cue;
            if (!Decode(path, *cue, clip.pcm)) {
                std::fprintf(stderr, "[VOICE] invalid/missing asset %s\n", cue->asset);
                return false;
            }
            pcm_bytes_ += clip.pcm.size() * 2;
            ++loaded_;
        }
    }
    std::fprintf(stderr,
                 "[VOICE] decoded/CRC verified %zu Opus assets, %zu PCM bytes before playback\n",
                 loaded_, pcm_bytes_);
    return loaded_ >= 88;
}

bool SdVoiceAudio::Command(const deskbot::VoiceCommand& c) {
    if (c.generation < generation_.load())
        return false;
    if (c.kind == deskbot::VoiceCommand::Kind::kSkip)
        return true;
    generation_ = c.generation;
    if (c.kind == deskbot::VoiceCommand::Kind::kCancel) {
        auto value = token_.load();
        if (value && (value >> 32) <= c.generation)
            token_.compare_exchange_strong(value, 0);
        return true;
    }
    if (!allowed_ || (c.is_idle && !idle_enabled_))
        return false;
    for (size_t i = 0; i < loaded_; ++i)
        if (clips_[i].cue == c.cue) {
            token_ = (uint64_t{c.generation} << 32) | (i + 1) | (c.is_idle ? 256U : 0U);
            return true;
        }
    return false;
}

void SdVoiceAudio::SetAllowed(bool allowed) {
    allowed_ = allowed;
    if (!allowed) {
        token_ = 0;
        rms_ = 0;
    }
}

bool SdVoiceAudio::Render(int16_t* out, size_t frames, uint8_t volume, uint8_t idle_volume) {
    const auto current = token_.load();
    if (!current || !allowed_) {
        rms_ = 0;
        return false;
    }
    if (current != render_token_) {
        position_ = 0;
        render_token_ = current;
    }
    const auto& clip = clips_[(current & 255U) - 1];
    const auto& pcm = clip.pcm;
    uint32_t gain = uint32_t(volume) * clip.cue->volume_pct;
    if (current & 256U)
        gain = gain * idle_volume / 100;
    played_samples_.fetch_add(std::min(frames, pcm.size()-position_));
    double energy = 0;
    for (size_t i = 0; i < frames; ++i) {
        out[i] = position_ < pcm.size() ? static_cast<int16_t>(int32_t(pcm[position_++]) *
                                                               static_cast<int32_t>(gain) / 10000)
                                        : 0;
        energy += double(out[i]) * out[i];
    }
    rms_ = static_cast<float>(std::sqrt(energy / std::max<size_t>(1, frames)) / 32768.0);
    if (position_ >= pcm.size()) {
        auto expected = current;
        token_.compare_exchange_strong(expected, 0);
    }
    return true;
}
}  // namespace deskbot_sim
