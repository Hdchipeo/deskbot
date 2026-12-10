#pragma once

#include "deskbot_sd_storage.h"
#include "display/display.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <model_path.h>
#include <string>

namespace deskbot_fw {

// Phase 4: Manages optional WakeNet/MultiNet models (/sdcard/models/*.bin) and custom
// LVGL .bin fonts (/sdcard/fonts/*.bin) loaded into Octal PSRAM with automatic Flash Fallback.
class DeskbotSdAssets {
public:
    static constexpr size_t kMaxAssetBytes = 4U * 1024U * 1024U;

    DeskbotSdAssets() = default;
    ~DeskbotSdAssets();

    DeskbotSdAssets(const DeskbotSdAssets&) = delete;
    DeskbotSdAssets& operator=(const DeskbotSdAssets&) = delete;

    void Init(DeskbotSdStorage* sd);

    // Idempotent boot override called right after Flash Assets::Apply() and before AudioEngine init.
    void ApplyBootOverrides(Display* display);

    // Configures active WakeNet/MultiNet .bin ("flash" or filename in /sdcard/models/).
    // Takes effect on next reboot (AudioService does not replace models after AFE init).
    bool SetActiveModel(const char* name, bool persist_nvs = true);

    // Configures and immediately applies active LVGL .bin font ("flash" or filename in /sdcard/fonts/).
    bool SetActiveFont(const char* name, Display* display, bool persist_nvs = true);

    std::string ListModelsJson() const;
    std::string ListFontsJson() const;

    const char* GetActiveModelName() const { return active_model_; }
    const char* GetActiveFontName() const { return active_font_; }
    bool IsSdModelLoaded() const { return sd_model_loaded_.load(std::memory_order_acquire); }
    bool IsSdFontLoaded() const { return sd_font_loaded_.load(std::memory_order_acquire); }

private:
    bool ApplyModelFromSd();
    bool ApplyFontFromSd(const char* filename, Display* display);
    std::string ListBinFilesJson(const char* rel_dir) const;

    static bool IsValidAssetName(const char* name);
    static void LoadNvsStr(const char* key, char* out, size_t out_sz, const char* fallback);
    static void SaveNvsStr(const char* key, const char* val);

    DeskbotSdStorage* sd_ = nullptr;
    uint8_t* model_psram_buf_ = nullptr;
    srmodel_list_t* models_list_ = nullptr;

    char active_model_[48] = "flash";
    char active_font_[48] = "flash";
    std::atomic<bool> boot_overrides_applied_{false};
    std::atomic<bool> sd_model_loaded_{false};
    std::atomic<bool> sd_font_loaded_{false};
};

} // namespace deskbot_fw
