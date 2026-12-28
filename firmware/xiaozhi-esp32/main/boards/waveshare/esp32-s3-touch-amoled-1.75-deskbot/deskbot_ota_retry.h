#pragma once

#include <cstddef>
#include <cstdint>

namespace deskbot_fw {

enum class OtaReadAction : uint8_t {
    kRetryRead = 0,
    kAbortStream = 1,
};

// Pure, host-testable retry policy for transient ESP_ERR_HTTP_EAGAIN (errno=11)
// read timeouts during HTTPS firmware downloads. Bounded to prevent hangs.
struct OtaReadRetryPolicy {
    static constexpr uint8_t kMaxConsecutiveEagain = 4U;
    static constexpr uint32_t kEagainDelayMs = 50U;
    static constexpr uint8_t kMaxStreamAttempts = 2U;
    static constexpr uint32_t kStreamRetryDelayMs = 1500U;

    uint8_t consecutive_eagain = 0U;

    void ResetStream() { consecutive_eagain = 0U; }

    void OnReadBytes(size_t bytes) {
        if (bytes > 0U) {
            consecutive_eagain = 0U;
        }
    }

    OtaReadAction OnReadError(bool is_eagain) {
        if (is_eagain && consecutive_eagain < kMaxConsecutiveEagain) {
            ++consecutive_eagain;
            return OtaReadAction::kRetryRead;
        }
        return OtaReadAction::kAbortStream;
    }

    static bool CanRestartStream(uint8_t attempt) {
        return (attempt + 1U) < kMaxStreamAttempts;
    }
};

}  // namespace deskbot_fw
