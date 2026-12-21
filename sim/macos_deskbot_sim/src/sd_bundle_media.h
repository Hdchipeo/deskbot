#pragma once

#include "deskbot_eyes.h"
#include "deskbot_scenario_engine.h"
#include <filesystem>
#include <string>
#include <vector>

namespace deskbot_sim {

struct SdLibraryEntry {
    std::string path;
    bool scenario = false;
};

// Host I/O adapter: same LVGL decoders, layer parents and placement as firmware.
// Widgets are allocated once. File/decoder work happens only on media changes.
class SdBundleMedia {
public:
    bool Init(const std::filesystem::path& root, deskbot::DeskbotEyes& eyes);
    void Bind(deskbot::ScenarioEngine& scenarios);
    bool Show(bool background, const char* relative_path, uint8_t placement = 1, uint8_t opacity = 255);
    void Hide(bool background);
    void HideAll();
    bool PlayScenario(const char* relative_path, deskbot::ScenarioEngine& scenarios);
    bool Resolve(const char* relative_path, std::filesystem::path& out) const;
    const std::vector<SdLibraryEntry>& Entries() const { return entries_; }
    bool IsRegistryCompatible() const { return registry_compatible_; }
    const char* Status() const { return status_; }
    const std::filesystem::path& Root() const { return root_; }
    bool IsVisible(bool background) const;
    lv_obj_t* GifObject(bool background) const;
    // Authored 8fps story animation is the master clock: late file decoding
    // must delay the matching eye/servo act rather than desynchronise it.
    uint32_t ScenarioDelta(uint32_t wall_dt_ms, const char* scenario_name);

private:
    struct Slot {
        lv_obj_t* image = nullptr;
        lv_obj_t* gif = nullptr;
        std::string source; // LVGL retains this string until the next load.
        bool visible = false;
    };
    bool InitSlot(Slot& slot, lv_obj_t* parent);
    std::filesystem::path root_;
    Slot bg_, fg_;
    std::vector<SdLibraryEntry> entries_;
    char status_[240] = "SD bundle not configured";
    bool registry_compatible_ = false;
    bool story_clock_ = false;
    bool story_complete_ = false;
    uint32_t story_elapsed_ms_ = 0;
};

int VerifySdMedia(const std::filesystem::path& root);

} // namespace deskbot_sim
