#include "deskbot_voice_gateway.h"

#include "deskbot_nvs.h"
#include "mqtt_protocol.h"
#include "websocket_protocol.h"

#include <esp_log.h>
#include <esp_timer.h>
#include <netdb.h>
#include <nvs.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>

namespace deskbot_fw {

namespace {

constexpr const char* kTag = "VoiceGw";
constexpr const char* kNvsNs = "nemo_voice";
constexpr const char* kNvsKey = "cfg_v1";
constexpr const char* kRouteNvsKey = "route_v1";

std::mutex g_state_mutex;
char g_logical_device_id[24]{};
VoiceGatewayRuntimeStats g_runtime_stats{};
std::atomic<bool> g_wake_greeting_enabled{false};
std::atomic<bool> g_nemo_pilot_configured{false};

void UpdateRuntimeStats(const VoiceFallbackPolicy& policy, int64_t now_us) {
    std::lock_guard<std::mutex> lock(g_state_mutex);
    g_runtime_stats.fallback_count = policy.fallback_count();
    g_runtime_stats.primary_fail_streak = policy.primary_fail_streak();
    g_runtime_stats.in_cooldown = policy.IsInCooldown(now_us);
    g_runtime_stats.active_transport = VoiceFallbackPolicy::TransportName(policy.active());
}

void UpdateRouteStats(const VoiceRouteSelector& selector, int64_t now_us) {
    std::lock_guard<std::mutex> lock(g_state_mutex);
    g_runtime_stats.secondary_failover_count = selector.secondary_failover_count();
    const auto tier = selector.active();
    g_runtime_stats.active_route = VoiceRouteSelector::TierName(tier);
    if (tier == VoiceRouteSelector::RouteTier::kPrimary ||
        tier == VoiceRouteSelector::RouteTier::kSecondary) {
        g_runtime_stats.active_transport = "nemo_pilot";
    } else if (tier == VoiceRouteSelector::RouteTier::kTertiary) {
        g_runtime_stats.active_transport = "xiaozhi";
    }
    g_runtime_stats.in_cooldown = !selector.ShouldAttemptPrimary(now_us);
}

void ResetRuntimeStats(const char* active_name) {
    std::lock_guard<std::mutex> lock(g_state_mutex);
    g_runtime_stats.primary_fail_streak = 0U;
    g_runtime_stats.in_cooldown = false;
    g_runtime_stats.active_transport = active_name;
}

std::unique_ptr<Protocol> CreateXiaozhiProtocol(bool ota_has_mqtt, bool ota_has_websocket) {
    if (ota_has_mqtt) {
        return std::make_unique<MqttProtocol>();
    }
    if (ota_has_websocket) {
        return std::make_unique<WebsocketProtocol>();
    }
    ESP_LOGW(kTag, "No protocol in OTA config; using MQTT fallback");
    return std::make_unique<MqttProtocol>();
}

class FallbackVoiceProtocol : public Protocol {
public:
    FallbackVoiceProtocol(std::unique_ptr<Protocol> primary,
                          std::unique_ptr<Protocol> secondary,
                          std::unique_ptr<Protocol> fallback,
                          VoiceGatewayConfigNvs cfg,
                          VoiceRouteSecondaryNvs route_cfg)
        : primary_(std::move(primary)),
          secondary_(std::move(secondary)),
          fallback_(std::move(fallback)),
          cfg_(cfg) {
        route_selector_.Configure(secondary_ != nullptr,
                                  route_cfg.failover_threshold,
                                  cfg_.cooldown_sec,
                                  route_cfg.recovery_probe_sec,
                                  route_cfg.stable_hold_sec);
        WireChildCallbacks(primary_.get(), true);
        if (secondary_ != nullptr) {
            WireChildCallbacks(secondary_.get(), false);
        }
        if (fallback_ != nullptr) {
            WireChildCallbacks(fallback_.get(), false);
        }
        UpdateRuntimeStats(policy_, esp_timer_get_time());
        UpdateRouteStats(route_selector_, esp_timer_get_time());
    }

    ~FallbackVoiceProtocol() override {
        ResetRuntimeStats("idle");
    }

    void PreloadSettings() override {
        if (primary_ != nullptr) {
            primary_->PreloadSettings();
        }
        if (secondary_ != nullptr) {
            secondary_->PreloadSettings();
        }
        if (fallback_ != nullptr) {
            // Preload XiaoZhi MQTT/WS NVS on the main internal-SRAM task so a
            // PSRAM-stacked voice_io worker never calls nvs_open() during fallback.
            fallback_->PreloadSettings();
        }
    }

    void CancelPendingIo() override {
        cancel_requested_.store(true, std::memory_order_release);
        if (primary_ != nullptr) {
            primary_->CancelPendingIo();
        }
        if (secondary_ != nullptr) {
            secondary_->CancelPendingIo();
        }
        if (fallback_ != nullptr) {
            fallback_->CancelPendingIo();
        }
    }

    void ClearCancelPendingIo() override {
        cancel_requested_.store(false, std::memory_order_release);
        if (primary_ != nullptr) {
            primary_->ClearCancelPendingIo();
        }
        if (secondary_ != nullptr) {
            secondary_->ClearCancelPendingIo();
        }
        if (fallback_ != nullptr) {
            fallback_->ClearCancelPendingIo();
        }
    }

    bool Start() override {
        PreloadSettings();
        // Warm LwIP DNS cache for the gateway host during background activation
        // (zero persistent socket/TLS RAM cost) so first wake avoids DNS delay.
        char host[128]{};
        uint8_t ip[4]{};
        if (ExtractHostFromWsUrl(cfg_.ws_url, host, sizeof(host)) &&
            !ParseIpv4(host, std::strlen(host), ip)) {
            const int64_t t0 = esp_timer_get_time();
            struct hostent* resolved = gethostbyname(host);
            const long dns_ms = static_cast<long>((esp_timer_get_time() - t0) / 1000LL);
            if (resolved != nullptr) {
                ESP_LOGI(kTag, "Pre-resolved Nemo gateway host %s in %ld ms", host, dns_ms);
            } else {
                ESP_LOGW(kTag, "Failed to pre-resolve Nemo gateway host %s (%ld ms)", host, dns_ms);
            }
        }
        // Keep XiaoZhi fallback lazy while Nemo pilot is healthy to preserve internal DMA SRAM.
        return primary_ ? primary_->Start() : false;
    }

    // Strict single-active-socket invariant: tear down only opened/active peers
    // so unopened lazy fallback (MQTT) is never churned on every wake/preconnect.
    void ReleasePeersExcept(Protocol* keep) {
        Protocol* cur_active = ActivePtr();
        for (Protocol* child : {primary_.get(), secondary_.get(), fallback_.get()}) {
            if (child == nullptr || child == keep) {
                continue;
            }
            if (child->IsAudioChannelOpened() || child == cur_active) {
                child->CloseAudioChannel(false);
            }
            if (child != fallback_.get()) {
                child->ReleaseIdleResources();
            } else if (fallback_opened_) {
                child->ReleaseIdleResources();
                fallback_opened_ = false;
            }
        }
    }

    bool OpenPreconnectChannel() override {
        const int64_t now_us = esp_timer_get_time();
        const bool try_primary = (primary_ != nullptr &&
                                  (route_selector_.ShouldAttemptPrimary(now_us) ||
                                   route_selector_.ShouldProbePrimary(now_us, true)));
        if (try_primary) {
            ReleasePeersExcept(primary_.get());
            opening_primary_.store(true, std::memory_order_release);
            pending_primary_error_.clear();
            const bool opened = primary_->OpenPreconnectChannel();
            opening_primary_.store(false, std::memory_order_release);
            if (opened) {
                {
                    std::lock_guard<std::mutex> lock(channel_mutex_);
                    active_ = primary_.get();
                    SyncMetadataFromLocked(active_);
                    last_open_metrics_ = primary_->GetLastOpenMetrics();
                    last_open_metrics_.used_fallback = false;
                    last_open_metrics_.fallback_ms = -1;
                }
                policy_.OnPrimarySuccess();
                route_selector_.OnPrimarySuccess();
                UpdateRuntimeStats(policy_, esp_timer_get_time());
                UpdateRouteStats(route_selector_, esp_timer_get_time());
                ESP_LOGI(kTag, "Opened Nemo Primary Direct channel (preconnect)");
                return true;
            }
            primary_->ReleaseIdleResources();
            if (!cancel_requested_.load(std::memory_order_acquire)) {
                const int64_t fail_us = esp_timer_get_time();
                route_selector_.OnPrimaryFailure(fail_us);
                policy_.OnPrimaryFailure(fail_us, cfg_.cooldown_sec);
                UpdateRuntimeStats(policy_, fail_us);
                UpdateRouteStats(route_selector_, fail_us);
            }
        }
        // Fail over standby cleanly to Secondary (Tunnel) when Primary is in cooldown.
        if (secondary_ != nullptr && !cancel_requested_.load(std::memory_order_acquire)) {
            ReleasePeersExcept(secondary_.get());
            if (secondary_->OpenPreconnectChannel()) {
                {
                    std::lock_guard<std::mutex> lock(channel_mutex_);
                    active_ = secondary_.get();
                    SyncMetadataFromLocked(active_);
                    last_open_metrics_ = secondary_->GetLastOpenMetrics();
                    last_open_metrics_.used_fallback = false;
                }
                const int64_t ok_us = esp_timer_get_time();
                route_selector_.OnSecondarySuccess(ok_us);
                UpdateRouteStats(route_selector_, ok_us);
                ESP_LOGI(kTag, "Opened Nemo Secondary Tunnel channel (preconnect)");
                return true;
            }
            secondary_->ReleaseIdleResources();
        }
        return false;
    }

    bool SendHeartbeat() override {
        Protocol* target = ActivePtr();
        if (target == nullptr) {
            return false;
        }
        const int64_t now_us = esp_timer_get_time();
        if (primary_ != nullptr && target == secondary_.get() &&
            route_selector_.ShouldProbePrimary(now_us, true)) {
            ESP_LOGI(kTag, "Idle recovery probe: switching Secondary Tunnel -> Primary Direct");
            CloseAudioChannel(false);
            secondary_->ReleaseIdleResources();
            return false;
        }
        return target->SendHeartbeat();
    }

    bool server_instant_connect() const override {
        Protocol* target = ActivePtr();
        return target != nullptr && target->server_instant_connect();
    }

    int server_heartbeat_sec() const override {
        Protocol* target = ActivePtr();
        return target != nullptr ? target->server_heartbeat_sec() : 25;
    }

    bool OpenAudioChannel() override {
        const int64_t open_t0_us = esp_timer_get_time();
        const int64_t now_us = open_t0_us;
        error_occurred_ = false;
        ClearCancelPendingIo();

        if (primary_ != nullptr && route_selector_.ShouldAttemptPrimary(now_us)) {
            ReleasePeersExcept(primary_.get());
            opening_primary_.store(true, std::memory_order_release);
            pending_primary_error_.clear();
            const bool opened = primary_->OpenAudioChannel();
            opening_primary_.store(false, std::memory_order_release);
            if (opened) {
                {
                    std::lock_guard<std::mutex> lock(channel_mutex_);
                    active_ = primary_.get();
                    SyncMetadataFromLocked(active_);
                    last_open_metrics_ = primary_->GetLastOpenMetrics();
                    last_open_metrics_.used_fallback = false;
                    last_open_metrics_.fallback_ms = -1;
                }
                policy_.OnPrimarySuccess();
                route_selector_.OnPrimarySuccess();
                UpdateRuntimeStats(policy_, esp_timer_get_time());
                UpdateRouteStats(route_selector_, esp_timer_get_time());
                ESP_LOGI(kTag, "Opened Nemo Primary Direct channel (open_ms=%ld)",
                         static_cast<long>((esp_timer_get_time() - open_t0_us) / 1000LL));
                return true;
            }
            primary_->ReleaseIdleResources();
            if (cancel_requested_.load(std::memory_order_acquire)) {
                ESP_LOGI(kTag, "Primary open cancelled; skipping fallback");
                return false;
            }
            const int64_t fail_us = esp_timer_get_time();
            route_selector_.OnPrimaryFailure(fail_us);
            policy_.OnPrimaryFailure(fail_us, cfg_.cooldown_sec);
            UpdateRuntimeStats(policy_, fail_us);
            UpdateRouteStats(route_selector_, fail_us);
            ESP_LOGW(kTag, "Nemo Primary unavailable (streak=%lu, secondary=%d, xiaozhi=%d)",
                     static_cast<unsigned long>(route_selector_.primary_fail_streak()),
                     secondary_ != nullptr ? 1 : 0,
                     cfg_.fallback_to_xiaozhi ? 1 : 0);
        }

        if (secondary_ != nullptr && !cancel_requested_.load(std::memory_order_acquire)) {
            ReleasePeersExcept(secondary_.get());
            const int64_t sec_t0_us = esp_timer_get_time();
            const bool opened = secondary_->OpenAudioChannel();
            const int64_t sec_done_us = esp_timer_get_time();
            if (opened) {
                {
                    std::lock_guard<std::mutex> lock(channel_mutex_);
                    active_ = secondary_.get();
                    SyncMetadataFromLocked(active_);
                    last_open_metrics_ = secondary_->GetLastOpenMetrics();
                    last_open_metrics_.used_fallback = false;
                    last_open_metrics_.fallback_ms =
                        static_cast<int32_t>((sec_done_us - sec_t0_us) / 1000LL);
                }
                route_selector_.OnSecondarySuccess(sec_done_us);
                UpdateRouteStats(route_selector_, sec_done_us);
                ESP_LOGI(kTag, "Opened Nemo Secondary Tunnel channel (open_ms=%ld)",
                         static_cast<long>((sec_done_us - sec_t0_us) / 1000LL));
                return true;
            }
            secondary_->ReleaseIdleResources();
            ESP_LOGW(kTag, "Nemo Secondary Tunnel unavailable (fallback=%d)",
                     cfg_.fallback_to_xiaozhi ? 1 : 0);
        }

        if (!cfg_.fallback_to_xiaozhi || fallback_ == nullptr) {
            if (!pending_primary_error_.empty()) {
                SetError(pending_primary_error_);
            }
            return false;
        }
        ReleasePeersExcept(fallback_.get());
        ESP_LOGI(kTag, "Opening direct XiaoZhi fallback channel");
        fallback_opened_ = true;
        const int64_t fb_t0_us = esp_timer_get_time();
        const bool opened = fallback_->OpenAudioChannel();
        const int64_t fb_done_us = esp_timer_get_time();
        if (opened) {
            {
                std::lock_guard<std::mutex> lock(channel_mutex_);
                active_ = fallback_.get();
                SyncMetadataFromLocked(active_);
                last_open_metrics_ = fallback_->GetLastOpenMetrics();
                last_open_metrics_.used_fallback = true;
                last_open_metrics_.fallback_ms =
                    static_cast<int32_t>((fb_done_us - fb_t0_us) / 1000LL);
            }
            policy_.OnFallbackSuccess();
            route_selector_.OnTertiarySuccess();
            UpdateRuntimeStats(policy_, fb_done_us);
            UpdateRouteStats(route_selector_, fb_done_us);
            ESP_LOGI(kTag, "Opened XiaoZhi fallback channel (open_ms=%ld, total_ms=%ld)",
                     static_cast<long>((fb_done_us - fb_t0_us) / 1000LL),
                     static_cast<long>((fb_done_us - open_t0_us) / 1000LL));
            return true;
        }
        UpdateRuntimeStats(policy_, esp_timer_get_time());
        return false;
    }

    void CloseAudioChannel(bool send_goodbye = true) override {
        Protocol* target = ActivePtr();
        if (target != nullptr) {
            target->CloseAudioChannel(send_goodbye);
            if (target == fallback_.get() && primary_ != nullptr) {
                fallback_->ReleaseIdleResources();
                fallback_opened_ = false;
            }
        }
        bool need_notify = false;
        {
            std::lock_guard<std::mutex> lock(channel_mutex_);
            if (target != nullptr && active_ == target) {
                active_ = nullptr;
                need_notify = true;
            } else if (target == nullptr) {
                active_ = nullptr;
            }
        }
        if (need_notify) {
            policy_.OnChannelClosed();
            UpdateRuntimeStats(policy_, esp_timer_get_time());
            if (on_audio_channel_closed_) {
                on_audio_channel_closed_();
            }
        }
    }

    bool IsAudioChannelOpened() const override {
        Protocol* target = ActivePtr();
        return target != nullptr && target->IsAudioChannelOpened();
    }

    bool SendAudio(std::unique_ptr<AudioStreamPacket> packet) override {
        Protocol* target = ActivePtr();
        return target != nullptr && target->SendAudio(std::move(packet));
    }

    void ProcessPending() override {
        Protocol* target = ActivePtr();
        if (target != nullptr) {
            target->ProcessPending();
        }
    }

    void SetWakeTraceId(const std::string& wake_id) override {
        Protocol::SetWakeTraceId(wake_id);
        if (primary_ != nullptr) {
            primary_->SetWakeTraceId(wake_id);
        }
        if (secondary_ != nullptr) {
            secondary_->SetWakeTraceId(wake_id);
        }
        if (fallback_ != nullptr) {
            fallback_->SetWakeTraceId(wake_id);
        }
    }

    bool HasServerWakeGreetingFlag() const override {
        Protocol* target = ActivePtr();
        return target != nullptr && target->HasServerWakeGreetingFlag();
    }

    bool IsWakeGreetingServerEnabled() const override {
        Protocol* target = ActivePtr();
        return target != nullptr && target->IsWakeGreetingServerEnabled();
    }

    int server_warm_standby_sec() const override {
        Protocol* target = ActivePtr();
        return target != nullptr ? target->server_warm_standby_sec() : 0;
    }

    int server_provider_idle_sec() const override {
        Protocol* target = ActivePtr();
        return target != nullptr ? target->server_provider_idle_sec() : 12;
    }

    bool SendStandby() override {
        Protocol* target = ActivePtr();
        return target != nullptr && target->SendStandby();
    }

    bool ResumeWarmSession(const std::string& wake_id, int timeout_ms = 2500) override {
        Protocol* target = ActivePtr();
        if (target == nullptr) {
            return false;
        }
        const bool ok = target->ResumeWarmSession(wake_id, timeout_ms);
        if (ok) {
            std::lock_guard<std::mutex> lock(channel_mutex_);
            SyncMetadataFromLocked(target);
            last_open_metrics_ = target->GetLastOpenMetrics();
            last_open_metrics_.used_fallback = (target == fallback_.get());
        }
        return ok;
    }

    bool BeginWarmSessionResume(const std::string& wake_id) override {
        Protocol* target = ActivePtr();
        if (target == nullptr) {
            return false;
        }
        const bool ok = target->BeginWarmSessionResume(wake_id);
        if (ok) {
            std::lock_guard<std::mutex> lock(channel_mutex_);
            SyncMetadataFromLocked(target);
            last_open_metrics_ = target->GetLastOpenMetrics();
            last_open_metrics_.used_fallback = (target == fallback_.get());
        }
        return ok;
    }

    bool IsWarmResumeAckTimedOut(int64_t now_us, int64_t timeout_us) const override {
        Protocol* target = ActivePtr();
        return target != nullptr && target->IsWarmResumeAckTimedOut(now_us, timeout_us);
    }

    TransportOpenMetrics GetLastOpenMetrics() const override {
        std::lock_guard<std::mutex> lock(channel_mutex_);
        return last_open_metrics_;
    }

    void SendWakeWordDetected(const std::string& wake_word) override {
        Protocol* target = ActivePtr();
        if (target != nullptr) {
            target->SendWakeWordDetected(wake_word);
        }
    }

    void SendWakeWordDetectedEx(const std::string& wake_word,
                                const std::string& wake_id,
                                bool greeting) override {
        Protocol* target = ActivePtr();
        if (target != nullptr) {
            target->SendWakeWordDetectedEx(wake_word, wake_id, greeting);
        }
    }

    void SendStartListening(ListeningMode mode) override {
        Protocol* target = ActivePtr();
        if (target != nullptr) {
            target->SendStartListening(mode);
        }
    }

    void SendStopListening() override {
        Protocol* target = ActivePtr();
        if (target != nullptr) {
            target->SendStopListening();
        }
    }

    void SendAbortSpeaking(AbortReason reason) override {
        Protocol* target = ActivePtr();
        if (target != nullptr) {
            target->SendAbortSpeaking(reason);
        }
    }

    void SendMcpMessage(const std::string& message) override {
        Protocol* target = ActivePtr();
        if (target != nullptr) {
            target->SendMcpMessage(message);
        }
    }

protected:
    bool SendText(const std::string& text) override {
        (void)text;
        return false;
    }

private:
    Protocol* ActivePtr() const {
        std::lock_guard<std::mutex> lock(channel_mutex_);
        return active_;
    }

    void SyncMetadataFromLocked(Protocol* child) {
        if (child == nullptr) {
            return;
        }
        // Protocol getters are non-virtual inline accessors; keep base fields in sync.
        server_sample_rate_ = child->server_sample_rate();
        server_frame_duration_ = child->server_frame_duration();
        server_warm_standby_sec_ = child->server_warm_standby_sec();
        server_provider_idle_sec_ = child->server_provider_idle_sec();
        server_instant_connect_ = child->server_instant_connect();
        server_heartbeat_sec_ = child->server_heartbeat_sec();
        session_id_ = child->session_id();
    }

    void WireChildCallbacks(Protocol* child, bool is_primary) {
        child->OnConnected([this, is_primary]() {
            if (is_primary || ActivePtr() != primary_.get()) {
                if (on_connected_) on_connected_();
            }
        });
        child->OnDisconnected([this, child]() {
            if (ActivePtr() == child && on_disconnected_) {
                on_disconnected_();
            }
        });
        child->OnNetworkError([this, is_primary](const std::string& message) {
            if (is_primary && opening_primary_.load(std::memory_order_acquire) &&
                cfg_.fallback_to_xiaozhi != 0U && fallback_ != nullptr) {
                pending_primary_error_ = message;
                return;
            }
            SetError(message);
        });
        child->OnIncomingAudio([this, child](std::unique_ptr<AudioStreamPacket> packet) {
            if (ActivePtr() == child && on_incoming_audio_) {
                on_incoming_audio_(std::move(packet));
            }
        });
        child->OnIncomingJson([this, child](const cJSON* root) {
            if (ActivePtr() == child && on_incoming_json_) {
                on_incoming_json_(root);
            }
        });
        child->OnAudioChannelOpened([this, child]() {
            {
                std::lock_guard<std::mutex> lock(channel_mutex_);
                active_ = child;
                SyncMetadataFromLocked(child);
            }
            if (on_audio_channel_opened_) {
                on_audio_channel_opened_();
            }
        });
        child->OnAudioChannelClosed([this, child]() {
            bool matched = false;
            {
                std::lock_guard<std::mutex> lock(channel_mutex_);
                if (active_ == child) {
                    active_ = nullptr;
                    matched = true;
                }
            }
            if (matched) {
                policy_.OnChannelClosed();
                UpdateRuntimeStats(policy_, esp_timer_get_time());
                if (on_audio_channel_closed_) {
                    on_audio_channel_closed_();
                }
            }
        });
    }

    std::unique_ptr<Protocol> primary_;
    std::unique_ptr<Protocol> secondary_;
    std::unique_ptr<Protocol> fallback_;
    bool fallback_opened_ = false;
    VoiceGatewayConfigNvs cfg_{};
    VoiceFallbackPolicy policy_{};
    VoiceRouteSelector route_selector_{};
    mutable std::mutex channel_mutex_;
    Protocol* active_ = nullptr;
    std::atomic<bool> opening_primary_{false};
    std::atomic<bool> cancel_requested_{false};
    std::string pending_primary_error_;
};

}  // namespace

VoiceGatewayConfigNvs LoadVoiceGatewayConfig() {
    nvs_handle_t handle = 0;
    if (nvs_open(kNvsNs, NVS_READONLY, &handle) != ESP_OK) {
        return MakeDefaultVoiceGatewayConfig();
    }
    VoiceGatewayConfigNvs stored{};
    size_t len = sizeof(stored);
    const esp_err_t err = nvs_get_blob(handle, kNvsKey, &stored, &len);
    nvs_close(handle);
    if (err != ESP_OK || len != sizeof(stored) || !ValidateVoiceGatewayConfig(stored)) {
        ESP_LOGW(kTag, "Invalid or absent nemo_voice config; using XiaoZhi default");
        g_wake_greeting_enabled.store(false, std::memory_order_release);
        return MakeDefaultVoiceGatewayConfig();
    }
    g_wake_greeting_enabled.store(stored.wake_greeting_enabled != 0U, std::memory_order_release);
    return stored;
}

bool SaveVoiceGatewayConfig(VoiceGatewayConfigNvs cfg, const char** out_err) {
    FinalizeVoiceGatewayConfig(cfg);
    if (!ValidateVoiceGatewayConfig(cfg, out_err)) {
        return false;
    }
    if (!SaveVerifiedNvsBlob(kNvsNs, kNvsKey, cfg)) {
        if (out_err != nullptr) {
            *out_err = "NVS write/verify failed";
        }
        return false;
    }
    g_wake_greeting_enabled.store(cfg.wake_greeting_enabled != 0U, std::memory_order_release);
    return true;
}

bool ResetVoiceGatewayConfig() {
    nvs_handle_t handle = 0;
    if (nvs_open(kNvsNs, NVS_READWRITE, &handle) != ESP_OK) {
        return true;
    }
    const esp_err_t err = nvs_erase_key(handle, kNvsKey);
    nvs_erase_key(handle, kRouteNvsKey);
    if (err == ESP_OK || err == ESP_ERR_NVS_NOT_FOUND) {
        const esp_err_t commit_err = nvs_commit(handle);
        nvs_close(handle);
        if (commit_err == ESP_OK) {
            g_wake_greeting_enabled.store(false, std::memory_order_release);
            return true;
        }
        return false;
    }
    nvs_close(handle);
    return false;
}

VoiceRouteSecondaryNvs LoadVoiceRouteSecondary() {
    nvs_handle_t handle = 0;
    if (nvs_open(kNvsNs, NVS_READONLY, &handle) != ESP_OK) {
        return MakeDefaultVoiceRouteSecondary();
    }
    VoiceRouteSecondaryNvs stored{};
    size_t len = sizeof(stored);
    const esp_err_t err = nvs_get_blob(handle, kRouteNvsKey, &stored, &len);
    nvs_close(handle);
    if (err != ESP_OK || len != sizeof(stored) || !ValidateVoiceRouteSecondary(stored)) {
        return MakeDefaultVoiceRouteSecondary();
    }
    return stored;
}

bool SaveVoiceRouteSecondary(VoiceRouteSecondaryNvs route, const char* primary_ws_url, const char** out_err) {
    FinalizeVoiceRouteSecondary(route);
    if (!ValidateVoiceRouteSecondary(route, primary_ws_url, out_err)) {
        return false;
    }
    if (!SaveVerifiedNvsBlob(kNvsNs, kRouteNvsKey, route)) {
        if (out_err != nullptr) {
            *out_err = "Route NVS write/verify failed";
        }
        return false;
    }
    return true;
}

bool ResetVoiceRouteSecondary() {
    nvs_handle_t handle = 0;
    if (nvs_open(kNvsNs, NVS_READWRITE, &handle) != ESP_OK) {
        return true;
    }
    const esp_err_t err = nvs_erase_key(handle, kRouteNvsKey);
    const esp_err_t commit_err = (err == ESP_OK || err == ESP_ERR_NVS_NOT_FOUND) ? nvs_commit(handle) : err;
    nvs_close(handle);
    return commit_err == ESP_OK;
}

void SetDeskbotLogicalDeviceId(const char* device_id) {
    std::lock_guard<std::mutex> lock(g_state_mutex);
    if (device_id == nullptr) {
        g_logical_device_id[0] = '\0';
        return;
    }
    std::snprintf(g_logical_device_id, sizeof(g_logical_device_id), "%s", device_id);
}

std::string GetDeskbotLogicalDeviceId() {
    std::lock_guard<std::mutex> lock(g_state_mutex);
    return std::string(g_logical_device_id);
}

VoiceGatewayRuntimeStats GetVoiceGatewayRuntimeStats() {
    std::lock_guard<std::mutex> lock(g_state_mutex);
    return g_runtime_stats;
}

bool IsNemoPilotTransportActive() {
    std::lock_guard<std::mutex> lock(g_state_mutex);
    return g_runtime_stats.active_transport != nullptr &&
           std::strcmp(g_runtime_stats.active_transport, "nemo_pilot") == 0;
}

bool IsNemoPilotConfigured() {
    return g_nemo_pilot_configured.load(std::memory_order_acquire);
}

bool IsWakeGreetingEnabled() {
    return g_wake_greeting_enabled.load(std::memory_order_acquire);
}

std::unique_ptr<Protocol> CreateDeskbotVoiceProtocol(bool ota_has_mqtt, bool ota_has_websocket) {
    const auto cfg = LoadVoiceGatewayConfig();
    if (cfg.mode != static_cast<uint8_t>(VoiceTransportMode::kNemoPilot) ||
        !ValidateVoiceGatewayConfig(cfg)) {
        g_nemo_pilot_configured.store(false, std::memory_order_release);
        ResetRuntimeStats("xiaozhi");
        return CreateXiaozhiProtocol(ota_has_mqtt, ota_has_websocket);
    }
    g_nemo_pilot_configured.store(true, std::memory_order_release);

    WebsocketOverrideConfig override_cfg{};
    override_cfg.enabled = true;
    override_cfg.url = cfg.ws_url;
    override_cfg.token = cfg.token;
    override_cfg.version = cfg.protocol_version;
    override_cfg.hello_timeout_ms = cfg.hello_timeout_ms;
    override_cfg.extra_device_id = GetDeskbotLogicalDeviceId();

    const auto route_cfg = LoadVoiceRouteSecondary();
    std::unique_ptr<Protocol> secondary;
    if (route_cfg.secondary_ws_url[0] != '\0' &&
        ValidateVoiceRouteSecondary(route_cfg, cfg.ws_url)) {
        WebsocketOverrideConfig sec_cfg{};
        sec_cfg.enabled = true;
        sec_cfg.url = route_cfg.secondary_ws_url;
        sec_cfg.token = cfg.token;
        sec_cfg.version = cfg.protocol_version;
        sec_cfg.hello_timeout_ms = cfg.hello_timeout_ms;
        sec_cfg.extra_device_id = GetDeskbotLogicalDeviceId();
        secondary = std::make_unique<WebsocketProtocol>(std::move(sec_cfg));
    }

    ESP_LOGI(kTag, "Voice transport: Nemo (v%u, timeout=%ums, secondary=%d, fallback=%u)",
             static_cast<unsigned>(cfg.protocol_version),
             static_cast<unsigned>(cfg.hello_timeout_ms),
             secondary != nullptr ? 1 : 0,
             static_cast<unsigned>(cfg.fallback_to_xiaozhi));
    auto primary = std::make_unique<WebsocketProtocol>(std::move(override_cfg));
    auto fallback = CreateXiaozhiProtocol(ota_has_mqtt, ota_has_websocket);
    return std::make_unique<FallbackVoiceProtocol>(
        std::move(primary), std::move(secondary), std::move(fallback), cfg, route_cfg);
}

}  // namespace deskbot_fw
