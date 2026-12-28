#ifndef _WEBSOCKET_PROTOCOL_H_
#define _WEBSOCKET_PROTOCOL_H_


#include "protocol.h"

#include <web_socket.h>
#include <freertos/FreeRTOS.h>
#include <freertos/event_groups.h>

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
    std::shared_ptr<WebSocket> websocket_;
    WebsocketOverrideConfig override_cfg_{};
    int version_ = 1;
    int audio_send_fail_streak_ = 0;

    void ParseServerHello(const cJSON* root);
    bool SendText(const std::string& text) override;
    std::string GetHelloMessage();
};

#endif
