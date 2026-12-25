#pragma once
#include "deskbot_cloud_bridge.h"
#include "deskbot_ota_ui.h"
#include <functional>

namespace deskbot_fw {
// Single worker, lifetime owned by the board. Prepare/finish execute on the application task.
// should_defer_poll may return true while graphics V2 scenes are active; bounded to 180s max deferral.
void StartNemoOta(DeskbotCloudBridge& cloud, std::function<bool()> prepare,
                  std::function<void()> finish,
                  std::function<void(OtaUiPhase,uint8_t)> progress,
                  std::function<bool()> should_defer_poll = nullptr);
uint32_t GetNemoOtaDeferCount();
}
