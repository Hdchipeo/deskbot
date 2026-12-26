#include "deskbot_sd_assets.h"
#include "deskbot_sd_font.h"
#include <strings.h>

LV_FONT_DECLARE(BUILTIN_TEXT_FONT);

#include "application.h"
#include "display/lvgl_display/lvgl_font.h"

#include <dirent.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <nvs.h>
#include <sys/stat.h>

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

namespace deskbot_fw {

namespace {

constexpr const char* kTag = "DeskbotSdAssets";
constexpr const char* kNvsNs = "deskbot_sd";
constexpr const char* kNvsModelKey = "model_v1";
constexpr const char* kNvsFontKey = "font_v1";

bool EndsWithBinCI(const char* name) {
    if (name == nullptr || name[0] == '.') {
        return false;
    }
    const size_t len = std::strlen(name);
    if (len < 5U) {
        return false;
    }
    const char* ext = name + (len - 4U);
    return (std::tolower(static_cast<unsigned char>(ext[0])) == '.' &&
            std::tolower(static_cast<unsigned char>(ext[1])) == 'b' &&
            std::tolower(static_cast<unsigned char>(ext[2])) == 'i' &&
            std::tolower(static_cast<unsigned char>(ext[3])) == 'n');
}

// Safe composition wrapper: LvglCBinFont destroys font_ BEFORE BufGuard frees raw PSRAM bytes.
class SafePsramCBinFont : public LvglFont {
public:
    explicit SafePsramCBinFont(uint8_t* psram_buf)
        : buf_(psram_buf), cbin_(psram_buf) {}

    ~SafePsramCBinFont() override = default;

    const lv_font_t* font() const override { return cbin_.font(); }
    void SetFallback(const lv_font_t* fallback) override { cbin_.SetFallback(fallback); }

private:
    struct BufGuard {
        uint8_t* ptr = nullptr;
        explicit BufGuard(uint8_t* p) : ptr(p) {}
        ~BufGuard() {
            if (ptr != nullptr) {
                heap_caps_free(ptr);
                ptr = nullptr;
            }
        }
    };
    // Declaration order guarantees cbin_ is destroyed BEFORE buf_!
    BufGuard buf_;
    LvglCBinFont cbin_;
};

uint8_t* LoadSdFileToPsram(DeskbotSdStorage* sd, const char* rel_path, size_t max_bytes, size_t& out_size) {
    out_size = 0U;
    if (sd == nullptr || !sd->IsMounted() || rel_path == nullptr) {
        return nullptr;
    }
    char full_path[160]{};
    if (!DeskbotSdStorage::BuildSafePath(rel_path, full_path, sizeof(full_path))) {
        return nullptr;
    }
    SemaphoreHandle_t mtx = sd->GetIoMutex();
    if (mtx == nullptr || xSemaphoreTake(mtx, pdMS_TO_TICKS(500)) != pdTRUE) {
        return nullptr;
    }

    uint8_t* buf = nullptr;
    struct stat st{};
    if (stat(full_path, &st) == 0 && S_ISREG(st.st_mode) &&
        st.st_size > 0 && static_cast<size_t>(st.st_size) <= max_bytes) {
        const size_t sz = static_cast<size_t>(st.st_size);
        buf = static_cast<uint8_t*>(heap_caps_malloc(sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (buf != nullptr) {
            FILE* f = std::fopen(full_path, "rb");
            if (f != nullptr) {
                const size_t n = std::fread(buf, 1U, sz, f);
                std::fclose(f);
                if (n == sz) {
                    out_size = sz;
                    sd->ResetIoErrors();
                } else {
                    heap_caps_free(buf);
                    buf = nullptr;
                    sd->ReportIoError();
                }
            } else {
                heap_caps_free(buf);
                buf = nullptr;
            }
        }
    }
    xSemaphoreGive(mtx);
    return buf;
}

} // namespace

DeskbotSdAssets::~DeskbotSdAssets() {
    if (models_list_ != nullptr) {
        esp_srmodel_deinit(models_list_);
        models_list_ = nullptr;
    }
    if (model_psram_buf_ != nullptr) {
        heap_caps_free(model_psram_buf_);
        model_psram_buf_ = nullptr;
    }
}

void DeskbotSdAssets::Init(DeskbotSdStorage* sd) {
    sd_ = sd;
    LoadNvsStr(kNvsModelKey, active_model_, sizeof(active_model_), "flash");
    LoadNvsStr(kNvsFontKey, active_font_, sizeof(active_font_), kCommonFont);
    ESP_LOGI(kTag, "SD assets config loaded (model=%s, font=%s)", active_model_, active_font_);
}

void DeskbotSdAssets::ApplyBootOverrides(Display* display) {
    if (boot_overrides_applied_.exchange(true, std::memory_order_acq_rel)) {
        return;
    }
    if (sd_ == nullptr || !sd_->IsMounted()) {
        return;
    }
    if (std::strcmp(active_model_, "flash") != 0) {
        if (!ApplyModelFromSd()) {
            ESP_LOGW(kTag, "Falling back to Flash WakeNet model (SD model '%s' failed)", active_model_);
        }
    }
    if (display != nullptr && std::strcmp(active_font_, "flash") != 0) {
        if (!ApplyFontFromSd(active_font_, display)) {
            ESP_LOGW(kTag, "Falling back to Flash text font (SD font '%s' failed)", active_font_);
        }
    }
}

bool DeskbotSdAssets::ApplyModelFromSd() {
    if (sd_ == nullptr || !sd_->IsMounted() || !IsValidAssetName(active_model_)) {
        return false;
    }
    char rel_path[96]{};
    std::snprintf(rel_path, sizeof(rel_path), "models/%s", active_model_);
    size_t sz = 0U;
    uint8_t* buf = LoadSdFileToPsram(sd_, rel_path, kMaxAssetBytes, sz);
    if (buf == nullptr || sz < 64U) {
        if (buf != nullptr) {
            heap_caps_free(buf);
        }
        return false;
    }

    srmodel_list_t* list = srmodel_load(buf);
    if (list == nullptr || list->num <= 0) {
        ESP_LOGW(kTag, "srmodel_load failed for /sdcard/%s", rel_path);
        if (list != nullptr) {
            esp_srmodel_deinit(list);
        }
        heap_caps_free(buf);
        return false;
    }

    model_psram_buf_ = buf;
    models_list_ = list;
    Application::GetInstance().GetAudioService().SetModelsList(models_list_);
    sd_model_loaded_.store(true, std::memory_order_release);
    ESP_LOGI(kTag, "Loaded WakeNet/SR model from SD '/sdcard/%s' (%u KB, count=%d, first=%s)",
             rel_path,
             static_cast<unsigned>(sz / 1024U),
             models_list_->num,
             (models_list_->model_name && models_list_->model_name[0]) ? models_list_->model_name[0] : "unknown");
    return true;
}

bool DeskbotSdAssets::ApplyFontFromSd(const char* filename, Display* display) {
    if (sd_ == nullptr || !sd_->IsMounted() || display == nullptr || !IsValidAssetName(filename)) {
        return false;
    }
    if (strcasecmp(filename, kCommonFont) == 0) {
        DisplayLockGuard lock(display);
        auto font = OpenCommonFont(sd_);
        if (!font || !font->font() || !display->SetTextFont(font)) return false;
        sd_font_loaded_.store(true, std::memory_order_release);
        ESP_LOGI(kTag, "Noto Common SD fallback ready (16 glyph cache)");
        return true;
    }
    char rel_path[96]{};
    std::snprintf(rel_path, sizeof(rel_path), "fonts/%s", filename);
    size_t sz = 0U;
    uint8_t* buf = LoadSdFileToPsram(sd_, rel_path, kMaxAssetBytes, sz);
    if (buf == nullptr || sz < 64U) {
        if (buf != nullptr) {
            heap_caps_free(buf);
        }
        return false;
    }

    DisplayLockGuard lock(display);
    auto font = std::make_shared<SafePsramCBinFont>(buf);
    if (font->font() == nullptr || !display->SetTextFont(font)) {
        ESP_LOGW(kTag, "Invalid LVGL .bin font: /sdcard/%s", rel_path);
        return false;
    }
    sd_font_loaded_.store(true, std::memory_order_release);
    ESP_LOGI(kTag, "Loaded LVGL font from SD '/sdcard/%s' (%u KB in PSRAM)",
             rel_path, static_cast<unsigned>(sz / 1024U));
    return true;
}

bool DeskbotSdAssets::SetActiveModel(const char* name, bool persist_nvs) {
    if (name == nullptr || name[0] == '\0' || std::strcmp(name, "flash") == 0) {
        std::snprintf(active_model_, sizeof(active_model_), "%s", "flash");
        if (persist_nvs) {
            SaveNvsStr(kNvsModelKey, active_model_);
        }
        return true;
    }
    if (!IsValidAssetName(name) || !EndsWithBinCI(name) || sd_ == nullptr || !sd_->IsMounted()) {
        return false;
    }
    char rel_path[96]{};
    std::snprintf(rel_path, sizeof(rel_path), "models/%s", name);
    char full_path[160]{};
    if (!DeskbotSdStorage::BuildSafePath(rel_path, full_path, sizeof(full_path))) {
        return false;
    }
    struct stat st{};
    if (stat(full_path, &st) != 0 || !S_ISREG(st.st_mode) ||
        st.st_size < 64 || static_cast<size_t>(st.st_size) > kMaxAssetBytes) {
        return false;
    }
    std::snprintf(active_model_, sizeof(active_model_), "%s", name);
    if (persist_nvs) {
        SaveNvsStr(kNvsModelKey, active_model_);
    }
    return true;
}

bool DeskbotSdAssets::SetActiveFont(const char* name, Display* display, bool persist_nvs) {
    if (name == nullptr || name[0] == '\0' || std::strcmp(name, "flash") == 0) {
        if (display && !display->SetTextFont(std::make_shared<LvglBuiltInFont>(&BUILTIN_TEXT_FONT))) {
            return false;
        }
        std::snprintf(active_font_, sizeof(active_font_), "%s", "flash");
        sd_font_loaded_.store(false, std::memory_order_release);
        if (persist_nvs) {
            SaveNvsStr(kNvsFontKey, active_font_);
        }
        return true;
    }
    if (!IsValidAssetName(name) || !EndsWithBinCI(name)) {
        return false;
    }
    if (!ApplyFontFromSd(name, display)) {
        return false;
    }
    std::snprintf(active_font_, sizeof(active_font_), "%s", name);
    if (persist_nvs) {
        SaveNvsStr(kNvsFontKey, active_font_);
    }
    return true;
}

std::string DeskbotSdAssets::ListModelsJson() const {
    return ListBinFilesJson("models");
}

std::string DeskbotSdAssets::ListFontsJson() const {
    return ListBinFilesJson("fonts");
}

std::string DeskbotSdAssets::ListBinFilesJson(const char* rel_dir) const {
    std::string out = "[";
    if (sd_ == nullptr || !sd_->IsMounted()) {
        out += "]";
        return out;
    }
    char full_dir[160]{};
    if (!DeskbotSdStorage::BuildSafePath(rel_dir, full_dir, sizeof(full_dir))) {
        out += "]";
        return out;
    }
    DIR* dir = opendir(full_dir);
    if (dir != nullptr) {
        struct dirent* ent = nullptr;
        size_t count = 0U;
        while ((ent = readdir(dir)) != nullptr && count < 32U) {
            if (!EndsWithBinCI(ent->d_name)) {
                continue;
            }
            const std::string full_file = std::string(full_dir) + "/" + ent->d_name;
            struct stat st{};
            if (stat(full_file.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) {
                continue;
            }
            if (count > 0U) {
                out += ",";
            }
            char kb_buf[24]{};
            std::snprintf(kb_buf, sizeof(kb_buf), "%lu",
                          static_cast<unsigned long>(st.st_size / 1024));
            out += "{\"name\":\"";
            out += ent->d_name;
            out += "\",\"size_kb\":";
            out += kb_buf;
            out += "}";
            count++;
        }
        closedir(dir);
    }
    out += "]";
    return out;
}

bool DeskbotSdAssets::IsValidAssetName(const char* name) {
    if (name == nullptr || name[0] == '\0' || std::strlen(name) >= 48U) {
        return false;
    }
    if (std::strstr(name, "..") != nullptr || std::strchr(name, '/') != nullptr ||
        std::strchr(name, '\\') != nullptr) {
        return false;
    }
    return true;
}

void DeskbotSdAssets::LoadNvsStr(const char* key, char* out, size_t out_sz, const char* fallback) {
    if (out == nullptr || out_sz == 0U) {
        return;
    }
    std::snprintf(out, out_sz, "%s", fallback);
    nvs_handle_t handle = 0;
    if (nvs_open(kNvsNs, NVS_READONLY, &handle) != ESP_OK) {
        return;
    }
    size_t len = out_sz;
    if (nvs_get_str(handle, key, out, &len) != ESP_OK || out[0] == '\0') {
        std::snprintf(out, out_sz, "%s", fallback);
    }
    nvs_close(handle);
}

void DeskbotSdAssets::SaveNvsStr(const char* key, const char* val) {
    if (key == nullptr || val == nullptr) {
        return;
    }
    nvs_handle_t handle = 0;
    if (nvs_open(kNvsNs, NVS_READWRITE, &handle) != ESP_OK) {
        return;
    }
    if (nvs_set_str(handle, key, val) == ESP_OK) {
        nvs_commit(handle);
    }
    nvs_close(handle);
}

} // namespace deskbot_fw
