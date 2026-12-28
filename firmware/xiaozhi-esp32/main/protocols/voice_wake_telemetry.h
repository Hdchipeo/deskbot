#ifndef _DESKBOT_VOICE_WAKE_TELEMETRY_H_
#define _DESKBOT_VOICE_WAKE_TELEMETRY_H_

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace deskbot_fw {

enum class VoiceFaultDomain : uint8_t {
    kNone = 0,
    kPowerUsbVbus = 1,
    kWifiTls = 2,
    kTunnelEdge = 3,
    kGateway = 4,
    kProviderGemini = 5,
    kDsp = 6,
    kAudioQueue = 7,
};

inline const char* VoiceFaultDomainName(VoiceFaultDomain d) noexcept {
    switch (d) {
        case VoiceFaultDomain::kPowerUsbVbus:
            return "power_usb_vbus";
        case VoiceFaultDomain::kWifiTls:
            return "wifi_tls";
        case VoiceFaultDomain::kTunnelEdge:
            return "tunnel_edge";
        case VoiceFaultDomain::kGateway:
            return "gateway";
        case VoiceFaultDomain::kProviderGemini:
            return "provider_gemini";
        case VoiceFaultDomain::kDsp:
            return "dsp";
        case VoiceFaultDomain::kAudioQueue:
            return "audio_queue";
        case VoiceFaultDomain::kNone:
        default:
            return "none";
    }
}

struct FaultClassificationInput {
    bool reset_is_usb_or_brownout = false;
    bool ext_power_good = true;
    int battery_pct = -1;
    float die_temp_drop_c = 0.0f;
    bool abrupt_disconnect_no_sock_err = false;
    bool wifi_disconnected = false;
    bool tcp_tls_failed = false;
    bool send_timeout = false;
    bool hello_timeout = false;
    int ws_close_code = 0;
    const char* close_reason = nullptr;
    bool dsp_degraded = false;
    bool dsp_timeout = false;
    uint32_t audio_send_drops = 0;
    uint32_t audio_decode_drops = 0;
    bool playback_stalled = false;
};

// Deterministically separates physical USB/VBUS power drops from Wi-Fi/TLS,
// tunnel, Gateway, Gemini provider, DSP, and audio-queue faults.
inline VoiceFaultDomain ClassifyVoiceFault(const FaultClassificationInput& in) noexcept {
    if (in.reset_is_usb_or_brownout &&
        ((!in.ext_power_good) || (in.battery_pct == 0 && in.die_temp_drop_c >= 5.0f) ||
         (in.battery_pct == 0 && in.abrupt_disconnect_no_sock_err))) {
        return VoiceFaultDomain::kPowerUsbVbus;
    }
    if (in.wifi_disconnected || in.tcp_tls_failed || in.send_timeout) {
        return VoiceFaultDomain::kWifiTls;
    }
    if (in.close_reason != nullptr && in.close_reason[0] != '\0') {
        if (std::strncmp(in.close_reason, "provider_", 9) == 0) {
            return VoiceFaultDomain::kProviderGemini;
        }
        if (std::strncmp(in.close_reason, "dsp_", 4) == 0) {
            return VoiceFaultDomain::kDsp;
        }
        if (std::strcmp(in.close_reason, "downlink_send_timeout") == 0 ||
            std::strcmp(in.close_reason, "upstream_backpressure") == 0) {
            return VoiceFaultDomain::kAudioQueue;
        }
        if (std::strcmp(in.close_reason, "control_unreachable") == 0 ||
            std::strcmp(in.close_reason, "hello_timeout") == 0 ||
            std::strcmp(in.close_reason, "cloudflare_502") == 0 ||
            std::strcmp(in.close_reason, "tunnel_error") == 0) {
            return VoiceFaultDomain::kTunnelEdge;
        }
        if (std::strcmp(in.close_reason, "gateway_disabled") == 0 ||
            std::strcmp(in.close_reason, "server_error") == 0) {
            return VoiceFaultDomain::kGateway;
        }
    }
    if (in.hello_timeout) {
        return VoiceFaultDomain::kTunnelEdge;
    }
    if (in.ws_close_code == 1013) {
        return VoiceFaultDomain::kTunnelEdge;
    }
    if (in.ws_close_code == 1011) {
        return VoiceFaultDomain::kGateway;
    }
    if (in.dsp_degraded || in.dsp_timeout) {
        return VoiceFaultDomain::kDsp;
    }
    if (in.playback_stalled || in.audio_send_drops > 0U || in.audio_decode_drops > 0U) {
        return VoiceFaultDomain::kAudioQueue;
    }
    return VoiceFaultDomain::kNone;
}

inline void FormatWakeId(uint64_t now_us, uint32_t seq, char* out, size_t out_sz) noexcept {
    if (out == nullptr || out_sz == 0U) {
        return;
    }
    const unsigned long long ms = static_cast<unsigned long long>(now_us / 1000ULL);
    std::snprintf(out, out_sz, "wk_%llx_%lu", ms & 0xFFFFFFFFULL,
                  static_cast<unsigned long>(seq & 0xFFFFU));
}

inline int32_t DeltaMs(int64_t start_us, int64_t end_us) noexcept {
    if (start_us <= 0 || end_us <= 0 || end_us < start_us) {
        return -1;
    }
    return static_cast<int32_t>((end_us - start_us) / 1000LL);
}

// Filters wake-word tail and local wake_ack chime bleed from early-speech suppression.
// Audio capture and uplink queueing are untouched so first user syllables are preserved.
class WakeEarlySpeechTracker {
public:
    static constexpr int64_t kPostWakeGuardUs = 550000LL;       // 550 ms wake tail + chime settle
    static constexpr int64_t kEarlySpeechConfirmUs = 240000LL;  // 240 ms sustained post-guard VAD

    void Reset(int64_t wake_detect_us) noexcept {
        wake_detect_us_ = wake_detect_us;
        speech_start_us_ = 0;
        confirmed_ = false;
        vad_active_ = false;
    }

    void OnVadSample(int64_t now_us, bool speaking) noexcept {
        if (wake_detect_us_ <= 0) {
            return;
        }
        vad_active_ = speaking;
        if (!speaking) {
            speech_start_us_ = 0;
            return;
        }
        if (confirmed_) {
            return;
        }
        if (now_us < wake_detect_us_ + kPostWakeGuardUs) {
            speech_start_us_ = 0;
            return;
        }
        if (speech_start_us_ == 0) {
            speech_start_us_ = now_us;
        }
        if ((now_us - speech_start_us_) >= kEarlySpeechConfirmUs) {
            confirmed_ = true;
        }
    }

    bool IsEarlySpeechConfirmed(int64_t now_us, bool current_vad) noexcept {
        OnVadSample(now_us, current_vad);
        return confirmed_;
    }

    bool confirmed() const noexcept { return confirmed_; }

private:
    int64_t wake_detect_us_ = 0;
    int64_t speech_start_us_ = 0;
    bool confirmed_ = false;
    bool vad_active_ = false;
};

struct WakeLatencySample {
    char wake_id[32]{};
    char session_id[40]{};
    char transport[24]{};
    bool is_cold = true;
    bool preconnected = false;
    bool dns_cache_hit = false;
    bool warm_session_reused = false;
    bool greeting_enabled = false;
    bool greeting_sent = false;
    bool greeting_suppressed = false;
    bool logged = false;

    int64_t t_wake_detect_us = 0;
    int64_t t_local_ack_us = 0;
    int64_t t_radio_wake_us = 0;
    int64_t t_first_capture_us = 0;
    int64_t t_dns_start_us = 0;
    int64_t t_dns_done_us = 0;
    int64_t t_connect_start_us = 0;
    int64_t t_ws_upgrade_done_us = 0;
    int64_t t_hello_sent_us = 0;
    int64_t t_server_hello_us = 0;
    int64_t t_ready_us = 0;
    int64_t t_first_upload_us = 0;
    int64_t t_first_speaker_us = 0;
    int64_t t_fallback_start_us = 0;
    int64_t t_fallback_done_us = 0;

    int32_t open_dns_ms = -1;
    int32_t open_ws_ms = -1;
    int32_t open_hello_ms = -1;
    int32_t open_fallback_ms = -1;
    VoiceFaultDomain fault = VoiceFaultDomain::kNone;

    void Reset(const char* new_wake_id, int64_t now_us, bool cold, bool greeting_cfg) noexcept {
        *this = WakeLatencySample{};
        if (new_wake_id != nullptr) {
            std::snprintf(wake_id, sizeof(wake_id), "%s", new_wake_id);
        }
        std::snprintf(transport, sizeof(transport), "pending");
        t_wake_detect_us = now_us;
        is_cold = cold;
        greeting_enabled = greeting_cfg;
    }

    int32_t local_ack_ms() const noexcept { return DeltaMs(t_wake_detect_us, t_local_ack_us); }
    int32_t radio_wake_ms() const noexcept { return DeltaMs(t_wake_detect_us, t_radio_wake_us); }
    int32_t dns_ms() const noexcept {
        return open_dns_ms >= 0 ? open_dns_ms : DeltaMs(t_dns_start_us, t_dns_done_us);
    }
    int32_t tcp_tls_ws_ms() const noexcept {
        return open_ws_ms >= 0 ? open_ws_ms : DeltaMs(t_connect_start_us, t_ws_upgrade_done_us);
    }
    int32_t server_hello_ms() const noexcept {
        return open_hello_ms >= 0 ? open_hello_ms : DeltaMs(t_hello_sent_us, t_server_hello_us);
    }
    int32_t fallback_ms() const noexcept {
        return open_fallback_ms >= 0 ? open_fallback_ms
                                     : DeltaMs(t_fallback_start_us, t_fallback_done_us);
    }
    int32_t wake_to_ready_ms() const noexcept { return DeltaMs(t_wake_detect_us, t_ready_us); }
    int32_t first_capture_ms() const noexcept {
        return DeltaMs(t_wake_detect_us, t_first_capture_us);
    }
    int32_t first_upload_ms() const noexcept {
        return DeltaMs(t_wake_detect_us, t_first_upload_us);
    }
    int32_t first_speaker_ms() const noexcept {
        return DeltaMs(t_wake_detect_us, t_first_speaker_us);
    }

    int FormatSummaryLine(char* out, size_t out_sz) const noexcept {
        if (out == nullptr || out_sz == 0U) {
            return 0;
        }
        const char* greet_str = !greeting_enabled ? "off"
                                : greeting_suppressed ? "suppressed"
                                : greeting_sent ? "sent"
                                : "pending";
        return std::snprintf(
            out, out_sz,
            "WKT wake_id=%s session=%s transport=%s cold=%d preconnect=%d warm_ws=%d "
            "ack_ms=%d radio_ms=%d dns_ms=%d dns_hit=%d ws_ms=%d hello_ms=%d "
            "fb_ms=%d ready_ms=%d cap_ms=%d up_ms=%d spk_ms=%d greet=%s fault=%s",
            wake_id[0] ? wake_id : "-", session_id[0] ? session_id : "-",
            transport[0] ? transport : "-", is_cold ? 1 : 0, preconnected ? 1 : 0,
            warm_session_reused ? 1 : 0,
            static_cast<int>(local_ack_ms()), static_cast<int>(radio_wake_ms()),
            static_cast<int>(dns_ms()), dns_cache_hit ? 1 : 0, static_cast<int>(tcp_tls_ws_ms()),
            static_cast<int>(server_hello_ms()), static_cast<int>(fallback_ms()),
            static_cast<int>(wake_to_ready_ms()), static_cast<int>(first_capture_ms()),
            static_cast<int>(first_upload_ms()), static_cast<int>(first_speaker_ms()), greet_str,
            VoiceFaultDomainName(fault));
    }
};

struct DnsCacheEntry {
    char host[128]{};
    uint8_t ipv4[4]{};
    int64_t expires_at_us = 0;
    bool valid = false;
};

// Bounded fixed-capacity DNS cache metadata tracker.
// Note: actual TLS connections always pass the original hostname for SNI/cert verification.
class BoundedDnsCache {
public:
    static constexpr size_t kCapacity = 8U;
    static constexpr int64_t kDefaultTtlUs = 300LL * 1000000LL;

    bool Lookup(const char* host, int64_t now_us, uint8_t out_ip[4] = nullptr) noexcept {
        if (host == nullptr || host[0] == '\0') {
            ++misses_;
            return false;
        }
        for (const auto& entry : entries_) {
            if (entry.valid && now_us < entry.expires_at_us &&
                std::strcmp(entry.host, host) == 0) {
                if (out_ip != nullptr) {
                    std::memcpy(out_ip, entry.ipv4, 4U);
                }
                ++hits_;
                return true;
            }
        }
        ++misses_;
        return false;
    }

    void Store(const char* host, const uint8_t ipv4[4], int64_t now_us,
               int64_t ttl_us = kDefaultTtlUs) noexcept {
        if (host == nullptr || host[0] == '\0' || ipv4 == nullptr || ttl_us <= 0) {
            return;
        }
        size_t slot = next_evict_;
        for (size_t i = 0; i < kCapacity; ++i) {
            if (entries_[i].valid && std::strcmp(entries_[i].host, host) == 0) {
                slot = i;
                break;
            }
            if (!entries_[i].valid || now_us >= entries_[i].expires_at_us) {
                slot = i;
                break;
            }
        }
        std::snprintf(entries_[slot].host, sizeof(entries_[slot].host), "%s", host);
        std::memcpy(entries_[slot].ipv4, ipv4, 4U);
        entries_[slot].expires_at_us = now_us + ttl_us;
        entries_[slot].valid = true;
        if (slot == next_evict_) {
            next_evict_ = (next_evict_ + 1U) % kCapacity;
        }
    }

    void Clear() noexcept {
        for (auto& e : entries_) {
            e = DnsCacheEntry{};
        }
        next_evict_ = 0U;
    }

    uint32_t hits() const noexcept { return hits_; }
    uint32_t misses() const noexcept { return misses_; }

private:
    std::array<DnsCacheEntry, kCapacity> entries_{};
    size_t next_evict_ = 0U;
    uint32_t hits_ = 0U;
    uint32_t misses_ = 0U;
};

}  // namespace deskbot_fw

#endif  // _DESKBOT_VOICE_WAKE_TELEMETRY_H_
