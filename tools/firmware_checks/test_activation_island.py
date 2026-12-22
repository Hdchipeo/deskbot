"""Exercise the firmware's pending activation code and LVGL island state."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
board = root / 'firmware/xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot'
display = (board / 'deskbot_display.cc').read_text()
phone = (board / 'deskbot_phone_ui.cc').read_text()
encode = display[display.index('void DeskbotLcdDisplay::SetActivationCode('):display.index('void DeskbotLcdDisplay::SetStatus(')]
render = phone[phone.index('void DeskbotPhoneUi::SetActivationCode('):phone.index('void DeskbotPhoneUi::SetOtaProgress(')]

harness = r'''
#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
struct DeskbotLcdDisplay {
    std::atomic<uint32_t> pending_activation_code_{0};
    void SetActivationCode(const char* code);
};
struct lv_obj_t { bool hidden = true; std::string text; };
constexpr int LV_ALIGN_BOTTOM_MID = 0, LV_OBJ_FLAG_HIDDEN = 1;
int text_updates = 0;
void lv_label_set_text(lv_obj_t* obj, const char* text) { obj->text = text; ++text_updates; }
void lv_obj_align(lv_obj_t*, int, int, int) {}
void lv_obj_set_flag(lv_obj_t* obj, int, bool hidden) { obj->hidden = hidden; }
struct DeskbotPhoneUi {
    lv_obj_t* activation_card_ = nullptr;
    lv_obj_t* activation_code_label_ = nullptr;
    uint32_t activation_code_ = 0;
    bool activation_visible_ = false;
    bool ota_visible_ = false;
    int sync_calls = 0;
    void SyncIslandVisibility() { ++sync_calls; }
    void SetActivationCode(uint32_t encoded_code);
};
''' + encode + render + r'''
int main() {
    DeskbotLcdDisplay display;
    lv_obj_t card, label;
    DeskbotPhoneUi ui{&card, &label};
    auto update = [&](const char* code) {
        display.SetActivationCode(code);
        ui.SetActivationCode(display.pending_activation_code_.load());
    };
    update(nullptr);
    assert(card.hidden && text_updates == 0);
    update("000000");
    assert(!card.hidden && label.text == "000000" && ui.sync_calls == 1);
    update("001234");
    assert(!card.hidden && label.text == "001234");
    update("001234");
    assert(text_updates == 2 && ui.sync_calls == 1);
    ui.ota_visible_ = true;
    update("001234");
    assert(card.hidden && ui.sync_calls == 2);
    ui.ota_visible_ = false;
    update("001234");
    assert(!card.hidden && label.text == "001234" && text_updates == 2);
    update("999999");
    assert(!card.hidden && label.text == "999999");
    update("12345a");
    assert(card.hidden && label.text.empty());
    update("1234567");
    assert(card.hidden);
    update("012345");
    assert(!card.hidden && label.text == "012345");
    update(nullptr);
    assert(card.hidden && label.text.empty());
}
'''

with tempfile.TemporaryDirectory() as directory:
    path = Path(directory)
    (path / 'check.cpp').write_text(harness)
    subprocess.run(['c++', '-std=c++17', str(path / 'check.cpp'), '-o', str(path / 'check')], check=True)
    subprocess.run([str(path / 'check')], check=True)
print('PASS Activation Island: six digits, leading zeroes, refresh, invalid input, OTA priority and dismissal')
