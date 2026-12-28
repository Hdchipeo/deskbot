#pragma once

#include "deskbot_voice_gateway_config.h"
#include "protocol.h"

#include <memory>

namespace deskbot_fw {

struct VoiceGatewayRuntimeStats {
    uint32_t fallback_count = 0U;
    uint32_t primary_fail_streak = 0U;
    bool in_cooldown = false;
    const char* active_transport = "idle";
};

// Loads config from dedicated NVS namespace "nemo_voice" (key "cfg_v1").
// Never touches XiaoZhi "mqtt" or "websocket" NVS namespaces.
VoiceGatewayConfigNvs LoadVoiceGatewayConfig();
bool SaveVoiceGatewayConfig(VoiceGatewayConfigNvs cfg, const char** out_err = nullptr);
bool ResetVoiceGatewayConfig();

// Logical device ID (e.g. "DB-001") sent as X-Nemo-Device-Id to Nemo Voice Gateway.
void SetDeskbotLogicalDeviceId(const char* device_id);
std::string GetDeskbotLogicalDeviceId();

// Snapshot of active runtime failover metrics for sanitized RPC reporting.
VoiceGatewayRuntimeStats GetVoiceGatewayRuntimeStats();
bool IsNemoPilotTransportActive();
bool IsNemoPilotConfigured();
bool IsWakeGreetingEnabled();

// Constructs either standard XiaoZhi protocol or FallbackVoiceProtocol wrapping
// Nemo Voice Gateway (primary) + standard XiaoZhi (fallback).
std::unique_ptr<Protocol> CreateDeskbotVoiceProtocol(bool ota_has_mqtt, bool ota_has_websocket);

}  // namespace deskbot_fw
