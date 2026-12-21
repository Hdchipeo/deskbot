#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace deskbot_fw {

// Keep masked frames below the 4096-byte TLS output record buffer. The SDK's
// Send(data, size, false, fin) API supplies text/continuation opcodes.
template <class Sender>
bool SendCloudTextFrames(const char* data, size_t length, Sender&& send) {
    constexpr size_t kFrameBytes = 1024;
    if ((data == nullptr && length != 0) || length > 256 * 1024) return false;
    if (length == 0) return send(data, 0, true);
    for (size_t offset = 0; offset < length;) {
        const size_t count = std::min(kFrameBytes, length - offset);
        if (!send(data + offset, count, offset + count == length)) return false;
        offset += count;
    }
    return true;
}

// Caller protects Store/Take/Reset with the board's short critical section.
// Receive callbacks only copy control bytes; the worker performs the send.
class DeferredCloudPong {
public:
    bool Store(const char* data, size_t length) {
        if (length > bytes_.size() || (data == nullptr && length != 0)) return false;
        if (length != 0) std::memcpy(bytes_.data(), data, length);
        length_ = length;
        ready_ = true;
        return true;
    }
    bool Take(std::array<uint8_t, 125>& bytes, size_t& length) {
        if (!ready_) return false;
        length = length_;
        if (length != 0) std::memcpy(bytes.data(), bytes_.data(), length);
        ready_ = false;
        return true;
    }
    void Reset() { ready_ = false; length_ = 0; }

private:
    std::array<uint8_t, 125> bytes_{};
    size_t length_ = 0;
    bool ready_ = false;
};

}  // namespace deskbot_fw
