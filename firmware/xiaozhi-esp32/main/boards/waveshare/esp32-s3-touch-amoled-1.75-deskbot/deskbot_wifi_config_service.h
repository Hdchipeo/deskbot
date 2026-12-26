#pragma once

#include "deskbot_wifi_ui_backend.h"
#include "deskbot_wifi_ui_types.h"

#include <atomic>
#include <esp_event.h>
#include <esp_netif.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/event_groups.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <functional>
#include <mutex>

namespace deskbot_fw {

// ESP32-S3 Core 0 worker backend for DeskbotWifiUi.
// Isolates all esp_wifi_* / esp_netif_* / NVS calls from the Core 1 LVGL task.
class DeskbotWifiConfigService : public deskbot::IWifiConfigBackend {
public:
    using SessionEndedCallback = std::function<void(bool connected, bool restart_station)>;

    DeskbotWifiConfigService() = default;
    ~DeskbotWifiConfigService() override;

    DeskbotWifiConfigService(const DeskbotWifiConfigService&) = delete;
    DeskbotWifiConfigService& operator=(const DeskbotWifiConfigService&) = delete;

    void SetSessionEndedCallback(SessionEndedCallback cb);

    // Starts a Touch WiFi Config session (stops WifiStation cleanly first).
    bool BeginSession(bool can_cancel_to_idle);
    // Force-closes an active session (e.g. if Fallback AP completed from web portal).
    void AbortSession(bool notify_callback = false);

    bool IsActive() const { return active_.load(std::memory_order_acquire); }
    bool IsFallbackApActive() const { return fallback_ap_active_.load(std::memory_order_acquire); }

    // IWifiConfigBackend
    void RequestScan() override;
    void RequestConnect(const char* ssid,
                        const char* password,
                        uint8_t channel_hint,
                        bool use_saved_password) override;
    void RequestCancelConnect() override;
    void RequestRemoveSaved(int index) override;
    void RequestSetDefaultSaved(int index) override;
    void RequestStartFallbackAp() override;
    void RequestStopFallbackAp() override;
    void RequestExit(bool connected) override;
    bool PollSnapshot(uint32_t last_gen, deskbot::WifiUiSnapshot& out) override;

private:
    enum class CmdType : uint8_t {
        kBegin = 0,
        kScan,
        kConnect,
        kRemoveSaved,
        kSetDefaultSaved,
        kStartFallbackAp,
        kStopFallbackAp,
        kExit,
    };

    struct Cmd {
        CmdType type = CmdType::kScan;
        char ssid[33]{};
        char password[65]{};
        uint8_t channel = 0U;
        bool flag = false;
        int index = -1;
    };

    static void WorkerTaskEntry(void* arg);
    static void WifiEventHandler(void* arg, esp_event_base_t base, int32_t id, void* data);
    static void IpEventHandler(void* arg, esp_event_base_t base, int32_t id, void* data);
    static deskbot::WifiConnectError MapDisconnectReason(uint8_t reason, bool saw_connected);

    void EnsureWorkerCreated();
    void ProcessCommand(const Cmd& cmd);
    bool InitStaSession();
    void CleanupStaSession();
    void RefreshSavedListLocked();
    void DoScan();
    void DoConnect(const Cmd& cmd);
    void DoStartFallbackAp();
    void DoStopFallbackAp();
    void DoEndSession(bool connected, bool restart_station, bool notify_callback);
    void LogResourceStats(const char* stage) const;

    QueueHandle_t cmd_queue_ = nullptr;
    TaskHandle_t worker_task_ = nullptr;
    EventGroupHandle_t conn_events_ = nullptr;

    esp_netif_t* sta_netif_ = nullptr;
    esp_event_handler_instance_t wifi_ev_inst_ = nullptr;
    esp_event_handler_instance_t ip_ev_inst_ = nullptr;

    mutable std::mutex snap_mutex_;
    deskbot::WifiUiSnapshot snapshot_{};

    std::atomic<bool> active_{false};
    std::atomic<bool> fallback_ap_active_{false};
    std::atomic<bool> cancel_requested_{false};
    std::atomic<bool> saw_sta_connected_{false};
    std::atomic<uint8_t> last_disconnect_reason_{0U};
    char connected_ip_buf_[16]{};

    SessionEndedCallback session_ended_cb_{};
};

} // namespace deskbot_fw
