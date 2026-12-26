#pragma once

#include "deskbot_sd_storage.h"
#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>

namespace deskbot_fw {

// Dedicated, bounded outbound HTTP downloader for the 11 extracted Graphics V2
// pilot files (~25.27 MB total, zero ZIP extraction on ESP32).
// - Strict safety gate: runs ONLY when V2 is OFF and audio/scene/voice are idle.
// - Allocates a single 4 KiB streaming buffer + optional 8 KiB task stack in PSRAM ONLY.
// - Downloads into /sdcard/media/v2_pilot_stage/, verifies SHA-256 + manifest.json,
//   then moves all 11 files + SHA256SUMS into /sdcard/media/v2_pilot/.
// - Never modifies Library50 (/sdcard/scenarios/, /sdcard/sounds/, /sdcard/music/).
// - Zero HTTP server opened on ESP32.
class DeskbotV2PilotPuller {
public:
    using IdleGuardFn = std::function<bool(std::string& out_reason)>;
    using OnActivatedFn = std::function<void()>;
    using OnRunningChangeFn = std::function<void(bool)>;

    DeskbotV2PilotPuller() = default;
    ~DeskbotV2PilotPuller() = default;

    DeskbotV2PilotPuller(const DeskbotV2PilotPuller&) = delete;
    DeskbotV2PilotPuller& operator=(const DeskbotV2PilotPuller&) = delete;

    void Init(DeskbotSdStorage* sd,
              IdleGuardFn idle_guard,
              OnActivatedFn on_activated,
              OnRunningChangeFn on_running_change = {});
    enum class PackMode : uint8_t { kRaw = 0, kLz4 = 1, kPair = 2, kApproved6 = 3 };
    bool StartPull(const char* base_url, std::string& out_err, bool lz4_pack = false, bool pair_pack = false, bool approved6_pack = false);
    void RequestCancel();
    bool IsRunning() const { return running_.load(std::memory_order_acquire); }
    std::string StatusJson() const;

private:
    static void TaskEntry(void* arg);
    void RunWorker();
    void SetState(const char* state, const char* err, const char* current_file = "");
    bool DownloadToBuffer(const char* url, uint8_t* out_buf, size_t max_len, size_t& out_len, std::string& out_err);
    bool DownloadAndVerifyFile(const char* url,
                               const char* stage_part_path,
                               const char* expected_sha256,
                               uint8_t* stream_buf,
                               size_t& out_bytes,
                               std::string& out_err);
    void CleanupStagingDir(const char* stage_rel, const char* const* allowlist, size_t file_count);

    DeskbotSdStorage* sd_ = nullptr;
    IdleGuardFn idle_guard_{};
    OnActivatedFn on_activated_{};
    OnRunningChangeFn on_running_change_{};

    std::atomic<bool> running_{false};
    std::atomic<bool> cancel_requested_{false};
    std::atomic<bool> stack_in_psram_{false};
    bool target_lz4_ = false;
    bool target_pair_ = false;
    bool target_approved6_ = false;
    mutable std::mutex status_mu_{};
    char base_url_[196]{};
    char state_[24] = "idle";
    char current_file_[32]{};
    char last_error_[96]{};
    uint32_t files_done_ = 0U;
    uint32_t files_total_ = 11U;
    uint64_t bytes_done_ = 0U;
};

}  // namespace deskbot_fw
