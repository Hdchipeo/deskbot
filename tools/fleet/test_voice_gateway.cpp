#include "deskbot_voice_gateway_config.h"

#include <cassert>
#include <cstdio>
#include <cstring>

int main() {
    using namespace deskbot_fw;

    // Default config is safe XiaoZhi with valid CRC32.
    VoiceGatewayConfigNvs def = MakeDefaultVoiceGatewayConfig();
    assert(sizeof(VoiceGatewayConfigNvs) <= 320U);
    assert(def.mode == static_cast<uint8_t>(VoiceTransportMode::kXiaozhi));
    assert(def.fallback_to_xiaozhi == 1U);
    assert(ValidateVoiceGatewayConfig(def));

    // Corrupting any field fails CRC validation.
    VoiceGatewayConfigNvs bad = def;
    bad.mode = 1U;
    assert(!ValidateVoiceGatewayConfig(bad));

    // Valid Nemo pilot LAN config (RFC1918 + .local + loopback) and public wss://.
    const char* valid_token = "nemo-pilot-token-0123456789-abcdef";
    const char* valid_urls[] = {
        "ws://127.0.0.1:8080/voice",
        "ws://localhost:8080/voice",
        "ws://10.0.0.5:8080/voice",
        "ws://172.16.0.1:8080/voice",
        "ws://172.31.255.254:8080/voice",
        "ws://192.168.1.50:8080/voice",
        "ws://mac-mini.local:8080/voice",
        "wss://voice.chotdiy.store/voice",
        "wss://voice.chotdiy.store:443/voice",
    };
    for (const char* url : valid_urls) {
        VoiceGatewayConfigNvs cfg = MakeDefaultVoiceGatewayConfig();
        cfg.mode = static_cast<uint8_t>(VoiceTransportMode::kNemoPilot);
        cfg.protocol_version = 2U;
        std::snprintf(cfg.ws_url, sizeof(cfg.ws_url), "%s", url);
        std::snprintf(cfg.token, sizeof(cfg.token), "%s", valid_token);
        FinalizeVoiceGatewayConfig(cfg);
        const char* err = nullptr;
        if (!ValidateVoiceGatewayConfig(cfg, &err)) {
            std::fprintf(stderr, "Expected valid URL %s, got err=%s\n", url, err ? err : "?");
            return 1;
        }
    }

    // Reject plaintext public ws://, out-of-range RFC1918, bad schemes, empty/bad ports.
    const char* invalid_urls[] = {
        "",
        "http://192.168.1.50:8080/voice",
        "ws://voice.chotdiy.store/voice",
        "ws://172.15.0.1:8080/voice",
        "ws://172.32.0.1:8080/voice",
        "ws://8.8.8.8:8080/voice",
        "ws://192.168.1.50:/voice",
        "ws://192.168.1.50:0/voice",
        "ws://192.168.1.50:70000/voice",
        "ws://user@192.168.1.50:8080/voice",
        "ws://.local:8080/voice",
    };
    for (const char* url : invalid_urls) {
        VoiceGatewayConfigNvs cfg = MakeDefaultVoiceGatewayConfig();
        cfg.mode = static_cast<uint8_t>(VoiceTransportMode::kNemoPilot);
        std::snprintf(cfg.ws_url, sizeof(cfg.ws_url), "%s", url);
        std::snprintf(cfg.token, sizeof(cfg.token), "%s", valid_token);
        FinalizeVoiceGatewayConfig(cfg);
        assert(!ValidateVoiceGatewayConfig(cfg));
    }

    // Reject short token or whitespace/CRLF inside token.
    const char* invalid_tokens[] = {
        "",
        "short-token",
        "token with spaces 1234567890",
        "token\r\ninjected-header-1234567890",
    };
    for (const char* tok : invalid_tokens) {
        VoiceGatewayConfigNvs cfg = MakeDefaultVoiceGatewayConfig();
        cfg.mode = static_cast<uint8_t>(VoiceTransportMode::kNemoPilot);
        std::snprintf(cfg.ws_url, sizeof(cfg.ws_url), "ws://192.168.1.50:8080/voice");
        std::snprintf(cfg.token, sizeof(cfg.token), "%s", tok);
        FinalizeVoiceGatewayConfig(cfg);
        assert(!ValidateVoiceGatewayConfig(cfg));
    }

    // Reject invalid protocol versions, timeouts, and cooldowns.
    {
        VoiceGatewayConfigNvs cfg = MakeDefaultVoiceGatewayConfig();
        cfg.protocol_version = 4U;
        FinalizeVoiceGatewayConfig(cfg);
        assert(!ValidateVoiceGatewayConfig(cfg));

        cfg = MakeDefaultVoiceGatewayConfig();
        cfg.hello_timeout_ms = 500U;
        FinalizeVoiceGatewayConfig(cfg);
        assert(!ValidateVoiceGatewayConfig(cfg));

        cfg = MakeDefaultVoiceGatewayConfig();
        cfg.cooldown_sec = 2U;
        FinalizeVoiceGatewayConfig(cfg);
        assert(!ValidateVoiceGatewayConfig(cfg));
    }

    // CRC corruption check on token payload.
    {
        VoiceGatewayConfigNvs cfg = MakeDefaultVoiceGatewayConfig();
        cfg.mode = static_cast<uint8_t>(VoiceTransportMode::kNemoPilot);
        std::snprintf(cfg.ws_url, sizeof(cfg.ws_url), "ws://192.168.1.50:8080/voice");
        std::snprintf(cfg.token, sizeof(cfg.token), "%s", valid_token);
        FinalizeVoiceGatewayConfig(cfg);
        assert(ValidateVoiceGatewayConfig(cfg));
        cfg.token[0] ^= 0x01;
        assert(!ValidateVoiceGatewayConfig(cfg));
    }

    // Fallback policy state machine.
    VoiceFallbackPolicy policy;
    const int64_t t0 = 10000000LL;
    assert(policy.ShouldAttemptPrimary(t0));
    assert(policy.active() == VoiceFallbackPolicy::ActiveTransport::kNone);

    policy.OnPrimaryFailure(t0, 30U);
    assert(policy.primary_fail_streak() == 1U);
    assert(!policy.ShouldAttemptPrimary(t0 + 29000000LL));
    assert(policy.ShouldAttemptPrimary(t0 + 30000000LL));

    policy.OnFallbackSuccess();
    assert(policy.fallback_count() == 1U);
    assert(policy.active() == VoiceFallbackPolicy::ActiveTransport::kFallback);
    policy.OnChannelClosed();
    assert(policy.active() == VoiceFallbackPolicy::ActiveTransport::kNone);

    // Second failure doubles cooldown (30 -> 60s), capped at 120s.
    const int64_t t1 = t0 + 31000000LL;
    policy.OnPrimaryFailure(t1, 30U);
    assert(policy.primary_fail_streak() == 2U);
    assert(!policy.ShouldAttemptPrimary(t1 + 59000000LL));
    assert(policy.ShouldAttemptPrimary(t1 + 60000000LL));

    const int64_t t2 = t1 + 61000000LL;
    policy.OnPrimaryFailure(t2, 100U);
    assert(policy.cooldown_until_us() == t2 + 120LL * 1000000LL);

    // Primary recovery resets streak and cooldown.
    policy.OnPrimarySuccess();
    assert(policy.primary_fail_streak() == 0U);
    assert(!policy.IsInCooldown(t2));
    assert(policy.active() == VoiceFallbackPolicy::ActiveTransport::kPrimary);

    policy.OnPrimaryFailure(t2, 30U);
    policy.Reset();
    assert(policy.primary_fail_streak() == 0U);
    assert(policy.ShouldAttemptPrimary(t2));
    assert(policy.active() == VoiceFallbackPolicy::ActiveTransport::kNone);

    std::printf("test_voice_gateway: PASS\n");
    return 0;
}
