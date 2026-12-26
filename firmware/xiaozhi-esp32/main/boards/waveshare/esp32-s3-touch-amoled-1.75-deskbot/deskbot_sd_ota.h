#pragma once

namespace deskbot_fw {
// Only at boot, before starting tasks which share the mounted card.
void CheckSdUpdate();
void ConfirmSdUpdate();
}  // namespace deskbot_fw
