#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace deskbot_fw {

constexpr uint32_t kVoiceGatewayMagic = 0x4E564731U;  // "NVG1"
constexpr uint16_t kVoiceGatewayVersion = 1U;
constexpr size_t kVoiceGatewayMinTokenLen = 24U;
constexpr uint16_t kVoiceGatewayMinTimeoutMs = 1000U;
constexpr uint16_t kVoiceGatewayMaxTimeoutMs = 10000U;
constexpr uint16_t kVoiceGatewayDefaultTimeoutMs = 3000U;
constexpr uint16_t kVoiceGatewayMinCooldownSec = 5U;
constexpr uint16_t kVoiceGatewayMaxCooldownSec = 300U;
constexpr uint16_t kVoiceGatewayDefaultCooldownSec = 30U;

enum class VoiceTransportMode : uint8_t {
    kXiaozhi = 0U,
    kNemoPilot = 1U,
};

struct VoiceGatewayConfigNvs {
    uint32_t magic = kVoiceGatewayMagic;
    uint16_t version = kVoiceGatewayVersion;
    uint8_t mode = static_cast<uint8_t>(VoiceTransportMode::kXiaozhi);
    uint8_t protocol_version = 1U;
    uint8_t fallback_to_xiaozhi = 1U;
    uint8_t wake_greeting_enabled = 0U;  // Reuses former reserved[0]; default OFF for compatibility.
    uint8_t reserved[2]{};
    uint16_t hello_timeout_ms = kVoiceGatewayDefaultTimeoutMs;
    uint16_t cooldown_sec = kVoiceGatewayDefaultCooldownSec;
    char ws_url[128]{};
    char token[96]{};
    uint32_t crc32 = 0U;
};

static_assert(sizeof(VoiceGatewayConfigNvs) <= 320U,
              "VoiceGatewayConfigNvs must remain compact for NVS and ESP32 stack frames");

inline uint32_t VoiceGatewayCrc32(const void* data, size_t len) {
    const auto* bytes = static_cast<const uint8_t*>(data);
    uint32_t crc = 0xFFFFFFFFU;
    for (size_t i = 0; i < len; ++i) {
        crc ^= bytes[i];
        for (int b = 0; b < 8; ++b) {
            const uint32_t mask = (crc & 1U) ? 0xFFFFFFFFU : 0U;
            crc = (crc >> 1) ^ (0xEDB88320U & mask);
        }
    }
    return ~crc;
}

inline uint32_t ComputeVoiceGatewayCrc(const VoiceGatewayConfigNvs& cfg) {
    return VoiceGatewayCrc32(&cfg, offsetof(VoiceGatewayConfigNvs, crc32));
}

inline void FinalizeVoiceGatewayConfig(VoiceGatewayConfigNvs& cfg) {
    cfg.magic = kVoiceGatewayMagic;
    cfg.version = kVoiceGatewayVersion;
    cfg.wake_greeting_enabled = cfg.wake_greeting_enabled ? 1U : 0U;
    cfg.reserved[0] = 0U;
    cfg.reserved[1] = 0U;
    cfg.ws_url[sizeof(cfg.ws_url) - 1U] = '\0';
    cfg.token[sizeof(cfg.token) - 1U] = '\0';
    cfg.crc32 = ComputeVoiceGatewayCrc(cfg);
}

inline VoiceGatewayConfigNvs MakeDefaultVoiceGatewayConfig() {
    VoiceGatewayConfigNvs cfg{};
    FinalizeVoiceGatewayConfig(cfg);
    return cfg;
}

inline bool EqualsIgnoreCaseAscii(const char* a, size_t a_len, const char* b) {
    const size_t b_len = std::strlen(b);
    if (a_len != b_len) {
        return false;
    }
    for (size_t i = 0; i < a_len; ++i) {
        unsigned char ca = static_cast<unsigned char>(a[i]);
        unsigned char cb = static_cast<unsigned char>(b[i]);
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<unsigned char>(ca + 32U);
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<unsigned char>(cb + 32U);
        if (ca != cb) {
            return false;
        }
    }
    return true;
}

inline bool EndsWithIgnoreCaseAscii(const char* s, size_t len, const char* suffix) {
    const size_t suf_len = std::strlen(suffix);
    if (len < suf_len) {
        return false;
    }
    return EqualsIgnoreCaseAscii(s + (len - suf_len), suf_len, suffix);
}

inline bool ParseIpv4(const char* s, size_t len, uint8_t out[4]) {
    size_t pos = 0;
    for (int part = 0; part < 4; ++part) {
        if (pos >= len) {
            return false;
        }
        uint32_t value = 0;
        size_t digits = 0;
        while (pos < len && s[pos] >= '0' && s[pos] <= '9') {
            value = value * 10U + static_cast<uint32_t>(s[pos] - '0');
            if (value > 255U || ++digits > 3U) {
                return false;
            }
            ++pos;
        }
        if (digits == 0U) {
            return false;
        }
        out[part] = static_cast<uint8_t>(value);
        if (part < 3) {
            if (pos >= len || s[pos] != '.') {
                return false;
            }
            ++pos;
        }
    }
    return pos == len;
}

inline bool IsAllowedPlaintextWsHost(const char* host, size_t len) {
    if (host == nullptr || len == 0U) {
        return false;
    }
    if (EqualsIgnoreCaseAscii(host, len, "localhost")) {
        return true;
    }
    if (len > 6U && EndsWithIgnoreCaseAscii(host, len, ".local")) {
        return true;
    }
    uint8_t ip[4]{};
    if (!ParseIpv4(host, len, ip)) {
        return false;
    }
    if (ip[0] == 127U) return true;                                  // loopback
    if (ip[0] == 10U) return true;                                   // RFC1918 10/8
    if (ip[0] == 172U && ip[1] >= 16U && ip[1] <= 31U) return true;  // RFC1918 172.16/12
    if (ip[0] == 192U && ip[1] == 168U) return true;                 // RFC1918 192.168/16
    return false;
}

inline bool ExtractHostFromWsUrl(const char* url, char* out, size_t out_sz) {
    if (url == nullptr || out == nullptr || out_sz == 0U) {
        return false;
    }
    out[0] = '\0';
    const char* rest = nullptr;
    if (std::strncmp(url, "wss://", 6) == 0) {
        rest = url + 6;
    } else if (std::strncmp(url, "ws://", 5) == 0) {
        rest = url + 5;
    } else {
        return false;
    }
    const size_t rest_len = std::strlen(rest);
    size_t host_end = rest_len;
    for (size_t i = 0; i < rest_len; ++i) {
        if (rest[i] == ':' || rest[i] == '/' || rest[i] == '?' || rest[i] == '#') {
            host_end = i;
            break;
        }
    }
    if (host_end == 0U || host_end >= out_sz) {
        return false;
    }
    std::memcpy(out, rest, host_end);
    out[host_end] = '\0';
    return true;
}

inline bool ValidateVoiceWsUrl(const char* url, const char** out_err = nullptr) {
    auto fail = [out_err](const char* msg) {
        if (out_err != nullptr) *out_err = msg;
        return false;
    };
    if (url == nullptr || url[0] == '\0') {
        return fail("Missing ws_url");
    }
    bool is_wss = false;
    const char* rest = nullptr;
    if (std::strncmp(url, "wss://", 6) == 0) {
        is_wss = true;
        rest = url + 6;
    } else if (std::strncmp(url, "ws://", 5) == 0) {
        is_wss = false;
        rest = url + 5;
    } else {
        return fail("URL must start with ws:// or wss://");
    }

    const size_t rest_len = std::strlen(rest);
    if (rest_len == 0U) {
        return fail("Missing URL host");
    }
    for (size_t i = 0; i < rest_len; ++i) {
        const unsigned char c = static_cast<unsigned char>(rest[i]);
        if (c <= 0x20U || c > 0x7EU || c == '@') {
            return fail("Invalid character in URL");
        }
    }

    size_t auth_end = rest_len;
    for (size_t i = 0; i < rest_len; ++i) {
        if (rest[i] == '/' || rest[i] == '?' || rest[i] == '#') {
            auth_end = i;
            break;
        }
    }
    if (auth_end == 0U) {
        return fail("Missing URL host");
    }

    size_t host_end = auth_end;
    for (size_t i = 0; i < auth_end; ++i) {
        if (rest[i] == ':') {
            host_end = i;
            // Require numeric port in 1..65535 when colon is present.
            if (i + 1U >= auth_end) {
                return fail("Empty URL port");
            }
            uint32_t port = 0;
            for (size_t p = i + 1U; p < auth_end; ++p) {
                if (rest[p] < '0' || rest[p] > '9') {
                    return fail("Invalid URL port");
                }
                port = port * 10U + static_cast<uint32_t>(rest[p] - '0');
                if (port > 65535U) {
                    return fail("URL port out of range");
                }
            }
            if (port == 0U) {
                return fail("URL port out of range");
            }
            break;
        }
    }
    if (host_end == 0U) {
        return fail("Missing URL host");
    }
    if (!is_wss && !IsAllowedPlaintextWsHost(rest, host_end)) {
        return fail("Plaintext ws:// allowed only on loopback, RFC1918 LAN, or .local");
    }
    return true;
}

inline bool ValidateVoiceToken(const char* token, const char** out_err = nullptr) {
    auto fail = [out_err](const char* msg) {
        if (out_err != nullptr) *out_err = msg;
        return false;
    };
    if (token == nullptr) {
        return fail("Missing token");
    }
    const size_t len = std::strlen(token);
    if (len < kVoiceGatewayMinTokenLen) {
        return fail("Token must be at least 24 characters");
    }
    for (size_t i = 0; i < len; ++i) {
        const unsigned char c = static_cast<unsigned char>(token[i]);
        if (c < 0x21U || c > 0x7EU) {
            return fail("Token must contain printable non-whitespace ASCII only");
        }
    }
    return true;
}

inline bool ValidateVoiceGatewayConfig(const VoiceGatewayConfigNvs& cfg,
                                       const char** out_err = nullptr) {
    auto fail = [out_err](const char* msg) {
        if (out_err != nullptr) *out_err = msg;
        return false;
    };
    if (cfg.magic != kVoiceGatewayMagic) {
        return fail("Invalid magic");
    }
    if (cfg.version != kVoiceGatewayVersion) {
        return fail("Unsupported config version");
    }
    if (cfg.crc32 != ComputeVoiceGatewayCrc(cfg)) {
        return fail("CRC32 mismatch");
    }
    if (cfg.mode > static_cast<uint8_t>(VoiceTransportMode::kNemoPilot)) {
        return fail("Invalid mode");
    }
    if (cfg.protocol_version < 1U || cfg.protocol_version > 3U) {
        return fail("protocol_version must be 1, 2, or 3");
    }
    if (cfg.hello_timeout_ms < kVoiceGatewayMinTimeoutMs ||
        cfg.hello_timeout_ms > kVoiceGatewayMaxTimeoutMs) {
        return fail("hello_timeout_ms must be 1000..10000");
    }
    if (cfg.cooldown_sec < kVoiceGatewayMinCooldownSec ||
        cfg.cooldown_sec > kVoiceGatewayMaxCooldownSec) {
        return fail("cooldown_sec must be 5..300");
    }
    if (std::memchr(cfg.ws_url, '\0', sizeof(cfg.ws_url)) == nullptr) {
        return fail("Unterminated ws_url");
    }
    if (std::memchr(cfg.token, '\0', sizeof(cfg.token)) == nullptr) {
        return fail("Unterminated token");
    }
    if (cfg.mode == static_cast<uint8_t>(VoiceTransportMode::kNemoPilot)) {
        if (!ValidateVoiceWsUrl(cfg.ws_url, out_err)) {
            return false;
        }
        if (!ValidateVoiceToken(cfg.token, out_err)) {
            return false;
        }
    }
    return true;
}

// Pure host-testable failover state machine keeping turns pinned once opened.
class VoiceFallbackPolicy {
public:
    enum class ActiveTransport : uint8_t {
        kNone = 0,
        kPrimary = 1,
        kFallback = 2,
    };

    bool ShouldAttemptPrimary(int64_t now_us) const {
        return now_us >= cooldown_until_us_;
    }

    bool IsInCooldown(int64_t now_us) const {
        return now_us < cooldown_until_us_;
    }

    void OnPrimarySuccess() {
        primary_fail_streak_ = 0U;
        cooldown_until_us_ = 0;
        active_ = ActiveTransport::kPrimary;
    }

    void OnPrimaryFailure(int64_t now_us, uint16_t base_cooldown_sec) {
        ++primary_fail_streak_;
        uint32_t cooldown_s = base_cooldown_sec;
        if (primary_fail_streak_ >= 2U && cooldown_s < 120U) {
            cooldown_s *= 2U;
        }
        if (cooldown_s > 120U) {
            cooldown_s = 120U;
        }
        cooldown_until_us_ = now_us + static_cast<int64_t>(cooldown_s) * 1000000LL;
        if (active_ == ActiveTransport::kPrimary) {
            active_ = ActiveTransport::kNone;
        }
    }

    void OnFallbackSuccess() {
        ++fallback_count_;
        active_ = ActiveTransport::kFallback;
    }

    void OnChannelClosed() {
        active_ = ActiveTransport::kNone;
    }

    void Reset() {
        primary_fail_streak_ = 0U;
        cooldown_until_us_ = 0;
        active_ = ActiveTransport::kNone;
    }

    ActiveTransport active() const { return active_; }
    uint32_t primary_fail_streak() const { return primary_fail_streak_; }
    uint32_t fallback_count() const { return fallback_count_; }
    int64_t cooldown_until_us() const { return cooldown_until_us_; }

    static const char* TransportName(ActiveTransport t) {
        switch (t) {
            case ActiveTransport::kPrimary: return "nemo_pilot";
            case ActiveTransport::kFallback: return "xiaozhi";
            default: return "idle";
        }
    }

private:
    ActiveTransport active_ = ActiveTransport::kNone;
    uint32_t primary_fail_streak_ = 0U;
    uint32_t fallback_count_ = 0U;
    int64_t cooldown_until_us_ = 0;
};

// Companion NVS config (nemo_voice/route_v1). Keeps cfg_v1 100% binary-unchanged.
constexpr uint32_t kVoiceRouteSecondaryMagic = 0x4E565231U;  // "NVR1"
constexpr uint16_t kVoiceRouteSecondaryVersion = 1U;
constexpr uint8_t kVoiceRouteDefaultFailoverThreshold = 2U;
constexpr uint16_t kVoiceRouteDefaultRecoveryProbeSec = 180U;
constexpr uint16_t kVoiceRouteDefaultStableHoldSec = 60U;

struct VoiceRouteSecondaryNvs {
    uint32_t magic = kVoiceRouteSecondaryMagic;
    uint16_t version = kVoiceRouteSecondaryVersion;
    uint8_t failover_threshold = kVoiceRouteDefaultFailoverThreshold;
    uint8_t reserved = 0U;
    uint16_t recovery_probe_sec = kVoiceRouteDefaultRecoveryProbeSec;
    uint16_t stable_hold_sec = kVoiceRouteDefaultStableHoldSec;
    char secondary_ws_url[128]{};
    uint32_t crc32 = 0U;
};

static_assert(sizeof(VoiceRouteSecondaryNvs) <= 160U,
              "VoiceRouteSecondaryNvs must remain compact for NVS and ESP32 stack frames");

inline uint32_t ComputeVoiceRouteSecondaryCrc(const VoiceRouteSecondaryNvs& r) {
    return VoiceGatewayCrc32(&r, offsetof(VoiceRouteSecondaryNvs, crc32));
}

inline void FinalizeVoiceRouteSecondary(VoiceRouteSecondaryNvs& r) {
    r.magic = kVoiceRouteSecondaryMagic;
    r.version = kVoiceRouteSecondaryVersion;
    r.reserved = 0U;
    r.secondary_ws_url[sizeof(r.secondary_ws_url) - 1U] = '\0';
    r.crc32 = ComputeVoiceRouteSecondaryCrc(r);
}

inline VoiceRouteSecondaryNvs MakeDefaultVoiceRouteSecondary() {
    VoiceRouteSecondaryNvs r{};
    FinalizeVoiceRouteSecondary(r);
    return r;
}

inline bool ValidateVoiceRouteSecondary(const VoiceRouteSecondaryNvs& r,
                                        const char* primary_ws_url = nullptr,
                                        const char** out_err = nullptr) {
    auto fail = [&](const char* msg) {
        if (out_err != nullptr) {
            *out_err = msg;
        }
        return false;
    };
    if (r.magic != kVoiceRouteSecondaryMagic || r.version != kVoiceRouteSecondaryVersion) {
        return fail("Invalid secondary route header");
    }
    if (r.crc32 != ComputeVoiceRouteSecondaryCrc(r)) {
        return fail("Secondary route CRC mismatch");
    }
    if (r.failover_threshold < 1U || r.failover_threshold > 5U) {
        return fail("failover_threshold must be 1..5");
    }
    if (r.recovery_probe_sec < 30U || r.recovery_probe_sec > 1800U) {
        return fail("recovery_probe_sec must be 30..1800");
    }
    if (r.stable_hold_sec < 10U || r.stable_hold_sec > 600U) {
        return fail("stable_hold_sec must be 10..600");
    }
    if (std::memchr(r.secondary_ws_url, '\0', sizeof(r.secondary_ws_url)) == nullptr) {
        return fail("Unterminated secondary_ws_url");
    }
    if (r.secondary_ws_url[0] != '\0') {
        if (!ValidateVoiceWsUrl(r.secondary_ws_url, out_err)) {
            return false;
        }
        if (primary_ws_url != nullptr && primary_ws_url[0] != '\0' &&
            std::strcmp(r.secondary_ws_url, primary_ws_url) == 0) {
            return fail("secondary_ws_url matches primary ws_url");
        }
    }
    return true;
}

// Pure host-testable 3-tier route selector with hysteresis (Primary Direct -> Secondary Tunnel -> Tertiary XiaoZhi).
// Never switches mid-turn and guarantees single active socket ownership.
class VoiceRouteSelector {
public:
    enum class RouteTier : uint8_t {
        kNone = 0,
        kPrimary = 1,
        kSecondary = 2,
        kTertiary = 3,
    };

    void Configure(bool has_secondary,
                   uint8_t failover_threshold = kVoiceRouteDefaultFailoverThreshold,
                   uint16_t base_cooldown_sec = 60U,
                   uint16_t recovery_probe_sec = kVoiceRouteDefaultRecoveryProbeSec,
                   uint16_t stable_hold_sec = kVoiceRouteDefaultStableHoldSec) {
        has_secondary_ = has_secondary;
        failover_threshold_ = failover_threshold < 1U ? 1U : failover_threshold;
        base_cooldown_sec_ = base_cooldown_sec < 5U ? 5U : base_cooldown_sec;
        recovery_probe_sec_ = recovery_probe_sec < 30U ? 30U : recovery_probe_sec;
        stable_hold_sec_ = stable_hold_sec < 10U ? 10U : stable_hold_sec;
    }

    bool ShouldAttemptPrimary(int64_t now_us) const {
        return now_us >= primary_cooldown_until_us_;
    }

    bool ShouldProbePrimary(int64_t now_us, bool in_idle) const {
        if (!in_idle || !has_secondary_ || active_ != RouteTier::kSecondary) {
            return false;
        }
        const int64_t hold_us = static_cast<int64_t>(stable_hold_sec_) * 1000000LL;
        if (now_us < secondary_since_us_ + hold_us) {
            return false;
        }
        return now_us >= primary_cooldown_until_us_;
    }

    void OnPrimarySuccess() {
        primary_fail_streak_ = 0U;
        demote_count_ = 0U;
        primary_cooldown_until_us_ = 0;
        active_ = RouteTier::kPrimary;
    }

    // Returns true when Primary is newly demoted into cooldown (hysteresis threshold reached).
    bool OnPrimaryFailure(int64_t now_us) {
        ++primary_fail_streak_;
        if (active_ == RouteTier::kPrimary) {
            active_ = RouteTier::kNone;
        }
        if (primary_fail_streak_ < failover_threshold_) {
            return false;
        }
        // In single-route mode (no Secondary Tunnel), keep cooldown bounded to
        // base_cooldown_sec_ (<=60s) so transient Wi-Fi glitches never lock out Nemo for 300s.
        if (!has_secondary_) {
            const uint32_t single_cd_s = base_cooldown_sec_ > 60U ? 60U : base_cooldown_sec_;
            ++demote_count_;
            primary_cooldown_until_us_ = now_us + static_cast<int64_t>(single_cd_s) * 1000000LL;
            return true;
        }
        // Exponential backoff capped at 300s (60s -> 120s -> 240s -> 300s) when Secondary Tunnel exists.
        uint32_t cd_s = base_cooldown_sec_;
        for (uint32_t i = 0; i < demote_count_ && cd_s < 300U; ++i) {
            cd_s = cd_s * 2U;
        }
        if (cd_s > 300U) {
            cd_s = 300U;
        }
        if (cd_s < recovery_probe_sec_ && demote_count_ > 0U) {
            cd_s = recovery_probe_sec_ > 300U ? 300U : recovery_probe_sec_;
        }
        ++demote_count_;
        primary_cooldown_until_us_ = now_us + static_cast<int64_t>(cd_s) * 1000000LL;
        return true;
    }

    void OnSecondarySuccess(int64_t now_us) {
        if (active_ != RouteTier::kSecondary) {
            ++secondary_failover_count_;
            secondary_since_us_ = now_us;
        }
        active_ = RouteTier::kSecondary;
    }

    void OnTertiarySuccess() {
        ++tertiary_fallback_count_;
        active_ = RouteTier::kTertiary;
    }

    void OnChannelClosed() {
        active_ = RouteTier::kNone;
    }

    RouteTier active() const { return active_; }
    uint32_t primary_fail_streak() const { return primary_fail_streak_; }
    uint32_t secondary_failover_count() const { return secondary_failover_count_; }
    uint32_t tertiary_fallback_count() const { return tertiary_fallback_count_; }
    int64_t primary_cooldown_until_us() const { return primary_cooldown_until_us_; }

    static const char* TierName(RouteTier t) {
        switch (t) {
            case RouteTier::kPrimary: return "primary_direct";
            case RouteTier::kSecondary: return "secondary_tunnel";
            case RouteTier::kTertiary: return "xiaozhi";
            default: return "idle";
        }
    }

private:
    bool has_secondary_ = false;
    uint8_t failover_threshold_ = kVoiceRouteDefaultFailoverThreshold;
    uint16_t base_cooldown_sec_ = 60U;
    uint16_t recovery_probe_sec_ = kVoiceRouteDefaultRecoveryProbeSec;
    uint16_t stable_hold_sec_ = kVoiceRouteDefaultStableHoldSec;
    RouteTier active_ = RouteTier::kNone;
    uint32_t primary_fail_streak_ = 0U;
    uint32_t demote_count_ = 0U;
    uint32_t secondary_failover_count_ = 0U;
    uint32_t tertiary_fallback_count_ = 0U;
    int64_t primary_cooldown_until_us_ = 0;
    int64_t secondary_since_us_ = 0;
};

}  // namespace deskbot_fw
