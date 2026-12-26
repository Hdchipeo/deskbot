#pragma once
#include <stdint.h>

namespace deskbot_fw {
enum class OtaUiPhase : uint8_t {
    kIdle, kPreparing, kDownloading, kVerifying, kRebooting, kChecking, kSuccess, kFailed
};

constexpr uint32_t PackOtaUi(OtaUiPhase phase, uint8_t progress) {
    return (static_cast<uint32_t>(phase) << 8) | (progress > 100 ? 100 : progress);
}
} // namespace deskbot_fw
