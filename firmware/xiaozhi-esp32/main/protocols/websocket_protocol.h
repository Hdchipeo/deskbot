#ifndef _WEBSOCKET_PROTOCOL_H_
#define _WEBSOCKET_PROTOCOL_H_


#include "protocol.h"
#include "voice_stall_guard.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <web_socket.h>
#include <freertos/FreeRTOS.h>
#include <freertos/event_groups.h>
#include <freertos/task.h>

#define WEBSOCKET_PROTOCOL_SERVER_HELLO_EVENT (1 << 0)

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
    bool SendAudio(std::unique_ptr<AudioStreamPacket> packet) override;
    bool OpenAudioChannel() override;
    void CloseAudioChannel(bool send_goodbye = true) override;
    bool IsAudioChannelOpened() const override;

private:
    EventGroupHandle_t event_group_handle_;
    mutable std::mutex websocket_mutex_;
    std::shared_ptr<WebSocket> websocket_;
    WebsocketOverrideConfig override_cfg_{};
    int version_ = 1;
    deskbot_fw::SendFailureTracker audio_send_failures_;
    deskbot_fw::IdempotentCloseGate close_gate_;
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
