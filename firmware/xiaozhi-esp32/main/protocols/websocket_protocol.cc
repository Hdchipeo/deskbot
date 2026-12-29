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
#include <netdb.h>
#include "assets/lang_config.h"

#define TAG "WS"

WebsocketProtocol::WebsocketProtocol() { event_group_handle_ = xEventGroupCreate(); }

WebsocketProtocol::WebsocketProtocol(WebsocketOverrideConfig override_cfg)
    : override_cfg_(std::move(override_cfg)) {
    event_group_handle_ = xEventGroupCreate();
}

WebsocketProtocol::~WebsocketProtocol() {
    alive_->store(false, std::memory_order_release);
    auto ws = TakeWebSocket();
    ws.reset();
    vEventGroupDelete(event_group_handle_);
}

std::shared_ptr<WebSocket> WebsocketProtocol::GetWebSocketCopy() const {
    std::lock_guard<std::mutex> lock(websocket_mutex_);
    return websocket_;
}

std::shared_ptr<WebSocket> WebsocketProtocol::TakeWebSocket() {
    std::lock_guard<std::mutex> lock(websocket_mutex_);
    return std::move(websocket_);
}

void WebsocketProtocol::NotifyAudioChannelClosedOnce() {
    if (close_gate_.ConsumeClosedOnce() && on_audio_channel_closed_ != nullptr) {
        on_audio_channel_closed_();
    }
}

void WebsocketProtocol::SetWakeTraceId(const std::string& wake_id) {
    Protocol::SetWakeTraceId(wake_id);
    std::lock_guard<std::mutex> lock(trace_mutex_);
    active_wake_id_ = wake_id;
}

Protocol::TransportOpenMetrics WebsocketProtocol::GetLastOpenMetrics() const {
    std::lock_guard<std::mutex> lock(trace_mutex_);
    return open_metrics_;
}

void WebsocketProtocol::PreloadSettings() {
    if (override_cfg_.enabled) {
        cached_url_ = override_cfg_.url;
        cached_token_ = override_cfg_.token;
        cached_version_ = (override_cfg_.version >= 1 && override_cfg_.version <= 3)
                              ? override_cfg_.version
                              : 1;
        cached_hello_timeout_ms_ =
            (override_cfg_.hello_timeout_ms >= 1000 && override_cfg_.hello_timeout_ms <= 10000)
                ? override_cfg_.hello_timeout_ms
                : 10000;
    } else {
        Settings settings("websocket", false);
        cached_url_ = settings.GetString("url");
        cached_token_ = settings.GetString("token");
        int version = settings.GetInt("version");
        cached_version_ = (version != 0) ? version : 1;
        cached_hello_timeout_ms_ = 10000;
    }
    cached_mac_ = SystemInfo::GetMacAddress();
    cached_client_uuid_ = Board::GetInstance().GetUuid();
    config_preloaded_ = true;
}

static bool ExtractWsHost(const std::string& url, std::string& out_host) {
    const size_t scheme_pos = url.find("://");
    if (scheme_pos == std::string::npos) {
        return false;
    }
    const size_t host_start = scheme_pos + 3;
    const size_t host_end = url.find_first_of(":/?#", host_start);
    out_host = (host_end == std::string::npos) ? url.substr(host_start)
                                               : url.substr(host_start, host_end - host_start);
    return !out_host.empty();
}

bool WebsocketProtocol::Start() {
    owner_task_.store(xTaskGetCurrentTaskHandle(), std::memory_order_release);
    // Preload NVS config on the main task so an off-loop PSRAM-stacked worker never touches flash.
    PreloadSettings();
    // Only connect to server when audio channel is needed
    return true;
}

void WebsocketProtocol::CancelPendingIo() {
    cancel_requested_.store(true, std::memory_order_release);
    if (event_group_handle_ != nullptr) {
        xEventGroupSetBits(event_group_handle_, WEBSOCKET_PROTOCOL_CANCEL_EVENT);
    }
}

void WebsocketProtocol::ClearCancelPendingIo() {
    cancel_requested_.store(false, std::memory_order_release);
    if (event_group_handle_ != nullptr) {
        xEventGroupClearBits(event_group_handle_, WEBSOCKET_PROTOCOL_CANCEL_EVENT);
    }
}

bool WebsocketProtocol::OpenPreconnectChannel() {
    preconnect_request_.store(true, std::memory_order_release);
    const bool ok = OpenAudioChannel();
    preconnect_request_.store(false, std::memory_order_release);
    return ok;
}

bool WebsocketProtocol::SendHeartbeat() {
    if (!IsAudioChannelOpened() || session_id_.empty()) {
        return false;
    }
    const std::string msg =
        "{\"session_id\":\"" + session_id_ + "\",\"type\":\"session\",\"state\":\"ping\"}";
    return SendText(msg);
}

bool WebsocketProtocol::ResumeWarmSession(const std::string& wake_id, int timeout_ms) {
    if (!IsAudioChannelOpened() || session_id_.empty()) {
        return false;
    }
    const int64_t t0_us = esp_timer_get_time();
    cancel_requested_.store(false, std::memory_order_release);
    xEventGroupClearBits(event_group_handle_,
                         WEBSOCKET_PROTOCOL_SESSION_RESUMED_EVENT |
                             WEBSOCKET_PROTOCOL_CANCEL_EVENT |
                             WEBSOCKET_PROTOCOL_DISCONNECTED_EVENT);
    SetWakeTraceId(wake_id);

    std::string msg = "{\"session_id\":\"" + session_id_ +
                      "\",\"type\":\"session\",\"state\":\"resume\"";
    if (!wake_id.empty()) {
        msg += ",\"wake_id\":\"" + wake_id + "\"";
    }
    msg += "}";
    if (!SendText(msg)) {
        return false;
    }

    const int bounded_ms = (timeout_ms >= 500 && timeout_ms <= 6000) ? timeout_ms : 2500;
    EventBits_t bits = xEventGroupWaitBits(
        event_group_handle_,
        WEBSOCKET_PROTOCOL_SESSION_RESUMED_EVENT | WEBSOCKET_PROTOCOL_CANCEL_EVENT |
            WEBSOCKET_PROTOCOL_DISCONNECTED_EVENT,
        pdTRUE, pdFALSE, pdMS_TO_TICKS(bounded_ms));
    const int64_t done_us = esp_timer_get_time();
    if ((bits & (WEBSOCKET_PROTOCOL_CANCEL_EVENT | WEBSOCKET_PROTOCOL_DISCONNECTED_EVENT)) ||
        !(bits & WEBSOCKET_PROTOCOL_SESSION_RESUMED_EVENT)) {
        return false;
    }
    TransportOpenMetrics m{};
    m.dns_ms = 0;
    m.dns_hit = true;
    m.ws_connect_ms = 0;
    m.hello_ms = static_cast<int32_t>((done_us - t0_us) / 1000LL);
    m.reused = true;
    m.used_fallback = false;
    {
        std::lock_guard<std::mutex> lock(trace_mutex_);
        open_metrics_ = m;
    }
    last_open_metrics_ = m;
    return true;
}

bool WebsocketProtocol::BeginWarmSessionResume(const std::string& wake_id) {
    if (!IsAudioChannelOpened() || session_id_.empty() || !server_instant_connect_) {
        return false;
    }
    const int64_t t0_us = esp_timer_get_time();
    cancel_requested_.store(false, std::memory_order_release);
    resume_tx_us_.store(t0_us, std::memory_order_release);
    resume_ack_pending_.store(true, std::memory_order_release);
    xEventGroupClearBits(event_group_handle_,
                         WEBSOCKET_PROTOCOL_SESSION_RESUMED_EVENT |
                             WEBSOCKET_PROTOCOL_CANCEL_EVENT |
                             WEBSOCKET_PROTOCOL_DISCONNECTED_EVENT);
    SetWakeTraceId(wake_id);

    std::string msg = "{\"session_id\":\"" + session_id_ +
                      "\",\"type\":\"session\",\"state\":\"resume\"";
    if (!wake_id.empty()) {
        msg += ",\"wake_id\":\"" + wake_id + "\"";
    }
    msg += "}";
    if (!SendText(msg)) {
        resume_ack_pending_.store(false, std::memory_order_release);
        return false;
    }

    TransportOpenMetrics m{};
    m.dns_ms = 0;
    m.dns_hit = true;
    m.ws_connect_ms = 0;
    m.hello_ms = 0;
    m.reused = true;
    m.used_fallback = false;
    {
        std::lock_guard<std::mutex> lock(trace_mutex_);
        open_metrics_ = m;
    }
    last_open_metrics_ = m;
    return true;
}

bool WebsocketProtocol::IsWarmResumeAckTimedOut(int64_t now_us, int64_t timeout_us) const {
    if (!resume_ack_pending_.load(std::memory_order_acquire)) {
        return false;
    }
    const int64_t tx_us = resume_tx_us_.load(std::memory_order_acquire);
    const int64_t rx_us = last_rx_us_.load(std::memory_order_acquire);
    return (now_us - tx_us) >= timeout_us && (rx_us == 0 || (now_us - rx_us) >= timeout_us);
}

bool WebsocketProtocol::SendAudio(std::unique_ptr<AudioStreamPacket> packet) {
    auto ws = GetWebSocketCopy();
    if (ws == nullptr || !ws->IsConnected()) {
        return false;
    }

    const int64_t t0_us = esp_timer_get_time();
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

        sent = ws->Send(serialized.data(), serialized.size(), true);
    } else if (version_ == 3) {
        std::string serialized;
        serialized.resize(sizeof(BinaryProtocol3) + packet->payload.size());
        auto bp3 = (BinaryProtocol3*)serialized.data();
        bp3->type = 0;
        bp3->reserved = 0;
        bp3->payload_size = htons(packet->payload.size());
        memcpy(bp3->payload, packet->payload.data(), packet->payload.size());

        sent = ws->Send(serialized.data(), serialized.size(), true);
    } else {
        sent = ws->Send(packet->payload.data(), packet->payload.size(), true);
    }
    const int64_t elapsed_us = esp_timer_get_time() - t0_us;

    if (sent) {
        audio_send_failures_.RecordSuccess();
        return true;
    }
    if (audio_send_failures_.RecordFailure(elapsed_us)) {
        ESP_LOGE(TAG, "Audio send stalled/failed (elapsed_ms=%ld), closing WebSocket",
                 static_cast<long>(elapsed_us / 1000LL));
        error_occurred_ = true;
        CloseAudioChannel(false);
    }
    return false;
}

bool WebsocketProtocol::SendText(const std::string& text) {
    auto ws = GetWebSocketCopy();
    if (ws == nullptr || !ws->IsConnected()) {
        return false;
    }

    if (!ws->Send(text)) {
        ESP_LOGE(TAG, "Failed to send text: %s", text.c_str());
        SetError(Lang::Strings::SERVER_ERROR);
        error_occurred_ = true;
        CloseAudioChannel(false);
        return false;
    }

    return true;
}

bool WebsocketProtocol::IsAudioChannelOpened() const {
    auto ws = GetWebSocketCopy();
    return ws != nullptr && ws->IsConnected() && !error_occurred_ && !IsTimeout();
}

void WebsocketProtocol::CloseAudioChannel(bool send_goodbye) {
    (void)send_goodbye;  // Websocket doesn't need to send goodbye message
    const TaskHandle_t owner = owner_task_.load(std::memory_order_acquire);
    if (owner != nullptr && xTaskGetCurrentTaskHandle() != owner) {
        // Never destroy EspSsl from ReceiveTask: Disconnect() waits for task exit.
        // Route via RequestProtocolClose() so the owning task (main or voice_io) closes it.
        if (close_gate_.TryScheduleDeferredClose()) {
            Application::GetInstance().RequestProtocolClose(false);
        }
        return;
    }

    close_gate_.ClearScheduledClose();
    resume_ack_pending_.store(false, std::memory_order_release);
    auto ws = TakeWebSocket();
    if (ws && ws->IsConnected() && !error_occurred_) {
        // Send RFC 6455 close frame so the Gateway records a clean close instead of ws_err_1006.
        ws->Close();
    }
    ws.reset();  // Release outside websocket_mutex_ to avoid lock inversion with callbacks.
    NotifyAudioChannelClosedOnce();
}

void WebsocketProtocol::ReleaseIdleResources() {
    close_gate_.ClearScheduledClose();
    resume_ack_pending_.store(false, std::memory_order_release);
    auto ws = TakeWebSocket();
    if (ws && ws->IsConnected() && !error_occurred_) {
        ws->Close();
    }
    ws.reset();
}

bool WebsocketProtocol::OpenAudioChannel() {
    owner_task_.store(xTaskGetCurrentTaskHandle(), std::memory_order_release);
    if (!config_preloaded_) {
#if CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY
        ESP_LOGE(TAG, "WebsocketProtocol settings were not preloaded on internal SRAM task");
        return false;
#else
        PreloadSettings();
#endif
    }
    std::string url = cached_url_;
    std::string token = cached_token_;
    int hello_timeout_ms = cached_hello_timeout_ms_;
    version_ = cached_version_;
    if (url.empty()) {
        ESP_LOGE(TAG, "Websocket URL is empty");
        return false;
    }

    TransportOpenMetrics metrics{};
    std::string wake_id;
    {
        std::lock_guard<std::mutex> lock(trace_mutex_);
        wake_id = active_wake_id_;
        open_metrics_ = metrics;
    }
    server_wake_greeting_known_ = false;
    server_wake_greeting_enabled_ = false;

    error_occurred_ = false;
    cancel_requested_.store(false, std::memory_order_release);
    resume_ack_pending_.store(false, std::memory_order_release);
    audio_send_failures_.RecordSuccess();
    close_gate_.ConsumeClosedOnce();
    close_gate_.ClearScheduledClose();
    xEventGroupClearBits(event_group_handle_,
                         WEBSOCKET_PROTOCOL_SERVER_HELLO_EVENT | WEBSOCKET_PROTOCOL_CANCEL_EVENT |
                             WEBSOCKET_PROTOCOL_SESSION_RESUMED_EVENT |
                             WEBSOCKET_PROTOCOL_DISCONNECTED_EVENT);

    // Measure DNS resolution and maintain TTL cache metadata while always connecting by hostname
    // so TLS SNI and certificate verification stay intact.
    std::string host;
    if (ExtractWsHost(url, host)) {
        struct in_addr literal_ip{};
        if (inet_pton(AF_INET, host.c_str(), &literal_ip) == 1) {
            metrics.dns_ms = 0;
            metrics.dns_hit = true;
        } else {
            const int64_t dns_t0_us = esp_timer_get_time();
            const bool cache_hit = dns_cache_.Lookup(host.c_str(), dns_t0_us);
            struct hostent* resolved = gethostbyname(host.c_str());
            const int64_t dns_t1_us = esp_timer_get_time();
            metrics.dns_ms = static_cast<int32_t>((dns_t1_us - dns_t0_us) / 1000LL);
            metrics.dns_hit = cache_hit;
            if (resolved != nullptr && resolved->h_addrtype == AF_INET &&
                resolved->h_addr_list != nullptr && resolved->h_addr_list[0] != nullptr) {
                uint8_t ip_bytes[4]{};
                std::memcpy(ip_bytes, resolved->h_addr_list[0], 4U);
                dns_cache_.Store(host.c_str(), ip_bytes, dns_t1_us);
            }
        }
    }

    // Release any stale disconnected socket before allocating a new WebSocket/EspSsl
    // so two TLS stacks can never overlap in internal SRAM/DMA during reconnects.
    {
        auto stale_ws = TakeWebSocket();
        if (stale_ws != nullptr) {
            stale_ws.reset();
        }
    }

    auto network = Board::GetInstance().GetNetwork();
    std::shared_ptr<WebSocket> new_ws = network->CreateWebSocket(1);
    if (new_ws == nullptr) {
        ESP_LOGE(TAG, "Failed to create websocket");
        return false;
    }

    if (!token.empty()) {
        // If token not has a space, add "Bearer " prefix
        if (token.find(" ") == std::string::npos) {
            token = "Bearer " + token;
        }
        new_ws->SetHeader("Authorization", token.c_str());
    }
    new_ws->SetHeader("Protocol-Version", std::to_string(version_).c_str());
    new_ws->SetHeader("Device-Id", cached_mac_.c_str());
    new_ws->SetHeader("Client-Id", cached_client_uuid_.c_str());
    if (override_cfg_.enabled && !override_cfg_.extra_device_id.empty()) {
        new_ws->SetHeader("X-Nemo-Device-Id", override_cfg_.extra_device_id.c_str());
    }
    if (!wake_id.empty()) {
        new_ws->SetHeader("X-Nemo-Wake-Id", wake_id.c_str());
    }

    new_ws->OnData([this](const char* data, size_t len, bool binary) {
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
                } else if (strcmp(type->valuestring, "session") == 0) {
                    auto state = cJSON_GetObjectItem(root, "state");
                    if (cJSON_IsString(state) && strcmp(state->valuestring, "resumed") == 0) {
                        auto wake_greeting = cJSON_GetObjectItem(root, "wake_greeting_enabled");
                        if (cJSON_IsBool(wake_greeting)) {
                            server_wake_greeting_known_ = true;
                            server_wake_greeting_enabled_ = cJSON_IsTrue(wake_greeting);
                        }
                        if (resume_ack_pending_.exchange(false, std::memory_order_acq_rel)) {
                            const long ack_ms = static_cast<long>(
                                (esp_timer_get_time() -
                                 resume_tx_us_.load(std::memory_order_acquire)) /
                                1000LL);
                            std::string wake_log;
                            {
                                std::lock_guard<std::mutex> lock(trace_mutex_);
                                wake_log = active_wake_id_;
                            }
                            ESP_LOGI(TAG, "Warm session resumed ACK (wake_id=%s, ack_ms=%ld)",
                                     wake_log.empty() ? "-" : wake_log.c_str(), ack_ms);
                        }
                        xEventGroupSetBits(event_group_handle_,
                                           WEBSOCKET_PROTOCOL_SESSION_RESUMED_EVENT);
                    } else if (cJSON_IsString(state) && strcmp(state->valuestring, "pong") == 0) {
                        // Keepalive reply refreshes last_incoming_time_ below without disturbing Idle UI.
                    } else if (on_incoming_json_ != nullptr) {
                        on_incoming_json_(root);
                    }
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
        audio_send_failures_.RecordSuccess();
        last_rx_us_.store(esp_timer_get_time(), std::memory_order_release);
        last_incoming_time_ = std::chrono::steady_clock::now();
    });

    // Callbacks run on the transport's receive task, which on 4G modems is the
    // AT event task and cannot send, so the Pong is sent from the main task.
    std::weak_ptr<WebSocket> weak_websocket = new_ws;
    new_ws->OnPing([weak_websocket](const char* data, size_t len) {
        Application::GetInstance().Schedule([weak_websocket, payload = std::string(data, len)]() {
            if (auto websocket = weak_websocket.lock()) {
                websocket->SendPong(payload.data(), payload.size());
            }
        });
    });

    std::weak_ptr<std::atomic<bool>> weak_alive = alive_;
    new_ws->OnDisconnected([this, weak_alive]() {
        if (auto alive = weak_alive.lock();
            alive == nullptr || !alive->load(std::memory_order_acquire)) {
            return;
        }
        ESP_LOGI(TAG, "Websocket disconnected");
        resume_ack_pending_.store(false, std::memory_order_release);
        if (event_group_handle_ != nullptr) {
            // Wake in-flight hello/resume waits immediately without setting cancel_requested_
            // so XiaoZhi fallback still fires on 1008/1013 close.
            xEventGroupSetBits(event_group_handle_, WEBSOCKET_PROTOCOL_DISCONNECTED_EVENT);
        }
        NotifyAudioChannelClosedOnce();
    });

    {
        std::lock_guard<std::mutex> lock(websocket_mutex_);
        websocket_ = std::move(new_ws);
    }

    ESP_LOGI(TAG, "Connecting to websocket server: %s with version: %d", url.c_str(), version_);
    const int64_t t0_us = esp_timer_get_time();
    auto ws_connect = GetWebSocketCopy();
    if (ws_connect == nullptr) {
        return false;
    }
    if (auto connected = ws_connect->Connect(url.c_str()); !connected) {
        const int64_t fail_us = esp_timer_get_time();
        metrics.ws_connect_ms = static_cast<int32_t>((fail_us - t0_us) / 1000LL);
        metrics.hello_ms = -1;
        metrics.reused = false;
        {
            std::lock_guard<std::mutex> lock(trace_mutex_);
            open_metrics_ = metrics;
        }
        last_open_metrics_ = metrics;
        ESP_LOGE(TAG, "Failed to connect to websocket server: %s",
                 connected.error().ToString().c_str());
        SetError(Lang::Strings::SERVER_NOT_CONNECTED, url);
        auto old_ws = TakeWebSocket();
        old_ws.reset();
        return false;
    }
    const int64_t ws_connected_us = esp_timer_get_time();

    // Send hello message to describe the client
    auto message = GetHelloMessage();
    if (!SendText(message)) {
        auto old_ws = TakeWebSocket();
        old_ws.reset();
        return false;
    }

    // Wait for server hello (also wake immediately on CancelPendingIo or disconnect)
    EventBits_t bits = xEventGroupWaitBits(
        event_group_handle_,
        WEBSOCKET_PROTOCOL_SERVER_HELLO_EVENT | WEBSOCKET_PROTOCOL_CANCEL_EVENT |
            WEBSOCKET_PROTOCOL_DISCONNECTED_EVENT,
        pdTRUE, pdFALSE, pdMS_TO_TICKS(hello_timeout_ms));
    const int64_t done_us = esp_timer_get_time();
    metrics.ws_connect_ms = static_cast<int32_t>((ws_connected_us - t0_us) / 1000LL);
    metrics.hello_ms = static_cast<int32_t>((done_us - ws_connected_us) / 1000LL);
    {
        std::lock_guard<std::mutex> lock(trace_mutex_);
        open_metrics_ = metrics;
    }
    last_open_metrics_ = metrics;
    if ((bits & WEBSOCKET_PROTOCOL_CANCEL_EVENT) || cancel_requested_.load(std::memory_order_acquire)) {
        ESP_LOGI(TAG, "WS OpenAudioChannel cancelled (wake_id=%s)",
                 wake_id.empty() ? "-" : wake_id.c_str());
        auto old_ws = TakeWebSocket();
        old_ws.reset();
        return false;
    }
    if (bits & WEBSOCKET_PROTOCOL_DISCONNECTED_EVENT) {
        ESP_LOGW(TAG, "WS disconnected during hello (wake_id=%s)",
                 wake_id.empty() ? "-" : wake_id.c_str());
        auto old_ws = TakeWebSocket();
        old_ws.reset();
        return false;
    }
    if (!(bits & WEBSOCKET_PROTOCOL_SERVER_HELLO_EVENT)) {
        ESP_LOGE(TAG,
                 "Failed to receive server hello (wake_id=%s, dns_ms=%ld, dns_hit=%d, ws_connect_ms=%ld, hello_ms=%ld)",
                 wake_id.empty() ? "-" : wake_id.c_str(),
                 static_cast<long>(metrics.dns_ms), metrics.dns_hit ? 1 : 0,
                 static_cast<long>(metrics.ws_connect_ms),
                 static_cast<long>(metrics.hello_ms));
        auto old_ws = TakeWebSocket();
        old_ws.reset();
        SetError(Lang::Strings::SERVER_TIMEOUT);
        return false;
    }
    ESP_LOGI(TAG,
             "WS channel opened (wake_id=%s, dns_ms=%ld, dns_hit=%d, ws_connect_ms=%ld, hello_ms=%ld, total_ms=%ld)",
             wake_id.empty() ? "-" : wake_id.c_str(),
             static_cast<long>(metrics.dns_ms), metrics.dns_hit ? 1 : 0,
             static_cast<long>(metrics.ws_connect_ms),
             static_cast<long>(metrics.hello_ms),
             static_cast<long>((done_us - t0_us) / 1000LL));

    close_gate_.MarkOpened();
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
    if (preconnect_request_.load(std::memory_order_acquire)) {
        cJSON_AddBoolToObject(root, "preconnect", true);
    }
    {
        std::lock_guard<std::mutex> lock(trace_mutex_);
        if (!active_wake_id_.empty()) {
            cJSON_AddStringToObject(root, "wake_id", active_wake_id_.c_str());
        }
    }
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

    auto wake_greeting = cJSON_GetObjectItem(root, "wake_greeting_enabled");
    if (cJSON_IsBool(wake_greeting)) {
        server_wake_greeting_known_ = true;
        server_wake_greeting_enabled_ = cJSON_IsTrue(wake_greeting);
    }
    auto warm_standby = cJSON_GetObjectItem(root, "warm_standby_sec");
    if (cJSON_IsNumber(warm_standby) && warm_standby->valueint >= 0) {
        server_warm_standby_sec_ = warm_standby->valueint;
    } else {
        server_warm_standby_sec_ = 0;
    }
    auto prov_idle = cJSON_GetObjectItem(root, "provider_idle_sec");
    if (cJSON_IsNumber(prov_idle) && prov_idle->valueint >= 2) {
        server_provider_idle_sec_ = prov_idle->valueint;
    } else {
        server_provider_idle_sec_ = 12;
    }
    auto instant = cJSON_GetObjectItem(root, "instant_connect");
    server_instant_connect_ = cJSON_IsBool(instant) && cJSON_IsTrue(instant);
    auto hb = cJSON_GetObjectItem(root, "heartbeat_sec");
    if (cJSON_IsNumber(hb) && hb->valueint >= 5 && hb->valueint <= 60) {
        server_heartbeat_sec_ = hb->valueint;
    } else {
        server_heartbeat_sec_ = 25;
    }

    xEventGroupSetBits(event_group_handle_, WEBSOCKET_PROTOCOL_SERVER_HELLO_EVENT);
}
