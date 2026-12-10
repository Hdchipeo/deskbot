#pragma once

#include "deskbot_scenario_types.h"
#include <cstddef>
#include <cstdint>

namespace deskbot {

// Binary .dbs (Deskbot Scenario) wire format constants — shared with macOS Scenario Studio & microSD loader.
static constexpr uint32_t kDbsMagic          = 0x53424432U; // "2DBS" little-endian
static constexpr uint16_t kDbsVersionV1      = 1U;
static constexpr uint16_t kDbsVersionV2      = 2U;
static constexpr uint16_t kDbsVersion        = 3U;
static constexpr uint8_t  kDbsV2FlagHasMedia  = 0x01U;
static constexpr uint8_t  kDbsV3FlagHasExt    = 0x02U;
static constexpr size_t   kDbsHeaderBytes    = 16U;
static constexpr size_t   kDbsMaxPacketSize  = 2048U;

// Control UDP packet ("2CMD" little-endian, 12 bytes) for live macOS studio controls.
static constexpr uint32_t kCmdMagic         = 0x434D4432U; // "2CMD" little-endian
static constexpr size_t   kCmdPacketBytes   = 12U;

enum class StudioUdpCmd : uint8_t {
    kStopScenario     = 1,
    kSetWeather       = 2, // arg1 = WeatherCondition, arg2 = temp_c (int8), arg3 = show_now (0/1)
    kSetKawaiiFace    = 3, // arg1 = enabled (0/1)
    kPlayBuiltin      = 4  // arg1 = ScenarioId
};

// Encodes `def` into `out_buf` (up to `max_len`) using .dbs v2 format (with tags + audio_keys) + CRC32.
// Returns total byte count written, or 0 on error/overflow. Zero heap allocations.
size_t EncodeBinaryScenario(const ScenarioDef& def, uint8_t* out_buf, size_t max_len);

// Encodes `def` into legacy .dbs v1 format (for backward-compatibility tests). Zero heap allocations.
size_t EncodeBinaryScenarioV1(const ScenarioDef& def, uint8_t* out_buf, size_t max_len);

// Decodes and validates a binary .dbs v1 or v2 buffer (magic, version, bounds, enum ranges, CRC32).
// Returns true on success; `out_def` is untouched on failure. Zero heap allocations.
bool DecodeBinaryScenario(const uint8_t* data, size_t len, ScenarioDef& out_def);

} // namespace deskbot
