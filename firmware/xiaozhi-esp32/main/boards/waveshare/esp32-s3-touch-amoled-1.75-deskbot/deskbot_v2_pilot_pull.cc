#include "deskbot_v2_pilot_pull.h"

#include "deskbot_nga1_reader.h"
#include "deskbot_sd_http.h"
#include "deskbot_v2_pilot_pull_spec.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <psa/crypto.h>
#include <sys/stat.h>

namespace deskbot_fw {

namespace {

constexpr const char* kTag = "DeskbotV2Pull";
constexpr size_t kStreamBufBytes = 4096U;
constexpr size_t kTaskStackBytes = 8192U;
constexpr size_t kMinPsramFreeForPull = 128U * 1024U;
constexpr size_t kMinPsramLargestForPull = 32U * 1024U;
constexpr size_t kMinDmaFreeForPull = 16U * 1024U; // Calibrated against 180s DB-001 OFF baseline (19.5..22.2 KiB)
constexpr const char* kMediaDir = "media";
constexpr const char* kStageRel = "media/v2_pilot_stage";
constexpr const char* kLiveRel = "media/v2_pilot";
constexpr const char* kStageLz4Rel = "media/v2_pilot_lz4_stage";
constexpr const char* kLiveLz4Rel = "media/v2_pilot_lz4";
constexpr const char* kStagePairRel = "media/v2_pilot_pair_stage";
constexpr const char* kLivePairRel = "media/v2_pilot_pair";
constexpr const char* kStageApproved6Rel = "media/v2_approved6_stage";
constexpr const char* kLiveApproved6Rel = "media/v2_approved6";
constexpr const char* kPrevApproved6Rel = "media/v2_approved6_prev";

struct ScopedSdLock {
    SemaphoreHandle_t mtx = nullptr;
    bool locked = false;
    ScopedSdLock(SemaphoreHandle_t m, TickType_t wait_ticks = pdMS_TO_TICKS(1500)) : mtx(m) {
        if (mtx != nullptr) {
            locked = (xSemaphoreTake(mtx, wait_ticks) == pdTRUE);
        }
    }
    ~ScopedSdLock() {
        if (locked && mtx != nullptr) {
            xSemaphoreGive(mtx);
        }
    }
};

bool EnsureRelDir(const char* rel_dir) {
    char abs_dir[160]{};
    if (!DeskbotSdStorage::BuildSafePath(rel_dir, abs_dir, sizeof(abs_dir))) {
        return false;
    }
    struct stat st{};
    if (stat(abs_dir, &st) == 0) {
        return S_ISDIR(st.st_mode);
    }
    return (mkdir(abs_dir, 0775) == 0) || (errno == EEXIST);
}

void RemoveRelQuiet(const char* rel_path) {
    char abs_path[180]{};
    if (DeskbotSdStorage::BuildSafePath(rel_path, abs_path, sizeof(abs_path))) {
        std::remove(abs_path);
    }
}

void FormatSha256Hex(const uint8_t digest[32], char out[65]) {
    for (size_t i = 0; i < 32U; ++i) {
        std::snprintf(out + i * 2U, 3U, "%02x", static_cast<unsigned>(digest[i]));
    }
    out[64] = '\0';
}

}  // namespace

void DeskbotV2PilotPuller::Init(DeskbotSdStorage* sd,
                                IdleGuardFn idle_guard,
                                OnActivatedFn on_activated,
                                OnRunningChangeFn on_running_change) {
    sd_ = sd;
    idle_guard_ = std::move(idle_guard);
    on_activated_ = std::move(on_activated);
    on_running_change_ = std::move(on_running_change);
}

void DeskbotV2PilotPuller::SetState(const char* state, const char* err, const char* current_file) {
    std::lock_guard<std::mutex> lock(status_mu_);
    std::snprintf(state_, sizeof(state_), "%s", state ? state : "");
    std::snprintf(last_error_, sizeof(last_error_), "%s", err ? err : "");
    std::snprintf(current_file_, sizeof(current_file_), "%s", current_file ? current_file : "");
}

std::string DeskbotV2PilotPuller::StatusJson() const {
    std::lock_guard<std::mutex> lock(status_mu_);
    char buf[384]{};
    std::snprintf(buf, sizeof(buf),
                  "{\"running\":%s,\"state\":\"%s\",\"files_done\":%lu,\"files_total\":%lu,"
                  "\"bytes_done\":%llu,\"current_file\":\"%s\",\"last_error\":\"%s\"}",
                  running_.load(std::memory_order_acquire) ? "true" : "false",
                  state_,
                  static_cast<unsigned long>(files_done_),
                  static_cast<unsigned long>(files_total_),
                  static_cast<unsigned long long>(bytes_done_),
                  current_file_,
                  last_error_);
    return std::string(buf);
}

void DeskbotV2PilotPuller::RequestCancel() {
    cancel_requested_.store(true, std::memory_order_release);
}

bool DeskbotV2PilotPuller::StartPull(const char* base_url, std::string& out_err, bool lz4_pack, bool pair_pack, bool approved6_pack) {
    if (running_.load(std::memory_order_acquire)) {
        out_err = "pull_already_running";
        return false;
    }
    char clean_url[196]{};
    if (!deskbot::ValidatePilotBaseUrl(base_url, clean_url, sizeof(clean_url))) {
        out_err = "invalid_or_disallowed_url";
        SetState("failed", out_err.c_str());
        return false;
    }
    if (sd_ == nullptr || !sd_->IsMounted()) {
        out_err = "sd_not_mounted";
        SetState("failed", out_err.c_str());
        return false;
    }
    sd_->RefreshSpaceInfo();
    const auto info = sd_->GetInfo();
    if (info.free_bytes < deskbot::kV2PilotMinFreeSdBytes) {
        out_err = "sd_insufficient_space_40mb";
        SetState("failed", out_err.c_str());
        return false;
    }
    const size_t psram_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    const size_t psram_largest = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
    const size_t dma_free = heap_caps_get_free_size(MALLOC_CAP_DMA);
    if (psram_free < kMinPsramFreeForPull ||
        psram_largest < kMinPsramLargestForPull ||
        dma_free < kMinDmaFreeForPull) {
        out_err = "psram_or_dma_low";
        SetState("failed", out_err.c_str());
        ESP_LOGW(kTag, "Pull admission denied: psram=%lu largest=%lu dma=%lu",
                 static_cast<unsigned long>(psram_free),
                 static_cast<unsigned long>(psram_largest),
                 static_cast<unsigned long>(dma_free));
        return false;
    }
    if (idle_guard_) {
        std::string busy_reason;
        if (!idle_guard_(busy_reason)) {
            out_err = busy_reason.empty() ? "system_not_idle" : busy_reason;
            SetState("failed", out_err.c_str());
            return false;
        }
    }

    {
        std::lock_guard<std::mutex> lock(status_mu_);
        std::snprintf(base_url_, sizeof(base_url_), "%s", clean_url);
        target_approved6_ = approved6_pack;
        target_pair_ = (!approved6_pack && pair_pack);
        target_lz4_ = (!approved6_pack && !pair_pack && lz4_pack);
        files_done_ = 0U;
        files_total_ = static_cast<uint32_t>(
            approved6_pack ? deskbot::kV2Approved6FileCount
                           : (pair_pack ? deskbot::kV2PilotPairFileCount : deskbot::kV2PilotFileCount));
        bytes_done_ = 0U;
        std::snprintf(state_, sizeof(state_), "%s", "starting");
        current_file_[0] = '\0';
        last_error_[0] = '\0';
    }

    cancel_requested_.store(false, std::memory_order_release);
    running_.store(true, std::memory_order_release);
    if (on_running_change_) {
        on_running_change_(true);
    }
    TaskHandle_t task = nullptr;
    BaseType_t rc = pdFAIL;
    stack_in_psram_.store(false, std::memory_order_release);
#if CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY
    // Set BEFORE task creation so Core 0 cannot observe a stale false flag.
    stack_in_psram_.store(true, std::memory_order_release);
    rc = xTaskCreatePinnedToCoreWithCaps(
        TaskEntry,
        "v2_pilot_pull",
        kTaskStackBytes,
        this,
        2,
        &task,
        0,
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (rc != pdPASS || task == nullptr) {
        stack_in_psram_.store(false, std::memory_order_release);
    }
#endif
    if (rc != pdPASS || task == nullptr) {
        stack_in_psram_.store(false, std::memory_order_release);
        rc = xTaskCreatePinnedToCore(TaskEntry, "v2_pilot_pull", kTaskStackBytes, this, 2, &task, 0);
    }
    if (rc != pdPASS || task == nullptr) {
        running_.store(false, std::memory_order_release);
        if (on_running_change_) {
            on_running_change_(false);
        }
        out_err = "task_create_failed";
        SetState("failed", out_err.c_str());
        return false;
    }
    ESP_LOGI(kTag, "Started pilot pull from %s (stack=%s)", clean_url,
             stack_in_psram_.load(std::memory_order_acquire) ? "psram" : "sram");
    return true;
}

void DeskbotV2PilotPuller::TaskEntry(void* arg) {
    auto* self = static_cast<DeskbotV2PilotPuller*>(arg);
    const bool psram_stack = self->stack_in_psram_.load(std::memory_order_acquire);
    self->RunWorker();
    self->running_.store(false, std::memory_order_release);
#if CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY
    if (psram_stack) {
        vTaskDeleteWithCaps(nullptr);
    } else {
        vTaskDelete(nullptr);
    }
#else
    (void)psram_stack;
    vTaskDelete(nullptr);
#endif
}

bool DeskbotV2PilotPuller::DownloadToBuffer(const char* url,
                                            uint8_t* out_buf,
                                            size_t max_len,
                                            size_t& out_len,
                                            std::string& out_err) {
    out_len = 0U;
    SdTransferHttp http(url);
    if (!http.Ready()) {
        out_err = "http_init_failed";
        return false;
    }
    http.SetTimeout(30000);
    http.SetHeader("Connection", "close");
    if (auto op = http.Open("GET", url); !op) {
        out_err = "http_open_failed";
        return false;
    }
    auto status = http.GetStatusCode();
    if (!status || *status != 200) {
        http.Close();
        out_err = "http_status_not_200";
        return false;
    }
    while (true) {
        auto r = http.Read(reinterpret_cast<char*>(out_buf + out_len), max_len - out_len);
        if (!r) {
            http.Close();
            out_err = "http_read_failed";
            return false;
        }
        if (*r <= 0) {
            break;
        }
        out_len += static_cast<size_t>(*r);
        if (out_len >= max_len) {
            http.Close();
            out_err = "sums_too_large";
            return false;
        }
    }
    http.Close();
    if (out_len == 0U) {
        out_err = "sums_empty";
        return false;
    }
    out_buf[out_len] = '\0';
    return true;
}

bool DeskbotV2PilotPuller::DownloadAndVerifyFile(const char* url,
                                                 const char* stage_part_rel,
                                                 const char* expected_sha256,
                                                 uint8_t* stream_buf,
                                                 size_t& out_bytes,
                                                 std::string& out_err) {
    out_bytes = 0U;
    SemaphoreHandle_t sd_mtx = sd_->GetIoMutex();
    if (sd_mtx == nullptr) {
        out_err = "sd_mutex_missing";
        return false;
    }

    char abs_part[180]{};
    if (!DeskbotSdStorage::BuildSafePath(stage_part_rel, abs_part, sizeof(abs_part))) {
        out_err = "bad_stage_path";
        return false;
    }

    SdTransferHttp http(url);
    if (!http.Ready()) {
        out_err = "http_init_failed";
        return false;
    }
    http.SetTimeout(30000);
    http.SetHeader("Connection", "close");
    if (auto op = http.Open("GET", url); !op) {
        out_err = "http_open_failed";
        return false;
    }
    auto status = http.GetStatusCode();
    if (!status || *status != 200) {
        http.Close();
        out_err = "http_status_not_200";
        return false;
    }

    FILE* fp = nullptr;
    {
        ScopedSdLock lk(sd_mtx);
        if (lk.locked) {
            fp = std::fopen(abs_part, "wb");
        }
    }
    if (fp == nullptr) {
        http.Close();
        out_err = "fopen_part_failed";
        return false;
    }

    psa_hash_operation_t hash_op = PSA_HASH_OPERATION_INIT;
    bool ok = (psa_hash_setup(&hash_op, PSA_ALG_SHA_256) == PSA_SUCCESS);
    if (!ok) {
        out_err = "sha_setup_failed";
    }

    size_t chunk_counter = 0U;
    while (ok) {
        auto r = http.Read(reinterpret_cast<char*>(stream_buf), kStreamBufBytes);
        if (!r) {
            ok = false;
            out_err = "http_read_failed";
            break;
        }
        const int n = *r;
        if (n <= 0) {
            break;
        }
        if (out_bytes + static_cast<size_t>(n) > deskbot::kV2PilotMaxSingleFileBytes) {
            ok = false;
            out_err = "file_exceeds_12mb_cap";
            break;
        }
        bool wr_ok = false;
        {
            ScopedSdLock lk(sd_mtx);
            wr_ok = lk.locked && (std::fwrite(stream_buf, 1, static_cast<size_t>(n), fp) == static_cast<size_t>(n));
        }
        if (!wr_ok) {
            ok = false;
            out_err = "sd_write_failed";
            break;
        }
        if (psa_hash_update(&hash_op, stream_buf, static_cast<size_t>(n)) != PSA_SUCCESS) {
            ok = false;
            out_err = "sha_update_failed";
            break;
        }
        out_bytes += static_cast<size_t>(n);
        {
            std::lock_guard<std::mutex> sl(status_mu_);
            bytes_done_ += static_cast<uint64_t>(n);
        }
        if ((++chunk_counter & 0x0FU) == 0U) {
            if (cancel_requested_.load(std::memory_order_acquire)) {
                ok = false;
                out_err = "cancelled";
                break;
            }
            if (idle_guard_) {
                std::string busy;
                if (!idle_guard_(busy)) {
                    ok = false;
                    out_err = busy.empty() ? "system_busy" : busy;
                    break;
                }
            }
            vTaskDelay(1);
        }
    }

    {
        ScopedSdLock lk(sd_mtx, pdMS_TO_TICKS(2500));
        std::fflush(fp);
        std::fclose(fp);
    }
    http.Close();

    uint8_t digest[32]{};
    size_t digest_len = 0U;
    if (ok) {
        if (psa_hash_finish(&hash_op, digest, sizeof(digest), &digest_len) != PSA_SUCCESS || digest_len != 32U) {
            ok = false;
            out_err = "sha_finish_failed";
        }
    } else {
        psa_hash_abort(&hash_op);
    }

    if (ok) {
        char actual_hex[65]{};
        FormatSha256Hex(digest, actual_hex);
        if (std::strcmp(actual_hex, expected_sha256) != 0) {
            ok = false;
            out_err = "sha256_mismatch";
            ESP_LOGE(kTag, "SHA256 mismatch: expected=%.12s... actual=%.12s...", expected_sha256, actual_hex);
        }
    }

    if (!ok) {
        ScopedSdLock lk(sd_mtx, pdMS_TO_TICKS(1500));
        std::remove(abs_part);
    }
    return ok;
}

void DeskbotV2PilotPuller::CleanupStagingDir(const char* stage_rel, const char* const* allowlist, size_t file_count) {
    if (sd_ == nullptr || !sd_->IsMounted() || stage_rel == nullptr || !allowlist) return;
    SemaphoreHandle_t sd_mtx = sd_->GetIoMutex();
    ScopedSdLock lk(sd_mtx, pdMS_TO_TICKS(2000));
    if (!lk.locked) return;
    char rel[96]{};
    for (size_t i = 0; i < file_count; ++i) {
        std::snprintf(rel, sizeof(rel), "%s/%s.part", stage_rel, allowlist[i]);
        RemoveRelQuiet(rel);
        std::snprintf(rel, sizeof(rel), "%s/%s", stage_rel, allowlist[i]);
        RemoveRelQuiet(rel);
    }
    std::snprintf(rel, sizeof(rel), "%s/SHA256SUMS", stage_rel);
    RemoveRelQuiet(rel);
    char abs_stage[160]{};
    if (DeskbotSdStorage::BuildSafePath(stage_rel, abs_stage, sizeof(abs_stage))) {
        rmdir(abs_stage);
    }
}

void DeskbotV2PilotPuller::RunWorker() {
    struct RunningGuard {
        DeskbotV2PilotPuller* self;
        ~RunningGuard() {
            if (self->on_running_change_) {
                self->on_running_change_(false);
            }
        }
    } running_guard{this};

    struct WorkScratch {
        char base[196]{};
        char url[280]{};
        char parse_err[64]{};
        char part_rel[96]{};
        char dst_rel[96]{};
        char abs_part[180]{};
        char abs_dst[180]{};
        char abs_mf[180]{};
        char mf_err[96]{};
        char abs_sums[180]{};
        char abs_stage[160]{};
        deskbot::PilotFileHash hashes[deskbot::kV2Approved6FileCount]{};
        deskbot::NgaPackManifest mf{};
        uint8_t buf[kStreamBufBytes + 1U]{};
    };

    // Single PSRAM-only scratch allocation keeps task stack frame < 256 B (zero internal/DMA SRAM cost).
    auto* ws = static_cast<WorkScratch*>(
        heap_caps_calloc(1U, sizeof(WorkScratch), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (ws == nullptr) {
        SetState("failed", "psram_buf_oom");
        return;
    }
    struct FreeScratch {
        WorkScratch* p;
        ~FreeScratch() { heap_caps_free(p); }
    } guard{ws};

    bool is_lz4 = false;
    bool is_pair = false;
    bool is_approved6 = false;
    {
        std::lock_guard<std::mutex> lock(status_mu_);
        std::snprintf(ws->base, sizeof(ws->base), "%s", base_url_);
        is_approved6 = target_approved6_;
        is_pair = target_pair_;
        is_lz4 = target_lz4_;
    }
    const char* stage_rel = is_approved6 ? kStageApproved6Rel
                                         : (is_pair ? kStagePairRel : (is_lz4 ? kStageLz4Rel : kStageRel));
    const char* live_rel = is_approved6 ? kLiveApproved6Rel
                                        : (is_pair ? kLivePairRel : (is_lz4 ? kLiveLz4Rel : kLiveRel));
    const char* const* allowlist = is_approved6 ? deskbot::kV2Approved6Allowlist
                                                : (is_pair ? deskbot::kV2PilotPairAllowlist : deskbot::kV2PilotAllowlist);
    const size_t file_count = is_approved6 ? deskbot::kV2Approved6FileCount
                                           : (is_pair ? deskbot::kV2PilotPairFileCount : deskbot::kV2PilotFileCount);
    const deskbot::PilotTrustedEntry* trusted_tbl =
        is_approved6 ? deskbot::kV2Approved6TrustedFiles
                     : (is_pair ? deskbot::kV2PilotPairTrustedFiles
                                : (is_lz4 ? deskbot::kV2PilotLz4TrustedFiles : deskbot::kV2PilotTrustedFiles));
    const char* pack_label = is_approved6 ? "approved6" : (is_pair ? "pair" : (is_lz4 ? "lz4" : "raw"));
    const uint32_t expected_scenes = is_approved6 ? 6U : 3U;

    SetState("fetching_sums", "", "SHA256SUMS");
    std::snprintf(ws->url, sizeof(ws->url), "%s/SHA256SUMS", ws->base);
    size_t sums_len = 0U;
    std::string err;
    if (!DownloadToBuffer(ws->url, ws->buf, deskbot::kV2PilotMaxSumsBytes, sums_len, err)) {
        SetState("failed", err.c_str(), "SHA256SUMS");
        ESP_LOGW(kTag, "Failed to fetch SHA256SUMS: %s", err.c_str());
        return;
    }

    if (!deskbot::ParseAndVerifyPilotSha256SumsN(reinterpret_cast<const char*>(ws->buf), sums_len,
                                                 allowlist, file_count, trusted_tbl,
                                                 ws->hashes, ws->parse_err, sizeof(ws->parse_err))) {
        SetState("failed", ws->parse_err, "SHA256SUMS");
        ESP_LOGW(kTag, "Invalid SHA256SUMS (pack=%s): %s", pack_label, ws->parse_err);
        return;
    }
    const std::string sums_copy(reinterpret_cast<const char*>(ws->buf), sums_len);

    // Prepare isolated staging directory (never touches Library50 or live packs during transfer).
    CleanupStagingDir(stage_rel, allowlist, file_count);
    {
        ScopedSdLock lk(sd_->GetIoMutex(), pdMS_TO_TICKS(2000));
        if (!lk.locked || !EnsureRelDir(kMediaDir) || !EnsureRelDir(stage_rel)) {
            SetState("failed", "mkdir_stage_failed");
            return;
        }
    }

    uint64_t total_ok_bytes = 0ULL;
    for (size_t i = 0; i < file_count; ++i) {
        if (cancel_requested_.load(std::memory_order_acquire)) {
            CleanupStagingDir(stage_rel, allowlist, file_count);
            SetState("cancelled", "cancelled", ws->hashes[i].name);
            ESP_LOGW(kTag, "Pilot pull cancelled before %s", ws->hashes[i].name);
            return;
        }
        if (idle_guard_) {
            std::string busy;
            if (!idle_guard_(busy)) {
                CleanupStagingDir(stage_rel, allowlist, file_count);
                SetState("aborted", busy.empty() ? "system_busy" : busy.c_str(), ws->hashes[i].name);
                ESP_LOGW(kTag, "Pilot pull aborted before %s: %s", ws->hashes[i].name, busy.c_str());
                return;
            }
        }

        SetState("downloading", "", ws->hashes[i].name);
        std::snprintf(ws->url, sizeof(ws->url), "%s/%s", ws->base, ws->hashes[i].name);
        std::snprintf(ws->part_rel, sizeof(ws->part_rel), "%s/%s.part", stage_rel, ws->hashes[i].name);
        std::snprintf(ws->dst_rel, sizeof(ws->dst_rel), "%s/%s", stage_rel, ws->hashes[i].name);

        size_t got = 0U;
        if (!DownloadAndVerifyFile(ws->url, ws->part_rel, ws->hashes[i].sha256, ws->buf, got, err)) {
            CleanupStagingDir(stage_rel, allowlist, file_count);
            const char* fail_state = (err == "cancelled") ? "cancelled" :
                                     ((err == "v2_must_be_off" || err == "audio_busy" || err == "scenario_busy" || err == "device_not_idle" || err == "system_busy") ? "aborted" : "failed");
            SetState(fail_state, err.c_str(), ws->hashes[i].name);
            ESP_LOGW(kTag, "Pilot file stopped (%s, state=%s): %s", ws->hashes[i].name, fail_state, err.c_str());
            return;
        }

        if (!DeskbotSdStorage::BuildSafePath(ws->part_rel, ws->abs_part, sizeof(ws->abs_part)) ||
            !DeskbotSdStorage::BuildSafePath(ws->dst_rel, ws->abs_dst, sizeof(ws->abs_dst))) {
            CleanupStagingDir(stage_rel, allowlist, file_count);
            SetState("failed", "bad_rename_path", ws->hashes[i].name);
            return;
        }
        bool ren_ok = false;
        {
            ScopedSdLock lk(sd_->GetIoMutex(), pdMS_TO_TICKS(1500));
            if (lk.locked) {
                std::remove(ws->abs_dst);
                ren_ok = (std::rename(ws->abs_part, ws->abs_dst) == 0);
            }
        }
        if (!ren_ok) {
            CleanupStagingDir(stage_rel, allowlist, file_count);
            SetState("failed", "stage_rename_failed", ws->hashes[i].name);
            return;
        }

        total_ok_bytes += static_cast<uint64_t>(got);
        if (is_approved6 && total_ok_bytes > deskbot::kV2Approved6MaxTotalBytes) {
            CleanupStagingDir(stage_rel, allowlist, file_count);
            SetState("failed", "approved6_size_cap_exceeded", ws->hashes[i].name);
            return;
        }
        {
            std::lock_guard<std::mutex> lock(status_mu_);
            files_done_ = static_cast<uint32_t>(i + 1U);
        }
        ESP_LOGI(kTag, "[%u/%u] %s OK (%lu B, sha=%.12s...)",
                 static_cast<unsigned>(i + 1U),
                 static_cast<unsigned>(file_count),
                 ws->hashes[i].name,
                 static_cast<unsigned long>(got),
                 ws->hashes[i].sha256);
    }

    // Save verified SHA256SUMS inside staging dir
    {
        std::snprintf(ws->dst_rel, sizeof(ws->dst_rel), "%s/SHA256SUMS", stage_rel);
        ScopedSdLock lk(sd_->GetIoMutex(), pdMS_TO_TICKS(2000));
        bool sums_ok = lk.locked && DeskbotSdStorage::BuildSafePath(ws->dst_rel, ws->abs_sums, sizeof(ws->abs_sums));
        if (sums_ok) {
            FILE* sfp = std::fopen(ws->abs_sums, "wb");
            sums_ok = (sfp != nullptr) &&
                      (std::fwrite(sums_copy.data(), 1, sums_copy.size(), sfp) == sums_copy.size());
            if (sfp != nullptr) {
                std::fflush(sfp);
                std::fclose(sfp);
            }
        }
        if (!sums_ok) {
            CleanupStagingDir(stage_rel, allowlist, file_count);
            SetState("failed", "write_sums_failed");
            return;
        }
    }

    // Validate staged manifest.json before activating pack!
    SetState("validating", "", "manifest.json");
    {
        std::snprintf(ws->dst_rel, sizeof(ws->dst_rel), "%s/manifest.json", stage_rel);
        ScopedSdLock lk(sd_->GetIoMutex(), pdMS_TO_TICKS(2000));
        const bool ok_mf = lk.locked &&
                           DeskbotSdStorage::BuildSafePath(ws->dst_rel, ws->abs_mf, sizeof(ws->abs_mf)) &&
                           ws->mf.LoadFromFile(ws->abs_mf, ws->mf_err, sizeof(ws->mf_err)) &&
                           (ws->mf.scene_count == expected_scenes);
        if (!ok_mf) {
            ESP_LOGW(kTag, "Staged manifest validation failed (expected=%u got=%u): %s",
                     static_cast<unsigned>(expected_scenes),
                     static_cast<unsigned>(ws->mf.scene_count),
                     ws->mf_err);
            CleanupStagingDir(stage_rel, allowlist, file_count);
            SetState("failed", ws->mf_err[0] ? ws->mf_err : "manifest_invalid", "manifest.json");
            return;
        }
    }

    // Move all verified files + SHA256SUMS from staging into live target dir (RAW, LZ4, PAIR, or APPROVED6 isolated).
    SetState("activating", "");
    {
        ScopedSdLock lk(sd_->GetIoMutex(), pdMS_TO_TICKS(3000));
        if (!lk.locked) {
            CleanupStagingDir(stage_rel, allowlist, file_count);
            SetState("failed", "sd_mutex_timeout");
            return;
        }
        if (is_approved6) {
            // Atomic directory swap with automatic rollback to _prev on failure.
            char abs_live[160]{};
            char abs_prev[160]{};
            if (!DeskbotSdStorage::BuildSafePath(stage_rel, ws->abs_stage, sizeof(ws->abs_stage)) ||
                !DeskbotSdStorage::BuildSafePath(live_rel, abs_live, sizeof(abs_live)) ||
                !DeskbotSdStorage::BuildSafePath(kPrevApproved6Rel, abs_prev, sizeof(abs_prev))) {
                CleanupStagingDir(stage_rel, allowlist, file_count);
                SetState("failed", "bad_activate_path");
                return;
            }
            CleanupStagingDir(kPrevApproved6Rel, allowlist, file_count);
            struct stat live_st{};
            const bool had_live = (stat(abs_live, &live_st) == 0);
            if (had_live && std::rename(abs_live, abs_prev) != 0) {
                CleanupStagingDir(stage_rel, allowlist, file_count);
                SetState("failed", "backup_prev_failed");
                return;
            }
            if (std::rename(ws->abs_stage, abs_live) != 0) {
                if (had_live) {
                    (void)std::rename(abs_prev, abs_live);
                }
                CleanupStagingDir(stage_rel, allowlist, file_count);
                SetState("failed", "atomic_swap_failed_rolled_back");
                return;
            }
            CleanupStagingDir(kPrevApproved6Rel, allowlist, file_count);
        } else {
            if (!EnsureRelDir(live_rel)) {
                CleanupStagingDir(stage_rel, allowlist, file_count);
                SetState("failed", "mkdir_live_failed");
                return;
            }
            auto move_one = [&](const char* fname) -> bool {
                std::snprintf(ws->part_rel, sizeof(ws->part_rel), "%s/%s", stage_rel, fname);
                std::snprintf(ws->dst_rel, sizeof(ws->dst_rel), "%s/%s", live_rel, fname);
                if (!DeskbotSdStorage::BuildSafePath(ws->part_rel, ws->abs_part, sizeof(ws->abs_part)) ||
                    !DeskbotSdStorage::BuildSafePath(ws->dst_rel, ws->abs_dst, sizeof(ws->abs_dst))) {
                    return false;
                }
                std::remove(ws->abs_dst);
                return std::rename(ws->abs_part, ws->abs_dst) == 0;
            };
            for (size_t i = 0; i < file_count; ++i) {
                if (!move_one(allowlist[i])) {
                    SetState("failed", "activate_rename_failed", allowlist[i]);
                    return;
                }
            }
            if (!move_one("SHA256SUMS")) {
                SetState("failed", "activate_sums_failed", "SHA256SUMS");
                return;
            }
            if (DeskbotSdStorage::BuildSafePath(stage_rel, ws->abs_stage, sizeof(ws->abs_stage))) {
                rmdir(ws->abs_stage);
            }
        }
    }

    // Only auto-reload active pack for RAW pulls; LZ4, PAIR & APPROVED6 stay staged until explicit switch.
    if (!is_lz4 && !is_pair && !is_approved6 && on_activated_) {
        on_activated_();
    }
    SetState("completed", "");
    ESP_LOGI(kTag, "PILOT_PULL_OK (%u/%u files, %llu B -> /sdcard/%s, pack=%s, V2 stays OFF)",
             static_cast<unsigned>(file_count),
             static_cast<unsigned>(file_count),
             static_cast<unsigned long long>(total_ok_bytes),
             live_rel,
             pack_label);
}

}  // namespace deskbot_fw
