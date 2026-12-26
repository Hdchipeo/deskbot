#pragma once

#include "deskbot_sd_storage.h"
#include "display/lvgl_display/lvgl_font.h"

#include <memory>

namespace deskbot_fw {
inline constexpr char kCommonFont[] = "font_noto_sans_common_30_4.bin";
std::shared_ptr<LvglFont> OpenCommonFont(DeskbotSdStorage* sd);
}  // namespace deskbot_fw
