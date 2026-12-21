#pragma once
#include "deskbot_cloud_bridge.h"
#include "deskbot_ota_ui.h"
#include <functional>

namespace deskbot_fw {
// Single worker, lifetime owned by the board. Prepare/finish execute on the application task.
void StartNemoOta(DeskbotCloudBridge& cloud, std::function<bool()> prepare,
                  std::function<void()> finish,
                  std::function<void(OtaUiPhase,uint8_t)> progress);
}
