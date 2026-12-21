#include "deskbot_sd_scenarios.h"
#include "config.h"
#include "deskbot_rig_registry.h"
#include "deskbot_scenario_codec.h"

#include <dirent.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <sys/stat.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace deskbot_fw {

namespace {

constexpr const char* kTag = "DeskbotSdScen";

bool HasDbsExtension(const char* name) {
    if (name == nullptr) {
        return false;
    }
    const size_t len = std::strlen(name);
    if (len < 5U) {
        return false;
    }
    const char* ext = name + len - 4U;
    return (std::tolower(static_cast<unsigned char>(ext[0])) == '.' &&
            std::tolower(static_cast<unsigned char>(ext[1])) == 'd' &&
            std::tolower(static_cast<unsigned char>(ext[2])) == 'b' &&
            std::tolower(static_cast<unsigned char>(ext[3])) == 's');
}

const char* CategoryToName(deskbot::ScenarioCategory cat) {
    switch (cat) {
        case deskbot::ScenarioCategory::kHoliday:    return "holiday";
        case deskbot::ScenarioCategory::kMusic:      return "music";
        case deskbot::ScenarioCategory::kFood:       return "food";
        case deskbot::ScenarioCategory::kRelax:      return "relax";
        case deskbot::ScenarioCategory::kWorkSearch: return "work_search";
        case deskbot::ScenarioCategory::kWeather:    return "weather";
        case deskbot::ScenarioCategory::kIdlePlay:   return "idle_play";
        case deskbot::ScenarioCategory::kUtility:    return "utility";
        default:                                     return "idle_play";
    }
}

const char* ContextModeToName(deskbot::ScenarioContextMode mode) {
    switch (mode) {
        case deskbot::ScenarioContextMode::kTalkOverlay: return "talk_overlay";
        case deskbot::ScenarioContextMode::kListenQuiet: return "listen_quiet";
        case deskbot::ScenarioContextMode::kFull:
        default:                                         return "full";
    }
}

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

bool ContainsCaseInsensitive(const char* haystack, const char* needle) {
    if (needle == nullptr || needle[0] == '\0') {
        return true;
    }
    if (haystack == nullptr || haystack[0] == '\0') {
        return false;
    }
    const size_t nlen = std::strlen(needle);
    for (const char* p = haystack; *p != '\0'; ++p) {
        size_t i = 0;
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

} // namespace

DeskbotSdScenarioCatalog::~DeskbotSdScenarioCatalog() {
    if (entries_ != nullptr) {
        std::free(entries_);
        entries_ = nullptr;
    }
    if (family_history_ != nullptr) {
        std::free(family_history_);
        family_history_ = nullptr;
    }
    if (dbs_scratch_ != nullptr) {
        std::free(dbs_scratch_);
        dbs_scratch_ = nullptr;
    }
    if (decode_tmp_ != nullptr) {
        std::free(decode_tmp_);
        decode_tmp_ = nullptr;
    }
    if (mutex_ != nullptr) {
        vSemaphoreDelete(mutex_);
        mutex_ = nullptr;
    }
}

bool DeskbotSdScenarioCatalog::Init(DeskbotSdStorage* sd) {
    sd_ = sd;
    if (initialized_) {
        return true;
    }
    mutex_ = xSemaphoreCreateMutex();
    entries_ = static_cast<SdScenarioEntry*>(AllocPsramOrHeap(sizeof(SdScenarioEntry) * kMaxEntries));
    family_history_ = static_cast<FamilyHistoryEntry*>(
        AllocPsramOrHeap(sizeof(FamilyHistoryEntry) * kMaxFamilies));
    dbs_scratch_ = static_cast<uint8_t*>(AllocPsramOrHeap(deskbot::kDbsMaxPacketSize));
    decode_tmp_ = static_cast<deskbot::ScenarioDef*>(AllocPsramOrHeap(sizeof(deskbot::ScenarioDef)));
    if (mutex_ == nullptr || entries_ == nullptr || family_history_ == nullptr ||
        dbs_scratch_ == nullptr || decode_tmp_ == nullptr) {
        ESP_LOGE(kTag, "Failed to allocate SD scenario catalog buffers");
        return false;
    }
    initialized_ = true;
    return true;
}

uint32_t DeskbotSdScenarioCatalog::NextRand() {
    rng_state_ = rng_state_ * 1664525U + 1013904223U;
    return rng_state_;
}

size_t DeskbotSdScenarioCatalog::Scan() {
    if (!initialized_ || sd_ == nullptr || !sd_->IsMounted()) {
        if (mutex_ != nullptr && xSemaphoreTake(mutex_, pdMS_TO_TICKS(100)) == pdTRUE) {
            count_ = 0U;
            family_history_count_ = 0U;
            last_picked_idx_ = -1;
            xSemaphoreGive(mutex_);
        }
        return 0U;
    }
    if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(1000)) != pdTRUE) {
        return count_;
    }
    count_ = 0U;
    family_history_count_ = 0U;
    last_picked_idx_ = -1;
    char identity[96]{};
    size_t identity_bytes = 0;
    char expected[96]{};
    std::snprintf(expected, sizeof(expected), "%u %s\n", deskbot::kRigRegistryVersion,
                  deskbot::kRigRegistrySha256);
    if (!sd_->ReadFile("config/rig-registry.txt", reinterpret_cast<uint8_t*>(identity),
                       sizeof(identity) - 1, identity_bytes) ||
        std::strcmp(identity, expected) != 0) {
        ESP_LOGW(kTag, "Rig registry mismatch: SD scenarios disabled, native face retained");
        xSemaphoreGive(mutex_);
        return 0;
    }
    ScanDirectory("scenarios", 0);
    if (count_ != deskbot::kLibrarySceneCount && count_ != deskbot::kPreviewSceneCount) {
        ESP_LOGW(kTag, "Incomplete or duplicate library50: rejecting scenario catalog");
        count_ = 0;
    }
    const size_t total = count_;
    xSemaphoreGive(mutex_);
    ESP_LOGI(kTag, "Indexed %u valid .dbs scenarios from microSD", static_cast<unsigned>(total));
    return total;
}

void DeskbotSdScenarioCatalog::ScanDirectory(const char* rel_dir, int depth) {
    if (depth > 3 || count_ >= kMaxEntries || !sd_->IsMounted()) {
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
    while ((ent = readdir(dir)) != nullptr && count_ < kMaxEntries) {
        // Skip '.', '..', macOS AppleDouble '._*', and hidden folders
        if (ent->d_name[0] == '.') {
            continue;
        }
        char rel_child[128]{};
        char full_child[200]{};
        const int rn = std::snprintf(rel_child, sizeof(rel_child), "%s/%s", rel_dir, ent->d_name);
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
            ScanDirectory(rel_child, depth + 1);
            continue;
        }
        if (!S_ISREG(st.st_mode) || !HasDbsExtension(ent->d_name)) {
            continue;
        }

        size_t read_len = 0U;
        if (!sd_->ReadFile(rel_child, dbs_scratch_, deskbot::kDbsMaxPacketSize, read_len)) {
            continue;
        }
        if (!deskbot::DecodeBinaryScenario(dbs_scratch_, read_len, *decode_tmp_)) {
            ESP_LOGW(kTag, "Rejected invalid/corrupt .dbs: %s", rel_child);
            continue;
        }

        const auto* recipe = deskbot::FindRigRecipe(decode_tmp_->name);
        if (!recipe || std::strcmp(recipe->name, decode_tmp_->name) != 0)
            continue;
        // Registry hash covers the exact packets, including eye policy and metadata.
        if (read_len != recipe->bytes || std::memcmp(dbs_scratch_, recipe->packet, read_len) != 0)
            continue;
        bool duplicate = false;
        for (size_t i = 0; i < count_; ++i)
            if (!std::strcmp(entries_[i].name, decode_tmp_->name))
                duplicate = true;
        if (duplicate)
            continue;
        SdScenarioEntry& dst = entries_[count_];
        std::memset(&dst, 0, sizeof(dst));
        std::snprintf(dst.name, sizeof(dst.name), "%s", decode_tmp_->name);
        if (decode_tmp_->family[0] != '\0') {
            std::snprintf(dst.family, sizeof(dst.family), "%s", decode_tmp_->family);
        } else {
            deskbot::ExtractScenarioFamily(decode_tmp_->name, dst.family, sizeof(dst.family));
        }
        std::snprintf(dst.rel_path, sizeof(dst.rel_path), "%s", rel_child);
        std::snprintf(dst.tags, sizeof(dst.tags), "%s", decode_tmp_->tags);
        dst.category = decode_tmp_->category;
        dst.context_mode = decode_tmp_->context_mode;
        dst.duration_ms = decode_tmp_->duration_ms;
        dst.idle_weight = decode_tmp_->idle_weight;
        count_++;
    }

    closedir(dir);
}

size_t DeskbotSdScenarioCatalog::Count() const {
    if (!initialized_ || mutex_ == nullptr) {
        return 0U;
    }
    size_t c = 0U;
    if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(50)) == pdTRUE) {
        c = count_;
        xSemaphoreGive(mutex_);
    }
    return c;
}

bool DeskbotSdScenarioCatalog::LoadByName(const char* name, deskbot::ScenarioDef& out_def) const {
    if (!initialized_ || sd_ == nullptr || !sd_->IsMounted() || name == nullptr || name[0] == '\0') {
        return false;
    }
    if (const auto* canonical = deskbot::ResolveLibraryName(name))
        name = canonical;
    else
        return false;
    if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(200)) != pdTRUE) {
        return false;
    }
    bool ok = false;
    for (size_t i = 0; i < count_; ++i) {
        if (std::strcmp(entries_[i].name, name) == 0) {
            size_t read_len = 0U;
            if (sd_->ReadFile(entries_[i].rel_path, dbs_scratch_, deskbot::kDbsMaxPacketSize, read_len) &&
                deskbot::DecodeBinaryScenario(dbs_scratch_, read_len, out_def)) {
                out_def.id = deskbot::kCustomScenarioId;
                ok = true;
            }
            break;
        }
    }
    xSemaphoreGive(mutex_);
    return ok;
}

bool DeskbotSdScenarioCatalog::LoadByNameOrFamily(const char* name_or_family,
                                                  deskbot::ScenarioDef& out_def,
                                                  bool prefer_talk_overlay) {
    if (!initialized_ || sd_ == nullptr || !sd_->IsMounted() ||
        name_or_family == nullptr || name_or_family[0] == '\0') {
        return false;
    }
    if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(200)) != pdTRUE) {
        return false;
    }

    if (const auto* canonical = deskbot::ResolveLibraryName(name_or_family))
        name_or_family = canonical;
    else {
        xSemaphoreGive(mutex_);
        return false;
    }

    constexpr size_t kMaxFamilyMatches = 32U;
    size_t exact_idx = count_;
    size_t fam_matches[kMaxFamilyMatches]{};
    size_t fam_cnt = 0U;
    size_t talk_matches[kMaxFamilyMatches]{};
    size_t talk_cnt = 0U;

    for (size_t i = 0; i < count_; ++i) {
        if (std::strcmp(entries_[i].name, name_or_family) == 0) {
            exact_idx = i;
            break;
        }
        if (std::strcmp(entries_[i].family, name_or_family) == 0) {
            if (fam_cnt < kMaxFamilyMatches) {
                fam_matches[fam_cnt++] = i;
            }
            if (entries_[i].context_mode == deskbot::ScenarioContextMode::kTalkOverlay &&
                talk_cnt < kMaxFamilyMatches) {
                talk_matches[talk_cnt++] = i;
            }
        }
    }

    size_t chosen = count_;
    if (exact_idx < count_) {
        chosen = exact_idx;
    } else if (fam_cnt > 0U) {
        const size_t* pool = (prefer_talk_overlay && talk_cnt > 0U) ? talk_matches : fam_matches;
        const size_t pool_cnt = (prefer_talk_overlay && talk_cnt > 0U) ? talk_cnt : fam_cnt;

        // Per-family non-repeating Shuffle-Bag bitmask
        FamilyHistoryEntry* hist = nullptr;
        for (size_t h = 0; h < family_history_count_; ++h) {
            if (std::strcmp(family_history_[h].family, name_or_family) == 0) {
                hist = &family_history_[h];
                break;
            }
        }
        if (hist == nullptr && family_history_count_ < kMaxFamilies) {
            hist = &family_history_[family_history_count_++];
            std::snprintf(hist->family, sizeof(hist->family), "%s", name_or_family);
            hist->played_mask = 0U;
        }

        const uint32_t full_mask = (pool_cnt >= 32U) ? 0xFFFFFFFFU : ((1U << pool_cnt) - 1U);
        uint32_t used_mask = (hist != nullptr) ? (hist->played_mask & full_mask) : 0U;
        if (used_mask == full_mask) {
            used_mask = 0U;
        }

        size_t avail[kMaxFamilyMatches]{};
        size_t avail_cnt = 0U;
        for (size_t k = 0; k < pool_cnt; ++k) {
            if ((used_mask & (1U << k)) == 0U) {
                avail[avail_cnt++] = k;
            }
        }
        const size_t slot = (avail_cnt > 0U) ? avail[NextRand() % avail_cnt] : (NextRand() % pool_cnt);
        if (hist != nullptr) {
            hist->played_mask = used_mask | (1U << slot);
        }
        chosen = pool[slot];
    }

    bool ok = false;
    if (chosen < count_) {
        size_t read_len = 0U;
        if (sd_->ReadFile(entries_[chosen].rel_path, dbs_scratch_, deskbot::kDbsMaxPacketSize, read_len) &&
            deskbot::DecodeBinaryScenario(dbs_scratch_, read_len, out_def)) {
            out_def.id = deskbot::kCustomScenarioId;
            ok = true;
        }
    }
    xSemaphoreGive(mutex_);
    return ok;
}

bool DeskbotSdScenarioCatalog::PickWeightedIdle(uint32_t rng_val, deskbot::ScenarioDef& out_def) {
    if (!initialized_ || sd_ == nullptr || !sd_->IsMounted()) {
        return false;
    }
    if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(100)) != pdTRUE) {
        return false;
    }
    if (count_ == 0U) {
        xSemaphoreGive(mutex_);
        return false;
    }

    uint32_t total_w = 0U;
    for (size_t i = 0; i < count_; ++i) {
        if (entries_[i].idle_weight == 0U) {
            continue;
        }
        if (count_ > 1U && static_cast<int32_t>(i) == last_picked_idx_) {
            continue;
        }
        total_w += entries_[i].idle_weight;
    }
    if (total_w == 0U) {
        xSemaphoreGive(mutex_);
        return false;
    }

    uint32_t pick = rng_val % total_w;
    int32_t chosen = -1;
    for (size_t i = 0; i < count_; ++i) {
        if (entries_[i].idle_weight == 0U) {
            continue;
        }
        if (count_ > 1U && static_cast<int32_t>(i) == last_picked_idx_) {
            continue;
        }
        if (pick < entries_[i].idle_weight) {
            chosen = static_cast<int32_t>(i);
            break;
        }
        pick -= entries_[i].idle_weight;
    }

    bool ok = false;
    if (chosen >= 0) {
        size_t read_len = 0U;
        if (sd_->ReadFile(entries_[chosen].rel_path, dbs_scratch_, deskbot::kDbsMaxPacketSize, read_len) &&
            deskbot::DecodeBinaryScenario(dbs_scratch_, read_len, out_def)) {
            out_def.id = deskbot::kCustomScenarioId;
            last_picked_idx_ = chosen;
            ok = true;
        }
    }
    xSemaphoreGive(mutex_);
    return ok;
}

std::string DeskbotSdScenarioCatalog::ListJson(const char* category_filter,
                                               const char* tag_filter,
                                               size_t max_items) const {
    if (!initialized_ || mutex_ == nullptr) {
        return "[]";
    }
    std::string out = "[";
    if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(150)) == pdTRUE) {
        size_t added = 0U;
        const size_t cap = std::max<size_t>(1U, max_items);
        for (size_t i = 0; i < count_ && added < cap; ++i) {
            const auto& e = entries_[i];
            const char* cat_name = CategoryToName(e.category);
            if (category_filter != nullptr && category_filter[0] != '\0' &&
                std::strcmp(category_filter, "all") != 0 &&
                std::strcmp(category_filter, cat_name) != 0) {
                continue;
            }
            if (!ContainsCaseInsensitive(e.tags, tag_filter) &&
                !ContainsCaseInsensitive(e.family, tag_filter) &&
                !ContainsCaseInsensitive(e.name, tag_filter)) {
                continue;
            }
            if (added > 0U) {
                out += ",";
            }
            char item[200]{};
            std::snprintf(item, sizeof(item),
                          "{\"name\":\"%s\",\"family\":\"%s\",\"category\":\"%s\",\"ctx\":\"%s\",\"duration_ms\":%lu,\"tags\":\"%s\"}",
                          e.name,
                          e.family,
                          cat_name,
                          ContextModeToName(e.context_mode),
                          static_cast<unsigned long>(e.duration_ms),
                          e.tags);
            out += item;
            added++;
        }
        xSemaphoreGive(mutex_);
    }
    out += "]";
    return out;
}

std::string DeskbotSdScenarioCatalog::ListFamiliesJson(const char* category_filter,
                                                       const char* tag_filter,
                                                       size_t max_items) const {
    if (!initialized_ || mutex_ == nullptr) {
        return "[]";
    }
    struct FamAgg {
        char                         family[32]{};
        deskbot::ScenarioCategory    category = deskbot::ScenarioCategory::kIdlePlay;
        deskbot::ScenarioContextMode ctx = deskbot::ScenarioContextMode::kFull;
        char                         tags[32]{};
        size_t                       variants = 0U;
    };
    std::vector<FamAgg> fams;
    const size_t cap = std::min<size_t>(64U, std::max<size_t>(1U, max_items));
    fams.reserve(cap);

    if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(150)) == pdTRUE) {
        for (size_t i = 0; i < count_; ++i) {
            const auto& e = entries_[i];
            const char* cat_name = CategoryToName(e.category);
            if (category_filter != nullptr && category_filter[0] != '\0' &&
                std::strcmp(category_filter, "all") != 0 &&
                std::strcmp(category_filter, cat_name) != 0) {
                continue;
            }
            if (!ContainsCaseInsensitive(e.tags, tag_filter) &&
                !ContainsCaseInsensitive(e.family, tag_filter) &&
                !ContainsCaseInsensitive(e.name, tag_filter)) {
                continue;
            }
            const char* fam_key = (e.family[0] != '\0') ? e.family : e.name;
            bool merged = false;
            for (auto& existing : fams) {
                if (std::strcmp(existing.family, fam_key) == 0) {
                    existing.variants++;
                    merged = true;
                    break;
                }
            }
            if (!merged && fams.size() < cap) {
                FamAgg agg{};
                std::snprintf(agg.family, sizeof(agg.family), "%s", fam_key);
                agg.category = e.category;
                agg.ctx = e.context_mode;
                std::snprintf(agg.tags, sizeof(agg.tags), "%s", e.tags);
                agg.variants = 1U;
                fams.push_back(agg);
            }
        }
        xSemaphoreGive(mutex_);
    }

    std::string out = "[";
    for (size_t i = 0; i < fams.size(); ++i) {
        if (i > 0U) {
            out += ",";
        }
        char item[200]{};
        std::snprintf(item, sizeof(item),
                      "{\"family\":\"%s\",\"variants\":%u,\"category\":\"%s\",\"ctx\":\"%s\",\"tags\":\"%s\"}",
                      fams[i].family,
                      static_cast<unsigned>(fams[i].variants),
                      CategoryToName(fams[i].category),
                      ContextModeToName(fams[i].ctx),
                      fams[i].tags);
        out += item;
    }
    out += "]";
    return out;
}

} // namespace deskbot_fw
