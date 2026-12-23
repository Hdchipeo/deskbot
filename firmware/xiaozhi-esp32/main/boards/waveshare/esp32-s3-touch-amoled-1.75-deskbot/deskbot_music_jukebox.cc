#include "deskbot_music_jukebox.h"
#include "deskbot_scenario_types.h"

#include <cJSON.h>
#include <dirent.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <nvs.h>
#include <sys/stat.h>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace deskbot_fw {

namespace {

constexpr const char* kTag = "DeskbotJukebox";
constexpr const char* kNvsNs = "deskbot_jbox";
constexpr const char* kNvsKey = "jbox_v1";

bool ContainsCI(const char* haystack, const char* needle) {
    if (needle == nullptr || needle[0] == '\0') {
        return true;
    }
    if (haystack == nullptr || haystack[0] == '\0') {
        return false;
    }
    const size_t nlen = std::strlen(needle);
    for (const char* p = haystack; *p != '\0'; ++p) {
        size_t i = 0U;
        while (i < nlen && p[i] != '\0' &&
               std::tolower(static_cast<unsigned char>(p[i])) ==
                   std::tolower(static_cast<unsigned char>(needle[i]))) {
            ++i;
        }
        if (i == nlen) {
            return true;
        }
    }
    return false;
}

bool HasAudioExt(const char* name) {
    if (name == nullptr) {
        return false;
    }
    const size_t len = std::strlen(name);
    if (len < 5U) {
        return false;
    }
    const char* ext = name + len - 4U;
    return ((std::tolower(static_cast<unsigned char>(ext[0])) == '.' &&
             std::tolower(static_cast<unsigned char>(ext[1])) == 'o' &&
             std::tolower(static_cast<unsigned char>(ext[2])) == 'g' &&
             std::tolower(static_cast<unsigned char>(ext[3])) == 'g') ||
            (std::tolower(static_cast<unsigned char>(ext[0])) == '.' &&
             std::tolower(static_cast<unsigned char>(ext[1])) == 'w' &&
             std::tolower(static_cast<unsigned char>(ext[2])) == 'a' &&
             std::tolower(static_cast<unsigned char>(ext[3])) == 'v'));
}

} // namespace

DeskbotMusicJukebox::~DeskbotMusicJukebox() {
    if (tracks_ != nullptr) {
        std::free(tracks_);
        tracks_ = nullptr;
    }
    if (mutex_ != nullptr) {
        vSemaphoreDelete(mutex_);
        mutex_ = nullptr;
    }
}

JukeboxConfigNvs DeskbotMusicJukebox::MakeDefaultConfig() {
    JukeboxConfigNvs cfg{};
    cfg.magic = 0x44424A42U;
    cfg.version = 1U;
    cfg.volume_pct = 72U;
    cfg.shuffle = 0U;
    cfg.repeat_one = 0U;
    std::snprintf(cfg.genre_filter, sizeof(cfg.genre_filter), "%s", "all");
    cfg.crc32 = deskbot::ComputeScenarioCrc32(
        reinterpret_cast<const uint8_t*>(&cfg), offsetof(JukeboxConfigNvs, crc32));
    return cfg;
}

bool DeskbotMusicJukebox::ValidateConfig(const JukeboxConfigNvs& cfg) {
    if (cfg.magic != 0x44424A42U || cfg.version != 1U) {
        return false;
    }
    if (cfg.volume_pct < 10U || cfg.volume_pct > 100U || cfg.shuffle > 1U || cfg.repeat_one > 1U) {
        return false;
    }
    const uint32_t expected = deskbot::ComputeScenarioCrc32(
        reinterpret_cast<const uint8_t*>(&cfg), offsetof(JukeboxConfigNvs, crc32));
    return expected == cfg.crc32;
}

JukeboxConfigNvs DeskbotMusicJukebox::LoadConfigFromNvs() {
    nvs_handle_t handle = 0;
    if (nvs_open(kNvsNs, NVS_READONLY, &handle) != ESP_OK) {
        return MakeDefaultConfig();
    }
    JukeboxConfigNvs cfg{};
    size_t len = sizeof(cfg);
    const esp_err_t err = nvs_get_blob(handle, kNvsKey, &cfg, &len);
    nvs_close(handle);
    if (err != ESP_OK || len != sizeof(cfg) || !ValidateConfig(cfg)) {
        return MakeDefaultConfig();
    }
    return cfg;
}

void DeskbotMusicJukebox::SaveConfigToNvs(JukeboxConfigNvs cfg) {
    cfg.magic = 0x44424A42U;
    cfg.version = 1U;
    cfg.crc32 = deskbot::ComputeScenarioCrc32(
        reinterpret_cast<const uint8_t*>(&cfg), offsetof(JukeboxConfigNvs, crc32));
    nvs_handle_t handle = 0;
    if (nvs_open(kNvsNs, NVS_READWRITE, &handle) != ESP_OK) {
        return;
    }
    if (nvs_set_blob(handle, kNvsKey, &cfg, sizeof(cfg)) == ESP_OK) {
        nvs_commit(handle);
    }
    nvs_close(handle);
}

bool DeskbotMusicJukebox::Init(DeskbotSdStorage* sd, DeskbotAudioManager* audio_mgr) {
    sd_ = sd;
    audio_mgr_ = audio_mgr;
    if (initialized_) {
        return true;
    }
    mutex_ = xSemaphoreCreateMutex();
    tracks_ = static_cast<JukeboxTrack*>(
        heap_caps_malloc(sizeof(JukeboxTrack) * kMaxTracks, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (tracks_ == nullptr) {
        tracks_ = static_cast<JukeboxTrack*>(std::malloc(sizeof(JukeboxTrack) * kMaxTracks));
    }
    if (mutex_ == nullptr || tracks_ == nullptr) {
        ESP_LOGE(kTag, "Failed to allocate jukebox track catalog");
        return false;
    }
    std::memset(tracks_, 0, sizeof(JukeboxTrack) * kMaxTracks);
    cfg_ = LoadConfigFromNvs();
    initialized_ = true;
    if (sd_ != nullptr && sd_->IsMounted()) {
        Scan();
    }
    return true;
}

uint32_t DeskbotMusicJukebox::NextRand() {
    rng_state_ = rng_state_ * 1664525U + 1013904223U;
    return rng_state_;
}

size_t DeskbotMusicJukebox::LoadFromIndexJsonLocked() {
    if (sd_ == nullptr || !sd_->FileExists("music/music_index.json")) {
        return 0U;
    }
    constexpr size_t kMaxBytes = 65536U;
    uint8_t* buf = static_cast<uint8_t*>(
        heap_caps_malloc(kMaxBytes + 1U, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (buf == nullptr) {
        buf = static_cast<uint8_t*>(std::malloc(kMaxBytes + 1U));
    }
    if (buf == nullptr) {
        return 0U;
    }
    size_t read_len = 0U;
    size_t loaded = 0U;
    if (sd_->ReadFile("music/music_index.json", buf, kMaxBytes, read_len) && read_len > 0U) {
        buf[read_len] = '\0';
        cJSON* root = cJSON_Parse(reinterpret_cast<const char*>(buf));
        if (root != nullptr) {
            const cJSON* arr = cJSON_GetObjectItemCaseSensitive(root, "tracks");
            if (cJSON_IsArray(arr)) {
                const cJSON* item = nullptr;
                cJSON_ArrayForEach(item, arr) {
                    if (loaded >= kMaxTracks) {
                        break;
                    }
                    const cJSON* p_obj = cJSON_GetObjectItemCaseSensitive(item, "path");
                    if (!cJSON_IsString(p_obj) || p_obj->valuestring == nullptr) {
                        continue;
                    }
                    if (!sd_->FileExists(p_obj->valuestring)) {
                        continue;
                    }
                    JukeboxTrack& dst = tracks_[loaded];
                    std::memset(&dst, 0, sizeof(dst));
                    std::snprintf(dst.path, sizeof(dst.path), "%.79s", p_obj->valuestring);
                    const cJSON* t_obj = cJSON_GetObjectItemCaseSensitive(item, "title");
                    const cJSON* g_obj = cJSON_GetObjectItemCaseSensitive(item, "genre");
                    const cJSON* b_obj = cJSON_GetObjectItemCaseSensitive(item, "bpm");
                    const cJSON* d_obj = cJSON_GetObjectItemCaseSensitive(item, "duration_s");
                    std::snprintf(dst.title, sizeof(dst.title), "%.39s",
                                  (cJSON_IsString(t_obj) && t_obj->valuestring) ? t_obj->valuestring : p_obj->valuestring);
                    std::snprintf(dst.genre, sizeof(dst.genre), "%.15s",
                                  (cJSON_IsString(g_obj) && g_obj->valuestring) ? g_obj->valuestring : "general");
                    dst.bpm = cJSON_IsNumber(b_obj) ? static_cast<uint16_t>(std::max(0, b_obj->valueint)) : 0U;
                    dst.duration_s = cJSON_IsNumber(d_obj) ? static_cast<float>(d_obj->valuedouble) : 0.0f;
                    loaded++;
                }
            }
            cJSON_Delete(root);
        }
    }
    std::free(buf);
    return loaded;
}

void DeskbotMusicJukebox::ScanDirectoryFallbackLocked(const char* rel_dir, int depth) {
    if (depth > 2 || track_count_ >= kMaxTracks || sd_ == nullptr || !sd_->IsMounted()) {
        return;
    }
    char full_dir[160]{};
    if (!DeskbotSdStorage::BuildSafePath(rel_dir, full_dir, sizeof(full_dir))) {
        return;
    }
    DIR* dir = opendir(full_dir);
    if (dir == nullptr) {
        return;
    }
    struct dirent* ent = nullptr;
    while ((ent = readdir(dir)) != nullptr && track_count_ < kMaxTracks) {
        if (ent->d_name[0] == '.') {
            continue;
        }
        char rel_child[128]{};
        char full_child[200]{};
        const int rn = std::snprintf(rel_child, sizeof(rel_child), "%s/%.63s", rel_dir, ent->d_name);
        if (rn <= 0 || static_cast<size_t>(rn) >= sizeof(rel_child)) {
            continue;
        }
        if (!DeskbotSdStorage::BuildSafePath(rel_child, full_child, sizeof(full_child))) {
            continue;
        }
        struct stat st{};
        if (stat(full_child, &st) != 0) {
            continue;
        }
        if (S_ISDIR(st.st_mode)) {
            ScanDirectoryFallbackLocked(rel_child, depth + 1);
            continue;
        }
        if (!S_ISREG(st.st_mode) || !HasAudioExt(ent->d_name)) {
            continue;
        }
        JukeboxTrack& dst = tracks_[track_count_];
        std::memset(&dst, 0, sizeof(dst));
        std::snprintf(dst.path, sizeof(dst.path), "%.79s", rel_child);
        std::snprintf(dst.title, sizeof(dst.title), "%.39s", ent->d_name);
        const char* slash = std::strchr(rel_dir, '/');
        std::snprintf(dst.genre, sizeof(dst.genre), "%.15s", (slash != nullptr) ? (slash + 1) : "general");
        track_count_++;
    }
    closedir(dir);
}

size_t DeskbotMusicJukebox::Scan() {
    if (!initialized_ || sd_ == nullptr || !sd_->IsMounted()) {
        if (mutex_ != nullptr && xSemaphoreTake(mutex_, pdMS_TO_TICKS(100)) == pdTRUE) {
            track_count_ = 0U;
            current_idx_ = -1;
            active_ = false;
            xSemaphoreGive(mutex_);
        }
        return 0U;
    }
    if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(500)) != pdTRUE) {
        return track_count_;
    }
    track_count_ = LoadFromIndexJsonLocked();
    if (track_count_ == 0U) {
        ScanDirectoryFallbackLocked("music", 0);
    }
    if (current_idx_ >= static_cast<int32_t>(track_count_)) {
        current_idx_ = -1;
        active_ = false;
    }
    const size_t total = track_count_;
    xSemaphoreGive(mutex_);
    ESP_LOGI(kTag, "Indexed %u music tracks from microSD", static_cast<unsigned>(total));
    return total;
}

size_t DeskbotMusicJukebox::Count() const {
    if (!initialized_ || mutex_ == nullptr) {
        return 0U;
    }
    size_t c = 0U;
    if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(50)) == pdTRUE) {
        c = track_count_;
        xSemaphoreGive(mutex_);
    }
    return c;
}

void DeskbotMusicJukebox::ScenarioFamilyForGenre(const char* genre, char* out_family, size_t out_sz) {
    if (out_family == nullptr || out_sz == 0U) {
        return;
    }
    const char* fam = "mus_lofi_study";
    if (genre != nullptr) {
        if (ContainsCI(genre, "synthwave")) fam = "mus_synthwave";
        else if (ContainsCI(genre, "chiptune")) fam = "mus_edm_rave";
        else if (ContainsCI(genre, "acoustic")) fam = "mus_acoustic";
        else if (ContainsCI(genre, "ambient")) fam = "emo_zen_chill";
        else if (ContainsCI(genre, "holiday")) fam = "hol_tet_vn";
    }
    std::snprintf(out_family, out_sz, "%s", fam);
}

bool DeskbotMusicJukebox::StartTrackLocked(size_t idx,
                                           uint32_t sleep_min,
                                           char* out_scenario_family,
                                           size_t fam_sz) {
    if (audio_mgr_ == nullptr || idx >= track_count_) {
        return false;
    }
    const JukeboxTrack& tr = tracks_[idx];
    const uint32_t sleep_ms = sleep_min * 60000U;
    if (!audio_mgr_->StartBgm(tr.path, cfg_.volume_pct, cfg_.repeat_one != 0U, sleep_ms)) {
        return false;
    }
    current_idx_ = static_cast<int32_t>(idx);
    sleep_min_ = sleep_min;
    active_ = true;
    paused_ = false;
    playing_atomic_.store(true, std::memory_order_release);
    ScenarioFamilyForGenre(tr.genre, out_scenario_family, fam_sz);
    return true;
}

size_t DeskbotMusicJukebox::PickStepIndexLocked(int delta) const {
    if (track_count_ == 0U) {
        return 0U;
    }
    const bool all_genres = (cfg_.genre_filter[0] == '\0' || std::strcmp(cfg_.genre_filter, "all") == 0);
    size_t matches[kMaxTracks]{};
    size_t mcnt = 0U;
    for (size_t i = 0; i < track_count_; ++i) {
        if (all_genres || ContainsCI(tracks_[i].genre, cfg_.genre_filter)) {
            matches[mcnt++] = i;
        }
    }
    if (mcnt == 0U) {
        for (size_t i = 0; i < track_count_; ++i) {
            matches[mcnt++] = i;
        }
    }
    if (mcnt == 1U) {
        return matches[0];
    }
    if (cfg_.shuffle != 0U) {
        size_t pos = static_cast<size_t>(const_cast<DeskbotMusicJukebox*>(this)->NextRand()) % mcnt;
        if (static_cast<int32_t>(matches[pos]) == current_idx_) {
            pos = (pos + 1U) % mcnt;
        }
        return matches[pos];
    }
    size_t cur_pos = 0U;
    bool found = false;
    for (size_t i = 0; i < mcnt; ++i) {
        if (static_cast<int32_t>(matches[i]) == current_idx_) {
            cur_pos = i;
            found = true;
            break;
        }
    }
    if (!found) {
        return matches[0];
    }
    if (delta >= 0) {
        return matches[(cur_pos + 1U) % mcnt];
    }
    return matches[(cur_pos + mcnt - 1U) % mcnt];
}

bool DeskbotMusicJukebox::Play(const char* query_or_path,
                               const char* genre_filter,
                               uint8_t volume_pct,
                               bool shuffle,
                               bool repeat_one,
                               uint32_t sleep_min,
                               char* out_scenario_family,
                               size_t fam_sz) {
    if (!initialized_ || mutex_ == nullptr) {
        return false;
    }
    if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(200)) != pdTRUE) {
        return false;
    }
    if (track_count_ == 0U) {
        xSemaphoreGive(mutex_);
        return false;
    }

    if (volume_pct >= 10U && volume_pct <= 100U) {
        cfg_.volume_pct = volume_pct;
    }
    cfg_.shuffle = shuffle ? 1U : 0U;
    cfg_.repeat_one = repeat_one ? 1U : 0U;
    if (genre_filter != nullptr && genre_filter[0] != '\0') {
        std::snprintf(cfg_.genre_filter, sizeof(cfg_.genre_filter), "%.15s", genre_filter);
    }
    SaveConfigToNvs(cfg_);

    size_t chosen = track_count_;
    if (query_or_path != nullptr && query_or_path[0] != '\0') {
        for (size_t i = 0; i < track_count_; ++i) {
            if (std::strcmp(tracks_[i].path, query_or_path) == 0) {
                chosen = i;
                break;
            }
        }
        if (chosen >= track_count_) {
            for (size_t i = 0; i < track_count_; ++i) {
                if (ContainsCI(tracks_[i].title, query_or_path) ||
                    ContainsCI(tracks_[i].path, query_or_path)) {
                    chosen = i;
                    break;
                }
            }
        }
    }
    if (chosen >= track_count_) {
        chosen = PickStepIndexLocked(+1);
    }

    const bool ok = StartTrackLocked(chosen, sleep_min, out_scenario_family, fam_sz);
    xSemaphoreGive(mutex_);
    return ok;
}

bool DeskbotMusicJukebox::Next(char* out_scenario_family, size_t fam_sz) {
    if (!initialized_ || mutex_ == nullptr || xSemaphoreTake(mutex_, pdMS_TO_TICKS(150)) != pdTRUE) {
        return false;
    }
    const bool ok = (track_count_ > 0U) &&
                    StartTrackLocked(PickStepIndexLocked(+1), sleep_min_, out_scenario_family, fam_sz);
    xSemaphoreGive(mutex_);
    return ok;
}

bool DeskbotMusicJukebox::Prev(char* out_scenario_family, size_t fam_sz) {
    if (!initialized_ || mutex_ == nullptr || xSemaphoreTake(mutex_, pdMS_TO_TICKS(150)) != pdTRUE) {
        return false;
    }
    const bool ok = (track_count_ > 0U) &&
                    StartTrackLocked(PickStepIndexLocked(-1), sleep_min_, out_scenario_family, fam_sz);
    xSemaphoreGive(mutex_);
    return ok;
}

void DeskbotMusicJukebox::Pause() {
    if (!initialized_ || mutex_ == nullptr || xSemaphoreTake(mutex_, pdMS_TO_TICKS(100)) != pdTRUE) {
        return;
    }
    if (active_ && audio_mgr_ != nullptr) {
        audio_mgr_->PauseBgm();
        paused_ = true;
        playing_atomic_.store(false, std::memory_order_release);
    }
    xSemaphoreGive(mutex_);
}

void DeskbotMusicJukebox::Resume() {
    if (!initialized_ || mutex_ == nullptr || xSemaphoreTake(mutex_, pdMS_TO_TICKS(100)) != pdTRUE) {
        return;
    }
    if (active_ && audio_mgr_ != nullptr) {
        audio_mgr_->ResumeBgm();
        paused_ = false;
        playing_atomic_.store(true, std::memory_order_release);
    }
    xSemaphoreGive(mutex_);
}

void DeskbotMusicJukebox::Stop() {
    if (!initialized_ || mutex_ == nullptr || xSemaphoreTake(mutex_, pdMS_TO_TICKS(100)) != pdTRUE) {
        return;
    }
    active_ = false;
    paused_ = false;
    playing_atomic_.store(false, std::memory_order_release);
    if (audio_mgr_ != nullptr) {
        audio_mgr_->StopBgm();
    }
    xSemaphoreGive(mutex_);
}

void DeskbotMusicJukebox::SetVolume(uint8_t volume_pct) {
    if (!initialized_ || mutex_ == nullptr || xSemaphoreTake(mutex_, pdMS_TO_TICKS(100)) != pdTRUE) {
        return;
    }
    const uint8_t clamped = std::max<uint8_t>(10U, std::min<uint8_t>(100U, volume_pct));
    cfg_.volume_pct = clamped;
    SaveConfigToNvs(cfg_);
    if (audio_mgr_ != nullptr) {
        audio_mgr_->SetBgmVolume(clamped);
    }
    xSemaphoreGive(mutex_);
}

bool DeskbotMusicJukebox::Tick(char* out_scenario_family, size_t fam_sz) {
    if (!initialized_ || audio_mgr_ == nullptr || !active_ || paused_ || cfg_.repeat_one != 0U) {
        return false;
    }
    if (audio_mgr_->IsBgmPlaying()) {
        return false;
    }
    if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(25)) != pdTRUE) {
        return false;
    }
    bool advanced = false;
    if (active_ && !paused_ && cfg_.repeat_one == 0U && !audio_mgr_->IsBgmPlaying() && track_count_ > 0U) {
        advanced = StartTrackLocked(PickStepIndexLocked(+1), sleep_min_, out_scenario_family, fam_sz);
    }
    xSemaphoreGive(mutex_);
    return advanced;
}

bool DeskbotMusicJukebox::IsActive() const {
    if (!initialized_ || mutex_ == nullptr) {
        return false;
    }
    bool res = false;
    if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(25)) == pdTRUE) {
        res = active_;
        xSemaphoreGive(mutex_);
    }
    return res;
}

bool DeskbotMusicJukebox::GetCurrentTrackInfo(JukeboxTrack& out_track,
                                              bool& out_playing,
                                              bool& out_paused) const {
    std::memset(&out_track, 0, sizeof(out_track));
    out_playing = false;
    out_paused = false;
    if (!initialized_ || mutex_ == nullptr || xSemaphoreTake(mutex_, pdMS_TO_TICKS(30)) != pdTRUE) {
        return false;
    }
    const bool has_cur = active_ && current_idx_ >= 0 && static_cast<size_t>(current_idx_) < track_count_;
    if (has_cur) {
        out_track = tracks_[current_idx_];
        out_paused = paused_;
        out_playing = !paused_ && (audio_mgr_ != nullptr) && audio_mgr_->IsBgmPlaying();
    }
    xSemaphoreGive(mutex_);
    return has_cur;
}

std::string DeskbotMusicJukebox::ListTracksJson(const char* genre_filter, size_t max_items) const {
    if (!initialized_ || mutex_ == nullptr) {
        return "[]";
    }
    std::string out = "[";
    const bool all_genres = (genre_filter == nullptr || genre_filter[0] == '\0' ||
                             std::strcmp(genre_filter, "all") == 0);
    if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(150)) == pdTRUE) {
        size_t added = 0U;
        const size_t cap = std::max<size_t>(1U, max_items);
        for (size_t i = 0; i < track_count_ && added < cap; ++i) {
            const auto& t = tracks_[i];
            if (!all_genres && !ContainsCI(t.genre, genre_filter)) {
                continue;
            }
            if (added > 0U) {
                out += ",";
            }
            char item[320]{};
            std::snprintf(item, sizeof(item),
                          "{\"idx\":%u,\"path\":\"%.79s\",\"title\":\"%.39s\",\"genre\":\"%.15s\",\"bpm\":%u,\"dur_s\":%.1f}",
                          static_cast<unsigned>(i),
                          t.path,
                          t.title,
                          t.genre,
                          static_cast<unsigned>(t.bpm),
                          static_cast<double>(t.duration_s));
            out += item;
            added++;
        }
        xSemaphoreGive(mutex_);
    }
    out += "]";
    return out;
}

std::string DeskbotMusicJukebox::GetStatusJson() const {
    if (!initialized_ || mutex_ == nullptr) {
        return "{}";
    }
    char out[384]{};
    if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(80)) == pdTRUE) {
        const bool has_cur = (current_idx_ >= 0 && static_cast<size_t>(current_idx_) < track_count_);
        const char* path = has_cur ? tracks_[current_idx_].path : "";
        const char* title = has_cur ? tracks_[current_idx_].title : "";
        const char* genre = has_cur ? tracks_[current_idx_].genre : cfg_.genre_filter;
        const uint16_t bpm = has_cur ? tracks_[current_idx_].bpm : 0U;
        const bool playing = (audio_mgr_ != nullptr) && audio_mgr_->IsBgmPlaying();
        std::snprintf(out, sizeof(out),
                      "{\"active\":%s,\"paused\":%s,\"playing\":%s,\"track_count\":%u,"
                      "\"current_idx\":%d,\"title\":\"%.39s\",\"genre\":\"%.15s\",\"bpm\":%u,"
                      "\"path\":\"%.79s\",\"volume_pct\":%u,\"shuffle\":%s,\"repeat_one\":%s}",
                      active_ ? "true" : "false",
                      paused_ ? "true" : "false",
                      playing ? "true" : "false",
                      static_cast<unsigned>(track_count_),
                      static_cast<int>(current_idx_),
                      title,
                      genre,
                      static_cast<unsigned>(bpm),
                      path,
                      static_cast<unsigned>(cfg_.volume_pct),
                      cfg_.shuffle ? "true" : "false",
                      cfg_.repeat_one ? "true" : "false");
        xSemaphoreGive(mutex_);
    }
    return (out[0] != '\0') ? std::string(out) : std::string("{}");
}

} // namespace deskbot_fw
