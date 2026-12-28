#include "protocol.h"
#include "assets.h"

#include <esp_log.h>

#define TAG "Protocol"

void Protocol::AddClientCapabilities(cJSON* root, bool include_text_font) {
    auto capability = Assets::GetInstance().text_font_capability();
    auto features = cJSON_AddObjectToObject(root, "features");
    if (features == nullptr) {
        return;
    }
    cJSON_AddBoolToObject(features, "mcp", true);
    cJSON_AddBoolToObject(features, "mcp_20260728", true);
    cJSON_AddBoolToObject(features, "udp_probe", true);
#if CONFIG_USE_SERVER_AEC
    cJSON_AddBoolToObject(features, "aec", true);
#else
    cJSON_AddBoolToObject(features, "aec", false);
#endif
    cJSON_AddBoolToObject(features, "glyph_push", capability.glyph_push);

    if (!include_text_font || !capability.glyph_push) {
        return;
    }
    auto font = cJSON_AddObjectToObject(root, "text_font");
    if (font == nullptr) {
        return;
    }
    cJSON_AddStringToObject(font, "bundle", capability.bundle.c_str());
    cJSON_AddStringToObject(font, "charset", capability.charset.c_str());
    cJSON_AddNumberToObject(font, "size", capability.size);
    cJSON_AddNumberToObject(font, "bpp", capability.bpp);
}

void Protocol::OnIncomingJson(std::function<void(const cJSON* root)> callback) {
    on_incoming_json_ = callback;
}

void Protocol::OnIncomingAudio(
    std::function<void(std::unique_ptr<AudioStreamPacket> packet)> callback) {
    on_incoming_audio_ = callback;
}

void Protocol::OnAudioChannelOpened(std::function<void()> callback) {
    on_audio_channel_opened_ = callback;
}

void Protocol::OnAudioChannelClosed(std::function<void()> callback) {
    on_audio_channel_closed_ = callback;
}

void Protocol::OnNetworkError(std::function<void(const std::string& message)> callback) {
    on_network_error_ = callback;
}

void Protocol::OnConnected(std::function<void()> callback) { on_connected_ = callback; }

void Protocol::OnDisconnected(std::function<void()> callback) { on_disconnected_ = callback; }

void Protocol::SetError(const std::string& message) {
    error_occurred_ = true;
    if (on_network_error_ != nullptr) {
        on_network_error_(message);
    }
}

void Protocol::SetError(const std::string& message, const std::string& detail) {
    if (detail.empty()) {
        SetError(message);
        return;
    }
    SetError(message + "\n" + detail);
}

void Protocol::SendAbortSpeaking(AbortReason reason) {
    std::string message = "{\"session_id\":\"" + session_id_ + "\",\"type\":\"abort\"";
    if (reason == kAbortReasonWakeWordDetected) {
        message += ",\"reason\":\"wake_word_detected\"";
    }
    message += "}";
    SendText(message);
}

static std::string EscapeJsonString(const std::string& src) {
    std::string out;
    out.reserve(src.size() + 4);
    for (unsigned char c : src) {
        if (c == '"' || c == '\\') {
            out.push_back('\\');
            out.push_back(static_cast<char>(c));
        } else if (c == '\n' || c == '\r' || c == '\t') {
            out.push_back(' ');
        } else if (c >= 0x20U) {
            out.push_back(static_cast<char>(c));
        }
    }
    return out;
}

void Protocol::SendWakeWordDetected(const std::string& wake_word) {
    std::string json = "{\"session_id\":\"" + EscapeJsonString(session_id_) +
                       "\",\"type\":\"listen\",\"state\":\"detect\",\"text\":\"" +
                       EscapeJsonString(wake_word) + "\"}";
    SendText(json);
}

void Protocol::SendWakeWordDetectedEx(const std::string& wake_word,
                                      const std::string& wake_id,
                                      bool greeting) {
    if (wake_id.empty()) {
        SendWakeWordDetected(wake_word);
        return;
    }
    std::string json = "{\"session_id\":\"" + EscapeJsonString(session_id_) +
                       "\",\"type\":\"listen\",\"state\":\"detect\",\"text\":\"" +
                       EscapeJsonString(wake_word) + "\",\"wake_id\":\"" +
                       EscapeJsonString(wake_id) + "\",\"greeting\":" +
                       (greeting ? "true" : "false") + ",\"event_version\":2}";
    SendText(json);
}

void Protocol::SendStartListening(ListeningMode mode) {
    std::string message = "{\"session_id\":\"" + session_id_ + "\"";
    message += ",\"type\":\"listen\",\"state\":\"start\"";
    if (mode == kListeningModeRealtime) {
        message += ",\"mode\":\"realtime\"";
    } else if (mode == kListeningModeAutoStop) {
        message += ",\"mode\":\"auto\"";
    } else {
        message += ",\"mode\":\"manual\"";
    }
    message += "}";
    SendText(message);
}

void Protocol::SendStopListening() {
    std::string message =
        "{\"session_id\":\"" + session_id_ + "\",\"type\":\"listen\",\"state\":\"stop\"}";
    SendText(message);
}

bool Protocol::SendStandby() {
    if (session_id_.empty()) {
        return false;
    }
    std::string message =
        "{\"session_id\":\"" + EscapeJsonString(session_id_) +
        "\",\"type\":\"listen\",\"state\":\"standby\"}";
    return SendText(message);
}

bool Protocol::ResumeWarmSession(const std::string& wake_id, int timeout_ms) {
    (void)wake_id;
    (void)timeout_ms;
    return false;
}

void Protocol::SendMcpMessage(const std::string& payload) {
    std::string message =
        "{\"session_id\":\"" + session_id_ + "\",\"type\":\"mcp\",\"payload\":" + payload + "}";
    SendText(message);
}

bool Protocol::IsTimeout() const {
    const int kTimeoutSeconds = 120;
    auto now = std::chrono::steady_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::seconds>(now - last_incoming_time_);
    bool timeout = duration.count() > kTimeoutSeconds;
    if (timeout) {
        ESP_LOGE(TAG, "Channel timeout %ld seconds", (long)duration.count());
    }
    return timeout;
}
