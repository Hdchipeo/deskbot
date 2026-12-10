#include "deskbot_sd_media.h"

#include <cJSON.h>
#include <dirent.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <sys/stat.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace deskbot_fw {

namespace {

constexpr const char* kTag = "DeskbotSdMedia";

bool EndsWithCI(const char* str, const char* suffix) {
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

bool IsSupportedMediaExt(const char* filename) {
    if (filename == nullptr || filename[0] == '.') {
        return false;
    }
    return EndsWithCI(filename, ".gif") ||
           EndsWithCI(filename, ".png") ||
           EndsWithCI(filename, ".bin");
}

// Reads only the 10-byte GIF87a/GIF89a header instead of LVGL's lv_gif_get_size(),
// which allocates a ~24 KB GIFIMAGE struct on the LVGL task stack.
bool ReadGifHeaderSize(DeskbotSdStorage* sd,
                       const char* sd_rel,
                       uint16_t& out_w,
                       uint16_t& out_h) {
    out_w = 0U;
    out_h = 0U;
    if (sd == nullptr || !sd->IsMounted() || sd_rel == nullptr) {
        return false;
    }
    char full_path[160]{};
    if (!DeskbotSdStorage::BuildSafePath(sd_rel, full_path, sizeof(full_path))) {
        return false;
    }
    SemaphoreHandle_t mtx = sd->GetIoMutex();
    if (mtx == nullptr || xSemaphoreTake(mtx, pdMS_TO_TICKS(100)) != pdTRUE) {
        return false;
    }
    uint8_t hdr[10]{};
    size_t n = 0U;
    FILE* f = std::fopen(full_path, "rb");
    if (f != nullptr) {
        n = std::fread(hdr, 1U, sizeof(hdr), f);
        std::fclose(f);
    }
    xSemaphoreGive(mtx);

    if (n != sizeof(hdr)) {
        return false;
    }
    if (std::memcmp(hdr, "GIF87a", 6) != 0 && std::memcmp(hdr, "GIF89a", 6) != 0) {
        return false;
    }
    out_w = static_cast<uint16_t>(hdr[6] | (static_cast<uint16_t>(hdr[7]) << 8));
    out_h = static_cast<uint16_t>(hdr[8] | (static_cast<uint16_t>(hdr[9]) << 8));
    return true;
}

} // namespace

bool DeskbotSdMediaOverlay::InitLayerSlot(lv_obj_t* parent, LayerSlot& slot) {
    if (parent == nullptr) {
        return false;
    }
    slot.img_obj = lv_image_create(parent);
    if (slot.img_obj == nullptr) {
        return false;
    }
    lv_obj_clear_flag(slot.img_obj, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(slot.img_obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(slot.img_obj, LV_OBJ_FLAG_HIDDEN);

#if LV_USE_GIF
    slot.gif_obj = lv_gif_create(parent);
    if (slot.gif_obj != nullptr) {
        lv_obj_clear_flag(slot.gif_obj, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_clear_flag(slot.gif_obj, LV_OBJ_FLAG_SCROLLABLE);
        lv_gif_set_color_format(slot.gif_obj, LV_COLOR_FORMAT_ARGB8888);
        lv_gif_set_auto_pause_invisible(slot.gif_obj, true);
        lv_obj_add_flag(slot.gif_obj, LV_OBJ_FLAG_HIDDEN);
    }
#endif
    return true;
}

bool DeskbotSdMediaOverlay::Init(lv_obj_t* bg_parent, lv_obj_t* fg_parent, DeskbotSdStorage* sd) {
    sd_ = sd;
    if (initialized_) {
        return true;
    }
    if (bg_parent == nullptr || fg_parent == nullptr) {
        return false;
    }
    if (!InitLayerSlot(bg_parent, bg_) || !InitLayerSlot(fg_parent, fg_)) {
        return false;
    }

    initialized_ = true;
    ESP_LOGI(kTag, "Dual-layer SD media overlay ready (LV_USE_FS_STDIO=%d, LV_USE_GIF=%d)",
             LV_USE_FS_STDIO, LV_USE_GIF);
    return true;
}

bool DeskbotSdMediaOverlay::ResolveMediaPath(const char* rel_path, char* out_sd_rel, size_t out_sz) const {
    if (sd_ == nullptr || !sd_->IsMounted() || rel_path == nullptr ||
        rel_path[0] == '\0' || out_sd_rel == nullptr || out_sz < 16U) {
        return false;
    }
    if (std::strstr(rel_path, "..") != nullptr) {
        return false;
    }
    const char* p = rel_path;
    while (*p == '/') {
        ++p;
    }
    if (*p == '\0') {
        return false;
    }
    if (sd_->FileExists(p)) {
        const int n = std::snprintf(out_sd_rel, out_sz, "%s", p);
        return n > 0 && static_cast<size_t>(n) < out_sz;
    }
    std::string candidate = std::string("media/") + p;
    if (candidate.size() < out_sz && sd_->FileExists(candidate.c_str())) {
        std::snprintf(out_sd_rel, out_sz, "%s", candidate.c_str());
        return true;
    }
    return false;
}

void DeskbotSdMediaOverlay::ApplyAlignment(lv_obj_t* obj, uint8_t placement) {
    if (obj == nullptr) {
        return;
    }
    switch (placement) {
        case 0: // top
            lv_obj_align(obj, LV_ALIGN_TOP_MID, 0, 44);
            break;
        case 2: // bottom
            lv_obj_align(obj, LV_ALIGN_BOTTOM_MID, 0, -44);
            break;
        case 1: // center
        default:
            lv_obj_align(obj, LV_ALIGN_CENTER, 0, 0);
            break;
    }
}

bool DeskbotSdMediaOverlay::Show(MediaLayer layer,
                                 const char* rel_path,
                                 uint8_t placement,
                                 uint32_t duration_ms,
                                 uint8_t opacity) {
    if (!initialized_ || sd_ == nullptr || !sd_->IsMounted()) {
        return false;
    }

    char sd_rel[128]{};
    if (!ResolveMediaPath(rel_path, sd_rel, sizeof(sd_rel))) {
        ESP_LOGW(kTag, "SD media file not found: %s", rel_path ? rel_path : "(null)");
        return false;
    }
    if (!IsSupportedMediaExt(sd_rel)) {
        ESP_LOGW(kTag, "Unsupported media extension: %s", sd_rel);
        return false;
    }

    LayerSlot& slot = (layer == MediaLayer::kBackground) ? bg_ : fg_;
    LayerSlot& other = (layer == MediaLayer::kBackground) ? fg_ : bg_;

    // lv_fs_stdio concatenates LV_FS_STDIO_PATH ("/sdcard") + path directly -> leading '/' is required.
    // Keep path inside LayerSlot because LVGL lv_gif_set_src/lv_image_set_src may retain the pointer.
    std::snprintf(slot.active_lv_path, sizeof(slot.active_lv_path), "S:/%s", sd_rel);

    const bool is_gif = EndsWithCI(sd_rel, ".gif");
    if (is_gif) {
#if LV_USE_GIF
        if (slot.gif_obj == nullptr) {
            return false;
        }
        uint16_t w = 0U;
        uint16_t h = 0U;
        if (!ReadGifHeaderSize(sd_, sd_rel, w, h) || w == 0U || h == 0U ||
            w > kMaxGifDimPx || h > kMaxGifDimPx) {
            ESP_LOGW(kTag, "GIF rejected (%ux%u, max=%u): %s",
                     static_cast<unsigned>(w), static_cast<unsigned>(h),
                     static_cast<unsigned>(kMaxGifDimPx), slot.active_lv_path);
            return false;
        }

        // Exclusive Dual-GIF PSRAM Guard: prevent two large ARGB8888 GIF buffers from exhausting PSRAM
        if (other.visible && other.showing_gif) {
            const size_t free_psram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
            if (free_psram < kMinPsramForDualGifBytes) {
                ESP_LOGW(kTag, "Low PSRAM (%uKB) for dual GIF — hiding %s GIF layer",
                         static_cast<unsigned>(free_psram / 1024U),
                         (layer == MediaLayer::kBackground) ? "foreground" : "background");
                HideLayerSlot(other);
            }
        }

        lv_obj_add_flag(slot.img_obj, LV_OBJ_FLAG_HIDDEN);
        lv_gif_set_src(slot.gif_obj, slot.active_lv_path);
        if (!lv_gif_is_loaded(slot.gif_obj)) {
            ESP_LOGW(kTag, "Failed to decode GIF: %s", slot.active_lv_path);
            lv_obj_add_flag(slot.gif_obj, LV_OBJ_FLAG_HIDDEN);
            return false;
        }
        ApplyAlignment(slot.gif_obj, placement);
        lv_obj_set_style_opa(slot.gif_obj, static_cast<lv_opa_t>(opacity), 0);
        lv_obj_clear_flag(slot.gif_obj, LV_OBJ_FLAG_HIDDEN);
        if (layer == MediaLayer::kForeground) {
            lv_obj_move_foreground(slot.gif_obj);
        } else {
            lv_obj_move_background(slot.gif_obj);
        }
        lv_gif_restart(slot.gif_obj);
        slot.showing_gif = true;
#else
        ESP_LOGW(kTag, "LV_USE_GIF disabled; cannot display %s", slot.active_lv_path);
        return false;
#endif
    } else {
#if LV_USE_GIF
        if (slot.gif_obj != nullptr) {
            lv_gif_pause(slot.gif_obj);
            lv_obj_add_flag(slot.gif_obj, LV_OBJ_FLAG_HIDDEN);
        }
#endif
        lv_image_set_src(slot.img_obj, slot.active_lv_path);
        ApplyAlignment(slot.img_obj, placement);
        lv_obj_set_style_opa(slot.img_obj, static_cast<lv_opa_t>(opacity), 0);
        lv_obj_clear_flag(slot.img_obj, LV_OBJ_FLAG_HIDDEN);
        if (layer == MediaLayer::kForeground) {
            lv_obj_move_foreground(slot.img_obj);
        } else {
            lv_obj_move_background(slot.img_obj);
        }
        slot.showing_gif = false;
    }

    slot.visible = true;
    if (duration_ms > 0U) {
        slot.has_deadline = true;
        slot.hide_deadline_ms = lv_tick_get() + duration_ms;
    } else {
        slot.has_deadline = false;
    }
    ESP_LOGI(kTag, "Showing SD media [%s] '%s' (place=%u, opa=%u, dur=%lums)",
             (layer == MediaLayer::kBackground) ? "BG" : "FG",
             slot.active_lv_path,
             static_cast<unsigned>(placement),
             static_cast<unsigned>(opacity),
             static_cast<unsigned long>(duration_ms));
    return true;
}

void DeskbotSdMediaOverlay::HideLayerSlot(LayerSlot& slot) {
    if (!slot.visible) {
        return;
    }
    if (slot.img_obj != nullptr) {
        lv_obj_add_flag(slot.img_obj, LV_OBJ_FLAG_HIDDEN);
    }
#if LV_USE_GIF
    if (slot.gif_obj != nullptr) {
        lv_gif_pause(slot.gif_obj);
        lv_obj_add_flag(slot.gif_obj, LV_OBJ_FLAG_HIDDEN);
    }
#endif
    slot.visible = false;
    slot.showing_gif = false;
    slot.has_deadline = false;
}

void DeskbotSdMediaOverlay::Hide(MediaLayer layer) {
    if (!initialized_) {
        return;
    }
    HideLayerSlot((layer == MediaLayer::kBackground) ? bg_ : fg_);
}

void DeskbotSdMediaOverlay::HideAll() {
    if (!initialized_) {
        return;
    }
    HideLayerSlot(bg_);
    HideLayerSlot(fg_);
}

bool DeskbotSdMediaOverlay::IsVisible(MediaLayer layer) const {
    return (layer == MediaLayer::kBackground) ? bg_.visible : fg_.visible;
}

void DeskbotSdMediaOverlay::Tick(uint32_t now_ms) {
    if (!initialized_) {
        return;
    }
    if (bg_.visible && bg_.has_deadline && static_cast<int32_t>(now_ms - bg_.hide_deadline_ms) >= 0) {
        HideLayerSlot(bg_);
    }
    if (fg_.visible && fg_.has_deadline && static_cast<int32_t>(now_ms - fg_.hide_deadline_ms) >= 0) {
        HideLayerSlot(fg_);
    }
}

void DeskbotSdMediaOverlay::ScanMediaDirRecursive(const char* sd_rel_dir,
                                                  const char* prefix,
                                                  const char* query_ci,
                                                  int depth,
                                                  std::string& out,
                                                  size_t& count,
                                                  size_t cap) const {
    if (depth > 2 || count >= cap || sd_ == nullptr || !sd_->IsMounted()) {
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
        const std::string next_sd_rel = std::string(sd_rel_dir) + "/" + ent->d_name;
        const std::string next_prefix = std::string(prefix) + "/" + ent->d_name;
        const std::string full_file = std::string(full_dir) + "/" + ent->d_name;
        struct stat st{};
        if (stat(full_file.c_str(), &st) != 0) {
            continue;
        }
        if (S_ISDIR(st.st_mode)) {
            ScanMediaDirRecursive(next_sd_rel.c_str(), next_prefix.c_str(), query_ci,
                                  depth + 1, out, count, cap);
            continue;
        }
        if (!S_ISREG(st.st_mode) || !IsSupportedMediaExt(ent->d_name)) {
            continue;
        }
        if (!ContainsCI(next_prefix.c_str(), query_ci)) {
            continue;
        }
        const std::string quoted = std::string("\"") + next_prefix + "\"";
        if (out.find(quoted) != std::string::npos) {
            continue;
        }
        if (count > 0U) {
            out += ",";
        }
        out += quoted;
        count++;
    }
    closedir(dir);
}

std::string DeskbotSdMediaOverlay::ListMediaFilesJson(const char* folder_filter, size_t max_items) const {
    return SearchMediaJson("", folder_filter, max_items);
}

std::string DeskbotSdMediaOverlay::SearchMediaJson(const char* query,
                                                   const char* folder_filter,
                                                   size_t max_items) const {
    std::string out = "[";
    if (sd_ == nullptr || !sd_->IsMounted()) {
        out += "]";
        return out;
    }

    struct FolderSpec {
        const char* tag;
        const char* sd_rel_dir;
        const char* prefix;
    };
    static constexpr FolderSpec kFolders[] = {
        {"gifs", "media/gifs", "gifs"},
        {"sprites", "media/sprites", "sprites"},
        {"wallpapers", "media/wallpapers", "wallpapers"},
        {"eyes", "media/eyes", "eyes"},
    };

    const bool all_folders = (folder_filter == nullptr || folder_filter[0] == '\0' ||
                              std::strcmp(folder_filter, "all") == 0);
    size_t count = 0U;
    const size_t cap = std::max<size_t>(1U, max_items);

    // 1. Bilingual tag/category search via /sdcard/media/gifs/gif_index.json when query is given
    if (query != nullptr && query[0] != '\0' &&
        (all_folders || std::strcmp(folder_filter, "gifs") == 0) &&
        sd_->FileExists("media/gifs/gif_index.json")) {
        constexpr size_t kMaxIndexBytes = 131072U;
        uint8_t* idx_buf = static_cast<uint8_t*>(
            heap_caps_malloc(kMaxIndexBytes + 1U, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (idx_buf == nullptr) {
            idx_buf = static_cast<uint8_t*>(std::malloc(kMaxIndexBytes + 1U));
        }
        if (idx_buf != nullptr) {
            size_t read_len = 0U;
            if (sd_->ReadFile("media/gifs/gif_index.json", idx_buf, kMaxIndexBytes, read_len) &&
                read_len > 0U) {
                idx_buf[read_len] = '\0';
                cJSON* root = cJSON_Parse(reinterpret_cast<const char*>(idx_buf));
                if (root != nullptr) {
                    const cJSON* items = cJSON_GetObjectItemCaseSensitive(root, "items");
                    if (cJSON_IsArray(items)) {
                        const cJSON* item = nullptr;
                        cJSON_ArrayForEach(item, items) {
                            if (count >= cap) {
                                break;
                            }
                            const cJSON* p_obj = cJSON_GetObjectItemCaseSensitive(item, "path");
                            const cJSON* t_obj = cJSON_GetObjectItemCaseSensitive(item, "tags");
                            const cJSON* c_obj = cJSON_GetObjectItemCaseSensitive(item, "cat");
                            if (!cJSON_IsString(p_obj) || p_obj->valuestring == nullptr) {
                                continue;
                            }
                            const char* rel = p_obj->valuestring;
                            const char* tags = (cJSON_IsString(t_obj) && t_obj->valuestring) ? t_obj->valuestring : "";
                            const char* cat = (cJSON_IsString(c_obj) && c_obj->valuestring) ? c_obj->valuestring : "";
                            if (!ContainsCI(rel, query) && !ContainsCI(tags, query) && !ContainsCI(cat, query)) {
                                continue;
                            }
                            char sd_rel[128]{};
                            if (!ResolveMediaPath(rel, sd_rel, sizeof(sd_rel))) {
                                continue;
                            }
                            const std::string quoted = std::string("\"") + rel + "\"";
                            if (out.find(quoted) != std::string::npos) {
                                continue;
                            }
                            if (count > 0U) {
                                out += ",";
                            }
                            out += quoted;
                            count++;
                        }
                    }
                    cJSON_Delete(root);
                }
            }
            std::free(idx_buf);
        }
    }

    // 2. Recursive filename scan fallback / supplement across matching folders
    for (const auto& f : kFolders) {
        if (count >= cap) {
            break;
        }
        if (!all_folders && std::strcmp(folder_filter, f.tag) != 0) {
            continue;
        }
        ScanMediaDirRecursive(f.sd_rel_dir, f.prefix, query, 0, out, count, cap);
    }

    out += "]";
    return out;
}

} // namespace deskbot_fw
