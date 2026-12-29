#ifndef _WEBSOCKET_PROTOCOL_H_
#define _WEBSOCKET_PROTOCOL_H_


#include "protocol.h"
#include "voice_stall_guard.h"
#include "voice_wake_telemetry.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <web_socket.h>
#include <freertos/FreeRTOS.h>
#include <freertos/event_groups.h>
#include <freertos/task.h>

#define WEBSOCKET_PROTOCOL_SERVER_HELLO_EVENT (1 << 0)
#define WEBSOCKET_PROTOCOL_CANCEL_EVENT (1 << 1)
#define WEBSOCKET_PROTOCOL_SESSION_RESUMED_EVENT (1 << 2)
#define WEBSOCKET_PROTOCOL_DISCONNECTED_EVENT (1 << 3)

struct WebsocketOverrideConfig {
    bool enabled = false;
    std::string url;
    std::string token;
    int version = 1;
    int hello_timeout_ms = 10000;
    std::string extra_device_id;
};

class WebsocketProtocol : public Protocol {
public:
    WebsocketProtocol();
    explicit WebsocketProtocol(WebsocketOverrideConfig override_cfg);
    ~WebsocketProtocol();

    bool Start() override;
    void PreloadSettings() override;
    void CancelPendingIo() override;
    void ClearCancelPendingIo() override;
    bool ResumeWarmSession(const std::string& wake_id, int timeout_ms = 2500) override;
    bool BeginWarmSessionResume(const std::string& wake_id) override;
    bool IsWarmResumeAckTimedOut(int64_t now_us, int64_t timeout_us) const override;
    bool SendAudio(std::unique_ptr<AudioStreamPacket> packet) override;
    bool OpenAudioChannel() override;
    bool OpenPreconnectChannel() override;
    bool SendHeartbeat() override;
    void ReleaseIdleResources() override;
    void CloseAudioChannel(bool send_goodbye = true) override;
    bool IsAudioChannelOpened() const override;

    void SetWakeTraceId(const std::string& wake_id) override;
    TransportOpenMetrics GetLastOpenMetrics() const override;

private:
    EventGroupHandle_t event_group_handle_;
    mutable std::mutex websocket_mutex_;
    std::shared_ptr<WebSocket> websocket_;
    WebsocketOverrideConfig override_cfg_{};
    int version_ = 1;
    std::string cached_url_;
    std::string cached_token_;
    int cached_version_ = 1;
    int cached_hello_timeout_ms_ = 10000;
    std::string cached_mac_;
    std::string cached_client_uuid_;
    bool config_preloaded_ = false;
    mutable std::mutex trace_mutex_;
    std::string active_wake_id_;
    TransportOpenMetrics open_metrics_{};
    deskbot_fw::BoundedDnsCache dns_cache_;
    deskbot_fw::SendFailureTracker audio_send_failures_;
    deskbot_fw::IdempotentCloseGate close_gate_;
    std::atomic<bool> cancel_requested_{false};
    std::atomic<bool> preconnect_request_{false};
    std::atomic<bool> resume_ack_pending_{false};
    std::atomic<int64_t> resume_tx_us_{0};
    std::atomic<int64_t> last_rx_us_{0};
    std::atomic<TaskHandle_t> owner_task_{nullptr};
    std::shared_ptr<std::atomic<bool>> alive_ = std::make_shared<std::atomic<bool>>(true);

    std::shared_ptr<WebSocket> GetWebSocketCopy() const;
    std::shared_ptr<WebSocket> TakeWebSocket();
    void NotifyAudioChannelClosedOnce();
    void ParseServerHello(const cJSON* root);
    bool SendText(const std::string& text) override;
    std::string GetHelloMessage();
};

#endif
