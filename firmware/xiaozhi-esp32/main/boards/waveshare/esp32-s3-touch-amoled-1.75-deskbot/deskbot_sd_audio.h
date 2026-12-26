#pragma once

#include "deskbot_audio_types.h"
#include "deskbot_sd_storage.h"
#include "deskbot_ogg_input.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>

namespace deskbot_fw {

// Dual-channel microSD audio streamer (.ogg Opus 24 kHz mono + .wav PCM auto-resampled to 24 kHz mono):
// - Channel B (`sfx_ch_`): One-shot SoundPack cues (with non-repeating Shuffle-Bag variants), blink, notify, scenario SFX.
// - Channel A (`bgm_ch_`): Looping music / relax ambient / alarm track with smooth fade, sleep timer & ducking.
// All ring/decode buffers are allocated once in PSRAM during Init() (zero hot-path heap allocs).
class DeskbotSdAudioStreamer {
public:
    static constexpr size_t kFileReadChunkBytes  = 2048U;
    static constexpr size_t kPcmRingCapacity     = 8192U;  // ~341 ms @ 24 kHz mono (16 KB PSRAM)
    static constexpr size_t kOpusOutMaxSamples   = 2880U;  // 120 ms @ 24 kHz mono
    static constexpr size_t kMaxPackEntries      = 640U;
    static constexpr size_t kMaxVariationsPerCue = 16U;

    DeskbotSdAudioStreamer() = default;
    ~DeskbotSdAudioStreamer();

    DeskbotSdAudioStreamer(const DeskbotSdAudioStreamer&) = delete;
    DeskbotSdAudioStreamer& operator=(const DeskbotSdAudioStreamer&) = delete;

    bool Init(DeskbotSdStorage* sd);

    // Scans /sdcard/sounds/packs/<pack_name>/ once into PSRAM cue index.
    // Pass "synth" or "" to disable pack overrides and revert to DSP synthesis.
    bool SetSoundPack(const char* pack_name);
    const char* GetSoundPackName() const { return active_pack_; }
    size_t GetPackCueCount() const { return pack_entry_count_; }
    std::string ListAvailablePacksJson() const;

    // Resolves a SoundCueId to a relative SD path in the active SoundPack using Shuffle-Bag variation.
    bool ResolveCuePath(deskbot::SoundCueId cue, char* out_rel_path, size_t out_sz);

    // Resolves an arbitrary relative asset path ("sfx/jingle.ogg" -> checks path directly, then "sounds/<path>").
    bool ResolveAssetPath(const char* asset_path, char* out_rel_path, size_t out_sz) const;

    // Lists playable .ogg / .wav files under sfx, voice, music, alarms, relax, notify as a JSON array.
    std::string ListAudioFilesJson(const char* folder_filter = "all", size_t max_items = 64U) const;

    // Channel B (SFX / Voice Pack / One-shot)
    bool StartFile(const char* rel_path, uint8_t volume_pct = 90U, uint8_t priority = 20U);
    void Stop();
    bool IsPlaying() const;
    uint8_t CurrentPriority() const { return sfx_ch_.priority; }

    // Channel A (BGM / Music / Relax / Alarm with loop, ducking, pause/resume & sleep timer)
    bool StartBgm(const char* rel_path,
                  uint8_t volume_pct = 75U,
                  bool loop = true,
                  uint32_t sleep_timer_ms = 0U);
    void StopBgm();
    void PauseBgm();
    void ResumeBgm();
    void SetBgmVolume(uint8_t volume_pct);
    void SetBgmDucking(float target_scale);
    bool IsBgmPlaying() const;
    bool IsBgmPaused() const { return bgm_ch_.paused; }
    const char* GetBgmPath() const { return bgm_ch_.active_rel_path; }
    uint8_t GetBgmVolume() const { return bgm_ch_.volume_pct; }

    bool IsAnyPlaying() const { return IsPlaying() || IsBgmPlaying(); }

    // Renders and mixes Channel A + Channel B mono 24 kHz PCM scaled by `master_vol_pct` (0..100).
    // Returns true if non-silent stream samples were produced.
    bool RenderBlock(int16_t* out_pcm, size_t frames, uint8_t master_vol_pct, float& out_rms);

private:
    enum class StreamFormat : uint8_t {
        kNone = 0,
        kOggOpus,
        kWavPcm
    };

    struct PackCueEntry {
        deskbot::SoundCueId cue = deskbot::SoundCueId::kNone;
        char                rel_path[80]{};
    };

    struct WavInfo {
        uint32_t sample_rate = 24000U;
        uint16_t channels = 1U;
        uint16_t bits_per_sample = 16U;
        uint32_t data_remaining = 0U;
        uint32_t src_pos_fp = 0U; // 16.16 fixed-point resampler phase
        int16_t  prev_sample = 0;
        bool     has_prev = false;
    };

    struct StreamChannel {
        std::unique_ptr<OggDemuxer> demuxer{};
        void*        opus_dec = nullptr;
        uint8_t*     file_buf = nullptr;
        OggInput     ogg_input{};
        int16_t*     pcm_ring = nullptr;
        int16_t*     opus_out_buf = nullptr;

        size_t       ring_head = 0U;
        size_t       ring_tail = 0U;
        size_t       ring_count = 0U;

        FILE*        file = nullptr;
        StreamFormat format = StreamFormat::kNone;
        bool         eof_reached = false;
        bool         loop = false;
        bool         paused = false;
        WavInfo      wav{};

        uint8_t      volume_pct = 90U;
        uint8_t      priority = 0U;
        uint32_t     fade_in_remaining = 0U;
        uint32_t     fade_in_total = 120U; // 5 ms @ 24 kHz
        float        duck_target = 1.0f;
        float        duck_cur = 1.0f;
        int64_t      sleep_deadline_us = 0LL;
        char         active_rel_path[112]{};
    };

    bool InitChannel(StreamChannel& ch, bool open_opus_now);
    bool EnsureChannelOpusDecoder(StreamChannel& ch);
    void DeinitChannel(StreamChannel& ch);
    bool OpenChannelStream(StreamChannel& ch, const char* rel_path, uint8_t volume_pct,
                           uint8_t priority, bool loop, uint32_t fade_in_samples);
    void StopChannel(StreamChannel& ch);
    void CloseChannelFile(StreamChannel& ch);
    bool IsChannelPlaying(const StreamChannel& ch) const;
    bool OpenOggStream(StreamChannel& ch, FILE* f);
    bool OpenWavStream(StreamChannel& ch, FILE* f);
    bool RewindChannelForLoop(StreamChannel& ch);
    void RefillChannel(StreamChannel& ch);
    void PushPcmToChannel(StreamChannel& ch, const int16_t* samples, size_t count);
    void OnChannelOggPacket(StreamChannel& ch, const uint8_t* data, size_t len);
    bool RenderChannelAccum(StreamChannel& ch,
                            int32_t* accum_buf,
                            size_t frames,
                            uint8_t master_vol_pct);
    void ScanAudioDirRecursive(const char* sd_rel_dir,
                             const char* play_prefix,
                             int depth,
                             std::string& out,
                             size_t& count,
                             size_t cap) const;
    uint32_t NextRand();

    DeskbotSdStorage* sd_ = nullptr;
    bool initialized_ = false;

    StreamChannel sfx_ch_{};
    StreamChannel bgm_ch_{};
    int32_t*      mix_accum_ = nullptr; // PSRAM mix buffer (zero stack bloat)

    PackCueEntry* pack_entries_ = nullptr;
    char active_pack_[32] = "synth";
    size_t pack_entry_count_ = 0U;
    uint16_t cue_played_mask_[static_cast<size_t>(deskbot::SoundCueId::kCount)]{};
    uint32_t rng_state_ = 0x9E3779B9U;
};

} // namespace deskbot_fw
