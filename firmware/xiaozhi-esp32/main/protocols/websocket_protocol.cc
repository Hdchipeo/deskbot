#include "websocket_protocol.h"
#include "application.h"
#include "board.h"
#include "settings.h"
#include "system_info.h"

#include <esp_log.h>
#include <esp_timer.h>
#include <arpa/inet.h>
#include <cJSON.h>
#include <cstring>
#include "assets/lang_config.h"

#define TAG "WS"

WebsocketProtocol::WebsocketProtocol() { event_group_handle_ = xEventGroupCreate(); }

WebsocketProtocol::WebsocketProtocol(WebsocketOverrideConfig override_cfg)
    : override_cfg_(std::move(override_cfg)) {
    event_group_handle_ = xEventGroupCreate();
}

WebsocketProtocol::~WebsocketProtocol() { vEventGroupDelete(event_group_handle_); }

bool WebsocketProtocol::Start() {
    // Only connect to server when audio channel is needed
    return true;
}

bool WebsocketProtocol::SendAudio(std::unique_ptr<AudioStreamPacket> packet) {
    if (websocket_ == nullptr || !websocket_->IsConnected()) {
        return false;
    }

    bool sent = false;
    if (version_ == 2) {
        std::string serialized;
        serialized.resize(sizeof(BinaryProtocol2) + packet->payload.size());
        auto bp2 = (BinaryProtocol2*)serialized.data();
        bp2->version = htons(version_);
        bp2->type = 0;
        bp2->reserved = 0;
        bp2->timestamp = htonl(packet->timestamp);
        bp2->payload_size = htonl(packet->payload.size());
        memcpy(bp2->payload, packet->payload.data(), packet->payload.size());

        sent = websocket_->Send(serialized.data(), serialized.size(), true);
    } else if (version_ == 3) {
        std::string serialized;
        serialized.resize(sizeof(BinaryProtocol3) + packet->payload.size());
        auto bp3 = (BinaryProtocol3*)serialized.data();
        bp3->type = 0;
        bp3->reserved = 0;
        bp3->payload_size = htons(packet->payload.size());
        memcpy(bp3->payload, packet->payload.data(), packet->payload.size());

        sent = websocket_->Send(serialized.data(), serialized.size(), true);
    } else {
        sent = websocket_->Send(packet->payload.data(), packet->payload.size(), true);
    }

    if (sent) {
        audio_send_fail_streak_ = 0;
        return true;
    }
    if (++audio_send_fail_streak_ >= 2) {
        ESP_LOGE(TAG, "Consecutive audio send failures (%d), closing stalled WebSocket",
                 audio_send_fail_streak_);
        audio_send_fail_streak_ = 0;
        error_occurred_ = true;
        CloseAudioChannel(false);
    }
    return false;
}

bool WebsocketProtocol::SendText(const std::string& text) {
    if (websocket_ == nullptr || !websocket_->IsConnected()) {
        return false;
    }

    if (!websocket_->Send(text)) {
        ESP_LOGE(TAG, "Failed to send text: %s", text.c_str());
        SetError(Lang::Strings::SERVER_ERROR);
        CloseAudioChannel(false);
        return false;
    }

    return true;
}

bool WebsocketProtocol::IsAudioChannelOpened() const {
    return websocket_ != nullptr && websocket_->IsConnected() && !error_occurred_ && !IsTimeout();
}

void WebsocketProtocol::CloseAudioChannel(bool send_goodbye) {
    (void)send_goodbye;  // Websocket doesn't need to send goodbye message
    websocket_.reset();
}

bool WebsocketProtocol::OpenAudioChannel() {
    std::string url;
    std::string token;
    int hello_timeout_ms = 10000;
    if (override_cfg_.enabled) {
        url = override_cfg_.url;
        token = override_cfg_.token;
        if (override_cfg_.version >= 1 && override_cfg_.version <= 3) {
            version_ = override_cfg_.version;
        }
        if (override_cfg_.hello_timeout_ms >= 1000 && override_cfg_.hello_timeout_ms <= 10000) {
            hello_timeout_ms = override_cfg_.hello_timeout_ms;
        }
        if (url.empty()) {
            ESP_LOGE(TAG, "Override websocket URL is empty");
            return false;
        }
    } else {
        Settings settings("websocket", false);
        url = settings.GetString("url");
        token = settings.GetString("token");
        int version = settings.GetInt("version");
        if (version != 0) {
            version_ = version;
        }
    }

    error_occurred_ = false;
    audio_send_fail_streak_ = 0;
    xEventGroupClearBits(event_group_handle_, WEBSOCKET_PROTOCOL_SERVER_HELLO_EVENT);

    auto network = Board::GetInstance().GetNetwork();
    websocket_ = network->CreateWebSocket(1);
    if (websocket_ == nullptr) {
        ESP_LOGE(TAG, "Failed to create websocket");
        return false;
    }

    if (!token.empty()) {
        // If token not has a space, add "Bearer " prefix
        if (token.find(" ") == std::string::npos) {
            token = "Bearer " + token;
        }
        websocket_->SetHeader("Authorization", token.c_str());
    }
    websocket_->SetHeader("Protocol-Version", std::to_string(version_).c_str());
    websocket_->SetHeader("Device-Id", SystemInfo::GetMacAddress().c_str());
    websocket_->SetHeader("Client-Id", Board::GetInstance().GetUuid().c_str());
    if (override_cfg_.enabled && !override_cfg_.extra_device_id.empty()) {
        websocket_->SetHeader("X-Nemo-Device-Id", override_cfg_.extra_device_id.c_str());
    }

    websocket_->OnData([this](const char* data, size_t len, bool binary) {
        if (binary) {
            if (on_incoming_audio_ != nullptr) {
                if (version_ == 2) {
                    if (len < sizeof(BinaryProtocol2)) {
                        ESP_LOGW(TAG, "Drop short v2 binary packet: len=%u",
                                 static_cast<unsigned>(len));
                        return;
                    }
                    BinaryProtocol2 hdr{};
                    memcpy(&hdr, data, sizeof(hdr));
                    uint32_t timestamp = ntohl(hdr.timestamp);
                    uint32_t payload_size = ntohl(hdr.payload_size);
                    if (ntohs(hdr.version) != 2 || ntohs(hdr.type) != 0 ||
                        payload_size > len - sizeof(BinaryProtocol2)) {
                        ESP_LOGW(TAG, "Drop malformed v2 binary packet: len=%u payload=%lu",
                                 static_cast<unsigned>(len),
                                 static_cast<unsigned long>(payload_size));
                        return;
                    }
                    auto payload = reinterpret_cast<const uint8_t*>(data + sizeof(BinaryProtocol2));
                    on_incoming_audio_(std::make_unique<AudioStreamPacket>(AudioStreamPacket{
                        .sample_rate = server_sample_rate_,
                        .frame_duration = server_frame_duration_,
                        .timestamp = timestamp,
                        .payload = std::vector<uint8_t>(payload, payload + payload_size)}));
                } else if (version_ == 3) {
                    if (len < sizeof(BinaryProtocol3)) {
                        ESP_LOGW(TAG, "Drop short v3 binary packet: len=%u",
                                 static_cast<unsigned>(len));
                        return;
                    }
                    BinaryProtocol3 hdr{};
                    memcpy(&hdr, data, sizeof(hdr));
                    uint16_t payload_size = ntohs(hdr.payload_size);
                    if (hdr.type != 0 || payload_size > len - sizeof(BinaryProtocol3)) {
                        ESP_LOGW(TAG, "Drop malformed v3 binary packet: len=%u payload=%u",
                                 static_cast<unsigned>(len),
                                 static_cast<unsigned>(payload_size));
                        return;
                    }
                    auto payload = reinterpret_cast<const uint8_t*>(data + sizeof(BinaryProtocol3));
                    on_incoming_audio_(std::make_unique<AudioStreamPacket>(AudioStreamPacket{
                        .sample_rate = server_sample_rate_,
                        .frame_duration = server_frame_duration_,
                        .timestamp = 0,
                        .payload = std::vector<uint8_t>(payload, payload + payload_size)}));
                } else {
                    on_incoming_audio_(std::make_unique<AudioStreamPacket>(AudioStreamPacket{
                        .sample_rate = server_sample_rate_,
                        .frame_duration = server_frame_duration_,
                        .timestamp = 0,
                        .payload = std::vector<uint8_t>((uint8_t*)data, (uint8_t*)data + len)}));
                }
            }
        } else {
            // Parse JSON data
            auto root = cJSON_ParseWithLength(data, len);
            auto type = cJSON_GetObjectItem(root, "type");
            if (cJSON_IsString(type)) {
                if (strcmp(type->valuestring, "hello") == 0) {
                    ParseServerHello(root);
                } else {
                    if (on_incoming_json_ != nullptr) {
                        on_incoming_json_(root);
                    }
                }
            } else {
                ESP_LOGE(TAG, "Missing message type, data: %s", std::string(data, len).c_str());
            }
            cJSON_Delete(root);
        }
        audio_send_fail_streak_ = 0;
        last_incoming_time_ = std::chrono::steady_clock::now();
    });

    // Callbacks run on the transport's receive task, which on 4G modems is the
    // AT event task and cannot send, so the Pong is sent from the main task.
    std::weak_ptr<WebSocket> weak_websocket = websocket_;
    websocket_->OnPing([weak_websocket](const char* data, size_t len) {
        Application::GetInstance().Schedule([weak_websocket, payload = std::string(data, len)]() {
            if (auto websocket = weak_websocket.lock()) {
                websocket->SendPong(payload.data(), payload.size());
            }
        });
    });

    websocket_->OnDisconnected([this]() {
        ESP_LOGI(TAG, "Websocket disconnected");
        if (on_audio_channel_closed_ != nullptr) {
            on_audio_channel_closed_();
        }
    });

    ESP_LOGI(TAG, "Connecting to websocket server: %s with version: %d", url.c_str(), version_);
    const int64_t t0_us = esp_timer_get_time();
    if (auto connected = websocket_->Connect(url.c_str()); !connected) {
        ESP_LOGE(TAG, "Failed to connect to websocket server: %s",
                 connected.error().ToString().c_str());
        SetError(Lang::Strings::SERVER_NOT_CONNECTED, url);
        return false;
    }
    const int64_t ws_connected_us = esp_timer_get_time();

    // Send hello message to describe the client
    auto message = GetHelloMessage();
    if (!SendText(message)) {
        websocket_.reset();
        return false;
    }

    // Wait for server hello
    EventBits_t bits =
        xEventGroupWaitBits(event_group_handle_, WEBSOCKET_PROTOCOL_SERVER_HELLO_EVENT, pdTRUE,
                            pdFALSE, pdMS_TO_TICKS(hello_timeout_ms));
    const int64_t done_us = esp_timer_get_time();
    if (!(bits & WEBSOCKET_PROTOCOL_SERVER_HELLO_EVENT)) {
        ESP_LOGE(TAG, "Failed to receive server hello (ws_connect_ms=%ld, hello_ms=%ld)",
                 static_cast<long>((ws_connected_us - t0_us) / 1000LL),
                 static_cast<long>((done_us - ws_connected_us) / 1000LL));
        websocket_.reset();
        SetError(Lang::Strings::SERVER_TIMEOUT);
        return false;
    }
    ESP_LOGI(TAG, "WS channel opened (ws_connect_ms=%ld, hello_ms=%ld, total_ms=%ld)",
             static_cast<long>((ws_connected_us - t0_us) / 1000LL),
             static_cast<long>((done_us - ws_connected_us) / 1000LL),
             static_cast<long>((done_us - t0_us) / 1000LL));

    if (on_audio_channel_opened_ != nullptr) {
        on_audio_channel_opened_();
    }

    return true;
}

std::string WebsocketProtocol::GetHelloMessage() {
    // keys: message type, version, audio_params (format, sample_rate, channels)
    cJSON* root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "type", "hello");
    cJSON_AddNumberToObject(root, "version", version_);
    AddClientCapabilities(root);
    cJSON_AddStringToObject(root, "transport", "websocket");
    cJSON* audio_params = cJSON_CreateObject();
    cJSON_AddStringToObject(audio_params, "format", "opus");
    cJSON_AddNumberToObject(audio_params, "sample_rate", 16000);
    cJSON_AddNumberToObject(audio_params, "channels", 1);
    cJSON_AddNumberToObject(audio_params, "frame_duration", OPUS_FRAME_DURATION_MS);
    cJSON_AddItemToObject(root, "audio_params", audio_params);
    auto json_str = cJSON_PrintUnformatted(root);
    std::string message(json_str);
    cJSON_free(json_str);
    cJSON_Delete(root);
    return message;
}

void WebsocketProtocol::ParseServerHello(const cJSON* root) {
    auto transport = cJSON_GetObjectItem(root, "transport");
    if (!cJSON_IsString(transport)) {
        ESP_LOGE(TAG, "Missing or non-string transport in server hello");
        return;
    }
    if (strcmp(transport->valuestring, "websocket") != 0) {
        ESP_LOGE(TAG, "Unsupported transport: %s", transport->valuestring);
        return;
    }

    auto session_id = cJSON_GetObjectItem(root, "session_id");
    if (cJSON_IsString(session_id)) {
        session_id_ = session_id->valuestring;
        ESP_LOGI(TAG, "Session ID: %s", session_id_.c_str());
    }

    auto audio_params = cJSON_GetObjectItem(root, "audio_params");
    if (cJSON_IsObject(audio_params)) {
        auto sample_rate = cJSON_GetObjectItem(audio_params, "sample_rate");
        if (cJSON_IsNumber(sample_rate)) {
            server_sample_rate_ = sample_rate->valueint;
        }
        auto frame_duration = cJSON_GetObjectItem(audio_params, "frame_duration");
        if (cJSON_IsNumber(frame_duration)) {
            server_frame_duration_ = frame_duration->valueint;
        }
    }

    xEventGroupSetBits(event_group_handle_, WEBSOCKET_PROTOCOL_SERVER_HELLO_EVENT);
}
