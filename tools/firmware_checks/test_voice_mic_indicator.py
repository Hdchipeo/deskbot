"""Exercise the actual phone UI indicator methods with a minimal LVGL fake."""
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
board = root / "firmware/xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot"
source = (board / "deskbot_phone_ui.cc").read_text()
constants = "\n".join(re.findall(r"^constexpr int32_t (?:kPillCompactW|kPillCompactH|kPillTopY|kMicDotSize|kMicDotGap) = .*;$", source, re.M))
methods = source[source.index("void DeskbotPhoneUi::SetVoiceMicActive("):source.index("void DeskbotPhoneUi::Tick(")]
harness = r'''
#include <cassert>
#include <cstdint>
struct lv_obj_t {
    int width = 0, height = 0, x = 0, y = 0, index = 0, children = 0;
    bool hidden = true;
    lv_obj_t* parent = nullptr;
};
constexpr int LV_OBJ_FLAG_HIDDEN = 1, LV_ALIGN_TOP_MID = 0, LV_PART_MAIN = 0;
int align_calls = 0, foreground_calls = 0;
void lv_obj_set_flag(lv_obj_t* o, int, bool flag) { o->hidden = flag; }
bool lv_obj_has_flag(lv_obj_t* o, int) { return o->hidden; }
int lv_obj_get_style_width(lv_obj_t* o, int) { return o->width; }
int lv_obj_get_style_height(lv_obj_t* o, int) { return o->height; }
void lv_obj_align(lv_obj_t* o, int, int x, int y) { ++align_calls; o->x=x; o->y=y; }
int lv_obj_get_index(lv_obj_t* o) { return o->index; }
lv_obj_t* lv_obj_get_parent(lv_obj_t* o) { return o->parent; }
int lv_obj_get_child_count(lv_obj_t* o) { return o->children; }
void lv_obj_move_foreground(lv_obj_t* o) { ++foreground_calls; o->index=o->parent->children-1; }
struct DeskbotPhoneUi {
    lv_obj_t* voice_mic_dot_ = nullptr;
    lv_obj_t* notify_card_ = nullptr;
    lv_obj_t* music_island_ = nullptr;
    bool voice_mic_active_ = false;
    int32_t mic_dot_x_ = 0, mic_dot_y_ = 0;
    void SetVoiceMicActive(bool active);
    void RefreshMicIndicator();
};
''' + constants + "\n" + methods + r'''
int main() {
    lv_obj_t parent; parent.children=3;
    lv_obj_t dot; dot.parent=&parent;
    lv_obj_t notice; notice.width=246; notice.height=60;
    lv_obj_t music; music.width=172; music.height=42;
    DeskbotPhoneUi ui{&dot,&notice,&music};
    ui.SetVoiceMicActive(false);
    assert(dot.hidden);
    ui.SetVoiceMicActive(true);
    assert(!dot.hidden && dot.x==60 && dot.y==55 && foreground_calls==1);
    ui.RefreshMicIndicator();
    assert(align_calls==1 && foreground_calls==1);
    music.hidden=false;
    ui.RefreshMicIndicator();
    assert(dot.x==100 && dot.y==59);
    notice.hidden=false;
    ui.RefreshMicIndicator();
    assert(dot.x==137 && dot.y==68);
    notice.width=272; notice.height=68;
    ui.RefreshMicIndicator();
    assert(dot.x==150 && dot.y==72);
    dot.index=0;
    ui.RefreshMicIndicator();
    assert(foreground_calls==2);
    notice.hidden=true; music.hidden=true;
    ui.RefreshMicIndicator();
    assert(dot.x==60 && dot.y==55);
    ui.SetVoiceMicActive(false);
    assert(dot.hidden);
    auto before=align_calls;
    ui.RefreshMicIndicator();
    assert(align_calls==before);
}
'''
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp)
    (path / "check.cpp").write_text(harness)
    subprocess.run(["c++", "-std=c++17", str(path / "check.cpp"), "-o", str(path / "check")], check=True)
    subprocess.run([str(path / "check")], check=True)
print("PASS voice mic indicator: on/off, compact fallback, music/notification priority, animation geometry, foreground and stable updates")
