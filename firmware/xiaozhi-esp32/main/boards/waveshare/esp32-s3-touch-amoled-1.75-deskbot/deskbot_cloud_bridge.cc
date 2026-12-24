#include "deskbot_cloud_bridge.h"
#include "application.h"
#include "board.h"
#include "config.h"
#include "deskbot_scenario_types.h"
#include "deskbot_sd_http.h"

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

#include "deskbot_nvs.h"
#include <esp_mac.h>
#include <hal/usb_serial_jtag_ll.h>

namespace deskbot_fw {

namespace {

constexpr const char* kTag = "DeskbotCloud";
constexpr const char* kNvsNs = "deskbot_cloud";
constexpr const char* kNvsKey = "cfg_v1";
constexpr size_t      kPullBufBytes = 4096U;
constexpr size_t      kMaxPullBytes = 32U * 1024U * 1024U;
constexpr size_t      kMaxPushBytes = 16U * 1024U * 1024U;

void AppendJsonEscaped(std::string& dst, const char* src) {
    if (src == nullptr) {
        return;
    }
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(src); *p != '\0'; ++p) {
        const char ch = static_cast<char>(*p);
        if (ch == '"' || ch == '\\') {
            dst.push_back('\\');
            dst.push_back(ch);
        } else if (ch == '\n' || ch == '\r' || ch == '\t') {
            dst.push_back(' ');
        } else {
            dst.push_back(ch);
        }
    }
}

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

bool ValidToken(const char* value, size_t size, bool id) {
    const size_t len = strnlen(value, size);
    if (len >= size || len < (id ? 3U : 32U)) return false;
    for (size_t i = 0; i < len; ++i) {
        const char c = value[i];
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            (c == '-' && (i || !id)) || (!id && (c == '_' || (c >= 'A' && c <= 'Z')))) continue;
        return false;
    }
    return true;
}

constexpr const char* kLegacyHostPrefix = "//deskbot.chotdiy.store";
constexpr const char* kApiHostPrefix = "//deskbot-api.chotdiy.store";
constexpr const char* kDefaultPullBaseUrl = "https://deskbot-api.chotdiy.store/device/pull/";

bool MigrateLegacyDeviceHostStr(std::string& url) {
    const size_t pos = url.find(kLegacyHostPrefix);
    if (pos == std::string::npos) {
        return false;
    }
    const size_t end = pos + std::strlen(kLegacyHostPrefix);
    if (end < url.size() && url[end] != '/' && url[end] != ':' && url[end] != '?') {
        return false;
    }
    url.replace(pos, std::strlen(kLegacyHostPrefix), kApiHostPrefix);
    return true;
}

bool MigrateLegacyDeviceHostBuf(char* url, size_t url_sz) {
    if (url == nullptr || url[0] == '\0') {
        return false;
    }
    std::string tmp(url);
    if (!MigrateLegacyDeviceHostStr(tmp)) {
        return false;
    }
    std::snprintf(url, url_sz, "%s", tmp.c_str());
    return true;
}

bool NormalizePullBaseUrlStr(std::string& url) {
    const std::string before = url;
    MigrateLegacyDeviceHostStr(url);
    if (url.empty()) {
        url = kDefaultPullBaseUrl;
    } else if (url.find("/device/pull") == std::string::npos) {
        while (!url.empty() && url.back() == '/') {
            url.pop_back();
        }
        url += "/device/pull/";
    } else if (url.back() != '/') {
        url.push_back('/');
    }
    return url != before;
}

bool NormalizePullBaseUrlBuf(char* url, size_t url_sz) {
    if (url == nullptr || url_sz == 0U) {
        return false;
    }
    std::string tmp(url);
    if (!NormalizePullBaseUrlStr(tmp)) {
        return false;
    }
    std::snprintf(url, url_sz, "%s", tmp.c_str());
    return true;
}

struct ScopedWifiPerformance {
    ScopedWifiPerformance() {
        Board::GetInstance().SetPowerSaveLevel(PowerSaveLevel::PERFORMANCE);
    }
    ~ScopedWifiPerformance() {
        if (Application::GetInstance().GetDeviceState() == kDeviceStateIdle) {
            Board::GetInstance().SetPowerSaveLevel(PowerSaveLevel::LOW_POWER);
        }
    }
};

struct ScopedSdMutex {
    SemaphoreHandle_t mtx = nullptr;
    bool locked = false;
    explicit ScopedSdMutex(SemaphoreHandle_t m, TickType_t wait_ticks = pdMS_TO_TICKS(1000))
        : mtx(m), locked(m != nullptr && xSemaphoreTake(m, wait_ticks) == pdTRUE) {}
    ~ScopedSdMutex() {
        if (locked) {
            xSemaphoreGive(mtx);
        }
    }
};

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
    return expected == cfg.crc32 && ValidToken(cfg.device_id, sizeof(cfg.device_id), true) &&
           ValidToken(cfg.device_secret, sizeof(cfg.device_secret), false) &&
           memchr(cfg.ws_url, 0, sizeof(cfg.ws_url)) && memchr(cfg.pull_base_url, 0, sizeof(cfg.pull_base_url));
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
    const bool m1 = MigrateLegacyDeviceHostBuf(cfg.ws_url, sizeof(cfg.ws_url));
    const bool m2 = NormalizePullBaseUrlBuf(cfg.pull_base_url, sizeof(cfg.pull_base_url));
    const auto defaults = MakeDefaultConfig();
    if (strcmp(cfg.ws_url, defaults.ws_url) || strcmp(cfg.pull_base_url, defaults.pull_base_url)) {
        cfg.enabled = 0;
        cfg.device_secret[0] = 0;
        return cfg;
    }
    if (m1 || m2) SaveConfigToNvs(cfg);
    return cfg;
}

bool DeskbotCloudBridge::SaveConfigToNvs(CloudConfigNvs cfg) {
    cfg.crc32 = deskbot::ComputeScenarioCrc32(
        reinterpret_cast<const uint8_t*>(&cfg), offsetof(CloudConfigNvs, crc32));
    return ValidateConfig(cfg) && SaveVerifiedNvsBlob(kNvsNs, kNvsKey, cfg);
}

// Early boot only. The secondary USB Serial/JTAG console is TX-only in this
// board profile. No REPL, SD file or network command can enter this path.
void DeskbotCloudBridge::ProvisionUsb() {
    uint8_t mac[6]{};
    if (esp_read_mac(mac, ESP_MAC_WIFI_STA) != ESP_OK) return;
    char hardware[13]{};
    for (int i = 0; i < 6; ++i) snprintf(hardware + 2*i, 3, "%02x", mac[i]);
    ESP_LOGI(kTag, "DBPROV1 READY %s", hardware);
    char frame[96]{};
    size_t used = 0;
    const auto start = esp_timer_get_time();
    while (esp_timer_get_time() - start < (used ? 2000000 : 500000)) {
        if (!usb_serial_jtag_ll_rxfifo_data_available()) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        uint8_t c;
        if (usb_serial_jtag_ll_read_rxfifo(&c, 1) != 1) continue;
        if (c != '\n') {
            if (c < 33 || c > 126 || used >= sizeof(frame)-1) break;
            frame[used++] = c;
            continue;
        }
        // DBPROV1:<12 hex MAC>:<immutable id>:<43 char key>
        if (strncmp(frame, "DBPROV1:", 8) || strncmp(frame+8, hardware, 12) || frame[20] != ':') break;
        char* id = frame+21;
        char* key = strchr(id, ':');
        if (!key) break;
        *key++ = 0;
        auto cfg = MakeDefaultConfig();
        if (!ValidToken(id, sizeof(cfg.device_id), true) || strlen(key) != 43 ||
            !ValidToken(key, sizeof(cfg.device_secret), false)) break;
        const auto prior = LoadConfigFromNvs();
        if (prior.device_id[0] && strcmp(prior.device_id, id)) break;
        strcpy(cfg.device_id, id);
        strcpy(cfg.device_secret, key);
        cfg.enabled = 1;
        ESP_LOGI(kTag, "DBPROV1 %s", SaveConfigToNvs(cfg) ? "SAVED" : "FAILED");
        break;
    }
    explicit_bzero(frame, sizeof(frame));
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
    initialized_ = true;

    // Unpinned (tskNO_AFFINITY) so TLS handshakes & HTTPS SD pulls run on Core 1 when Core 0 is busy with AFE/Wi-Fi.
    xTaskCreatePinnedToCore(TaskEntry, "deskbot_cloud", 8192, this, 2, &task_, tskNO_AFFINITY);
    ESP_LOGI(kTag, "Cloud bridge initialized (enabled=%u, has_secret=%u, id=%.23s, url=%.95s)",
             static_cast<unsigned>(cfg_.enabled),
             cfg_.device_secret[0] != '\0' ? 1U : 0U,
             cfg_.device_id,
             cfg_.ws_url);
    return true;
}

void DeskbotCloudBridge::SetEnabled(bool enabled) {
    if (!initialized_ || mutex_ == nullptr) {
        return;
    }
    if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(150)) == pdTRUE) {
        auto next = cfg_;
        next.enabled = enabled ? 1U : 0U;
        if (SaveConfigToNvs(next)) cfg_.enabled = next.enabled;
        xSemaphoreGive(mutex_);
    }
    reconnect_req_.store(true, std::memory_order_release);
}

void DeskbotCloudBridge::RequestReconnect() {
    reconnect_req_.store(true, std::memory_order_release);
    if (task_ != nullptr) {
        xTaskNotifyGive(task_);
    }
}

void DeskbotCloudBridge::RequestTranslate(uint32_t req_id, const std::string& text, const char* target_lang) {
    if (!initialized_ || mutex_ == nullptr || text.empty() || !IsConnected()) {
        return;
    }
    if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(50)) == pdTRUE) {
        pending_translate_.has_pending = true;
        pending_translate_.req_id = req_id;
        pending_translate_.text = (text.size() > 512U) ? text.substr(0U, 512U) : text;
        std::snprintf(pending_translate_.target, sizeof(pending_translate_.target), "%s",
                      (target_lang != nullptr && target_lang[0] != '\0') ? target_lang : "vi");
        xSemaphoreGive(mutex_);
        if (task_ != nullptr) {
            xTaskNotifyGive(task_);
        }
    }
}

namespace {
std::string ExtractHttpsOrigin(const char* url) {
    if (url == nullptr) return "";
    const char* scheme = std::strstr(url, "://");
    if (scheme == nullptr) return "";
    const char* host_start = scheme + 3;
    const char* path_start = std::strchr(host_start, '/');
    const std::string host = (path_start != nullptr)
                                 ? std::string(host_start, static_cast<size_t>(path_start - host_start))
                                 : std::string(host_start);
    if (host.empty()) return "";
    return std::string("https://") + host;
}
} // namespace

bool DeskbotCloudBridge::RequestPairingCode(std::string& out_code,
                                              std::string& out_device_id,
                                              std::string& out_err) {
    out_code.clear();
    out_device_id.clear();
    out_err.clear();

    const auto cfg = GetConfig();
    if (cfg.device_secret[0] == '\0') {
        out_err = "Thieu device_secret tren mach";
        return false;
    }
    if (!WifiManager::GetInstance().IsConnected()) {
        out_err = "Chua ket noi Wi-Fi";
        return false;
    }

    std::string origin = ExtractHttpsOrigin(cfg.pull_base_url);
    if (origin.empty()) {
        origin = ExtractHttpsOrigin(cfg.ws_url);
    }
    if (origin.empty()) {
        origin = "https://deskbot-api.chotdiy.store";
    }
    const std::string url = origin + "/device/pairing-code";
    const std::string dev_id(cfg.device_id);
    out_device_id = dev_id;

    char body[64]{};
    const int body_len = std::snprintf(body, sizeof(body), "{\"device_id\":\"%.23s\"}", dev_id.c_str());
    if (body_len <= 0 || static_cast<size_t>(body_len) >= sizeof(body)) {
        out_err = "device_id khong hop le";
        return false;
    }

    ScopedWifiPerformance wifi_perf;
    SdTransferHttp http(url);
    if (!http.Ready()) {
        out_err = "Khong tao duoc HTTP client";
        return false;
    }
    http.SetTimeout(12000);
    http.SetHeader("X-Device-Secret", cfg.device_secret);
    http.SetHeader("Content-Type", "application/json");
    http.SetHeader("Content-Length", std::to_string(body_len));

    if (const auto open_res = http.Open("POST", url); !open_res) {
        out_err = "Loi ket noi Cloud";
        return false;
    }
    if (const auto wr_res = http.Write(body, static_cast<size_t>(body_len)); !wr_res) {
        http.Close();
        out_err = "Gui yeu cau that bai";
        return false;
    }
    const auto status_res = http.GetStatusCode();
    if (!status_res) {
        http.Close();
        out_err = "Khong nhan duoc phan hoi";
        return false;
    }

    char resp_buf[256]{};
    size_t total = 0U;
    while (total + 1U < sizeof(resp_buf)) {
        const auto rd = http.Read(resp_buf + total, sizeof(resp_buf) - 1U - total);
        if (!rd || *rd <= 0) break;
        total += static_cast<size_t>(*rd);
    }
    resp_buf[total] = '\0';
    http.Close();

    if (*status_res != 200 && *status_res != 201) {
        out_err = "Cloud tu choi HTTP " + std::to_string(*status_res);
        return false;
    }

    cJSON* root = cJSON_Parse(resp_buf);
    if (root == nullptr) {
        out_err = "Phan hoi JSON loi";
        return false;
    }
    const cJSON* ok_obj = cJSON_GetObjectItemCaseSensitive(root, "ok");
    const cJSON* code_obj = cJSON_GetObjectItemCaseSensitive(root, "code");
    const cJSON* did_obj = cJSON_GetObjectItemCaseSensitive(root, "device_id");
    const cJSON* err_obj = cJSON_GetObjectItemCaseSensitive(root, "error");
    const bool ok = cJSON_IsTrue(ok_obj) && cJSON_IsString(code_obj) && code_obj->valuestring[0] != '\0';
    if (ok) {
        out_code = code_obj->valuestring;
        if (cJSON_IsString(did_obj) && did_obj->valuestring[0] != '\0') {
            out_device_id = did_obj->valuestring;
        }
    } else if (cJSON_IsString(err_obj) && err_obj->valuestring[0] != '\0') {
        out_err = err_obj->valuestring;
    } else {
        out_err = "Khong lay duoc ma ghep noi";
    }
    cJSON_Delete(root);
    return ok;
}

void DeskbotCloudBridge::RequestPairingCodeAsync(PairingResultFn cb) {
    if (!initialized_ || mutex_ == nullptr) {
        if (cb) cb(false, "", "", "Cloud bridge chua khoi tao");
        return;
    }
    if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(50)) == pdTRUE) {
        pending_pairing_.has_pending = true;
        pending_pairing_.cb = std::move(cb);
        xSemaphoreGive(mutex_);
        if (task_ != nullptr) {
            xTaskNotifyGive(task_);
        }
    } else if (cb) {
        cb(false, "", "", "He thong dang ban");
    }
}

void DeskbotCloudBridge::SendDeviceEvent(const char* event_name, const char* params_json) {
    if (!initialized_ || mutex_ == nullptr || event_name == nullptr || event_name[0] == '\0' || !IsConnected()) {
        return;
    }
    const char* pjson = (params_json != nullptr && params_json[0] != '\0') ? params_json : "{}";
    std::string frame = "{\"type\":\"device_event\",\"event\":\"";
    frame += event_name;
    frame += "\",\"params\":";
    frame += pjson;
    frame += "}";
    if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(20)) == pdTRUE) {
        if (event_count_ >= kEventQueueCap) {
            event_head_ = (event_head_ + 1U) % kEventQueueCap;
            event_count_--;
        }
        const size_t tail = (event_head_ + event_count_) % kEventQueueCap;
        event_queue_[tail] = std::move(frame);
        event_count_++;
        xSemaphoreGive(mutex_);
        if (task_ != nullptr) {
            xTaskNotifyGive(task_);
        }
    }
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
        ESP_LOGW(kTag, "SD pull failed (%s): %s", clean_dst, out_err.c_str());
        return false;
    }

    const auto cfg = GetConfig();
    std::string url = cfg.pull_base_url;
    NormalizePullBaseUrlStr(url);
    url += cfg.device_id;
    url.push_back('/');
    url += file_id;

    ESP_LOGI(kTag, "SD pull GET %s -> %s (%u B)",
             url.c_str(), clean_dst, static_cast<unsigned>(expected_size));
    ScopedWifiPerformance wifi_perf;
    auto* network = Board::GetInstance().GetNetwork();
    if (network == nullptr) {
        out_err = "Network unavailable";
        return false;
    }
    SdTransferHttp transfer_http(url);
    auto* http = &transfer_http;
    if (!http->Ready()) {
        out_err = "Failed to allocate HTTP client";
        return false;
    }
    http->SetTimeout(20000);
    http->SetHeader("Authorization", std::string("Bearer ") + cfg.device_secret);
    http->SetHeader("X-Device-Id", cfg.device_id);
    http->SetHeader("Connection", "close");
    if (auto opened = http->Open("GET", url); !opened) {
        out_err = std::string("HTTP open failed: ") + opened.error().ToString();
        ESP_LOGW(kTag, "SD pull open failed: %s", out_err.c_str());
        return false;
    }
    auto status = http->GetStatusCode();
    if (!status || *status != 200) {
        const int st_code = status ? *status : -1;
        out_err = "HTTP error status from staging";
        ESP_LOGW(kTag, "SD pull failed (status=%d): %s", st_code, url.c_str());
        return false;
    }

    uint8_t* buf = static_cast<uint8_t*>(
        heap_caps_malloc(kPullBufBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (buf == nullptr) {
        buf = static_cast<uint8_t*>(std::malloc(kPullBufBytes));
    }
    if (buf == nullptr) {
        out_err = "OOM pull buffer";
        ESP_LOGW(kTag, "SD pull failed (%s): %s", clean_dst, out_err.c_str());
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
        ESP_LOGW(kTag, "SD pull failed (%s): %s", clean_dst, out_err.c_str());
        return false;
    }

    SemaphoreHandle_t sd_mtx = sd_->GetIoMutex();
    if (sd_mtx == nullptr) {
        std::free(buf);
        out_err = "SD mutex unavailable";
        return false;
    }

    FILE* fp = nullptr;
    int open_err = 0;
    {
        ScopedSdMutex sd_lock(sd_mtx);
        if (!sd_lock.locked) {
            std::free(buf);
            out_err = "SD mutex timeout";
            return false;
        }
        EnsureParentDirs(clean_dst);
        fp = std::fopen(full_tmp, "wb");
        if (fp == nullptr) {
            open_err = errno;
        }
    }
    if (fp == nullptr) {
        std::free(buf);
        out_err = "Failed to create .tmp file on SD (errno=" + std::to_string(open_err) + ")";
        ESP_LOGW(kTag, "SD pull failed (%s -> %s): %s", clean_dst, full_tmp, out_err.c_str());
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
        bool write_ok = false;
        {
            ScopedSdMutex sd_lock(sd_mtx);
            write_ok = sd_lock.locked &&
                       (std::fwrite(buf, 1, static_cast<size_t>(n), fp) == static_cast<size_t>(n));
            if (!sd_lock.locked) {
                out_err = "SD mutex timeout";
            } else if (!write_ok) {
                out_err = "SD write error";
            }
        }
        if (!write_ok) {
            io_ok = false;
            break;
        }
        if (psa_hash_update(&hash_op, buf, static_cast<size_t>(n)) != PSA_SUCCESS) {
            io_ok = false;
            out_err = "SHA-256 update failed";
            break;
        }
        total_written += static_cast<size_t>(n);
    }

    {
        ScopedSdMutex sd_lock(sd_mtx, pdMS_TO_TICKS(2000));
        std::fflush(fp);
        std::fclose(fp);
    }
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
        {
            ScopedSdMutex sd_lock(sd_mtx, pdMS_TO_TICKS(1500));
            std::remove(full_tmp);
        }
        ESP_LOGW(kTag, "SD pull failed (%s): %s", clean_dst, out_err.c_str());
        return false;
    }

    if (before_write_cb_) {
        before_write_cb_(clean_dst);
    }
    bool rename_ok = false;
    int rename_errno = 0;
    {
        ScopedSdMutex sd_lock(sd_mtx, pdMS_TO_TICKS(1500));
        if (sd_lock.locked) {
            std::remove(full_dst);
            if (std::rename(full_tmp, full_dst) == 0) {
                rename_ok = true;
            } else {
                rename_errno = errno;
                std::remove(full_tmp);
            }
        } else {
            rename_errno = EBUSY;
        }
    }
    if (!rename_ok) {
        out_err = "Atomic rename failed (errno=" + std::to_string(rename_errno) + ")";
        ESP_LOGW(kTag, "SD pull failed (%s -> %s): %s", full_tmp, full_dst, out_err.c_str());
        return false;
    }
    if (after_change_cb_) {
        after_change_cb_(clean_dst);
    }
    ESP_LOGI(kTag, "Atomic SD pull OK: %s (%u bytes, sha=%.12s...)",
             clean_dst, static_cast<unsigned>(total_written), actual_hex);
    return true;
}

namespace {

bool TarIsZeroBlock(const uint8_t blk[512]) {
    for (size_t i = 0; i < 512U; ++i) {
        if (blk[i] != 0U) return false;
    }
    return true;
}

bool TarParseOctal(const uint8_t* field, size_t len, uint64_t& out) {
    out = 0ULL;
    size_t i = 0;
    while (i < len && (field[i] == ' ' || field[i] == '\0')) ++i;
    bool any = false;
    for (; i < len && field[i] != ' ' && field[i] != '\0'; ++i) {
        if (field[i] < '0' || field[i] > '7') return false;
        out = (out << 3) | static_cast<uint64_t>(field[i] - '0');
        any = true;
    }
    return any || (len > 0U);
}

bool TarVerifyChecksum(const uint8_t hdr[512]) {
    uint64_t expected = 0ULL;
    if (!TarParseOctal(hdr + 148, 8, expected)) return false;
    uint32_t sum = 0U;
    for (size_t i = 0; i < 512U; ++i) {
        sum += (i >= 148U && i < 156U) ? static_cast<uint32_t>(' ') : static_cast<uint32_t>(hdr[i]);
    }
    return static_cast<uint64_t>(sum) == expected;
}

bool TarBuildEntryPath(const uint8_t hdr[512], char* out, size_t out_sz) {
    if (out == nullptr || out_sz < 8U) return false;
    char name[101]{};
    char prefix[156]{};
    std::memcpy(name, hdr, 100);
    std::memcpy(prefix, hdr + 345, 155);
    name[100] = '\0';
    prefix[155] = '\0';
    int n = 0;
    if (prefix[0] != '\0') {
        n = std::snprintf(out, out_sz, "%s/%s", prefix, name);
    } else {
        n = std::snprintf(out, out_sz, "%s", name);
    }
    if (n <= 0 || static_cast<size_t>(n) >= out_sz) return false;
    if (std::strncmp(out, "./", 2) == 0) {
        std::memmove(out, out + 2, std::strlen(out + 2) + 1U);
    }
    return out[0] != '\0';
}

} // namespace

bool DeskbotCloudBridge::ExecuteSdPullBundle(const char* file_id,
                                             const char* dst_path,
                                             const char* expected_sha256,
                                             size_t expected_size,
                                             uint32_t& out_extracted,
                                             uint32_t& out_bytes,
                                             std::string& out_err) {
    out_extracted = 0U;
    out_bytes = 0U;

    char clean_dst[104]{};
    if (!IsSafeRelPath(dst_path, clean_dst, sizeof(clean_dst)) || clean_dst[0] == '\0') {
        out_err = "Unsafe bundle dst_path";
        return false;
    }
    if (!ExecuteSdPull(file_id, clean_dst, expected_sha256, expected_size, out_err)) {
        return false;
    }

    char full_tar[160]{};
    if (!DeskbotSdStorage::BuildSafePath(clean_dst, full_tar, sizeof(full_tar))) {
        out_err = "Bundle path buffer overflow";
        return false;
    }
    SemaphoreHandle_t sd_mtx = sd_->GetIoMutex();
    if (sd_mtx == nullptr) {
        out_err = "SD mutex unavailable";
        return false;
    }

    FILE* tar_fp = nullptr;
    {
        ScopedSdMutex sd_lock(sd_mtx);
        if (sd_lock.locked) tar_fp = std::fopen(full_tar, "rb");
    }
    if (tar_fp == nullptr) {
        out_err = "Failed to open downloaded bundle";
        return false;
    }

    struct BundleWork {
        uint8_t buf[kPullBufBytes];
        uint8_t hdr[512];
        char    raw_rel[260];
        char    entry_rel[104];
        char    tmp_rel[112];
        char    full_tmp[160];
        char    full_entry[160];
    };
    auto* work = static_cast<BundleWork*>(
        heap_caps_malloc(sizeof(BundleWork), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (work == nullptr) {
        work = static_cast<BundleWork*>(std::malloc(sizeof(BundleWork)));
    }
    if (work == nullptr) {
        ScopedSdMutex sd_lock(sd_mtx);
        std::fclose(tar_fp);
        std::remove(full_tar);
        out_err = "OOM bundle extract buffer";
        return false;
    }

    uint8_t* buf = work->buf;
    uint8_t* hdr = work->hdr;
    bool ok = true;
    uint32_t zero_blocks = 0U;

    while (ok) {
        size_t got = 0U;
        {
            ScopedSdMutex sd_lock(sd_mtx);
            if (!sd_lock.locked) {
                out_err = "SD mutex timeout reading bundle";
                ok = false;
                break;
            }
            got = std::fread(hdr, 1, 512U, tar_fp);
        }
        if (got == 0U) {
            break;
        }
        if (got != 512U) {
            out_err = "Truncated tar header";
            ok = false;
            break;
        }
        if (TarIsZeroBlock(hdr)) {
            zero_blocks++;
            if (zero_blocks >= 2U) break;
            continue;
        }
        zero_blocks = 0U;

        if (std::memcmp(hdr + 257, "ustar", 5) != 0 || !TarVerifyChecksum(hdr)) {
            out_err = "Invalid ustar header or checksum";
            ok = false;
            break;
        }

        uint64_t fsize = 0ULL;
        if (!TarParseOctal(hdr + 124, 12, fsize) || fsize > 8ULL * 1024ULL * 1024ULL) {
            out_err = "Invalid tar entry size";
            ok = false;
            break;
        }

        const char typeflag = static_cast<char>(hdr[156]);
        if (typeflag == '5') {
            continue;
        }
        if (typeflag != '0' && typeflag != '\0') {
            out_err = "Unsupported tar entry type";
            ok = false;
            break;
        }

        if (!TarBuildEntryPath(hdr, work->raw_rel, sizeof(work->raw_rel)) ||
            !IsSafeRelPath(work->raw_rel, work->entry_rel, sizeof(work->entry_rel)) ||
            std::strncmp(work->entry_rel, "sounds/", 7) != 0) {
            out_err = "Rejected unsafe tar member path";
            ok = false;
            break;
        }

        std::snprintf(work->tmp_rel, sizeof(work->tmp_rel), "%.96s.tmp", work->entry_rel);
        if (!DeskbotSdStorage::BuildSafePath(work->tmp_rel, work->full_tmp, sizeof(work->full_tmp)) ||
            !DeskbotSdStorage::BuildSafePath(work->entry_rel, work->full_entry, sizeof(work->full_entry))) {
            out_err = "Entry path overflow";
            ok = false;
            break;
        }

        if (before_write_cb_) before_write_cb_(work->entry_rel);

        FILE* out_fp = nullptr;
        {
            ScopedSdMutex sd_lock(sd_mtx);
            if (sd_lock.locked) {
                EnsureParentDirs(work->entry_rel);
                out_fp = std::fopen(work->full_tmp, "wb");
            }
        }
        if (out_fp == nullptr) {
            out_err = "Failed to open extracted .tmp file";
            ok = false;
            break;
        }

        uint64_t rem = fsize;
        while (rem > 0ULL && ok) {
            const size_t want = static_cast<size_t>(std::min<uint64_t>(rem, kPullBufBytes));
            ScopedSdMutex sd_lock(sd_mtx);
            if (!sd_lock.locked) {
                out_err = "SD mutex timeout extracting file";
                ok = false;
                break;
            }
            const size_t nread = std::fread(buf, 1, want, tar_fp);
            if (nread != want || std::fwrite(buf, 1, nread, out_fp) != nread) {
                out_err = "Bundle extract I/O error";
                ok = false;
                break;
            }
            rem -= static_cast<uint64_t>(nread);
        }

        {
            ScopedSdMutex sd_lock(sd_mtx, pdMS_TO_TICKS(2000));
            std::fflush(out_fp);
            std::fclose(out_fp);
            if (ok) {
                std::remove(work->full_entry);
                if (std::rename(work->full_tmp, work->full_entry) != 0) {
                    std::remove(work->full_tmp);
                    out_err = "Atomic extract rename failed";
                    ok = false;
                }
            } else {
                std::remove(work->full_tmp);
            }
        }

        if (!ok) break;

        const uint64_t pad = (512ULL - (fsize % 512ULL)) % 512ULL;
        if (pad > 0ULL) {
            ScopedSdMutex sd_lock(sd_mtx);
            if (!sd_lock.locked || std::fseek(tar_fp, static_cast<long>(pad), SEEK_CUR) != 0) {
                out_err = "Failed to skip tar padding";
                ok = false;
                break;
            }
        }

        out_extracted++;
        out_bytes += static_cast<uint32_t>(fsize);
        if ((out_extracted & 3U) == 0U) {
            vTaskDelay(1);
        }
    }

    {
        ScopedSdMutex sd_lock(sd_mtx, pdMS_TO_TICKS(2000));
        std::fclose(tar_fp);
        std::remove(full_tar);
    }
    std::free(work);

    if (ok && after_change_cb_) {
        after_change_cb_("sounds/");
    }
    if (ok) {
        ESP_LOGI(kTag, "Bundle extract OK: %s (%u files, %u bytes)",
                 clean_dst, static_cast<unsigned>(out_extracted), static_cast<unsigned>(out_bytes));
    } else {
        ESP_LOGW(kTag, "Bundle extract failed (%s): %s", clean_dst, out_err.c_str());
    }
    return ok;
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
    NormalizePullBaseUrlStr(url);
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
    ScopedWifiPerformance wifi_perf;
    SdTransferHttp transfer_http(url);
    auto* http = &transfer_http;
    if (!http->Ready()) {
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

bool DeskbotCloudBridge::ExecuteSdHash(const char* src_path, std::string& out_data,
                                      std::string& out_err) {
    char clean[104]{}, full[160]{};
    if (!IsSafeRelPath(src_path, clean, sizeof(clean)) || clean[0] == '\0' ||
        !DeskbotSdStorage::BuildSafePath(clean, full, sizeof(full))) {
        out_err = "Unsafe src_path";
        return false;
    }
    auto* buffer = static_cast<uint8_t*>(
        heap_caps_malloc(kPullBufBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (buffer == nullptr) {
        out_err = "OOM hash buffer";
        return false;
    }
    ScopedSdMutex lock(sd_->GetIoMutex());
    if (!lock.locked) {
        std::free(buffer);
        out_err = "SD mutex timeout";
        return false;
    }
    struct stat st{};
    FILE* fp = (stat(full, &st) == 0 && S_ISREG(st.st_mode)) ? std::fopen(full, "rb") : nullptr;
    if (fp == nullptr || st.st_size < 0 || static_cast<size_t>(st.st_size) > kMaxPullBytes) {
        if (fp != nullptr) std::fclose(fp);
        std::free(buffer);
        out_err = "Source file not found on SD or exceeds hash limit";
        return false;
    }
    psa_hash_operation_t op = PSA_HASH_OPERATION_INIT;
    bool ok = psa_hash_setup(&op, PSA_ALG_SHA_256) == PSA_SUCCESS;
    size_t bytes = 0;
    while (ok) {
        const size_t n = std::fread(buffer, 1, kPullBufBytes, fp);
        if (std::ferror(fp)) { ok = false; break; }
        if (n == 0) break;
        bytes += n;
        ok = psa_hash_update(&op, buffer, n) == PSA_SUCCESS;
    }
    std::fclose(fp);
    std::free(buffer);
    uint8_t digest[32]{};
    size_t length = 0;
    if (ok) ok = psa_hash_finish(&op, digest, sizeof(digest), &length) == PSA_SUCCESS;
    psa_hash_abort(&op);
    if (!ok || length != sizeof(digest) || bytes != static_cast<size_t>(st.st_size)) {
        out_err = "SD read/hash failed";
        return false;
    }
    char hex[65]{};
    for (size_t i = 0; i < sizeof(digest); ++i) {
        std::snprintf(hex + i * 2, 3, "%02x", static_cast<unsigned>(digest[i]));
    }
    out_data = "{\"path\":\"";
    AppendJsonEscaped(out_data, clean);
    out_data += "\",\"size\":" + std::to_string(bytes) + ",\"sha256\":\"" + hex + "\"}";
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

    if (std::strcmp(cmd, "sd_hash") == 0) {
        const cJSON* path = cJSON_GetObjectItemCaseSensitive(params, "path");
        return ExecuteSdHash(cJSON_IsString(path) ? path->valuestring : "", out_data_json, out_err);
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
    int64_t last_music_poll = 0;
    int64_t last_telemetry_us = 0LL;

    auto send_ws_payload = [&](const std::string& payload, const char* context) -> bool {
        bool sent = false;
        if (ws) {
            auto send_frames = [&]() {
                return SendCloudTextFrames(payload.data(), payload.size(),
                    [&](const char* data, size_t size, bool fin) {
                        return ws->Send(data, size, false, fin);
                    });
            };
            if (payload.size() >= 4096U) {
                ScopedWifiPerformance wifi_perf;
                sent = send_frames();
            } else {
                sent = send_frames();
            }
        }
        if (sent) {
            return true;
        }
        ESP_LOGW(kTag, "%s send failed (%u B); reconnecting",
                 context, static_cast<unsigned>(payload.size()));
        if (ws) {
            ws->Close();
            ws.reset();
        }
        connected_.store(false, std::memory_order_release);
        return false;
    };

    auto flush_pending_pong = [&]() {
        std::array<uint8_t, 125> data{};
        size_t length = 0;
        taskENTER_CRITICAL(&pong_mux_);
        const bool pending = pending_pong_.Take(data, length);
        taskEXIT_CRITICAL(&pong_mux_);
        if (!pending) return true;
        if (ws && ws->IsConnected() && ws->SendPong(data.data(), length)) return true;
        if (ws) { ws->Close(); ws.reset(); }
        connected_.store(false, std::memory_order_release);
        return false;
    };

    while (true) {
        stack_hwm_.store(uxTaskGetStackHighWaterMark(nullptr), std::memory_order_release);
        const auto cfg = GetConfig();

        PendingPairingReq preq{};
        if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(20)) == pdTRUE) {
            if (pending_pairing_.has_pending) {
                preq = std::move(pending_pairing_);
                pending_pairing_.has_pending = false;
            }
            xSemaphoreGive(mutex_);
        }
        if (preq.has_pending && preq.cb) {
            std::string code;
            std::string dev_id;
            std::string err;
            const bool ok = RequestPairingCode(code, dev_id, err);
            preq.cb(ok, code, dev_id, err);
        }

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
                taskENTER_CRITICAL(&pong_mux_);
                pending_pong_.Reset();
                taskEXIT_CRITICAL(&pong_mux_);
                ws->OnPing([this](const char* data, size_t length) {
                    taskENTER_CRITICAL(&pong_mux_);
                    const bool valid = pending_pong_.Store(data, length);
                    taskEXIT_CRITICAL(&pong_mux_);
                    if (!valid) reconnect_req_.store(true, std::memory_order_release);
                    if (task_ != nullptr) xTaskNotifyGive(task_);
                });
                ws->OnPong([this](const char*, size_t) { heartbeat_.OnPong(esp_timer_get_time()); });
                ws->SetHeader("Authorization", (std::string("Bearer ") + cfg.device_secret).c_str());
                ws->SetHeader("X-Device-Id", cfg.device_id);
                ws->OnData([this](const char* data, size_t len, bool binary) {
                    if (!binary && data != nullptr && len > 0U && rx_queue_ != nullptr) {
                        // Authenticated server traffic also proves liveness;
                        // do not reconnect an active RPC stream for a delayed Pong.
                        heartbeat_.OnTraffic(esp_timer_get_time());
                        auto* copy = new std::string(data, len);
                        if (xQueueSend(rx_queue_, &copy, 0) != pdTRUE) {
                            delete copy;
                        } else if (task_ != nullptr) {
                            xTaskNotifyGive(task_);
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
                    heartbeat_.Reset(esp_timer_get_time());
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

        if (!flush_pending_pong()) continue;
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
                        if (cJSON_IsString(t_obj) && std::strcmp(t_obj->valuestring, "translate_res") == 0) {
                            const cJSON* ok_obj = cJSON_GetObjectItemCaseSensitive(root, "ok");
                            const cJSON* txt_obj = cJSON_GetObjectItemCaseSensitive(root, "text");
                            if (cJSON_IsTrue(ok_obj) && cJSON_IsNumber(id_obj) && cJSON_IsString(txt_obj) &&
                                txt_obj->valuestring[0] != '\0' && translate_cb_) {
                                translate_cb_(static_cast<uint32_t>(id_obj->valuedouble), txt_obj->valuestring);
                            }
                        } else if (cJSON_IsString(t_obj) && std::strcmp(t_obj->valuestring, "rpc") == 0 &&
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
                                const char* fid_str = cJSON_IsString(fid) ? fid->valuestring : "";
                                const char* dst_str = cJSON_IsString(dst) ? dst->valuestring : "";
                                std::string ack = "{\"type\":\"sd_pull_ack\",\"file_id\":\"";
                                AppendJsonEscaped(ack, fid_str);
                                ack += "\",\"dst_path\":\"";
                                AppendJsonEscaped(ack, dst_str);
                                ack += "\",\"ok\":";
                                ack += ok ? "true" : "false";
                                if (!ok && !err_str.empty()) {
                                    ack += ",\"error\":\"";
                                    AppendJsonEscaped(ack, err_str.c_str());
                                    ack += "\"";
                                }
                                ack += "}";
                                send_ws_payload(ack, "SD pull ack");
                            } else if (std::strcmp(cmd, "sd_pull_bundle") == 0 && cJSON_IsObject(par_obj)) {
                                const cJSON* fid = cJSON_GetObjectItemCaseSensitive(par_obj, "file_id");
                                const cJSON* dst = cJSON_GetObjectItemCaseSensitive(par_obj, "dst_path");
                                const cJSON* sha = cJSON_GetObjectItemCaseSensitive(par_obj, "sha256");
                                const cJSON* sz = cJSON_GetObjectItemCaseSensitive(par_obj, "size");
                                uint32_t extracted = 0U;
                                uint32_t total_bytes = 0U;
                                ok = ExecuteSdPullBundle(
                                    cJSON_IsString(fid) ? fid->valuestring : "",
                                    cJSON_IsString(dst) ? dst->valuestring : "",
                                    cJSON_IsString(sha) ? sha->valuestring : "",
                                    cJSON_IsNumber(sz) ? static_cast<size_t>(sz->valuedouble) : 0U,
                                    extracted, total_bytes, err_str);
                                if (ok) {
                                    pull_ok_count_++;
                                    char ok_buf[96]{};
                                    std::snprintf(ok_buf, sizeof(ok_buf),
                                                  "{\"ok\":true,\"extracted\":%u,\"bytes\":%u}",
                                                  static_cast<unsigned>(extracted),
                                                  static_cast<unsigned>(total_bytes));
                                    data_json = ok_buf;
                                } else {
                                    pull_fail_count_++;
                                }
                                const char* fid_str = cJSON_IsString(fid) ? fid->valuestring : "";
                                const char* dst_str = cJSON_IsString(dst) ? dst->valuestring : "";
                                std::string ack = "{\"type\":\"sd_pull_ack\",\"file_id\":\"";
                                AppendJsonEscaped(ack, fid_str);
                                ack += "\",\"dst_path\":\"";
                                AppendJsonEscaped(ack, dst_str);
                                ack += "\",\"ok\":";
                                ack += ok ? "true" : "false";
                                if (!ok && !err_str.empty()) {
                                    ack += ",\"error\":\"";
                                    AppendJsonEscaped(ack, err_str.c_str());
                                    ack += "\"";
                                }
                                ack += "}";
                                send_ws_payload(ack, "SD bundle pull ack");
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
                            } else if (std::strcmp(cmd, "sd_hash") == 0 ||
                                       std::strcmp(cmd, "sd_list") == 0 ||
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
                                AppendJsonEscaped(reply, err_str.c_str());
                                reply += "\"";
                            }
                            reply += "}";
                            send_ws_payload(reply, "RPC reply");
                        }
                        cJSON_Delete(root);
                    }
                }
                delete msg;
                msg = nullptr;
                if (!flush_pending_pong()) break;
                if (!ws || !ws->IsConnected()) {
                    break;
                }
            }
        }
        if (!ws || !ws->IsConnected()) {
            continue;
        }

        // Flush queued device events (FIFO, up to 4 per cycle) and pending subtitle translation request
        if (ws && ws->IsConnected() && mutex_ != nullptr) {
            bool ev_send_failed = false;
            for (size_t i = 0; i < kEventQueueCap; ++i) {
                std::string ev_payload;
                if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(20)) == pdTRUE) {
                    if (event_count_ > 0U) {
                        ev_payload = std::move(event_queue_[event_head_]);
                        event_queue_[event_head_].clear();
                        event_head_ = (event_head_ + 1U) % kEventQueueCap;
                        event_count_--;
                    }
                    xSemaphoreGive(mutex_);
                }
                if (ev_payload.empty()) {
                    break;
                }
                if (!send_ws_payload(ev_payload, "Device event")) {
                    ev_send_failed = true;
                    break;
                }
            }
            if (ev_send_failed) {
                continue;
            }
            PendingTranslate tr{};
            if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(20)) == pdTRUE) {
                if (pending_translate_.has_pending) {
                    tr = std::move(pending_translate_);
                    pending_translate_.has_pending = false;
                }
                xSemaphoreGive(mutex_);
            }
            if (tr.has_pending && !tr.text.empty()) {
                cJSON* req = cJSON_CreateObject();
                if (req != nullptr) {
                    cJSON_AddStringToObject(req, "type", "translate_req");
                    cJSON_AddNumberToObject(req, "req_id", static_cast<double>(tr.req_id));
                    cJSON_AddStringToObject(req, "target", tr.target);
                    cJSON_AddStringToObject(req, "text", tr.text.c_str());
                    char* json_str = cJSON_PrintUnformatted(req);
                    bool tr_ok = true;
                    if (json_str != nullptr) {
                        tr_ok = send_ws_payload(std::string(json_str), "Translate req");
                        cJSON_free(json_str);
                    }
                    cJSON_Delete(req);
                    if (!tr_ok) {
                        continue;
                    }
                }
            }
        }

        // Send 15-second heartbeat telemetry
        const int64_t now_us = esp_timer_get_time();
        if (ws && ws->IsConnected() && music_lookup_ && now_us - last_music_poll >= 500000) {
            last_music_poll = now_us;
            const auto frame = music_lookup_();
            if (!frame.empty() && !send_ws_payload(frame, "Music lookup")) continue;
        }
        if (ws && ws->IsConnected() && telemetry_cb_ &&
            (last_telemetry_us == 0LL || (now_us - last_telemetry_us) >= 15000000LL)) {
            last_telemetry_us = now_us;
            if (!send_ws_payload(telemetry_cb_(), "Telemetry")) {
                continue;
            }
        }
        if (ws && ws->IsConnected()) {
            const auto action = heartbeat_.Tick(esp_timer_get_time());
            if (action == CloudHeartbeat::Action::kPing) ws->Ping();
            else if (action == CloudHeartbeat::Action::kReconnect) {
                ESP_LOGW(kTag, "Cloud pong timeout; reconnecting");
                ws->Close();
                ws.reset();
                connected_.store(false, std::memory_order_release);
            }
        }

        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(150));
    }
}

} // namespace deskbot_fw
