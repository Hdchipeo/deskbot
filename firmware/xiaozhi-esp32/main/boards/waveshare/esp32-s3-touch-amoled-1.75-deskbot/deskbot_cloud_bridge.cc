#include "deskbot_cloud_bridge.h"
#include "board.h"
#include "config.h"
#include "deskbot_scenario_types.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <nvs.h>
#include <psa/crypto.h>
#include <sys/stat.h>
#include <unistd.h>
#include <wifi_manager.h>

#if defined(__has_include) && __has_include("deskbot_cloud_local.h")
#include "deskbot_cloud_local.h"
#endif

namespace deskbot_fw {

namespace {

constexpr const char* kTag = "DeskbotCloud";
constexpr const char* kNvsNs = "deskbot_cloud";
constexpr const char* kNvsKey = "cfg_v1";
constexpr size_t      kPullBufBytes = 4096U;
constexpr size_t      kMaxPullBytes = 32U * 1024U * 1024U;
constexpr size_t      kMaxPushBytes = 16U * 1024U * 1024U;

bool IsValidFileId(const char* id) {
    if (id == nullptr) {
        return false;
    }
    const size_t len = std::strlen(id);
    if (len < 8U || len > 32U) {
        return false;
    }
    for (size_t i = 0U; i < len; ++i) {
        const unsigned char c = static_cast<unsigned char>(id[i]);
        const bool ok = (c >= 'a' && c <= 'z') ||
                        (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') ||
                        c == '_' || c == '-';
        if (!ok) {
            return false;
        }
    }
    return true;
}

bool TryImportPairJsonFromSd(DeskbotSdStorage* sd, CloudConfigNvs& cfg) {
    if (sd == nullptr || !sd->IsMounted()) {
        return false;
    }
    char full_path[160]{};
    if (!DeskbotSdStorage::BuildSafePath("cloud_pair.json", full_path, sizeof(full_path))) {
        return false;
    }
    SemaphoreHandle_t mtx = sd->GetIoMutex();
    if (mtx == nullptr || xSemaphoreTake(mtx, pdMS_TO_TICKS(300)) != pdTRUE) {
        return false;
    }
    char buf[1024]{};
    size_t n = 0U;
    bool found = false;
    FILE* f = std::fopen(full_path, "rb");
    if (f != nullptr) {
        found = true;
        n = std::fread(buf, 1U, sizeof(buf) - 1U, f);
        std::fclose(f);
    }
    xSemaphoreGive(mtx);
    if (!found || n == 0U) {
        return false;
    }
    buf[n] = '\0';

    cJSON* root = cJSON_Parse(buf);
    if (root == nullptr) {
        return false;
    }
    const cJSON* sec = cJSON_GetObjectItemCaseSensitive(root, "secret");
    if (!cJSON_IsString(sec) || sec->valuestring == nullptr || sec->valuestring[0] == '\0') {
        cJSON_Delete(root);
        return false;
    }
    std::snprintf(cfg.device_secret, sizeof(cfg.device_secret), "%.47s", sec->valuestring);

    const cJSON* en = cJSON_GetObjectItemCaseSensitive(root, "enabled");
    cfg.enabled = (cJSON_IsBool(en) && !cJSON_IsTrue(en)) ? 0U : 1U;

    const cJSON* ws = cJSON_GetObjectItemCaseSensitive(root, "ws_url");
    if (cJSON_IsString(ws) && ws->valuestring[0] != '\0') {
        std::snprintf(cfg.ws_url, sizeof(cfg.ws_url), "%.95s", ws->valuestring);
    }
    const cJSON* pull = cJSON_GetObjectItemCaseSensitive(root, "pull_base_url");
    if (cJSON_IsString(pull) && pull->valuestring[0] != '\0') {
        std::snprintf(cfg.pull_base_url, sizeof(cfg.pull_base_url), "%.95s", pull->valuestring);
    }
    const cJSON* id = cJSON_GetObjectItemCaseSensitive(root, "device_id");
    if (cJSON_IsString(id) && id->valuestring[0] != '\0') {
        std::snprintf(cfg.device_id, sizeof(cfg.device_id), "%.23s", id->valuestring);
    }
    cJSON_Delete(root);

    // Delete plaintext pairing file from microSD immediately after importing into NVS.
    if (xSemaphoreTake(mtx, pdMS_TO_TICKS(300)) == pdTRUE) {
        unlink(full_path);
        xSemaphoreGive(mtx);
    }
    return true;
}

} // namespace

DeskbotCloudBridge::~DeskbotCloudBridge() {
    if (rx_queue_ != nullptr) {
        std::string* item = nullptr;
        while (xQueueReceive(rx_queue_, &item, 0) == pdTRUE) {
            delete item;
        }
        vQueueDelete(rx_queue_);
        rx_queue_ = nullptr;
    }
    if (mutex_ != nullptr) {
        vSemaphoreDelete(mutex_);
        mutex_ = nullptr;
    }
}

CloudConfigNvs DeskbotCloudBridge::MakeDefaultConfig() {
    CloudConfigNvs cfg{};
    cfg.magic = 0x4442434CU;
    cfg.version = 1U;
    cfg.enabled = 0U;
    std::snprintf(cfg.ws_url, sizeof(cfg.ws_url), "%s", "wss://deskbot-api.chotdiy.store/ws/device");
    std::snprintf(cfg.pull_base_url, sizeof(cfg.pull_base_url), "%s", "https://deskbot-api.chotdiy.store/device/pull/");
    std::snprintf(cfg.device_id, sizeof(cfg.device_id), "%s", "deskbot-01");
    cfg.crc32 = deskbot::ComputeScenarioCrc32(
        reinterpret_cast<const uint8_t*>(&cfg), offsetof(CloudConfigNvs, crc32));
    return cfg;
}

bool DeskbotCloudBridge::ValidateConfig(const CloudConfigNvs& cfg) {
    if (cfg.magic != 0x4442434CU || cfg.version != 1U || cfg.enabled > 1U) {
        return false;
    }
    const uint32_t expected = deskbot::ComputeScenarioCrc32(
        reinterpret_cast<const uint8_t*>(&cfg), offsetof(CloudConfigNvs, crc32));
    return expected == cfg.crc32;
}

CloudConfigNvs DeskbotCloudBridge::LoadConfigFromNvs() {
    nvs_handle_t handle = 0;
    if (nvs_open(kNvsNs, NVS_READONLY, &handle) != ESP_OK) {
        return MakeDefaultConfig();
    }
    CloudConfigNvs cfg{};
    size_t len = sizeof(cfg);
    const esp_err_t err = nvs_get_blob(handle, kNvsKey, &cfg, &len);
    nvs_close(handle);
    if (err != ESP_OK || len != sizeof(cfg) || !ValidateConfig(cfg)) {
        return MakeDefaultConfig();
    }
    return cfg;
}

void DeskbotCloudBridge::SaveConfigToNvs(CloudConfigNvs cfg) {
    cfg.magic = 0x4442434CU;
    cfg.version = 1U;
    cfg.crc32 = deskbot::ComputeScenarioCrc32(
        reinterpret_cast<const uint8_t*>(&cfg), offsetof(CloudConfigNvs, crc32));
    nvs_handle_t handle = 0;
    if (nvs_open(kNvsNs, NVS_READWRITE, &handle) != ESP_OK) {
        return;
    }
    if (nvs_set_blob(handle, kNvsKey, &cfg, sizeof(cfg)) == ESP_OK) {
        nvs_commit(handle);
    }
    nvs_close(handle);
}

bool DeskbotCloudBridge::IsSafeRelPath(const char* raw, char* out_clean, size_t out_sz) {
    if (out_clean == nullptr || out_sz < 8U) {
        return false;
    }
    if (raw == nullptr) {
        out_clean[0] = '\0';
        return true;
    }
    if (std::strstr(raw, "..") != nullptr) {
        return false;
    }
    const char* p = raw;
    while (*p == '/') {
        ++p;
    }
    size_t n = std::strlen(p);
    while (n > 0U && p[n - 1U] == '/') {
        --n;
    }
    if (n >= out_sz) {
        return false;
    }
    for (size_t i = 0; i < n; ++i) {
        const unsigned char c = static_cast<unsigned char>(p[i]);
        if (c < 32U || c == '\\' || c == '"' || c == '\'') {
            return false;
        }
        out_clean[i] = static_cast<char>(c);
    }
    out_clean[n] = '\0';
    return true;
}

void DeskbotCloudBridge::EnsureParentDirs(const char* sd_rel_path) {
    if (sd_rel_path == nullptr) {
        return;
    }
    char work[128]{};
    std::snprintf(work, sizeof(work), "%.127s", sd_rel_path);
    for (char* p = work; *p != '\0'; ++p) {
        if (*p == '/') {
            *p = '\0';
            char full[160]{};
            if (DeskbotSdStorage::BuildSafePath(work, full, sizeof(full))) {
                mkdir(full, 0775);
            }
            *p = '/';
        }
    }
}

bool DeskbotCloudBridge::Init(DeskbotSdStorage* sd,
                              TelemetryFn telemetry_cb,
                              RpcFn rpc_cb,
                              SdPathHookFn before_write_cb,
                              SdPathHookFn after_change_cb) {
    if (initialized_) {
        return true;
    }
    sd_ = sd;
    telemetry_cb_ = std::move(telemetry_cb);
    rpc_cb_ = std::move(rpc_cb);
    before_write_cb_ = std::move(before_write_cb);
    after_change_cb_ = std::move(after_change_cb);

    mutex_ = xSemaphoreCreateMutex();
    rx_queue_ = xQueueCreate(12, sizeof(std::string*));
    if (mutex_ == nullptr || rx_queue_ == nullptr) {
        ESP_LOGE(kTag, "Failed to allocate cloud bridge primitives");
        return false;
    }
    cfg_ = LoadConfigFromNvs();
    if (TryImportPairJsonFromSd(sd_, cfg_)) {
        SaveConfigToNvs(cfg_);
        ESP_LOGI(kTag, "Imported cloud pairing from /sdcard/cloud_pair.json into NVS (file removed)");
    }
#ifdef DESKBOT_CLOUD_LOCAL_SECRET
    else if (cfg_.device_secret[0] == '\0' && DESKBOT_CLOUD_LOCAL_SECRET[0] != '\0') {
        std::snprintf(cfg_.device_secret, sizeof(cfg_.device_secret), "%.47s", DESKBOT_CLOUD_LOCAL_SECRET);
        cfg_.enabled = DESKBOT_CLOUD_LOCAL_ENABLED ? 1U : 0U;
        if (cfg_.ws_url[0] == '\0') {
            std::snprintf(cfg_.ws_url, sizeof(cfg_.ws_url), "%.95s", DESKBOT_CLOUD_LOCAL_WS_URL);
        }
        if (cfg_.pull_base_url[0] == '\0') {
            std::snprintf(cfg_.pull_base_url, sizeof(cfg_.pull_base_url), "%.95s", DESKBOT_CLOUD_LOCAL_PULL_URL);
        }
        if (cfg_.device_id[0] == '\0') {
            std::snprintf(cfg_.device_id, sizeof(cfg_.device_id), "%.23s", DESKBOT_CLOUD_LOCAL_DEVICE_ID);
        }
        SaveConfigToNvs(cfg_);
        ESP_LOGI(kTag, "Seeded cloud pairing secret into NVS (enabled=%u, id=%.23s, has_secret=1)",
                 static_cast<unsigned>(cfg_.enabled), cfg_.device_id);
    }
#endif
    initialized_ = true;

    xTaskCreatePinnedToCore(TaskEntry, "deskbot_cloud", 8192, this, 2, &task_, 0);
    ESP_LOGI(kTag, "Cloud bridge initialized (enabled=%u, has_secret=%u, id=%.23s, url=%.95s)",
             static_cast<unsigned>(cfg_.enabled),
             cfg_.device_secret[0] != '\0' ? 1U : 0U,
             cfg_.device_id,
             cfg_.ws_url);
    return true;
}

void DeskbotCloudBridge::Configure(bool enabled,
                                   const char* ws_url,
                                   const char* pull_base_url,
                                   const char* device_id,
                                   const char* device_secret) {
    if (!initialized_ || mutex_ == nullptr) {
        return;
    }
    if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(200)) == pdTRUE) {
        cfg_.enabled = enabled ? 1U : 0U;
        if (ws_url != nullptr && ws_url[0] != '\0') {
            std::snprintf(cfg_.ws_url, sizeof(cfg_.ws_url), "%.95s", ws_url);
        }
        if (pull_base_url != nullptr && pull_base_url[0] != '\0') {
            std::snprintf(cfg_.pull_base_url, sizeof(cfg_.pull_base_url), "%.95s", pull_base_url);
        }
        if (device_id != nullptr && device_id[0] != '\0') {
            std::snprintf(cfg_.device_id, sizeof(cfg_.device_id), "%.23s", device_id);
        }
        if (device_secret != nullptr && device_secret[0] != '\0') {
            std::snprintf(cfg_.device_secret, sizeof(cfg_.device_secret), "%.47s", device_secret);
        }
        SaveConfigToNvs(cfg_);
        xSemaphoreGive(mutex_);
    }
    reconnect_req_.store(true, std::memory_order_release);
}

void DeskbotCloudBridge::SetEnabled(bool enabled) {
    if (!initialized_ || mutex_ == nullptr) {
        return;
    }
    if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(150)) == pdTRUE) {
        cfg_.enabled = enabled ? 1U : 0U;
        SaveConfigToNvs(cfg_);
        xSemaphoreGive(mutex_);
    }
    reconnect_req_.store(true, std::memory_order_release);
}

void DeskbotCloudBridge::RequestReconnect() {
    reconnect_req_.store(true, std::memory_order_release);
}

CloudConfigNvs DeskbotCloudBridge::GetConfig() const {
    CloudConfigNvs out{};
    if (mutex_ != nullptr && xSemaphoreTake(mutex_, pdMS_TO_TICKS(100)) == pdTRUE) {
        out = cfg_;
        xSemaphoreGive(mutex_);
    }
    return out;
}

std::string DeskbotCloudBridge::GetStatusJson() const {
    const auto c = GetConfig();
    char buf[384]{};
    std::snprintf(buf, sizeof(buf),
                  "{\"enabled\":%s,\"connected\":%s,\"device_id\":\"%.23s\","
                  "\"has_secret\":%s,\"ws_url\":\"%.95s\","
                  "\"pulls_ok\":%lu,\"pulls_fail\":%lu,\"stack_free\":%lu}",
                  c.enabled ? "true" : "false",
                  IsConnected() ? "true" : "false",
                  c.device_id,
                  (c.device_secret[0] != '\0') ? "true" : "false",
                  c.ws_url,
                  static_cast<unsigned long>(pull_ok_count_),
                  static_cast<unsigned long>(pull_fail_count_),
                  static_cast<unsigned long>(stack_hwm_.load(std::memory_order_acquire)));
    return std::string(buf);
}

bool DeskbotCloudBridge::ExecuteSdPull(const char* file_id,
                                       const char* dst_path,
                                       const char* expected_sha256,
                                       size_t expected_size,
                                       std::string& out_err) {
    if (sd_ == nullptr || !sd_->IsMounted()) {
        out_err = "microSD is not mounted";
        return false;
    }
    if (file_id == nullptr || file_id[0] == '\0' || expected_size == 0U || expected_size > kMaxPullBytes) {
        out_err = "Invalid file_id or size";
        return false;
    }
    char clean_dst[104]{};
    if (!IsSafeRelPath(dst_path, clean_dst, sizeof(clean_dst)) || clean_dst[0] == '\0') {
        out_err = "Unsafe dst_path";
        return false;
    }
    const auto info = sd_->GetInfo();
    if (info.free_bytes < static_cast<uint64_t>(expected_size) + 8ULL * 1024ULL * 1024ULL) {
        out_err = "Insufficient microSD free space (<8MB headroom)";
        return false;
    }

    const auto cfg = GetConfig();
    std::string url = cfg.pull_base_url;
    if (!url.empty() && url.back() != '/') {
        url.push_back('/');
    }
    url += cfg.device_id;
    url.push_back('/');
    url += file_id;

    auto* network = Board::GetInstance().GetNetwork();
    if (network == nullptr) {
        out_err = "Network unavailable";
        return false;
    }
    auto http = network->CreateHttp(2);
    if (!http) {
        out_err = "Failed to allocate HTTP client";
        return false;
    }
    http->SetTimeout(15000);
    http->SetHeader("Authorization", std::string("Bearer ") + cfg.device_secret);
    http->SetHeader("X-Device-Id", cfg.device_id);
    if (auto opened = http->Open("GET", url); !opened) {
        out_err = std::string("HTTP open failed: ") + opened.error().ToString();
        return false;
    }
    auto status = http->GetStatusCode();
    if (!status || *status != 200) {
        out_err = "HTTP error status from staging";
        return false;
    }

    uint8_t* buf = static_cast<uint8_t*>(
        heap_caps_malloc(kPullBufBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (buf == nullptr) {
        buf = static_cast<uint8_t*>(std::malloc(kPullBufBytes));
    }
    if (buf == nullptr) {
        out_err = "OOM pull buffer";
        return false;
    }

    char tmp_rel[112]{};
    char full_tmp[160]{};
    char full_dst[160]{};
    std::snprintf(tmp_rel, sizeof(tmp_rel), "%.96s.tmp", clean_dst);
    if (!DeskbotSdStorage::BuildSafePath(tmp_rel, full_tmp, sizeof(full_tmp)) ||
        !DeskbotSdStorage::BuildSafePath(clean_dst, full_dst, sizeof(full_dst))) {
        std::free(buf);
        out_err = "Path buffer overflow";
        return false;
    }

    EnsureParentDirs(clean_dst);
    FILE* fp = std::fopen(full_tmp, "wb");
    if (fp == nullptr) {
        std::free(buf);
        out_err = "Failed to create .tmp file on SD";
        return false;
    }

    psa_hash_operation_t hash_op = PSA_HASH_OPERATION_INIT;
    const bool hash_init_ok = (psa_hash_setup(&hash_op, PSA_ALG_SHA_256) == PSA_SUCCESS);
    size_t total_written = 0U;
    bool io_ok = hash_init_ok;

    while (io_ok) {
        auto ret = http->Read(reinterpret_cast<char*>(buf), kPullBufBytes);
        if (!ret) {
            io_ok = false;
            out_err = std::string("HTTP read failed: ") + ret.error().ToString();
            break;
        }
        const int n = *ret;
        if (n <= 0) {
            break;
        }
        if (total_written + static_cast<size_t>(n) > kMaxPullBytes) {
            io_ok = false;
            out_err = "Payload exceeded 8MB limit";
            break;
        }
        if (std::fwrite(buf, 1, static_cast<size_t>(n), fp) != static_cast<size_t>(n)) {
            io_ok = false;
            out_err = "SD write error";
            break;
        }
        if (psa_hash_update(&hash_op, buf, static_cast<size_t>(n)) != PSA_SUCCESS) {
            io_ok = false;
            out_err = "SHA-256 update failed";
            break;
        }
        total_written += static_cast<size_t>(n);
    }

    std::fflush(fp);
    std::fclose(fp);
    std::free(buf);
    http->Close();

    uint8_t digest[32]{};
    size_t digest_len = 0U;
    if (io_ok) {
        if (psa_hash_finish(&hash_op, digest, sizeof(digest), &digest_len) != PSA_SUCCESS || digest_len != 32U) {
            io_ok = false;
            out_err = "SHA-256 finish failed";
        }
    } else {
        psa_hash_abort(&hash_op);
    }

    if (io_ok && total_written != expected_size) {
        io_ok = false;
        out_err = "Downloaded byte size mismatch";
    }

    char actual_hex[65]{};
    if (io_ok) {
        for (size_t i = 0; i < 32U; ++i) {
            std::snprintf(actual_hex + i * 2U, 3U, "%02x", static_cast<unsigned>(digest[i]));
        }
        if (expected_sha256 != nullptr && expected_sha256[0] != '\0' &&
            std::strcmp(actual_hex, expected_sha256) != 0) {
            io_ok = false;
            out_err = "SHA-256 verification failed";
        }
    }

    if (!io_ok) {
        std::remove(full_tmp);
        return false;
    }

    if (before_write_cb_) {
        before_write_cb_(clean_dst);
    }
    std::remove(full_dst);
    if (std::rename(full_tmp, full_dst) != 0) {
        std::remove(full_tmp);
        out_err = "Atomic rename failed";
        return false;
    }
    if (after_change_cb_) {
        after_change_cb_(clean_dst);
    }
    ESP_LOGI(kTag, "Atomic SD pull OK: %s (%u bytes, sha=%.12s...)",
             clean_dst, static_cast<unsigned>(total_written), actual_hex);
    return true;
}

bool DeskbotCloudBridge::ExecuteSdPush(const char* src_path,
                                       const char* file_id,
                                       size_t& out_size,
                                       std::string& out_err) {
    out_size = 0U;
    if (sd_ == nullptr || !sd_->IsMounted()) {
        out_err = "microSD is not mounted";
        return false;
    }
    if (!IsValidFileId(file_id)) {
        out_err = "Invalid file_id";
        return false;
    }
    char clean_src[104]{};
    if (!IsSafeRelPath(src_path, clean_src, sizeof(clean_src)) || clean_src[0] == '\0') {
        out_err = "Unsafe src_path";
        return false;
    }
    char full_src[160]{};
    if (!DeskbotSdStorage::BuildSafePath(clean_src, full_src, sizeof(full_src))) {
        out_err = "Path buffer overflow";
        return false;
    }

    SemaphoreHandle_t sd_mtx = sd_->GetIoMutex();
    if (sd_mtx == nullptr || xSemaphoreTake(sd_mtx, pdMS_TO_TICKS(500)) != pdTRUE) {
        out_err = "SD mutex timeout";
        return false;
    }
    struct stat st{};
    const bool stat_ok = (stat(full_src, &st) == 0 && S_ISREG(st.st_mode));
    FILE* fp = stat_ok ? std::fopen(full_src, "rb") : nullptr;
    xSemaphoreGive(sd_mtx);

    if (!stat_ok || fp == nullptr) {
        if (fp != nullptr) {
            if (xSemaphoreTake(sd_mtx, pdMS_TO_TICKS(300)) == pdTRUE) {
                std::fclose(fp);
                xSemaphoreGive(sd_mtx);
            } else {
                std::fclose(fp);
            }
        }
        out_err = "Source file not found on SD";
        return false;
    }
    if (st.st_size <= 0 || static_cast<size_t>(st.st_size) > kMaxPushBytes) {
        if (xSemaphoreTake(sd_mtx, pdMS_TO_TICKS(300)) == pdTRUE) {
            std::fclose(fp);
            xSemaphoreGive(sd_mtx);
        } else {
            std::fclose(fp);
        }
        out_err = "File is empty or exceeds 16MB upload limit";
        return false;
    }
    const size_t file_size = static_cast<size_t>(st.st_size);

    const auto cfg = GetConfig();
    std::string url = cfg.pull_base_url;
    const size_t pull_pos = url.find("/device/pull");
    if (pull_pos != std::string::npos) {
        url.replace(pull_pos, std::strlen("/device/pull"), "/device/push");
    } else {
        url = "https://deskbot-api.chotdiy.store/device/push/";
    }
    if (!url.empty() && url.back() != '/') {
        url.push_back('/');
    }
    url += cfg.device_id;
    url.push_back('/');
    url += file_id;

    auto* network = Board::GetInstance().GetNetwork();
    if (network == nullptr) {
        if (xSemaphoreTake(sd_mtx, pdMS_TO_TICKS(300)) == pdTRUE) {
            std::fclose(fp);
            xSemaphoreGive(sd_mtx);
        } else {
            std::fclose(fp);
        }
        out_err = "Network unavailable";
        return false;
    }
    auto http = network->CreateHttp(2);
    if (!http) {
        if (xSemaphoreTake(sd_mtx, pdMS_TO_TICKS(300)) == pdTRUE) {
            std::fclose(fp);
            xSemaphoreGive(sd_mtx);
        } else {
            std::fclose(fp);
        }
        out_err = "Failed to allocate HTTP client";
        return false;
    }

    uint8_t* buf = static_cast<uint8_t*>(
        heap_caps_malloc(kPullBufBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (buf == nullptr) {
        buf = static_cast<uint8_t*>(std::malloc(kPullBufBytes));
    }
    if (buf == nullptr) {
        if (xSemaphoreTake(sd_mtx, pdMS_TO_TICKS(300)) == pdTRUE) {
            std::fclose(fp);
            xSemaphoreGive(sd_mtx);
        } else {
            std::fclose(fp);
        }
        out_err = "OOM push buffer";
        return false;
    }

    http->SetTimeout(30000);
    http->SetHeader("Authorization", std::string("Bearer ") + cfg.device_secret);
    http->SetHeader("X-Device-Id", cfg.device_id);
    http->SetHeader("X-Src-Path", clean_src);
    http->SetHeader("Content-Type", "application/octet-stream");
    http->SetHeader("Content-Length", std::to_string(file_size));

    if (auto opened = http->Open("POST", url); !opened) {
        std::free(buf);
        if (xSemaphoreTake(sd_mtx, pdMS_TO_TICKS(300)) == pdTRUE) {
            std::fclose(fp);
            xSemaphoreGive(sd_mtx);
        } else {
            std::fclose(fp);
        }
        out_err = std::string("HTTP open failed: ") + opened.error().ToString();
        return false;
    }

    size_t sent_total = 0U;
    bool io_ok = true;
    while (sent_total < file_size) {
        size_t n = 0U;
        bool read_err = false;
        if (xSemaphoreTake(sd_mtx, pdMS_TO_TICKS(500)) == pdTRUE) {
            const size_t to_read = std::min<size_t>(kPullBufBytes, file_size - sent_total);
            n = std::fread(buf, 1U, to_read, fp);
            read_err = (std::ferror(fp) != 0);
            xSemaphoreGive(sd_mtx);
        } else {
            io_ok = false;
            out_err = "SD mutex timeout";
            break;
        }
        if (read_err) {
            io_ok = false;
            out_err = "SD read error";
            break;
        }
        if (n == 0U) {
            break;
        }
        auto wret = http->Write(reinterpret_cast<const char*>(buf), n);
        if (!wret || *wret != static_cast<int>(n)) {
            io_ok = false;
            out_err = wret ? "Short HTTP write" : (std::string("HTTP write failed: ") + wret.error().ToString());
            break;
        }
        sent_total += n;
    }

    if (xSemaphoreTake(sd_mtx, pdMS_TO_TICKS(300)) == pdTRUE) {
        std::fclose(fp);
        xSemaphoreGive(sd_mtx);
    } else {
        std::fclose(fp);
    }
    std::free(buf);

    if (io_ok && sent_total != file_size) {
        io_ok = false;
        out_err = "Truncated SD read during upload";
    }
    if (io_ok) {
        auto status = http->GetStatusCode();
        if (!status || *status != 200) {
            io_ok = false;
            out_err = status ? (std::string("HTTP upload status ") + std::to_string(*status))
                             : (std::string("HTTP status failed: ") + status.error().ToString());
        }
    }
    http->Close();

    if (!io_ok) {
        return false;
    }
    out_size = sent_total;
    ESP_LOGI(kTag, "SD push OK: %s (%u bytes -> %s)",
             clean_src, static_cast<unsigned>(sent_total), file_id);
    return true;
}

bool DeskbotCloudBridge::HandleBuiltinSdRpc(const char* cmd,
                                            const cJSON* params,
                                            std::string& out_data_json,
                                            std::string& out_err) {
    if (sd_ == nullptr || !sd_->IsMounted()) {
        out_err = "microSD is not mounted";
        return false;
    }

    if (std::strcmp(cmd, "sd_list") == 0) {
        const cJSON* p_obj = cJSON_GetObjectItemCaseSensitive(params, "path");
        const cJSON* m_obj = cJSON_GetObjectItemCaseSensitive(params, "max_items");
        char clean[104]{};
        if (!IsSafeRelPath(cJSON_IsString(p_obj) ? p_obj->valuestring : "", clean, sizeof(clean))) {
            out_err = "Invalid path";
            return false;
        }
        const size_t cap = std::clamp<size_t>(
            cJSON_IsNumber(m_obj) ? static_cast<size_t>(std::max(1, m_obj->valueint)) : 80U,
            size_t{1}, size_t{160});
        char full_dir[160]{};
        if (clean[0] == '\0') {
            std::snprintf(full_dir, sizeof(full_dir), "%s", DESKBOT_SD_MOUNT_POINT);
        } else if (!DeskbotSdStorage::BuildSafePath(clean, full_dir, sizeof(full_dir))) {
            out_err = "Path too long";
            return false;
        }
        DIR* dir = opendir(full_dir);
        if (dir == nullptr) {
            out_err = "Directory not found";
            return false;
        }
        out_data_json = "{\"items\":[";
        struct dirent* ent = nullptr;
        size_t count = 0U;
        while ((ent = readdir(dir)) != nullptr && count < cap) {
            if (ent->d_name[0] == '.') {
                continue;
            }
            char child_full[200]{};
            const int n = std::snprintf(child_full, sizeof(child_full), "%s/%.63s", full_dir, ent->d_name);
            if (n <= 0 || static_cast<size_t>(n) >= sizeof(child_full)) {
                continue;
            }
            struct stat st{};
            if (stat(child_full, &st) != 0) {
                continue;
            }
            if (count > 0U) {
                out_data_json += ",";
            }
            char item[160]{};
            std::snprintf(item, sizeof(item), "{\"name\":\"%.63s\",\"dir\":%s,\"size\":%llu}",
                          ent->d_name,
                          S_ISDIR(st.st_mode) ? "true" : "false",
                          static_cast<unsigned long long>(st.st_size));
            out_data_json += item;
            count++;
        }
        closedir(dir);
        out_data_json += "]}";
        return true;
    }

    if (std::strcmp(cmd, "sd_mkdir") == 0) {
        const cJSON* p_obj = cJSON_GetObjectItemCaseSensitive(params, "path");
        char clean[104]{};
        if (!cJSON_IsString(p_obj) || !IsSafeRelPath(p_obj->valuestring, clean, sizeof(clean)) || clean[0] == '\0') {
            out_err = "Invalid folder path";
            return false;
        }
        char dummy[112]{};
        std::snprintf(dummy, sizeof(dummy), "%.96s/.dir", clean);
        EnsureParentDirs(dummy);
        char full[160]{};
        if (!DeskbotSdStorage::BuildSafePath(clean, full, sizeof(full)) ||
            (mkdir(full, 0775) != 0 && errno != EEXIST)) {
            out_err = "mkdir failed";
            return false;
        }
        out_data_json = "{\"ok\":true}";
        return true;
    }

    if (std::strcmp(cmd, "sd_delete") == 0) {
        const cJSON* p_obj = cJSON_GetObjectItemCaseSensitive(params, "path");
        char clean[104]{};
        if (!cJSON_IsString(p_obj) || !IsSafeRelPath(p_obj->valuestring, clean, sizeof(clean)) || clean[0] == '\0') {
            out_err = "Invalid path";
            return false;
        }
        if (std::strcmp(clean, "deskbot.json") == 0 || std::strchr(clean, '/') == nullptr) {
            out_err = "Cannot delete root manifest or top-level folder";
            return false;
        }
        char full[160]{};
        if (!DeskbotSdStorage::BuildSafePath(clean, full, sizeof(full))) {
            out_err = "Path too long";
            return false;
        }
        if (before_write_cb_) {
            before_write_cb_(clean);
        }
        if (std::remove(full) != 0) {
            out_err = "Failed to delete file (may be a non-empty folder)";
            return false;
        }
        if (after_change_cb_) {
            after_change_cb_(clean);
        }
        out_data_json = "{\"ok\":true}";
        return true;
    }

    out_err = "Unknown SD command";
    return false;
}

void DeskbotCloudBridge::TaskEntry(void* arg) {
    static_cast<DeskbotCloudBridge*>(arg)->RunTaskLoop();
}

void DeskbotCloudBridge::RunTaskLoop() {
    uint32_t backoff_ms = 3000U;
    std::unique_ptr<WebSocket> ws{};
    int64_t last_telemetry_us = 0LL;

    while (true) {
        stack_hwm_.store(uxTaskGetStackHighWaterMark(nullptr), std::memory_order_release);
        const auto cfg = GetConfig();
        const bool want_connect = (cfg.enabled != 0U) && (cfg.device_secret[0] != '\0') &&
                                  WifiManager::GetInstance().IsConnected();

        if (!want_connect || reconnect_req_.exchange(false, std::memory_order_acq_rel)) {
            if (ws) {
                ws->Close();
                ws.reset();
            }
            connected_.store(false, std::memory_order_release);
            if (!want_connect) {
                vTaskDelay(pdMS_TO_TICKS(1000));
                continue;
            }
        }

        if (!ws || !ws->IsConnected()) {
            connected_.store(false, std::memory_order_release);
            auto* network = Board::GetInstance().GetNetwork();
            if (network == nullptr) {
                vTaskDelay(pdMS_TO_TICKS(1000));
                continue;
            }
            ws = network->CreateWebSocket(1);
            if (ws) {
                ws->SetHeader("Authorization", (std::string("Bearer ") + cfg.device_secret).c_str());
                ws->SetHeader("X-Device-Id", cfg.device_id);
                ws->OnData([this](const char* data, size_t len, bool binary) {
                    if (!binary && data != nullptr && len > 0U && rx_queue_ != nullptr) {
                        auto* copy = new std::string(data, len);
                        if (xQueueSend(rx_queue_, &copy, 0) != pdTRUE) {
                            delete copy;
                        }
                    }
                });
                ws->OnDisconnected([this]() {
                    connected_.store(false, std::memory_order_release);
                });
                if (auto res = ws->Connect(cfg.ws_url); res) {
                    connected_.store(true, std::memory_order_release);
                    backoff_ms = 3000U;
                    last_telemetry_us = 0LL;
                    ESP_LOGI(kTag, "Connected to Deskbot Cloud (%s)", cfg.ws_url);
                } else {
                    ESP_LOGW(kTag, "WS connect failed: %s (retry in %lums)",
                             res.error().ToString().c_str(), static_cast<unsigned long>(backoff_ms));
                    ws.reset();
                    vTaskDelay(pdMS_TO_TICKS(backoff_ms));
                    backoff_ms = std::min<uint32_t>(30000U, backoff_ms * 2U);
                    continue;
                }
            }
        }

        // Drain incoming RPC queue safely inside worker task
        std::string* msg = nullptr;
        while (xQueueReceive(rx_queue_, &msg, 0) == pdTRUE) {
            if (msg != nullptr) {
                if (ws && ws->IsConnected()) {
                    cJSON* root = cJSON_Parse(msg->c_str());
                    if (root != nullptr) {
                        const cJSON* t_obj = cJSON_GetObjectItemCaseSensitive(root, "type");
                        const cJSON* id_obj = cJSON_GetObjectItemCaseSensitive(root, "req_id");
                        const cJSON* cmd_obj = cJSON_GetObjectItemCaseSensitive(root, "cmd");
                        const cJSON* par_obj = cJSON_GetObjectItemCaseSensitive(root, "params");
                        if (cJSON_IsString(t_obj) && std::strcmp(t_obj->valuestring, "rpc") == 0 &&
                            cJSON_IsString(cmd_obj)) {
                            const char* req_id = cJSON_IsString(id_obj) ? id_obj->valuestring : "";
                            const char* cmd = cmd_obj->valuestring;
                            std::string data_json = "{}";
                            std::string err_str;
                            bool ok = false;

                            if (std::strcmp(cmd, "sd_pull") == 0 && cJSON_IsObject(par_obj)) {
                                const cJSON* fid = cJSON_GetObjectItemCaseSensitive(par_obj, "file_id");
                                const cJSON* dst = cJSON_GetObjectItemCaseSensitive(par_obj, "dst_path");
                                const cJSON* sha = cJSON_GetObjectItemCaseSensitive(par_obj, "sha256");
                                const cJSON* sz = cJSON_GetObjectItemCaseSensitive(par_obj, "size");
                                ok = ExecuteSdPull(
                                    cJSON_IsString(fid) ? fid->valuestring : "",
                                    cJSON_IsString(dst) ? dst->valuestring : "",
                                    cJSON_IsString(sha) ? sha->valuestring : "",
                                    cJSON_IsNumber(sz) ? static_cast<size_t>(sz->valuedouble) : 0U,
                                    err_str);
                                if (ok) {
                                    pull_ok_count_++;
                                    data_json = "{\"ok\":true}";
                                } else {
                                    pull_fail_count_++;
                                }
                                // Explicit ack so DO/R2 deletes staging blob right away
                                char ack[200]{};
                                std::snprintf(ack, sizeof(ack),
                                              "{\"type\":\"sd_pull_ack\",\"file_id\":\"%.31s\",\"dst_path\":\"%.95s\",\"ok\":%s}",
                                              cJSON_IsString(fid) ? fid->valuestring : "",
                                              cJSON_IsString(dst) ? dst->valuestring : "",
                                              ok ? "true" : "false");
                                ws->Send(ack);
                            } else if (std::strcmp(cmd, "sd_push") == 0 && cJSON_IsObject(par_obj)) {
                                const cJSON* src = cJSON_GetObjectItemCaseSensitive(par_obj, "src_path");
                                const cJSON* fid = cJSON_GetObjectItemCaseSensitive(par_obj, "file_id");
                                const char* src_str = cJSON_IsString(src) ? src->valuestring : "";
                                const char* fid_str = cJSON_IsString(fid) ? fid->valuestring : "";
                                size_t pushed_bytes = 0U;
                                ok = ExecuteSdPush(src_str, fid_str, pushed_bytes, err_str);
                                if (ok) {
                                    char ok_buf[200]{};
                                    std::snprintf(ok_buf, sizeof(ok_buf),
                                                  "{\"ok\":true,\"file_id\":\"%.32s\",\"src_path\":\"%.95s\",\"size\":%u}",
                                                  fid_str, src_str, static_cast<unsigned>(pushed_bytes));
                                    data_json = ok_buf;
                                }
                            } else if (std::strcmp(cmd, "sd_list") == 0 ||
                                       std::strcmp(cmd, "sd_mkdir") == 0 ||
                                       std::strcmp(cmd, "sd_delete") == 0) {
                                ok = HandleBuiltinSdRpc(cmd, par_obj, data_json, err_str);
                            } else if (rpc_cb_) {
                                ok = rpc_cb_(cmd, par_obj, data_json, err_str);
                            } else {
                                err_str = "Unsupported RPC";
                            }

                            std::string reply = "{\"type\":\"rpc_reply\",\"req_id\":\"";
                            reply += req_id;
                            reply += "\",\"ok\":";
                            reply += ok ? "true" : "false";
                            if (ok) {
                                reply += ",\"data\":";
                                reply += data_json.empty() ? "null" : data_json;
                            } else {
                                reply += ",\"error\":\"";
                                for (char ch : err_str) {
                                    if (ch == '"' || ch == '\\') reply.push_back('\\');
                                    reply.push_back(ch);
                                }
                                reply += "\"";
                            }
                            reply += "}";
                            ws->Send(reply);
                        }
                        cJSON_Delete(root);
                    }
                }
                delete msg;
                msg = nullptr;
            }
        }

        // Send 15-second heartbeat telemetry
        const int64_t now_us = esp_timer_get_time();
        if (ws && ws->IsConnected() && telemetry_cb_ &&
            (last_telemetry_us == 0LL || (now_us - last_telemetry_us) >= 15000000LL)) {
            last_telemetry_us = now_us;
            ws->Send(telemetry_cb_());
        }

        vTaskDelay(pdMS_TO_TICKS(150));
    }
}

} // namespace deskbot_fw
