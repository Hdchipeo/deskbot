#pragma once

#include "deskbot_audio_manager.h"
#include "deskbot_sd_storage.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <string>

namespace deskbot_fw {

struct JukeboxTrack {
    char     path[80]{};
    char     title[40]{};
    char     genre[16]{};
    uint16_t bpm = 0U;
    float    duration_s = 0.0f;
};

struct JukeboxConfigNvs {
    uint32_t magic = 0x44424A42U; // "DBJB"
    uint16_t version = 1U;
    uint8_t  volume_pct = 72U;
    uint8_t  shuffle = 0U;
    uint8_t  repeat_one = 0U;
    uint8_t  reserved[3]{};
    char     genre_filter[16]{};
    uint32_t crc32 = 0U;
};

// PSRAM-backed SD Music Jukebox coordinating /sdcard/music/music_index.json,
// non-repeating shuffle playlists, sleep timer, NVS settings, and Channel A BGM playback.
class DeskbotMusicJukebox {
public:
    static constexpr size_t kMaxTracks = 128U;

    DeskbotMusicJukebox() = default;
    ~DeskbotMusicJukebox();

    DeskbotMusicJukebox(const DeskbotMusicJukebox&) = delete;
    DeskbotMusicJukebox& operator=(const DeskbotMusicJukebox&) = delete;

    bool Init(DeskbotSdStorage* sd, DeskbotAudioManager* audio_mgr);
    size_t Scan();
    size_t Count() const;

    bool Play(const char* query_or_path,
              const char* genre_filter,
              uint8_t volume_pct,
              bool shuffle,
              bool repeat_one,
              uint32_t sleep_min,
              char* out_scenario_family = nullptr,
              size_t fam_sz = 0U);
    bool Next(char* out_scenario_family = nullptr, size_t fam_sz = 0U);
    bool Prev(char* out_scenario_family = nullptr, size_t fam_sz = 0U);
    void Pause();
    void Resume();
    void Stop();
    void SetVolume(uint8_t volume_pct);

    // Call at ~1 Hz from MotionTask to auto-advance playlist when a non-looping track finishes.
    bool Tick(char* out_scenario_family = nullptr, size_t fam_sz = 0U);
    bool IsPlaying() const { return playing_atomic_.load(std::memory_order_acquire); }
    bool IsActive() const;
    bool GetCurrentTrackInfo(JukeboxTrack& out_track, bool& out_playing, bool& out_paused) const;

    std::string ListTracksJson(const char* genre_filter = "all", size_t max_items = 48U) const;
    std::string GetStatusJson() const;

    static void ScenarioFamilyForGenre(const char* genre, char* out_family, size_t out_sz);

private:
    size_t LoadFromIndexJsonLocked();
    void ScanDirectoryFallbackLocked(const char* rel_dir, int depth);
    bool StartTrackLocked(size_t idx, uint32_t sleep_min, char* out_scenario_family, size_t fam_sz);
    size_t PickStepIndexLocked(int delta) const;
    uint32_t NextRand();

    static JukeboxConfigNvs MakeDefaultConfig();
    static bool ValidateConfig(const JukeboxConfigNvs& cfg);
    static JukeboxConfigNvs LoadConfigFromNvs();
    static void SaveConfigToNvs(JukeboxConfigNvs cfg);

    DeskbotSdStorage*    sd_ = nullptr;
    DeskbotAudioManager* audio_mgr_ = nullptr;
    mutable SemaphoreHandle_t mutex_ = nullptr;
    JukeboxTrack*        tracks_ = nullptr;
    size_t               track_count_ = 0U;
    int32_t              current_idx_ = -1;
    uint32_t             sleep_min_ = 0U;
    bool                 active_ = false;
    bool                 paused_ = false;
    std::atomic<bool>    playing_atomic_{false};
    uint32_t             rng_state_ = 0x7A9C31E5U;
    JukeboxConfigNvs     cfg_{};
    bool                 initialized_ = false;
};

} // namespace deskbot_fw
