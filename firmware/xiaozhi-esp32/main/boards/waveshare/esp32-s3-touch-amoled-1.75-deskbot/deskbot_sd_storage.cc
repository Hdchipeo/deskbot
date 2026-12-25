#include "deskbot_sd_storage.h"
#include "config.h"

#include <driver/gpio.h>
#include <driver/sdmmc_host.h>
#include <esp_log.h>
#include <esp_vfs_fat.h>
#include <freertos/task.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>

namespace deskbot_fw {

namespace {

constexpr const char* kTag = "DeskbotSD";
constexpr uint32_t kMaxConsecutiveIoErrors = 5U;

constexpr const char* kStandardDirs[] = {
    "covercache",
    "config",
    "scenarios",
    "scenarios/conversation",
    "scenarios/daily",
    "scenarios/emotion_expr",
    "scenarios/games",
    "scenarios/holiday",
    "scenarios/mood",
    "scenarios/music",
    "scenarios/custom",
    "sounds",
    "sounds/packs",
    "sounds/alarms",
    "sounds/relax",
    "sounds/notify",
    "sounds/sfx",
    "sounds/voice",
    "music",
    "media",
    "media/eyes",
    "media/eyes/overlays",
    "media/sprites",
    "media/sprites/neon",
    "media/sprites/pixel",
    "media/sprites/kawaii",
    "media/sprites/flat",
    "media/sprites/scifi",
    "media/gifs",
    "media/gifs/meme",
    "media/gifs/bg",
    "media/gifs/explain",
    "media/gifs/emotion",
    "media/gifs/holiday",
    "media/wallpapers",
    "models",
    "fonts",
    "firmware",
    "recordings",
    "backup",
    "logs",
};

} // namespace

DeskbotSdStorage::~DeskbotSdStorage() {
    Deinit();
    if (io_mutex_ != nullptr) {
        vSemaphoreDelete(io_mutex_);
        io_mutex_ = nullptr;
    }
}

bool DeskbotSdStorage::Init() {
    if (mounted_.load(std::memory_order_acquire)) {
        return true;
    }
    if (io_mutex_ == nullptr) {
        io_mutex_ = xSemaphoreCreateMutex();
        if (io_mutex_ == nullptr) {
            ESP_LOGE(kTag, "Failed to create SD I/O mutex");
            return false;
        }
    }

    // Drive D3/CS (GPIO41) HIGH with pull-up before SDMMC init so cards don't latch into SPI mode.
    gpio_config_t d3_cfg = {};
    d3_cfg.pin_bit_mask = (1ULL << static_cast<uint32_t>(DESKBOT_SDMMC_D3_GPIO));
    d3_cfg.mode = GPIO_MODE_OUTPUT;
    d3_cfg.pull_up_en = GPIO_PULLUP_ENABLE;
    d3_cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
    d3_cfg.intr_type = GPIO_INTR_DISABLE;
    if (gpio_config(&d3_cfg) == ESP_OK) {
        gpio_set_level(DESKBOT_SDMMC_D3_GPIO, 1);
    }
    vTaskDelay(pdMS_TO_TICKS(5));

    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.max_freq_khz = SDMMC_FREQ_DEFAULT; // 20 MHz conservative default for 24/7 stability
    // Bound transient DMA bounce allocation for PSRAM reads/writes to 4 KiB (8 sectors, matching FATFS sector size).
    host.unaligned_multi_block_rw_max_chunk_size = 8;

    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.width = 1;
    slot.clk = DESKBOT_SDMMC_CLK_GPIO;
    slot.cmd = DESKBOT_SDMMC_CMD_GPIO;
    slot.d0 = DESKBOT_SDMMC_D0_GPIO;
    slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;

    const esp_vfs_fat_sdmmc_mount_config_t mount_cfg = {
        .format_if_mount_failed = false,
        .max_files = 12,
        .allocation_unit_size = 32 * 1024,
        .disk_status_check_enable = false,
        .use_one_fat = false,
    };

    sdmmc_card_t* mounted_card = nullptr;
    const esp_err_t ret = esp_vfs_fat_sdmmc_mount(
        DESKBOT_SD_MOUNT_POINT, &host, &slot, &mount_cfg, &mounted_card);
    if (ret != ESP_OK || mounted_card == nullptr) {
        ESP_LOGW(kTag, "microSD unavailable (%s) — running in Flash Fallback mode",
                 esp_err_to_name(ret));
        card_ = nullptr;
        info_ = SdStorageInfo{};
        mounted_.store(false, std::memory_order_release);
        return false;
    }

    card_ = mounted_card;
    info_ = SdStorageInfo{};
    info_.mounted = true;
    info_.clock_khz = card_->max_freq_khz;
    std::snprintf(info_.card_name, sizeof(info_.card_name), "%s", card_->cid.name);
    mounted_.store(true, std::memory_order_release);
    consecutive_io_errors_.store(0U, std::memory_order_release);

    RefreshSpaceInfo();
    EnsureDirectoryTree();

    ESP_LOGI(kTag, "microSD mounted at %s | card='%s' | freq=%lu kHz | total=%llu MB | free=%llu MB",
             DESKBOT_SD_MOUNT_POINT,
             info_.card_name,
             static_cast<unsigned long>(info_.clock_khz),
             static_cast<unsigned long long>(info_.total_bytes / (1024ULL * 1024ULL)),
             static_cast<unsigned long long>(info_.free_bytes / (1024ULL * 1024ULL)));
    return true;
}

void DeskbotSdStorage::Deinit() {
    if (!mounted_.load(std::memory_order_acquire)) {
        return;
    }
    if (io_mutex_ != nullptr) {
        xSemaphoreTake(io_mutex_, pdMS_TO_TICKS(500));
    }
    if (card_ != nullptr) {
        esp_vfs_fat_sdcard_unmount(DESKBOT_SD_MOUNT_POINT, card_);
        card_ = nullptr;
    }
    mounted_.store(false, std::memory_order_release);
    info_.mounted = false;
    if (io_mutex_ != nullptr) {
        xSemaphoreGive(io_mutex_);
    }
    ESP_LOGI(kTag, "microSD safely unmounted");
}

bool DeskbotSdStorage::RefreshSpaceInfo() {
    if (!mounted_.load(std::memory_order_acquire)) {
        return false;
    }
    uint64_t total_b = 0;
    uint64_t free_b = 0;
    if (io_mutex_ != nullptr && xSemaphoreTake(io_mutex_, pdMS_TO_TICKS(200)) == pdTRUE) {
        const esp_err_t err = esp_vfs_fat_info(DESKBOT_SD_MOUNT_POINT, &total_b, &free_b);
        if (err == ESP_OK) {
            info_.total_bytes = total_b;
            info_.free_bytes = free_b;
        }
        xSemaphoreGive(io_mutex_);
        return err == ESP_OK;
    }
    return false;
}

SdStorageInfo DeskbotSdStorage::GetInfo() const {
    SdStorageInfo out{};
    if (io_mutex_ != nullptr && xSemaphoreTake(io_mutex_, pdMS_TO_TICKS(100)) == pdTRUE) {
        out = info_;
        out.mounted = mounted_.load(std::memory_order_acquire);
        out.io_error_count = consecutive_io_errors_.load(std::memory_order_acquire);
        xSemaphoreGive(io_mutex_);
    } else {
        out.mounted = mounted_.load(std::memory_order_acquire);
        out.io_error_count = consecutive_io_errors_.load(std::memory_order_acquire);
    }
    return out;
}

void DeskbotSdStorage::ReportIoError() {
    const uint32_t errs = consecutive_io_errors_.fetch_add(1U, std::memory_order_acq_rel) + 1U;
    info_.io_error_count = errs;
    if (errs >= kMaxConsecutiveIoErrors && mounted_.load(std::memory_order_acquire)) {
        ESP_LOGE(kTag, "microSD reached %lu consecutive I/O errors — degrading to Flash Fallback",
                 static_cast<unsigned long>(errs));
        mounted_.store(false, std::memory_order_release);
        info_.mounted = false;
    }
}

void DeskbotSdStorage::ResetIoErrors() {
    consecutive_io_errors_.store(0U, std::memory_order_release);
    info_.io_error_count = 0U;
}

bool DeskbotSdStorage::BuildSafePath(const char* rel_path, char* out, size_t out_sz) {
    if (rel_path == nullptr || rel_path[0] == '\0' || out == nullptr || out_sz < 16U) {
        return false;
    }
    if (std::strstr(rel_path, "..") != nullptr) {
        return false;
    }
    const char* trimmed = rel_path;
    constexpr const char* kPrefix = DESKBOT_SD_MOUNT_POINT "/";
    const size_t prefix_len = std::strlen(kPrefix);
    if (std::strncmp(trimmed, kPrefix, prefix_len) == 0) {
        trimmed += prefix_len;
    }
    while (*trimmed == '/') {
        ++trimmed;
    }
    if (*trimmed == '\0') {
        return false;
    }
    const int n = std::snprintf(out, out_sz, "%s/%s", DESKBOT_SD_MOUNT_POINT, trimmed);
    return (n > 0) && (static_cast<size_t>(n) < out_sz);
}

bool DeskbotSdStorage::FileExists(const char* rel_path) const {
    if (!mounted_.load(std::memory_order_acquire)) {
        return false;
    }
    char full_path[160]{};
    if (!BuildSafePath(rel_path, full_path, sizeof(full_path))) {
        return false;
    }
    struct stat st{};
    if (stat(full_path, &st) != 0) {
        return false;
    }
    return S_ISREG(st.st_mode);
}

bool DeskbotSdStorage::ReadFile(const char* rel_path, uint8_t* out_buf, size_t max_len, size_t& out_read) {
    out_read = 0U;
    if (!mounted_.load(std::memory_order_acquire) || out_buf == nullptr || max_len == 0U) {
        return false;
    }
    char full_path[160]{};
    if (!BuildSafePath(rel_path, full_path, sizeof(full_path))) {
        return false;
    }
    if (io_mutex_ == nullptr || xSemaphoreTake(io_mutex_, pdMS_TO_TICKS(300)) != pdTRUE) {
        return false;
    }
    bool ok = false;
    FILE* f = std::fopen(full_path, "rb");
    if (f != nullptr) {
        const size_t n = std::fread(out_buf, 1U, max_len, f);
        const bool read_err = (std::ferror(f) != 0);
        std::fclose(f);
        if (!read_err && n > 0U) {
            out_read = n;
            ok = true;
            ResetIoErrors();
        } else if (read_err) {
            ReportIoError();
        }
    }
    xSemaphoreGive(io_mutex_);
    return ok;
}

bool DeskbotSdStorage::WriteFileAtomic(const char* rel_path, const void* data, size_t len) {
    if (!mounted_.load(std::memory_order_acquire) || data == nullptr || len == 0U) {
        return false;
    }
    char full_path[160]{};
    char tmp_path[168]{};
    if (!BuildSafePath(rel_path, full_path, sizeof(full_path))) {
        return false;
    }
    const int tn = std::snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", full_path);
    if (tn <= 0 || static_cast<size_t>(tn) >= sizeof(tmp_path)) {
        return false;
    }
    if (io_mutex_ == nullptr || xSemaphoreTake(io_mutex_, pdMS_TO_TICKS(500)) != pdTRUE) {
        return false;
    }

    bool ok = false;
    FILE* f = std::fopen(tmp_path, "wb");
    if (f != nullptr) {
        const size_t written = std::fwrite(data, 1U, len, f);
        std::fflush(f);
        fsync(fileno(f));
        std::fclose(f);
        if (written == len) {
            std::remove(full_path);
            if (std::rename(tmp_path, full_path) == 0) {
                ok = true;
                ResetIoErrors();
            } else {
                std::remove(tmp_path);
                ReportIoError();
            }
        } else {
            std::remove(tmp_path);
            ReportIoError();
        }
    } else {
        ReportIoError();
    }

    xSemaphoreGive(io_mutex_);
    return ok;
}

bool DeskbotSdStorage::EnsureDir(const char* rel_dir) {
    char full_path[160]{};
    if (!BuildSafePath(rel_dir, full_path, sizeof(full_path))) {
        return false;
    }
    struct stat st{};
    if (stat(full_path, &st) == 0) {
        return S_ISDIR(st.st_mode);
    }
    if (mkdir(full_path, 0775) == 0 || errno == EEXIST) {
        return true;
    }
    ESP_LOGW(kTag, "Failed to create dir %s (errno=%d)", full_path, errno);
    return false;
}

bool DeskbotSdStorage::EnsureDirectoryTree() {
    bool all_ok = true;
    for (const char* d : kStandardDirs) {
        if (!EnsureDir(d)) {
            all_ok = false;
        }
    }
    return all_ok;
}

} // namespace deskbot_fw
