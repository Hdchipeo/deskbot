#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <sdmmc_cmd.h>

namespace deskbot_fw {

struct SdStorageInfo {
    bool     mounted = false;
    uint64_t total_bytes = 0;
    uint64_t free_bytes = 0;
    uint32_t clock_khz = 0;
    uint32_t io_error_count = 0;
    char     card_name[16]{};
};

// Thread-safe 1-bit SDMMC storage manager for Waveshare ESP32-S3-Touch-AMOLED-1.75.
// Designed for 24/7 graceful fallback: missing, unformatted, or hot-removed cards never
// crash or block core Deskbot subsystems.
class DeskbotSdStorage {
public:
    DeskbotSdStorage() = default;
    ~DeskbotSdStorage();

    DeskbotSdStorage(const DeskbotSdStorage&) = delete;
    DeskbotSdStorage& operator=(const DeskbotSdStorage&) = delete;

    bool Init();
    void Deinit();

    bool IsMounted() const { return mounted_.load(std::memory_order_acquire); }
    SdStorageInfo GetInfo() const;
    bool RefreshSpaceInfo();

    // Tracks consecutive I/O errors; automatically marks card degraded/unmounted after threshold.
    void ReportIoError();
    void ResetIoErrors();

    // Safely builds an absolute VFS path inside DESKBOT_SD_MOUNT_POINT; rejects "..".
    static bool BuildSafePath(const char* rel_path, char* out, size_t out_sz);

    // Checks if a relative path exists as a regular file.
    bool FileExists(const char* rel_path) const;

    // Reads a bounded file into caller buffer (no heap allocation).
    bool ReadFile(const char* rel_path, uint8_t* out_buf, size_t max_len, size_t& out_read);

    // Atomic write (.tmp -> fflush -> fsync -> fclose -> rename) for power-loss safety.
    bool WriteFileAtomic(const char* rel_path, const void* data, size_t len);

    SemaphoreHandle_t GetIoMutex() const { return io_mutex_; }

private:
    bool EnsureDirectoryTree();
    bool EnsureDir(const char* rel_dir);

    mutable SemaphoreHandle_t io_mutex_ = nullptr;
    sdmmc_card_t* card_ = nullptr;
    std::atomic<bool> mounted_{false};
    std::atomic<uint32_t> consecutive_io_errors_{0};
    SdStorageInfo info_{};
};

} // namespace deskbot_fw
