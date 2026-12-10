#pragma once

#include "deskbot_scenario_types.h"
#include "deskbot_sd_storage.h"

#include <cstddef>
#include <cstdint>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <string>

namespace deskbot_fw {

struct SdScenarioEntry {
    char                         name[32]{};
    char                         family[24]{};
    char                         rel_path[80]{};
    char                         tags[32]{};
    deskbot::ScenarioCategory    category = deskbot::ScenarioCategory::kIdlePlay;
    deskbot::ScenarioContextMode context_mode = deskbot::ScenarioContextMode::kFull;
    uint32_t                     duration_ms = 7000;
    uint8_t                      idle_weight = 10;
};

// PSRAM-backed catalog of .dbs v1/v2/v3 scenarios stored on /sdcard/scenarios/.
// Scan() validates every .dbs CRC32 once and caches metadata in PSRAM so IdleDirector
// and MCP tools incur zero Flash/SRAM bloat and minimal SD card I/O.
class DeskbotSdScenarioCatalog {
public:
    static constexpr size_t kMaxEntries = 512U;
    static constexpr size_t kMaxFamilies = 128U;

    DeskbotSdScenarioCatalog() = default;
    ~DeskbotSdScenarioCatalog();

    DeskbotSdScenarioCatalog(const DeskbotSdScenarioCatalog&) = delete;
    DeskbotSdScenarioCatalog& operator=(const DeskbotSdScenarioCatalog&) = delete;

    bool Init(DeskbotSdStorage* sd);
    size_t Scan();

    size_t Count() const;
    bool LoadByName(const char* name, deskbot::ScenarioDef& out_def) const;
    bool LoadByNameOrFamily(const char* name_or_family,
                            deskbot::ScenarioDef& out_def,
                            bool prefer_talk_overlay = false);
    bool PickWeightedIdle(uint32_t rng_val, deskbot::ScenarioDef& out_def);
    std::string ListJson(const char* category_filter = nullptr,
                         const char* tag_filter = nullptr,
                         size_t max_items = 32U) const;
    std::string ListFamiliesJson(const char* category_filter = nullptr,
                                 const char* tag_filter = nullptr,
                                 size_t max_items = 64U) const;

private:
    struct FamilyHistoryEntry {
        char     family[24]{};
        uint32_t played_mask = 0U;
    };

    void ScanDirectory(const char* rel_dir, int depth);
    uint32_t NextRand();

    DeskbotSdStorage* sd_ = nullptr;
    mutable SemaphoreHandle_t mutex_ = nullptr;
    SdScenarioEntry* entries_ = nullptr;
    FamilyHistoryEntry* family_history_ = nullptr;
    uint8_t* dbs_scratch_ = nullptr;
    deskbot::ScenarioDef* decode_tmp_ = nullptr;
    size_t count_ = 0U;
    size_t family_history_count_ = 0U;
    int32_t last_picked_idx_ = -1;
    uint32_t rng_state_ = 0x517CC1B7U;
    bool initialized_ = false;
};

} // namespace deskbot_fw
