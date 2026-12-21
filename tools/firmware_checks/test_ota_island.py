"""Exercise the firmware's OTA Dynamic Island state updates with LVGL fakes."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
board = root / "firmware/xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot"
source = (board / "deskbot_phone_ui.cc").read_text()
set_progress = source[source.index("void DeskbotPhoneUi::SetOtaProgress("):
                      source.index("void DeskbotPhoneUi::SetVoiceMicActive(")]
tick = source[source.index("void DeskbotPhoneUi::Tick("):
              source.index("    if (notify_visible_", source.index("void DeskbotPhoneUi::Tick("))] + "}\n"

harness = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <string>
#include "deskbot_ota_ui.h"

using namespace deskbot_fw;

struct lv_obj_t {
    bool hidden = true;
    uint32_t color = 0;
    int value = 0;
    int index = 0;
    int children = 0;
    lv_obj_t* parent = nullptr;
    std::string text;
};

constexpr int LV_OBJ_FLAG_HIDDEN = 1, LV_PART_INDICATOR = 2, LV_ANIM_OFF = 0;
uint32_t clock_ms = 100;
int foreground_calls = 0;
uint32_t lv_tick_get() { return clock_ms; }
uint32_t lv_color_hex(uint32_t color) { return color; }
void lv_obj_set_flag(lv_obj_t* o, int, bool flag) { o->hidden = flag; }
void lv_obj_add_flag(lv_obj_t* o, int) { o->hidden = true; }
void lv_label_set_text(lv_obj_t* o, const char* text) { o->text = text; }
void lv_obj_set_style_bg_color(lv_obj_t* o, uint32_t color, int) { o->color = color; }
void lv_bar_set_value(lv_obj_t* o, int value, int) { o->value = value; }
int lv_obj_get_index(lv_obj_t* o) { return o->index; }
lv_obj_t* lv_obj_get_parent(lv_obj_t* o) { return o->parent; }
int lv_obj_get_child_count(lv_obj_t* o) { return o->children; }
void lv_obj_move_foreground(lv_obj_t* o) {
    ++foreground_calls;
    o->index = o->parent->children - 1;
}

struct DeskbotPhoneUi {
    lv_obj_t* ota_card_ = nullptr;
    lv_obj_t* ota_label_ = nullptr;
    lv_obj_t* ota_bar_ = nullptr;
    uint32_t ota_status_ = 0;
    uint32_t ota_hide_at_ = 0;
    bool ota_visible_ = false;
    int sync_calls = 0;
    void SyncIslandVisibility() { ++sync_calls; }
    void SetOtaProgress(OtaUiPhase phase, uint8_t progress);
    void Tick(uint32_t now_ms);
};
''' + set_progress + tick + r'''
int main() {
    lv_obj_t parent;
    parent.children = 3;
    lv_obj_t card, label, bar;
    card.parent = &parent;
    DeskbotPhoneUi ui{&card, &label, &bar};
    ui.SetOtaProgress(OtaUiPhase::kIdle, 0);
    assert(card.hidden && ui.sync_calls == 0);
    ui.SetOtaProgress(OtaUiPhase::kPreparing, 0);
    assert(!card.hidden && ui.sync_calls == 1 && label.text == "Chuẩn bị cập nhật");
    for (int value : {0, 18, 43, 71, 90}) {
        ui.SetOtaProgress(OtaUiPhase::kDownloading, value);
        assert(bar.value == value && bar.color == 0x26D9FF);
        assert(label.text == "Đang tải FW " + std::to_string(value) + "%");
        assert(!card.hidden);
    }
    const int before = foreground_calls;
    ui.SetOtaProgress(OtaUiPhase::kDownloading, 90);
    assert(foreground_calls == before);
    card.index = 0;
    ui.Tick(200);
    assert(card.index == 2);
    ui.SetOtaProgress(OtaUiPhase::kVerifying, 95);
    assert(bar.value == 95 && label.text == "Xác minh FW 95%");
    ui.SetOtaProgress(OtaUiPhase::kRebooting, 99);
    assert(bar.value == 99 && label.text == "Khởi động lại 99%");
    ui.SetOtaProgress(OtaUiPhase::kSuccess, 100);
    assert(bar.value == 100 && bar.color == 0x30D158 && label.text == "Cập nhật thành công");
    ui.Tick(5099);
    assert(!card.hidden);
    ui.Tick(5100);
    assert(card.hidden && ui.sync_calls == 2);
    ui.SetOtaProgress(OtaUiPhase::kSuccess, 100);
    assert(card.hidden);
    clock_ms = 6000;
    ui.SetOtaProgress(OtaUiPhase::kPreparing, 0);
    ui.SetOtaProgress(OtaUiPhase::kFailed, 0);
    assert(!card.hidden && bar.color == 0xFF453A && label.text == "Cập nhật thất bại");
    ui.Tick(11000);
    assert(card.hidden);
}
'''

with tempfile.TemporaryDirectory() as directory:
    path = Path(directory)
    (path / "check.cpp").write_text(harness)
    subprocess.run(["c++", "-std=c++17", "-I", str(board), str(path / "check.cpp"),
                    "-o", str(path / "check")], check=True)
    subprocess.run([str(path / "check")], check=True)
print("PASS OTA Island: phases, download percentage, priority, duplicate updates, terminal colors and five-second dismissal")
