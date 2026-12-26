"""Host unit checks for offline boot state transitions and WS host extraction."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
dsm_src = (root / "firmware/xiaozhi-esp32/main/device_state_machine.cc").read_text()
start = dsm_src.index("bool DeviceStateMachine::IsValidTransition(")
end = dsm_src.index("bool DeviceStateMachine::CanTransitionTo(", start)
is_valid_fn = dsm_src[start:end]

vg_hdr = root / "firmware/xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot/deskbot_voice_gateway_config.h"

harness = f'''
#include <cassert>
#include <cstring>
#include <iostream>
#include "{vg_hdr}"

enum DeviceState {{
    kDeviceStateUnknown,
    kDeviceStateStarting,
    kDeviceStateWifiConfiguring,
    kDeviceStateIdle,
    kDeviceStateConnecting,
    kDeviceStateListening,
    kDeviceStateSpeaking,
    kDeviceStateNotifying,
    kDeviceStateUpgrading,
    kDeviceStateActivating,
    kDeviceStateAudioTesting,
    kDeviceStateFatalError,
}};

struct DeviceStateMachine {{
    bool IsValidTransition(DeviceState from, DeviceState to) const;
}};

{is_valid_fn}

int main() {{
    DeviceStateMachine sm;
    // Offline boot timeout must cleanly reach eyes UI (idle).
    assert(sm.IsValidTransition(kDeviceStateStarting, kDeviceStateIdle));
    assert(sm.IsValidTransition(kDeviceStateStarting, kDeviceStateActivating));
    assert(sm.IsValidTransition(kDeviceStateStarting, kDeviceStateWifiConfiguring));
    // Captive portal / offline retry flows must allow exiting to idle and back.
    assert(sm.IsValidTransition(kDeviceStateActivating, kDeviceStateIdle));
    assert(sm.IsValidTransition(kDeviceStateWifiConfiguring, kDeviceStateIdle));
    assert(sm.IsValidTransition(kDeviceStateIdle, kDeviceStateWifiConfiguring));
    assert(sm.IsValidTransition(kDeviceStateIdle, kDeviceStateActivating));
    assert(!sm.IsValidTransition(kDeviceStateFatalError, kDeviceStateIdle));

    // ExtractHostFromWsUrl checks for DNS pre-resolution.
    char host[128]{{}};
    uint8_t ip[4]{{}};
    assert(deskbot_fw::ExtractHostFromWsUrl("wss://nemo-gw.example.com/voice", host, sizeof(host)));
    assert(std::strcmp(host, "nemo-gw.example.com") == 0);
    assert(!deskbot_fw::ParseIpv4(host, std::strlen(host), ip));

    assert(deskbot_fw::ExtractHostFromWsUrl("ws://192.168.1.50:8080/voice", host, sizeof(host)));
    assert(std::strcmp(host, "192.168.1.50") == 0);
    assert(deskbot_fw::ParseIpv4(host, std::strlen(host), ip));

    assert(deskbot_fw::ExtractHostFromWsUrl("wss://gateway.local:8443?x=1", host, sizeof(host)));
    assert(std::strcmp(host, "gateway.local") == 0);

    assert(!deskbot_fw::ExtractHostFromWsUrl("https://bad-scheme.example.com", host, sizeof(host)));
    assert(!deskbot_fw::ExtractHostFromWsUrl("wss:///no-host", host, sizeof(host)));

    std::cout << "PASS boot offline state transitions and WS host extraction\\n";
    return 0;
}}
'''

with tempfile.TemporaryDirectory() as tmp:
    p = Path(tmp)
    (p / "test.cc").write_text(harness)
    subprocess.run(["c++", "-std=c++17", "-Wall", "-Wextra", str(p / "test.cc"), "-o", str(p / "test")], check=True)
    subprocess.run([str(p / "test")], check=True)
