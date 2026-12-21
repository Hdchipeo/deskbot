#include "deskbot_wifi_config_service.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_system.h>
#include <ssid_manager.h>
#include <wifi_manager.h>

namespace deskbot_fw {

namespace {

constexpr const char* kTag = "DeskbotWifiCfg";
constexpr EventBits_t kBitGotIp = BIT0;
constexpr EventBits_t kBitDisconnected = BIT1;
constexpr EventBits_t kBitCancelled = BIT2;
constexpr uint32_t kConnectTimeoutMs = 12000U;

} // namespace

DeskbotWifiConfigService::~DeskbotWifiConfigService() {
    if (worker_task_ != nullptr) {
        vTaskDelete(worker_task_);
        worker_task_ = nullptr;
    }
    if (cmd_queue_ != nullptr) {
        vQueueDelete(cmd_queue_);
        cmd_queue_ = nullptr;
    }
    if (conn_events_ != nullptr) {
        vEventGroupDelete(conn_events_);
        conn_events_ = nullptr;
    }
}

void DeskbotWifiConfigService::SetSessionEndedCallback(SessionEndedCallback cb) {
    session_ended_cb_ = std::move(cb);
}

void DeskbotWifiConfigService::EnsureWorkerCreated() {
    if (conn_events_ == nullptr) {
        conn_events_ = xEventGroupCreate();
    }
    if (cmd_queue_ == nullptr) {
        cmd_queue_ = xQueueCreate(8, sizeof(Cmd));
    }
    if (worker_task_ == nullptr) {
        xTaskCreatePinnedToCore(WorkerTaskEntry, "deskbot_wifi_cfg", 4096, this, 3, &worker_task_, 0);
    }
}

void DeskbotWifiConfigService::LogResourceStats(const char* stage) const {
    ESP_LOGI(kTag, "[%s] FreeHeap=%lu FreeDMA=%lu StackHWM=%u",
             stage,
             static_cast<unsigned long>(esp_get_free_heap_size()),
             static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_DMA)),
             worker_task_ ? static_cast<unsigned>(uxTaskGetStackHighWaterMark(worker_task_)) : 0U);
}

bool DeskbotWifiConfigService::BeginSession(bool can_cancel_to_idle) {
    EnsureWorkerCreated();
    if (cmd_queue_ == nullptr || worker_task_ == nullptr) {
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(snap_mutex_);
        snapshot_ = deskbot::WifiUiSnapshot{};
        snapshot_.phase = deskbot::WifiUiPhase::kScanning;
        snapshot_.can_cancel_to_idle = can_cancel_to_idle;
        RefreshSavedListLocked();
        snapshot_.generation++;
    }

    active_.store(true, std::memory_order_release);
    fallback_ap_active_.store(false, std::memory_order_release);
    cancel_requested_.store(false, std::memory_order_release);

    Cmd cmd{};
    cmd.type = CmdType::kBegin;
    cmd.flag = can_cancel_to_idle;
    if (xQueueSend(cmd_queue_, &cmd, pdMS_TO_TICKS(50)) != pdTRUE) {
        return false;
    }
    return true;
}

void DeskbotWifiConfigService::AbortSession(bool notify_callback) {
    if (!active_.load(std::memory_order_acquire)) {
        return;
    }
    cancel_requested_.store(true, std::memory_order_release);
    if (conn_events_ != nullptr) {
        xEventGroupSetBits(conn_events_, kBitCancelled);
    }
    Cmd cmd{};
    cmd.type = CmdType::kExit;
    cmd.flag = false;
    cmd.index = notify_callback ? 1 : 0;
    if (cmd_queue_ != nullptr) {
        xQueueSend(cmd_queue_, &cmd, 0);
    }
}

void DeskbotWifiConfigService::RequestScan() {
    if (!active_.load(std::memory_order_acquire) || cmd_queue_ == nullptr) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(snap_mutex_);
        if (snapshot_.phase == deskbot::WifiUiPhase::kScanning ||
            snapshot_.phase == deskbot::WifiUiPhase::kConnecting) return;
        snapshot_.phase = deskbot::WifiUiPhase::kScanning;
        snapshot_.generation++;
    }
    Cmd cmd{};
    cmd.type = CmdType::kScan;
    if (xQueueSend(cmd_queue_, &cmd, 0) != pdTRUE) {
        std::lock_guard<std::mutex> lock(snap_mutex_);
        snapshot_.phase = deskbot::WifiUiPhase::kFailed;
        snapshot_.last_error = deskbot::WifiConnectError::kDriverError;
        snapshot_.generation++;
    }
}

void DeskbotWifiConfigService::RequestConnect(const char* ssid,
                                              const char* password,
                                              uint8_t channel_hint,
                                              bool use_saved_password) {
    if (!active_.load(std::memory_order_acquire) || cmd_queue_ == nullptr || ssid == nullptr) {
        return;
    }
    cancel_requested_.store(false, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(snap_mutex_);
        snapshot_.phase = deskbot::WifiUiPhase::kConnecting;
        snapshot_.last_error = deskbot::WifiConnectError::kNone;
        std::snprintf(snapshot_.target_ssid, sizeof(snapshot_.target_ssid), "%s", ssid);
        snapshot_.connected_ip[0] = '\0';
        snapshot_.generation++;
    }
    Cmd cmd{};
    cmd.type = CmdType::kConnect;
    std::snprintf(cmd.ssid, sizeof(cmd.ssid), "%s", ssid);
    std::snprintf(cmd.password, sizeof(cmd.password), "%s", password ? password : "");
    cmd.channel = channel_hint;
    cmd.flag = use_saved_password;
    if (xQueueSend(cmd_queue_, &cmd, 0) != pdTRUE) {
        std::lock_guard<std::mutex> lock(snap_mutex_);
        snapshot_.phase = deskbot::WifiUiPhase::kFailed;
        snapshot_.last_error = deskbot::WifiConnectError::kDriverError;
        snapshot_.generation++;
    }
}

void DeskbotWifiConfigService::RequestCancelConnect() {
    cancel_requested_.store(true, std::memory_order_release);
    if (conn_events_ != nullptr) {
        xEventGroupSetBits(conn_events_, kBitCancelled);
    }
}

void DeskbotWifiConfigService::RequestRemoveSaved(int index) {
    if (cmd_queue_ == nullptr) {
        return;
    }
    Cmd cmd{};
    cmd.type = CmdType::kRemoveSaved;
    cmd.index = index;
    xQueueSend(cmd_queue_, &cmd, 0);
}

void DeskbotWifiConfigService::RequestSetDefaultSaved(int index) {
    if (cmd_queue_ == nullptr) {
        return;
    }
    Cmd cmd{};
    cmd.type = CmdType::kSetDefaultSaved;
    cmd.index = index;
    xQueueSend(cmd_queue_, &cmd, 0);
}

void DeskbotWifiConfigService::RequestStartFallbackAp() {
    if (cmd_queue_ == nullptr) {
        return;
    }
    Cmd cmd{};
    cmd.type = CmdType::kStartFallbackAp;
    xQueueSend(cmd_queue_, &cmd, 0);
}

void DeskbotWifiConfigService::RequestStopFallbackAp() {
    if (cmd_queue_ == nullptr) {
        return;
    }
    Cmd cmd{};
    cmd.type = CmdType::kStopFallbackAp;
    xQueueSend(cmd_queue_, &cmd, 0);
}

void DeskbotWifiConfigService::RequestExit(bool connected) {
    if (!active_.load(std::memory_order_acquire) || cmd_queue_ == nullptr) {
        return;
    }
    cancel_requested_.store(true, std::memory_order_release);
    if (conn_events_ != nullptr) {
        xEventGroupSetBits(conn_events_, kBitCancelled);
    }
    Cmd cmd{};
    cmd.type = CmdType::kExit;
    cmd.flag = true;
    cmd.index = connected ? 1 : 0;
    xQueueSend(cmd_queue_, &cmd, 0);
}

bool DeskbotWifiConfigService::PollSnapshot(uint32_t last_gen, deskbot::WifiUiSnapshot& out) {
    std::lock_guard<std::mutex> lock(snap_mutex_);
    if (snapshot_.generation != last_gen) {
        out = snapshot_;
        return true;
    }
    return false;
}

void DeskbotWifiConfigService::WorkerTaskEntry(void* arg) {
    auto* self = static_cast<DeskbotWifiConfigService*>(arg);
    Cmd cmd{};
    while (true) {
        if (xQueueReceive(self->cmd_queue_, &cmd, portMAX_DELAY) == pdTRUE) {
            self->ProcessCommand(cmd);
        }
    }
}

void DeskbotWifiConfigService::ProcessCommand(const Cmd& cmd) {
    switch (cmd.type) {
        case CmdType::kBegin:
            LogResourceStats("BeginSession");
            if (InitStaSession()) {
                DoScan();
            } else {
                std::lock_guard<std::mutex> lock(snap_mutex_);
                snapshot_.phase = deskbot::WifiUiPhase::kFailed;
                snapshot_.last_error = deskbot::WifiConnectError::kDriverError;
                snapshot_.generation++;
            }
            break;

        case CmdType::kScan:
            if (active_.load(std::memory_order_acquire) && !fallback_ap_active_.load(std::memory_order_acquire)) {
                DoScan();
            }
            break;

        case CmdType::kConnect:
            if (active_.load(std::memory_order_acquire) && !fallback_ap_active_.load(std::memory_order_acquire)) {
                DoConnect(cmd);
            }
            break;

        case CmdType::kRemoveSaved: {
            SsidManager::GetInstance().RemoveSsid(cmd.index);
            std::lock_guard<std::mutex> lock(snap_mutex_);
            RefreshSavedListLocked();
            const auto& saved = SsidManager::GetInstance().GetSsidList();
            for (uint8_t i = 0; i < snapshot_.scan_count; ++i) {
                bool found = false;
                for (const auto& s : saved) {
                    if (s.ssid == snapshot_.scan_list[i].ssid) {
                        found = true;
                        break;
                    }
                }
                snapshot_.scan_list[i].is_saved = found;
            }
            snapshot_.generation++;
            break;
        }

        case CmdType::kSetDefaultSaved: {
            SsidManager::GetInstance().SetDefaultSsid(cmd.index);
            std::lock_guard<std::mutex> lock(snap_mutex_);
            RefreshSavedListLocked();
            snapshot_.generation++;
            break;
        }

        case CmdType::kStartFallbackAp:
            DoStartFallbackAp();
            break;

        case CmdType::kStopFallbackAp:
            DoStopFallbackAp();
            break;

        case CmdType::kExit:
            DoEndSession(cmd.index != 0, cmd.flag, cmd.flag || cmd.index != 0);
            break;
    }
}

bool DeskbotWifiConfigService::InitStaSession() {
    auto& wifi_mgr = WifiManager::GetInstance();
    wifi_mgr.StopStation();
    wifi_mgr.StopConfigAp();

    if (sta_netif_ == nullptr) {
        sta_netif_ = esp_netif_create_default_wifi_sta();
    }
    const auto& cfg = wifi_mgr.GetConfig();
    if (sta_netif_ != nullptr && !cfg.station_hostname.empty()) {
        esp_netif_set_hostname(sta_netif_, cfg.station_hostname.c_str());
    }

    if (wifi_ev_inst_ == nullptr) {
        ESP_ERROR_CHECK(esp_event_handler_instance_register(
            WIFI_EVENT, ESP_EVENT_ANY_ID, &DeskbotWifiConfigService::WifiEventHandler, this, &wifi_ev_inst_));
    }
    if (ip_ev_inst_ == nullptr) {
        ESP_ERROR_CHECK(esp_event_handler_instance_register(
            IP_EVENT, IP_EVENT_STA_GOT_IP, &DeskbotWifiConfigService::IpEventHandler, this, &ip_ev_inst_));
    }

    if (esp_wifi_set_mode(WIFI_MODE_STA) != ESP_OK) {
        return false;
    }
    if (esp_wifi_start() != ESP_OK) {
        return false;
    }
    esp_wifi_set_ps(WIFI_PS_NONE);
    return true;
}

void DeskbotWifiConfigService::CleanupStaSession() {
    esp_wifi_scan_stop();
    esp_wifi_disconnect();

    if (wifi_ev_inst_ != nullptr) {
        esp_event_handler_instance_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_ev_inst_);
        wifi_ev_inst_ = nullptr;
    }
    if (ip_ev_inst_ != nullptr) {
        esp_event_handler_instance_unregister(IP_EVENT, IP_EVENT_STA_GOT_IP, ip_ev_inst_);
        ip_ev_inst_ = nullptr;
    }

    esp_wifi_stop();
    if (sta_netif_ != nullptr) {
        esp_netif_destroy_default_wifi(sta_netif_);
        sta_netif_ = nullptr;
    }
}

void DeskbotWifiConfigService::RefreshSavedListLocked() {
    const auto& list = SsidManager::GetInstance().GetSsidList();
    snapshot_.saved_count = static_cast<uint8_t>(std::min<size_t>(list.size(), 10U));
    for (uint8_t i = 0; i < snapshot_.saved_count; ++i) {
        std::snprintf(snapshot_.saved_list[i].ssid, sizeof(snapshot_.saved_list[i].ssid), "%s", list[i].ssid.c_str());
        snapshot_.saved_list[i].channel = list[i].channel;
        snapshot_.saved_list[i].index = static_cast<int8_t>(i);
    }
}

void DeskbotWifiConfigService::DoScan() {
    {
        std::lock_guard<std::mutex> lock(snap_mutex_);
        snapshot_.phase = deskbot::WifiUiPhase::kScanning;
        snapshot_.generation++;
    }

    esp_wifi_scan_stop();
    wifi_scan_config_t scan_cfg{};
    scan_cfg.show_hidden = false;
    esp_err_t err = esp_wifi_scan_start(&scan_cfg, true);
    if (err != ESP_OK) {
        ESP_LOGW(kTag, "esp_wifi_scan_start failed: %s", esp_err_to_name(err));
        std::lock_guard<std::mutex> lock(snap_mutex_);
        snapshot_.phase = deskbot::WifiUiPhase::kScanReady;
        snapshot_.scan_count = 0U;
        snapshot_.generation++;
        return;
    }

    uint16_t ap_num = 0U;
    esp_wifi_scan_get_ap_num(&ap_num);
    std::vector<wifi_ap_record_t> records(ap_num);
    if (ap_num > 0U) {
        esp_wifi_scan_get_ap_records(&ap_num, records.data());
    }

    std::sort(records.begin(), records.end(), [](const wifi_ap_record_t& a, const wifi_ap_record_t& b) {
        return a.rssi > b.rssi;
    });

    const auto& saved_list = SsidManager::GetInstance().GetSsidList();

    std::lock_guard<std::mutex> lock(snap_mutex_);
    RefreshSavedListLocked();
    snapshot_.scan_count = 0U;

    for (const auto& rec : records) {
        if (snapshot_.scan_count >= 20U) {
            break;
        }
        const char* rec_ssid = reinterpret_cast<const char*>(rec.ssid);
        if (rec_ssid[0] == '\0') {
            continue;
        }
        bool dup = false;
        for (uint8_t k = 0; k < snapshot_.scan_count; ++k) {
            if (std::strcmp(snapshot_.scan_list[k].ssid, rec_ssid) == 0) {
                dup = true;
                break;
            }
        }
        if (dup) {
            continue;
        }

        auto& out = snapshot_.scan_list[snapshot_.scan_count++];
        out = deskbot::WifiScanEntry{};
        std::snprintf(out.ssid, sizeof(out.ssid), "%s", rec_ssid);
        out.rssi = rec.rssi;
        out.channel = rec.primary;
        out.secured = (rec.authmode != WIFI_AUTH_OPEN);
        out.enterprise = (rec.authmode == WIFI_AUTH_ENTERPRISE ||
                          rec.authmode == WIFI_AUTH_WPA3_ENT_192 ||
                          rec.authmode == WIFI_AUTH_WPA3_ENTERPRISE ||
                          rec.authmode == WIFI_AUTH_WPA2_WPA3_ENTERPRISE ||
                          rec.authmode == WIFI_AUTH_WPA_ENTERPRISE);
        for (const auto& s : saved_list) {
            if (s.ssid == out.ssid) {
                out.is_saved = true;
                break;
            }
        }
    }

    snapshot_.phase = deskbot::WifiUiPhase::kScanReady;
    snapshot_.generation++;
    ESP_LOGI(kTag, "Scan ready: %u unique 2.4GHz SSIDs", static_cast<unsigned>(snapshot_.scan_count));
}

deskbot::WifiConnectError DeskbotWifiConfigService::MapDisconnectReason(uint8_t reason, bool saw_connected) {
    switch (reason) {
        case WIFI_REASON_AUTH_FAIL:
        case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
        case WIFI_REASON_HANDSHAKE_TIMEOUT:
        case WIFI_REASON_MIC_FAILURE:
        case WIFI_REASON_AUTH_EXPIRE:
        case WIFI_REASON_ASSOC_NOT_AUTHED:
        case WIFI_REASON_AKMP_INVALID:
        case WIFI_REASON_GROUP_CIPHER_INVALID:
        case WIFI_REASON_PAIRWISE_CIPHER_INVALID:
            return deskbot::WifiConnectError::kWrongPassword;
        case WIFI_REASON_NO_AP_FOUND:
            return deskbot::WifiConnectError::kApNotFound;
        default:
            return saw_connected ? deskbot::WifiConnectError::kDhcpTimeout
                                 : deskbot::WifiConnectError::kDriverError;
    }
}

void DeskbotWifiConfigService::DoConnect(const Cmd& cmd) {
    std::string password = cmd.password;
    if (cmd.flag) {
        const auto& list = SsidManager::GetInstance().GetSsidList();
        for (const auto& s : list) {
            if (s.ssid == cmd.ssid) {
                password = s.password;
                break;
            }
        }
    }

    esp_wifi_scan_stop();
    esp_wifi_disconnect();

    wifi_config_t wifi_cfg{};
    const size_t ssid_len = std::min(std::strlen(cmd.ssid), sizeof(wifi_cfg.sta.ssid));
    std::memcpy(wifi_cfg.sta.ssid, cmd.ssid, ssid_len);

    const size_t pass_len = std::min(password.size(), sizeof(wifi_cfg.sta.password));
    std::memcpy(wifi_cfg.sta.password, password.data(), pass_len);
    wifi_cfg.sta.channel = cmd.channel;
    wifi_cfg.sta.scan_method = (cmd.channel == 0U) ? WIFI_ALL_CHANNEL_SCAN : WIFI_FAST_SCAN;
    wifi_cfg.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    wifi_cfg.sta.failure_retry_cnt = 1;
    wifi_cfg.sta.threshold.authmode = password.empty() ? WIFI_AUTH_OPEN : WIFI_AUTH_WEP;

    if (esp_wifi_set_config(WIFI_IF_STA, &wifi_cfg) != ESP_OK) {
        std::lock_guard<std::mutex> lock(snap_mutex_);
        snapshot_.phase = deskbot::WifiUiPhase::kFailed;
        snapshot_.last_error = deskbot::WifiConnectError::kDriverError;
        snapshot_.generation++;
        return;
    }

    bool connected = false;
    deskbot::WifiConnectError err_out = deskbot::WifiConnectError::kDriverError;

    for (int attempt = 0; attempt < 2; ++attempt) {
        if (cancel_requested_.load(std::memory_order_acquire)) {
            err_out = deskbot::WifiConnectError::kCancelled;
            break;
        }
        saw_sta_connected_.store(false, std::memory_order_release);
        last_disconnect_reason_.store(0U, std::memory_order_release);
        connected_ip_buf_[0] = '\0';
        xEventGroupClearBits(conn_events_, kBitGotIp | kBitDisconnected | kBitCancelled);

        esp_err_t rc = esp_wifi_connect();
        if (rc != ESP_OK) {
            ESP_LOGW(kTag, "esp_wifi_connect attempt %d failed: %s", attempt + 1, esp_err_to_name(rc));
            esp_wifi_disconnect();
            vTaskDelay(pdMS_TO_TICKS(250));
            continue;
        }

        const EventBits_t bits = xEventGroupWaitBits(
            conn_events_, kBitGotIp | kBitDisconnected | kBitCancelled, pdTRUE, pdFALSE, pdMS_TO_TICKS(kConnectTimeoutMs));

        if (bits & kBitCancelled) {
            esp_wifi_disconnect();
            err_out = deskbot::WifiConnectError::kCancelled;
            break;
        }
        if (bits & kBitGotIp) {
            connected = true;
            break;
        }

        const bool timed_out = (bits == 0);
        if (timed_out) {
            esp_wifi_disconnect();
        }
        if (timed_out && saw_sta_connected_.load(std::memory_order_acquire)) {
            err_out = deskbot::WifiConnectError::kDhcpTimeout;
            break;
        }
        err_out = MapDisconnectReason(last_disconnect_reason_.load(std::memory_order_acquire),
                                      saw_sta_connected_.load(std::memory_order_acquire));
        if (err_out == deskbot::WifiConnectError::kWrongPassword) {
            break;
        }
        // Retry once with all-channel scan in case channel hint was stale
        if (attempt == 0 && wifi_cfg.sta.channel != 0U) {
            wifi_cfg.sta.channel = 0U;
            wifi_cfg.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
            esp_wifi_set_config(WIFI_IF_STA, &wifi_cfg);
        }
    }

    if (connected) {
        uint8_t ch = cmd.channel;
        wifi_ap_record_t ap_info{};
        if (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK) {
            ch = ap_info.primary;
        }
        // Verify-Before-Commit: only save credentials after receiving a valid IPv4 address.
        SsidManager::GetInstance().AddSsid(cmd.ssid, password, ch);
        ESP_LOGI(kTag, "Verified WiFi '%s' (ch=%u, ip=%s), saved to NVS",
                 cmd.ssid, static_cast<unsigned>(ch), connected_ip_buf_);

        std::lock_guard<std::mutex> lock(snap_mutex_);
        RefreshSavedListLocked();
        snapshot_.phase = deskbot::WifiUiPhase::kConnected;
        snapshot_.last_error = deskbot::WifiConnectError::kNone;
        std::snprintf(snapshot_.target_ssid, sizeof(snapshot_.target_ssid), "%s", cmd.ssid);
        std::snprintf(snapshot_.connected_ip, sizeof(snapshot_.connected_ip), "%s", connected_ip_buf_);
        snapshot_.generation++;
    } else {
        esp_wifi_disconnect();
        if (err_out == deskbot::WifiConnectError::kCancelled) {
            std::lock_guard<std::mutex> lock(snap_mutex_);
            snapshot_.phase = deskbot::WifiUiPhase::kScanReady;
            snapshot_.last_error = deskbot::WifiConnectError::kCancelled;
            snapshot_.generation++;
            return;
        }
        ESP_LOGW(kTag, "Connect to '%s' failed (err=%d, raw_reason=%u)",
                 cmd.ssid, static_cast<int>(err_out),
                 static_cast<unsigned>(last_disconnect_reason_.load(std::memory_order_acquire)));
        std::lock_guard<std::mutex> lock(snap_mutex_);
        snapshot_.phase = deskbot::WifiUiPhase::kFailed;
        snapshot_.last_error = err_out;
        snapshot_.generation++;
    }
}

void DeskbotWifiConfigService::DoStartFallbackAp() {
    if (fallback_ap_active_.load(std::memory_order_acquire)) {
        return;
    }
    CleanupStaSession();

    auto& wifi_mgr = WifiManager::GetInstance();
    wifi_mgr.StartConfigAp();
    fallback_ap_active_.store(true, std::memory_order_release);

    std::lock_guard<std::mutex> lock(snap_mutex_);
    snapshot_.phase = deskbot::WifiUiPhase::kFallbackAp;
    std::snprintf(snapshot_.fallback_ap_ssid, sizeof(snapshot_.fallback_ap_ssid), "%s", wifi_mgr.GetApSsid().c_str());
    std::snprintf(snapshot_.fallback_ap_url, sizeof(snapshot_.fallback_ap_url), "%s", wifi_mgr.GetApWebUrl().c_str());
    snapshot_.generation++;
}

void DeskbotWifiConfigService::DoStopFallbackAp() {
    if (!fallback_ap_active_.load(std::memory_order_acquire)) {
        return;
    }
    WifiManager::GetInstance().StopConfigAp();
    fallback_ap_active_.store(false, std::memory_order_release);
    if (InitStaSession()) {
        DoScan();
    }
}

void DeskbotWifiConfigService::DoEndSession(bool connected, bool restart_station, bool notify_callback) {
    if (!active_.exchange(false, std::memory_order_acq_rel)) {
        return;
    }
    if (fallback_ap_active_.exchange(false, std::memory_order_acq_rel)) {
        WifiManager::GetInstance().StopConfigAp();
    } else {
        CleanupStaSession();
    }
    {
        std::lock_guard<std::mutex> lock(snap_mutex_);
        snapshot_.phase = deskbot::WifiUiPhase::kClosed;
        snapshot_.generation++;
    }
    LogResourceStats("EndSession");

    if (notify_callback && session_ended_cb_) {
        session_ended_cb_(connected, restart_station);
    }
}

void DeskbotWifiConfigService::WifiEventHandler(void* arg,
                                                esp_event_base_t /*base*/,
                                                int32_t id,
                                                void* data) {
    auto* self = static_cast<DeskbotWifiConfigService*>(arg);
    if (self == nullptr) {
        return;
    }
    if (id == WIFI_EVENT_STA_CONNECTED) {
        self->saw_sta_connected_.store(true, std::memory_order_release);
    } else if (id == WIFI_EVENT_STA_DISCONNECTED) {
        const auto* ev = static_cast<const wifi_event_sta_disconnected_t*>(data);
        if (ev != nullptr) {
            self->last_disconnect_reason_.store(ev->reason, std::memory_order_release);
        }
        if (self->conn_events_ != nullptr) {
            xEventGroupSetBits(self->conn_events_, kBitDisconnected);
        }
    }
}

void DeskbotWifiConfigService::IpEventHandler(void* arg,
                                              esp_event_base_t /*base*/,
                                              int32_t id,
                                              void* data) {
    auto* self = static_cast<DeskbotWifiConfigService*>(arg);
    if (self == nullptr || id != IP_EVENT_STA_GOT_IP) {
        return;
    }
    const auto* ev = static_cast<const ip_event_got_ip_t*>(data);
    if (ev != nullptr) {
        esp_ip4addr_ntoa(&ev->ip_info.ip, self->connected_ip_buf_, sizeof(self->connected_ip_buf_));
    }
    if (self->conn_events_ != nullptr) {
        xEventGroupSetBits(self->conn_events_, kBitGotIp);
    }
}

} // namespace deskbot_fw
