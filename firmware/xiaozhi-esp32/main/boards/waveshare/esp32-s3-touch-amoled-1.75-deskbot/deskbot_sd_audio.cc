#include "deskbot_sd_audio.h"
#include "esp_opus_dec.h"

#include <dirent.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <sys/stat.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace deskbot_fw {

namespace {

constexpr const char* kTag = "DeskbotSdAudio";
constexpr size_t kMaxMixFrames = 1024U;

void* AllocPsramOrHeap(size_t bytes) {
    void* p = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (p == nullptr) {
        p = std::malloc(bytes);
    }
    if (p != nullptr) {
        std::memset(p, 0, bytes);
    }
    return p;
}

bool EndsWithCaseInsensitive(const char* str, const char* suffix) {
    if (str == nullptr || suffix == nullptr) {
        return false;
    }
    const size_t slen = std::strlen(str);
    const size_t suflen = std::strlen(suffix);
    if (slen < suflen) {
        return false;
    }
    const char* tail = str + (slen - suflen);
    for (size_t i = 0; i < suflen; ++i) {
        if (std::tolower(static_cast<unsigned char>(tail[i])) !=
            std::tolower(static_cast<unsigned char>(suffix[i]))) {
            return false;
        }
    }
    return true;
}

uint16_t ReadLe16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t ReadLe32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

// Parses "<cue_name>.ogg" or "<cue_name>_01.wav" into a SoundCueId.
deskbot::SoundCueId MatchCueFromFilename(const char* filename) {
    if (filename == nullptr || filename[0] == '.') {
        return deskbot::SoundCueId::kNone;
    }
    if (!EndsWithCaseInsensitive(filename, ".ogg") && !EndsWithCaseInsensitive(filename, ".wav")) {
        return deskbot::SoundCueId::kNone;
    }
    char stem[48]{};
    const size_t flen = std::strlen(filename);
    const size_t copy_len = std::min(sizeof(stem) - 1U, flen - 4U);
    std::memcpy(stem, filename, copy_len);
    stem[copy_len] = '\0';

    deskbot::SoundCueId exact = deskbot::SoundCueFromName(stem);
    if (exact != deskbot::SoundCueId::kNone) {
        return exact;
    }
    char* last_us = std::strrchr(stem, '_');
    if (last_us != nullptr && last_us[1] != '\0') {
        bool all_digits = true;
        for (const char* p = last_us + 1; *p != '\0'; ++p) {
            if (!std::isdigit(static_cast<unsigned char>(*p))) {
                all_digits = false;
                break;
            }
        }
        if (all_digits) {
            *last_us = '\0';
            return deskbot::SoundCueFromName(stem);
        }
    }
    return deskbot::SoundCueId::kNone;
}

} // namespace

DeskbotSdAudioStreamer::~DeskbotSdAudioStreamer() {
    DeinitChannel(sfx_ch_);
    DeinitChannel(bgm_ch_);
    if (mix_accum_ != nullptr) {
        std::free(mix_accum_);
        mix_accum_ = nullptr;
    }
    if (pack_entries_ != nullptr) {
        std::free(pack_entries_);
        pack_entries_ = nullptr;
    }
}

bool DeskbotSdAudioStreamer::InitChannel(StreamChannel& ch, bool open_opus_now) {
    if (ch.file_buf == nullptr) {
        ch.file_buf = static_cast<uint8_t*>(AllocPsramOrHeap(kFileReadChunkBytes));
    }
    if (ch.pcm_ring == nullptr) {
        ch.pcm_ring = static_cast<int16_t*>(AllocPsramOrHeap(sizeof(int16_t) * kPcmRingCapacity));
    }
    if (ch.opus_out_buf == nullptr) {
        ch.opus_out_buf = static_cast<int16_t*>(AllocPsramOrHeap(sizeof(int16_t) * kOpusOutMaxSamples));
    }
    if (!ch.demuxer) {
        ch.demuxer = std::make_unique<OggDemuxer>();
        if (ch.demuxer) {
            ch.demuxer->OnPacket([this, &ch](const uint8_t* data, int /*sr*/, int /*dur_ms*/, size_t len) {
                OnChannelOggPacket(ch, data, len);
            });
        }
    }

    if (ch.file_buf == nullptr || ch.pcm_ring == nullptr || ch.opus_out_buf == nullptr || !ch.demuxer) {
        DeinitChannel(ch);
        return false;
    }

    if (open_opus_now && !EnsureChannelOpusDecoder(ch)) {
        DeinitChannel(ch);
        return false;
    }
    return true;
}

bool DeskbotSdAudioStreamer::EnsureChannelOpusDecoder(StreamChannel& ch) {
    if (ch.opus_dec != nullptr) {
        return true;
    }
    esp_opus_dec_cfg_t dec_cfg = {
        .sample_rate = deskbot::kAudioSampleRateHz,
        .channel = ESP_AUDIO_MONO,
        .frame_duration = ESP_OPUS_DEC_FRAME_DURATION_INVALID,
        .self_delimited = false,
    };
    const esp_audio_err_t err = esp_opus_dec_open(&dec_cfg, sizeof(dec_cfg), &ch.opus_dec);
    if (err != ESP_AUDIO_ERR_OK || ch.opus_dec == nullptr) {
        ESP_LOGE(kTag, "Failed to open 24 kHz Opus decoder: %d", static_cast<int>(err));
        ch.opus_dec = nullptr;
        return false;
    }
    return true;
}

void DeskbotSdAudioStreamer::DeinitChannel(StreamChannel& ch) {
    StopChannel(ch);
    if (ch.opus_dec != nullptr) {
        esp_opus_dec_close(ch.opus_dec);
        ch.opus_dec = nullptr;
    }
    ch.demuxer.reset();
    if (ch.file_buf != nullptr) {
        std::free(ch.file_buf);
        ch.file_buf = nullptr;
    }
    if (ch.pcm_ring != nullptr) {
        std::free(ch.pcm_ring);
        ch.pcm_ring = nullptr;
    }
    if (ch.opus_out_buf != nullptr) {
        std::free(ch.opus_out_buf);
        ch.opus_out_buf = nullptr;
    }
}

bool DeskbotSdAudioStreamer::Init(DeskbotSdStorage* sd) {
    sd_ = sd;
    if (initialized_) {
        return true;
    }

    pack_entries_ = static_cast<PackCueEntry*>(AllocPsramOrHeap(sizeof(PackCueEntry) * kMaxPackEntries));
    mix_accum_ = static_cast<int32_t*>(AllocPsramOrHeap(sizeof(int32_t) * kMaxMixFrames));
    // Allocate SFX eagerly for instant blink/cue playback; lazy-allocate BGM on StartBgm()
    // and reclaim completely on StopBgm()/EOF so idle BGM consumes 0 B PSRAM.
    if (pack_entries_ == nullptr || mix_accum_ == nullptr ||
        !InitChannel(sfx_ch_, true)) {
        ESP_LOGE(kTag, "Failed to allocate PSRAM buffers for SD audio");
        return false;
    }

    std::memset(cue_played_mask_, 0, sizeof(cue_played_mask_));
    initialized_ = true;
    ESP_LOGI(kTag, "Dual-channel SD audio ready (SFX eager, BGM lazy Opus 24kHz/WAV, pack_cap=%u)",
             static_cast<unsigned>(kMaxPackEntries));
    return true;
}

uint32_t DeskbotSdAudioStreamer::NextRand() {
    rng_state_ = rng_state_ * 1664525U + 1013904223U;
    return rng_state_;
}

bool DeskbotSdAudioStreamer::SetSoundPack(const char* pack_name) {
    pack_entry_count_ = 0U;
    std::memset(cue_played_mask_, 0, sizeof(cue_played_mask_));

    if (pack_name == nullptr || pack_name[0] == '\0' || std::strcmp(pack_name, "synth") == 0) {
        std::snprintf(active_pack_, sizeof(active_pack_), "%s", "synth");
        return true;
    }
    if (!initialized_ || sd_ == nullptr || !sd_->IsMounted()) {
        std::snprintf(active_pack_, sizeof(active_pack_), "%s", pack_name);
        return false;
    }

    char rel_dir[64]{};
    char full_dir[160]{};
    std::snprintf(rel_dir, sizeof(rel_dir), "sounds/packs/%s", pack_name);
    if (!DeskbotSdStorage::BuildSafePath(rel_dir, full_dir, sizeof(full_dir))) {
        return false;
    }
    DIR* dir = opendir(full_dir);
    if (dir == nullptr) {
        ESP_LOGW(kTag, "Sound pack not found on SD: %s (keeping synth fallback)", rel_dir);
        std::snprintf(active_pack_, sizeof(active_pack_), "%s", "synth");
        return false;
    }

    std::snprintf(active_pack_, sizeof(active_pack_), "%s", pack_name);
    struct dirent* ent = nullptr;
    while ((ent = readdir(dir)) != nullptr && pack_entry_count_ < kMaxPackEntries) {
        if (ent->d_name[0] == '.') {
            continue;
        }
        const deskbot::SoundCueId cue = MatchCueFromFilename(ent->d_name);
        if (cue == deskbot::SoundCueId::kNone) {
            continue;
        }
        PackCueEntry& entry = pack_entries_[pack_entry_count_];
        const size_t rel_len = std::strlen(rel_dir);
        const size_t name_len = std::strlen(ent->d_name);
        if (rel_len + 1U + name_len >= sizeof(entry.rel_path)) {
            continue;
        }
        entry.cue = cue;
        std::memcpy(entry.rel_path, rel_dir, rel_len);
        entry.rel_path[rel_len] = '/';
        std::memcpy(entry.rel_path + rel_len + 1U, ent->d_name, name_len + 1U);
        pack_entry_count_++;
    }
    closedir(dir);

    ESP_LOGI(kTag, "Activated SD sound pack '%s' (%u cue files indexed)",
             active_pack_, static_cast<unsigned>(pack_entry_count_));
    return true;
}

std::string DeskbotSdAudioStreamer::ListAvailablePacksJson() const {
    std::string out = "[\"synth\"";
    if (sd_ == nullptr || !sd_->IsMounted()) {
        out += "]";
        return out;
    }
    char full_dir[160]{};
    if (!DeskbotSdStorage::BuildSafePath("sounds/packs", full_dir, sizeof(full_dir))) {
        out += "]";
        return out;
    }
    DIR* dir = opendir(full_dir);
    if (dir != nullptr) {
        struct dirent* ent = nullptr;
        while ((ent = readdir(dir)) != nullptr) {
            if (ent->d_name[0] == '.') {
                continue;
            }
            const std::string sub = std::string(full_dir) + "/" + ent->d_name;
            struct stat st{};
            if (stat(sub.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
                out += ",\"";
                out += ent->d_name;
                out += "\"";
            }
        }
        closedir(dir);
    }
    out += "]";
    return out;
}

bool DeskbotSdAudioStreamer::ResolveCuePath(deskbot::SoundCueId cue, char* out_rel_path, size_t out_sz) {
    if (!initialized_ || sd_ == nullptr || !sd_->IsMounted() ||
        pack_entry_count_ == 0U || cue == deskbot::SoundCueId::kNone ||
        out_rel_path == nullptr || out_sz == 0U) {
        return false;
    }

    int32_t matches[kMaxVariationsPerCue]{};
    size_t match_cnt = 0U;
    for (size_t i = 0; i < pack_entry_count_ && match_cnt < kMaxVariationsPerCue; ++i) {
        if (pack_entries_[i].cue == cue) {
            matches[match_cnt++] = static_cast<int32_t>(i);
        }
    }
    if (match_cnt == 0U) {
        return false;
    }

    const size_t cue_idx = static_cast<size_t>(cue);
    size_t pick = 0U;
    if (match_cnt > 1U) {
        // Non-repeating Shuffle-Bag bitmask over all cue variations
        const uint16_t full_mask = (match_cnt >= 16U) ? 0xFFFFU : static_cast<uint16_t>((1U << match_cnt) - 1U);
        uint16_t used = cue_played_mask_[cue_idx] & full_mask;
        if (used == full_mask) {
            used = 0U;
        }
        size_t avail[kMaxVariationsPerCue]{};
        size_t avail_cnt = 0U;
        for (size_t k = 0; k < match_cnt; ++k) {
            if ((used & (1U << k)) == 0U) {
                avail[avail_cnt++] = k;
            }
        }
        pick = (avail_cnt > 0U)
                   ? avail[static_cast<size_t>(NextRand() % static_cast<uint32_t>(avail_cnt))]
                   : static_cast<size_t>(NextRand() % static_cast<uint32_t>(match_cnt));
        cue_played_mask_[cue_idx] = static_cast<uint16_t>(used | (1U << pick));
    }

    std::snprintf(out_rel_path, out_sz, "%s", pack_entries_[matches[pick]].rel_path);
    return true;
}

bool DeskbotSdAudioStreamer::ResolveAssetPath(const char* asset_path, char* out_rel_path, size_t out_sz) const {
    if (!initialized_ || sd_ == nullptr || !sd_->IsMounted() ||
        asset_path == nullptr || asset_path[0] == '\0' || out_rel_path == nullptr || out_sz == 0U) {
        return false;
    }
    if (sd_->FileExists(asset_path)) {
        std::snprintf(out_rel_path, out_sz, "%s", asset_path);
        return true;
    }
    char candidate[128]{};
    std::snprintf(candidate, sizeof(candidate), "sounds/%s", asset_path);
    if (sd_->FileExists(candidate)) {
        std::snprintf(out_rel_path, out_sz, "%s", candidate);
        return true;
    }
    return false;
}

void DeskbotSdAudioStreamer::ScanAudioDirRecursive(const char* sd_rel_dir,
                                                   const char* play_prefix,
                                                   int depth,
                                                   std::string& out,
                                                   size_t& count,
                                                   size_t cap) const {
    if (depth > 1 || count >= cap) {
        return;
    }
    char full_dir[160]{};
    if (!DeskbotSdStorage::BuildSafePath(sd_rel_dir, full_dir, sizeof(full_dir))) {
        return;
    }
    DIR* dir = opendir(full_dir);
    if (dir == nullptr) {
        return;
    }
    struct dirent* ent = nullptr;
    while ((ent = readdir(dir)) != nullptr && count < cap) {
        if (ent->d_name[0] == '.') {
            continue;
        }
        const std::string next_sd = std::string(sd_rel_dir) + "/" + ent->d_name;
        const std::string next_play = std::string(play_prefix) + "/" + ent->d_name;
        const std::string full_file = std::string(full_dir) + "/" + ent->d_name;
        struct stat st{};
        if (stat(full_file.c_str(), &st) != 0) {
            continue;
        }
        if (S_ISDIR(st.st_mode)) {
            ScanAudioDirRecursive(next_sd.c_str(), next_play.c_str(), depth + 1, out, count, cap);
            continue;
        }
        if (!S_ISREG(st.st_mode)) {
            continue;
        }
        if (!EndsWithCaseInsensitive(ent->d_name, ".ogg") &&
            !EndsWithCaseInsensitive(ent->d_name, ".wav")) {
            continue;
        }
        if (count > 0U) {
            out += ",";
        }
        out += "\"";
        out += next_play;
        out += "\"";
        count++;
    }
    closedir(dir);
}

std::string DeskbotSdAudioStreamer::ListAudioFilesJson(const char* folder_filter, size_t max_items) const {
    std::string out = "[";
    if (!initialized_ || sd_ == nullptr || !sd_->IsMounted()) {
        out += "]";
        return out;
    }

    struct FolderSpec {
        const char* tag;
        const char* sd_rel_dir;
        const char* play_prefix;
    };
    static constexpr FolderSpec kFolders[] = {
        {"sfx", "sounds/sfx", "sfx"},
        {"voice", "sounds/voice", "voice"},
        {"music", "music", "music"},
        {"alarms", "sounds/alarms", "alarms"},
        {"relax", "sounds/relax", "relax"},
        {"notify", "sounds/notify", "notify"},
    };

    const bool all_folders = (folder_filter == nullptr || folder_filter[0] == '\0' ||
                              std::strcmp(folder_filter, "all") == 0);
    size_t count = 0U;
    const size_t cap = std::max<size_t>(1U, max_items);

    for (const auto& f : kFolders) {
        if (count >= cap) {
            break;
        }
        if (!all_folders && std::strcmp(folder_filter, f.tag) != 0) {
            continue;
        }
        ScanAudioDirRecursive(f.sd_rel_dir, f.play_prefix, 0, out, count, cap);
    }

    out += "]";
    return out;
}

bool DeskbotSdAudioStreamer::OpenOggStream(StreamChannel& ch, FILE* f) {
    uint8_t magic[4]{};
    if (f == nullptr || std::fread(magic, 1U, sizeof(magic), f) != sizeof(magic) ||
        std::memcmp(magic, "OggS", 4) != 0 || std::fseek(f, 0, SEEK_SET) != 0) {
        return false;
    }
    ch.ogg_input.Reset();
    ch.demuxer->Reset();
    if (ch.opus_dec != nullptr) {
        esp_opus_dec_reset(ch.opus_dec);
    }
    ch.format = StreamFormat::kOggOpus;
    return true;
}

bool DeskbotSdAudioStreamer::OpenWavStream(StreamChannel& ch, FILE* f) {
    uint8_t hdr[12]{};
    if (std::fread(hdr, 1U, sizeof(hdr), f) != sizeof(hdr)) {
        return false;
    }
    if (std::memcmp(hdr, "RIFF", 4) != 0 || std::memcmp(hdr + 8, "WAVE", 4) != 0) {
        return false;
    }

    ch.wav = WavInfo{};
    bool fmt_found = false;
    bool data_found = false;

    uint8_t chunk_hdr[8]{};
    while (std::fread(chunk_hdr, 1U, sizeof(chunk_hdr), f) == sizeof(chunk_hdr)) {
        const uint32_t chunk_sz = ReadLe32(chunk_hdr + 4);
        if (std::memcmp(chunk_hdr, "fmt ", 4) == 0 && chunk_sz >= 16U) {
            uint8_t fmt[16]{};
            if (std::fread(fmt, 1U, sizeof(fmt), f) != sizeof(fmt)) {
                return false;
            }
            const uint16_t audio_fmt = ReadLe16(fmt + 0);
            ch.wav.channels = ReadLe16(fmt + 2);
            ch.wav.sample_rate = ReadLe32(fmt + 4);
            ch.wav.bits_per_sample = ReadLe16(fmt + 14);
            if (chunk_sz > sizeof(fmt)) {
                std::fseek(f, static_cast<long>(chunk_sz - sizeof(fmt)), SEEK_CUR);
            }
            if (audio_fmt != 1U || ch.wav.bits_per_sample != 16U ||
                ch.wav.channels < 1U || ch.wav.channels > 2U ||
                ch.wav.sample_rate < 8000U || ch.wav.sample_rate > 48000U) {
                ESP_LOGW(kTag, "Unsupported WAV format (fmt=%u, ch=%u, sr=%lu, bits=%u)",
                         audio_fmt, ch.wav.channels, static_cast<unsigned long>(ch.wav.sample_rate), ch.wav.bits_per_sample);
                return false;
            }
            fmt_found = true;
        } else if (std::memcmp(chunk_hdr, "data", 4) == 0) {
            ch.wav.data_remaining = chunk_sz;
            data_found = true;
            break;
        } else {
            const long skip = static_cast<long>(chunk_sz + (chunk_sz & 1U));
            if (std::fseek(f, skip, SEEK_CUR) != 0) {
                return false;
            }
        }
    }

    if (!fmt_found || !data_found || ch.wav.data_remaining == 0U) {
        return false;
    }
    ch.format = StreamFormat::kWavPcm;
    return true;
}

bool DeskbotSdAudioStreamer::OpenChannelStream(StreamChannel& ch,
                                               const char* rel_path,
                                               uint8_t volume_pct,
                                               uint8_t priority,
                                               bool loop,
                                               uint32_t fade_in_samples) {
    if (!initialized_ || sd_ == nullptr || !sd_->IsMounted() || rel_path == nullptr) {
        return false;
    }
    if (IsChannelPlaying(ch) && priority < ch.priority) {
        return false;
    }

    char full_path[160]{};
    if (!DeskbotSdStorage::BuildSafePath(rel_path, full_path, sizeof(full_path))) {
        return false;
    }

    const bool is_ogg = EndsWithCaseInsensitive(full_path, ".ogg");
    const bool is_wav = EndsWithCaseInsensitive(full_path, ".wav");
    if (!is_ogg && !is_wav) {
        return false;
    }

    StopChannel(ch);

    FILE* f = std::fopen(full_path, "rb");
    if (f == nullptr) {
        ESP_LOGW(kTag, "Failed to open SD audio file: %s", full_path);
        return false;
    }

    const bool header_ok = is_ogg ? OpenOggStream(ch, f) : OpenWavStream(ch, f);
    if (!header_ok) {
        ESP_LOGW(kTag, "Invalid audio header in SD file: %s", full_path);
        std::fclose(f);
        ch.format = StreamFormat::kNone;
        return false;
    }

    ch.file = f;
    ch.eof_reached = false;
    ch.loop = loop;
    ch.paused = false;
    ch.ring_head = 0U;
    ch.ring_tail = 0U;
    ch.ring_count = 0U;
    ch.volume_pct = std::min<uint8_t>(volume_pct, 100U);
    ch.priority = priority;
    ch.fade_in_total = std::max<uint32_t>(120U, fade_in_samples);
    ch.fade_in_remaining = ch.fade_in_total;
    ch.duck_target = 1.0f;
    ch.duck_cur = 1.0f;
    ch.sleep_deadline_us = 0LL;
    std::snprintf(ch.active_rel_path, sizeof(ch.active_rel_path), "%s", rel_path);

    // Defer Ogg/Opus & WAV decoding to deskbot_sfx's 24 KB task loop so caller tasks
    // (main, LVGL, deskbot_motion, deskbot_cloud) never execute libopus on small stacks.
    sd_->ResetIoErrors();
    ESP_LOGI(kTag, "Streaming '%s' (fmt=%s, loop=%d, vol=%u%%, lazy_decode=1)",
             rel_path,
             is_ogg ? "ogg" : "wav",
             loop ? 1 : 0,
             static_cast<unsigned>(ch.volume_pct));
    return true;
}

bool DeskbotSdAudioStreamer::StartFile(const char* rel_path, uint8_t volume_pct, uint8_t priority) {
    return OpenChannelStream(sfx_ch_, rel_path, volume_pct, priority, false, 120U);
}

void DeskbotSdAudioStreamer::Stop() {
    StopChannel(sfx_ch_);
}

bool DeskbotSdAudioStreamer::IsPlaying() const {
    return IsChannelPlaying(sfx_ch_);
}

bool DeskbotSdAudioStreamer::StartBgm(const char* rel_path,
                                      uint8_t volume_pct,
                                      bool loop,
                                      uint32_t sleep_timer_ms) {
    // Open Opus decoder lazily on deskbot_sfx's 24 KiB PSRAM stack inside RefillChannel().
    if (bgm_ch_.file_buf == nullptr && !InitChannel(bgm_ch_, false)) {
        ESP_LOGE(kTag, "Failed to lazy-allocate BGM channel buffers");
        return false;
    }
    if (!OpenChannelStream(bgm_ch_, rel_path, volume_pct, 100U, loop, 4800U)) { // 200 ms gentle fade-in
        DeinitChannel(bgm_ch_);
        return false;
    }
    if (sleep_timer_ms > 0U) {
        bgm_ch_.sleep_deadline_us =
            esp_timer_get_time() + static_cast<int64_t>(sleep_timer_ms) * 1000LL;
    } else {
        bgm_ch_.sleep_deadline_us = 0LL;
    }
    return true;
}

void DeskbotSdAudioStreamer::StopBgm() {
    DeinitChannel(bgm_ch_);
}

void DeskbotSdAudioStreamer::PauseBgm() {
    if (IsChannelPlaying(bgm_ch_)) {
        bgm_ch_.paused = true;
    }
}

void DeskbotSdAudioStreamer::ResumeBgm() {
    if (IsChannelPlaying(bgm_ch_)) {
        bgm_ch_.paused = false;
        bgm_ch_.fade_in_total = 1200U;
        bgm_ch_.fade_in_remaining = 1200U;
    }
}

void DeskbotSdAudioStreamer::SetBgmVolume(uint8_t volume_pct) {
    bgm_ch_.volume_pct = std::min<uint8_t>(volume_pct, 100U);
}

void DeskbotSdAudioStreamer::SetBgmDucking(float target_scale) {
    bgm_ch_.duck_target = std::clamp(target_scale, 0.0f, 1.0f);
}

bool DeskbotSdAudioStreamer::IsBgmPlaying() const {
    return IsChannelPlaying(bgm_ch_);
}

void DeskbotSdAudioStreamer::CloseChannelFile(StreamChannel& ch) {
    if (ch.file != nullptr) {
        std::fclose(ch.file);
        ch.file = nullptr;
    }
    ch.eof_reached = true;
}

void DeskbotSdAudioStreamer::StopChannel(StreamChannel& ch) {
    CloseChannelFile(ch);
    ch.format = StreamFormat::kNone;
    ch.loop = false;
    ch.paused = false;
    ch.ring_head = 0U;
    ch.ring_tail = 0U;
    ch.ring_count = 0U;
    ch.priority = 0U;
    ch.sleep_deadline_us = 0LL;
    ch.active_rel_path[0] = '\0';
}

bool DeskbotSdAudioStreamer::IsChannelPlaying(const StreamChannel& ch) const {
    return (ch.file != nullptr) || (ch.ring_count > 0U);
}

void DeskbotSdAudioStreamer::PushPcmToChannel(StreamChannel& ch, const int16_t* samples, size_t count) {
    static_assert((kPcmRingCapacity & (kPcmRingCapacity - 1U)) == 0U, "kPcmRingCapacity must be power of 2");
    if (samples == nullptr || count == 0U) {
        return;
    }
    constexpr size_t kMask = kPcmRingCapacity - 1U;
    const size_t space = kPcmRingCapacity - ch.ring_count;
    const size_t to_copy = std::min(count, space);
    if (to_copy == 0U) {
        return;
    }
    const size_t first = std::min(to_copy, kPcmRingCapacity - ch.ring_tail);
    std::memcpy(ch.pcm_ring + ch.ring_tail, samples, first * sizeof(int16_t));
    const size_t second = to_copy - first;
    if (second > 0U) {
        std::memcpy(ch.pcm_ring, samples + first, second * sizeof(int16_t));
    }
    ch.ring_tail = (ch.ring_tail + to_copy) & kMask;
    ch.ring_count += to_copy;
}

void DeskbotSdAudioStreamer::OnChannelOggPacket(StreamChannel& ch, const uint8_t* data, size_t len) {
    if (ch.opus_dec == nullptr || data == nullptr || len == 0U) {
        return;
    }
    esp_audio_dec_in_raw_t raw = {
        .buffer = const_cast<uint8_t*>(data),
        .len = static_cast<uint32_t>(len),
        .consumed = 0U,
        .frame_recover = ESP_AUDIO_DEC_RECOVERY_NONE,
    };
    esp_audio_dec_out_frame_t out_frame = {
        .buffer = reinterpret_cast<uint8_t*>(ch.opus_out_buf),
        .len = static_cast<uint32_t>(kOpusOutMaxSamples * sizeof(int16_t)),
        .decoded_size = 0U,
    };
    esp_audio_dec_info_t dec_info = {};
    const esp_audio_err_t ret = esp_opus_dec_decode(ch.opus_dec, &raw, &out_frame, &dec_info);
    if (ret == ESP_AUDIO_ERR_OK && out_frame.decoded_size > 0U) {
        const size_t samples = out_frame.decoded_size / sizeof(int16_t);
        PushPcmToChannel(ch, ch.opus_out_buf, samples);
    } else if (ret != ESP_AUDIO_ERR_OK) {
        ESP_LOGW(kTag, "Opus decode failed (err=%d, in_len=%u)",
                 static_cast<int>(ret), static_cast<unsigned>(len));
    }
}

bool DeskbotSdAudioStreamer::RewindChannelForLoop(StreamChannel& ch) {
    if (ch.file == nullptr || !ch.loop) {
        return false;
    }
    if (std::fseek(ch.file, 0, SEEK_SET) != 0) {
        return false;
    }
    if (ch.format == StreamFormat::kOggOpus) {
        return OpenOggStream(ch, ch.file);
    }
    if (ch.format == StreamFormat::kWavPcm) {
        return OpenWavStream(ch, ch.file);
    }
    return false;
}

void DeskbotSdAudioStreamer::RefillChannel(StreamChannel& ch) {
    if (ch.file == nullptr || ch.eof_reached || ch.file_buf == nullptr || ch.pcm_ring == nullptr || !ch.demuxer) {
        return;
    }
    if (ch.format == StreamFormat::kOggOpus && !EnsureChannelOpusDecoder(ch)) {
        CloseChannelFile(ch);
        return;
    }
    // A mono 8 kHz WAV chunk can expand to three times as many output samples.
    constexpr size_t kMaxWavChunkSamples = (kFileReadChunkBytes / sizeof(int16_t)) * 3U;
    const size_t reserve = ch.format == StreamFormat::kOggOpus ? kOpusOutMaxSamples : kMaxWavChunkSamples;
    bool rewound_once = false;

    while (!ch.eof_reached && (kPcmRingCapacity - ch.ring_count) >= reserve) {
        if (ch.format == StreamFormat::kOggOpus) {
            const size_t packet_budget = (kPcmRingCapacity - ch.ring_count) / kOpusOutMaxSamples;
            const auto result = ch.ogg_input.Pump(ch.file, ch.file_buf, kFileReadChunkBytes,
                                                 *ch.demuxer, packet_budget);
            if (result == OggInput::Result::kMore) continue;
            if (result == OggInput::Result::kReadError && sd_ != nullptr) {
                sd_->ReportIoError();
            }
            if (result == OggInput::Result::kInvalidStream) {
                ESP_LOGW(kTag, "Invalid or incomplete Ogg stream: %s", ch.active_rel_path);
            }
            if (result == OggInput::Result::kEnd && ch.loop &&
                !rewound_once && RewindChannelForLoop(ch)) {
                rewound_once = true;
                continue;
            }
            CloseChannelFile(ch);
            break;
        } else if (ch.format == StreamFormat::kWavPcm) {
            const size_t frame_bytes = static_cast<size_t>(ch.wav.channels) * sizeof(int16_t);
            const size_t max_bytes = std::min<size_t>(kFileReadChunkBytes, ch.wav.data_remaining);
            const size_t aligned_bytes = (max_bytes / frame_bytes) * frame_bytes;
            if (aligned_bytes == 0U) {
                if (ch.loop && !rewound_once && RewindChannelForLoop(ch)) {
                    rewound_once = true;
                    continue;
                }
                CloseChannelFile(ch);
                break;
            }
            const size_t n = std::fread(ch.file_buf, 1U, aligned_bytes, ch.file);
            if (n == 0U) {
                if (std::ferror(ch.file) != 0 && sd_ != nullptr) {
                    sd_->ReportIoError();
                }
                CloseChannelFile(ch);
                break;
            }
            ch.wav.data_remaining -= static_cast<uint32_t>(n);
            const size_t in_frames = n / frame_bytes;

            if (ch.wav.sample_rate == deskbot::kAudioSampleRateHz && ch.wav.channels == 1U) {
                PushPcmToChannel(ch, reinterpret_cast<const int16_t*>(ch.file_buf), in_frames);
            } else {
                const uint32_t step_fp = static_cast<uint32_t>(
                    (static_cast<uint64_t>(ch.wav.sample_rate) << 16) / deskbot::kAudioSampleRateHz);
                const int16_t* pcm_in = reinterpret_cast<const int16_t*>(ch.file_buf);
                for (size_t i = 0; i < in_frames; ++i) {
                    int16_t cur = pcm_in[i * ch.wav.channels];
                    if (ch.wav.channels == 2U) {
                        const int32_t mix = static_cast<int32_t>(pcm_in[i * 2U]) +
                                            static_cast<int32_t>(pcm_in[i * 2U + 1U]);
                        cur = static_cast<int16_t>(mix >> 1);
                    }
                    if (!ch.wav.has_prev) {
                        ch.wav.prev_sample = cur;
                        ch.wav.has_prev = true;
                    }
                    while (ch.wav.src_pos_fp < (1U << 16)) {
                        const int32_t frac = static_cast<int32_t>(ch.wav.src_pos_fp);
                        const int32_t s = ch.wav.prev_sample +
                                          (((static_cast<int32_t>(cur) - ch.wav.prev_sample) * frac) >> 16);
                        const int16_t out_s = static_cast<int16_t>(std::clamp<int32_t>(s, -32768, 32767));
                        PushPcmToChannel(ch, &out_s, 1U);
                        ch.wav.src_pos_fp += step_fp;
                    }
                    ch.wav.src_pos_fp -= (1U << 16);
                    ch.wav.prev_sample = cur;
                }
            }
            if (ch.wav.data_remaining == 0U || std::feof(ch.file)) {
                if (ch.loop && !rewound_once && RewindChannelForLoop(ch)) {
                    rewound_once = true;
                    continue;
                }
                CloseChannelFile(ch);
                break;
            }
        } else {
            CloseChannelFile(ch);
            break;
        }
    }
}

bool DeskbotSdAudioStreamer::RenderChannelAccum(StreamChannel& ch,
                                                int32_t* accum_buf,
                                                size_t frames,
                                                uint8_t master_vol_pct) {
    if (!IsChannelPlaying(ch)) {
        return false;
    }

    if (ch.sleep_deadline_us > 0LL && esp_timer_get_time() >= ch.sleep_deadline_us) {
        ESP_LOGI(kTag, "BGM sleep timer expired — stopping '%s'", ch.active_rel_path);
        StopChannel(ch);
        return false;
    }

    const float eff_duck_target = ch.paused ? 0.0f : ch.duck_target;
    if (ch.paused && ch.duck_cur < 0.005f) {
        return false;
    }
    if (eff_duck_target <= 0.001f && ch.duck_cur < 0.005f) {
        return false;
    }

    if (ch.ring_count < frames && ch.file != nullptr && !ch.eof_reached) {
        RefillChannel(ch);
    }

    constexpr size_t kMask = kPcmRingCapacity - 1U;
    const size_t avail = std::min(frames, ch.ring_count);
    const float base_gain = (static_cast<float>(ch.volume_pct) * 0.01f) *
                            (static_cast<float>(std::min<uint8_t>(master_vol_pct, 100U)) * 0.01f);

    const bool steady_q15 = (ch.fade_in_remaining == 0U) &&
                            !(ch.eof_reached && !ch.loop && ch.ring_count < 120U) &&
                            (std::fabs(eff_duck_target - ch.duck_cur) < 1e-4f);
    if (steady_q15) {
        ch.duck_cur = eff_duck_target;
        const int32_t gain_q15 = static_cast<int32_t>(base_gain * ch.duck_cur * 32768.0f + 0.5f);
        size_t head = ch.ring_head;
        for (size_t i = 0; i < avail; ++i) {
            accum_buf[i] += (static_cast<int32_t>(ch.pcm_ring[head]) * gain_q15 + 16384) >> 15;
            head = (head + 1U) & kMask;
        }
        ch.ring_head = head;
        ch.ring_count -= avail;
    } else {
        for (size_t i = 0; i < avail; ++i) {
            ch.duck_cur += (eff_duck_target - ch.duck_cur) * 0.004f; // ~10 ms smooth duck/unduck
            float s = static_cast<float>(ch.pcm_ring[ch.ring_head]) * base_gain * ch.duck_cur;
            ch.ring_head = (ch.ring_head + 1U) & kMask;
            ch.ring_count--;

            if (ch.fade_in_remaining > 0U) {
                const float env = 1.0f - (static_cast<float>(ch.fade_in_remaining) /
                                          static_cast<float>(std::max<uint32_t>(1U, ch.fade_in_total)));
                s *= env;
                ch.fade_in_remaining--;
            }
            if (ch.eof_reached && !ch.loop && ch.ring_count < 120U) {
                const float env = static_cast<float>(ch.ring_count) / 120.0f;
                s *= env;
            }
            accum_buf[i] += static_cast<int32_t>(s >= 0.0f ? (s + 0.5f) : (s - 0.5f));
        }
    }

    if (ch.ring_count == 0U && ch.eof_reached) {
        StopChannel(ch);
        if (&ch == &bgm_ch_) {
            DeinitChannel(bgm_ch_);
        }
    }
    return avail > 0U;
}

bool DeskbotSdAudioStreamer::RenderBlock(int16_t* out_pcm, size_t frames, uint8_t master_vol_pct, float& out_rms) {
    out_rms = 0.0f;
    if (out_pcm == nullptr || frames == 0U || !initialized_ || mix_accum_ == nullptr) {
        return false;
    }
    const size_t nframes = std::min(frames, kMaxMixFrames);
    if (!IsAnyPlaying()) {
        std::memset(out_pcm, 0, frames * sizeof(int16_t));
        return false;
    }

    std::memset(mix_accum_, 0, nframes * sizeof(int32_t));
    const bool bgm_ok = RenderChannelAccum(bgm_ch_, mix_accum_, nframes, master_vol_pct);
    const bool sfx_ok = RenderChannelAccum(sfx_ch_, mix_accum_, nframes, master_vol_pct);
    if (!bgm_ok && !sfx_ok) {
        std::memset(out_pcm, 0, frames * sizeof(int16_t));
        return false;
    }

    uint64_t sum_sq = 0ULL;
    for (size_t i = 0; i < nframes; ++i) {
        const int32_t clamped = std::clamp<int32_t>(mix_accum_[i], -32768, 32767);
        out_pcm[i] = static_cast<int16_t>(clamped);
        sum_sq += static_cast<uint64_t>(static_cast<int64_t>(clamped) * clamped);
    }
    if (nframes < frames) {
        std::memset(out_pcm + nframes, 0, (frames - nframes) * sizeof(int16_t));
    }

    const float rms = std::sqrt(static_cast<float>(sum_sq) / (static_cast<float>(nframes) * (32768.0f * 32768.0f)));
    out_rms = std::min(1.0f, rms * 3.0f);
    return true;
}

} // namespace deskbot_fw
