#pragma once

#include <cstddef>
#include <cstdint>

namespace deskbot {
inline uint32_t VoiceCrc32Update(uint32_t crc, const uint8_t* data, size_t bytes) {
    for (size_t i = 0; i < bytes; ++i) {
        crc ^= data[i];
        for (unsigned b = 0; b < 8; ++b)
            crc = (crc >> 1) ^ ((0U - (crc & 1U)) & 0xEDB88320U);
    }
    return crc;
}
struct VoiceCue {
    uint32_t at_ms;
    uint32_t duration_ms;
    const char* asset;
    const char* event;
    const char* sha256;
    uint32_t crc32;
    uint32_t bytes;
    uint8_t volume_pct;
};

struct VoicePlan {
    const VoiceCue* cues;
    uint8_t count;
};

struct VoiceCommand {
    enum class Kind : uint8_t { kStart, kCancel, kSkip };
    Kind kind = Kind::kCancel;
    const VoiceCue* cue = nullptr;  // Immutable registry storage, never a transient pointer.
    uint32_t generation = 0;
    uint32_t scene_ms = 0;
    bool is_idle = false;
    const char* reason = "stop";
};
}  // namespace deskbot
