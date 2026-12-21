#include "deskbot_nemo_ui.h"
#include "deskbot_round_keyboard.h"

#include <algorithm>
#include <cstring>

namespace deskbot {

namespace {

// Static keymaps (must remain valid for lifetime of lv_buttonmatrix).
// Row 1 (10 keys, chord width ~392 px at y=138..184)
const char* const kMapLowerR1[] = {"q", "w", "e", "r", "t", "y", "u", "i", "o", "p", ""};
const char* const kMapUpperR1[] = {"Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", ""};
const char* const kMapDigitsR1[] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", ""};
const char* const kMapSymR1[] = {"[", "]", "{", "}", "#", "%", "^", "*", "+", "=", ""};

// Row 2 (9 keys, chord width ~418 px at y=188..234)
const char* const kMapLowerR2[] = {"a", "s", "d", "f", "g", "h", "j", "k", "l", ""};
const char* const kMapUpperR2[] = {"A", "S", "D", "F", "G", "H", "J", "K", "L", ""};
const char* const kMapDigitsR2[] = {"-", "/", ":", ";", "(", ")", "$", "&", "@", ""};
const char* const kMapSymR2[] = {"_", "\\", "|", "~", "<", ">", "`", "\"", "'", ""};

// Row 3 (9 keys: Shift/SubPage + 7 chars + Backspace, chord width ~404 px at y=238..284)
const char* const kMapLowerR3[] = {LV_SYMBOL_UP, "z", "x", "c", "v", "b", "n", "m", LV_SYMBOL_BACKSPACE, ""};
const char* const kMapUpperR3[] = {LV_SYMBOL_UP, "Z", "X", "C", "V", "B", "N", "M", LV_SYMBOL_BACKSPACE, ""};
const char* const kMapDigitsR3[] = {"#+=", ".", ",", "?", "!", "'", "\"", "_", LV_SYMBOL_BACKSPACE, ""};
const char* const kMapSymR3[] = {"123", ".", ",", "?", "!", ":", ";", "-", LV_SYMBOL_BACKSPACE, ""};

// Row 4 (4 keys: Mode + Space + '.' + '@', chord width ~356 px at y=288..334)
const char* const kMapAlphaR4[] = {"123", " ", ".", "@", ""};
const char* const kMapNumR4[] = {"abc", " ", ".", "@", ""};

constexpr lv_buttonmatrix_ctrl_t kCtrlChar =
    static_cast<lv_buttonmatrix_ctrl_t>(LV_BUTTONMATRIX_CTRL_NO_REPEAT | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | 1U);
constexpr lv_buttonmatrix_ctrl_t kCtrlMod =
    static_cast<lv_buttonmatrix_ctrl_t>(LV_BUTTONMATRIX_CTRL_NO_REPEAT | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | 2U);
constexpr lv_buttonmatrix_ctrl_t kCtrlBackspace =
    static_cast<lv_buttonmatrix_ctrl_t>(2U); // Repeat allowed on hold

const lv_buttonmatrix_ctrl_t kCtrlR1[10] = {
    kCtrlChar, kCtrlChar, kCtrlChar, kCtrlChar, kCtrlChar,
    kCtrlChar, kCtrlChar, kCtrlChar, kCtrlChar, kCtrlChar,
};
const lv_buttonmatrix_ctrl_t kCtrlR2[9] = {
    kCtrlChar, kCtrlChar, kCtrlChar, kCtrlChar, kCtrlChar,
    kCtrlChar, kCtrlChar, kCtrlChar, kCtrlChar,
};
const lv_buttonmatrix_ctrl_t kCtrlR3[9] = {
    kCtrlMod,
    kCtrlChar, kCtrlChar, kCtrlChar, kCtrlChar, kCtrlChar, kCtrlChar, kCtrlChar,
    kCtrlBackspace,
};
const lv_buttonmatrix_ctrl_t kCtrlR4[4] = {
    static_cast<lv_buttonmatrix_ctrl_t>(LV_BUTTONMATRIX_CTRL_NO_REPEAT | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | 2U),
    static_cast<lv_buttonmatrix_ctrl_t>(LV_BUTTONMATRIX_CTRL_NO_REPEAT | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | 4U),
    kCtrlChar,
    kCtrlChar,
};

constexpr int32_t kRowWidths[4] = {392, 418, 404, 356};
constexpr int32_t kRowTopY[4] = {138, 188, 238, 288};
constexpr int32_t kRowHeight = 46;

} // namespace

void DeskbotRoundKeyboard::Create(lv_obj_t* parent,
                                  lv_obj_t* target_textarea,
                                  const DeskbotUiFonts& fonts,
                                  const char* confirm_text,
                                  const char* cancel_text) {
    Destroy();
    textarea_ = target_textarea;
    fonts_ = fonts;
    page_ = KeyboardPage::kLower;

    const lv_font_t* text_sm = fonts_.text_sm ? fonts_.text_sm : lv_font_get_default();
    const lv_font_t* text_md = fonts_.text_md ? fonts_.text_md : text_sm;

    container_ = lv_obj_create(parent);
    lv_obj_remove_style_all(container_);
    lv_obj_clear_flag(container_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(container_, 466, 336);
    lv_obj_set_pos(container_, 0, 130);

    for (uint8_t r = 0; r < 4; ++r) {
        lv_obj_t* bm = lv_buttonmatrix_create(container_);
        row_btnm_[r] = bm;
        lv_obj_remove_style_all(bm);
        lv_obj_set_size(bm, kRowWidths[r], kRowHeight);
        lv_obj_set_pos(bm, (466 - kRowWidths[r]) / 2, kRowTopY[r] - 130);
        lv_obj_set_style_bg_opa(bm, LV_OPA_TRANSP, 0);
        lv_obj_set_style_pad_all(bm, 1, 0);
        lv_obj_set_style_pad_column(bm, 4, 0);

        lv_obj_set_style_bg_color(bm, lv_color_hex(nemo_ui::card), LV_PART_ITEMS);
        lv_obj_set_style_bg_opa(bm, LV_OPA_COVER, LV_PART_ITEMS);
        lv_obj_set_style_radius(bm, 10, LV_PART_ITEMS);
        lv_obj_set_style_border_width(bm, 1, LV_PART_ITEMS);
        lv_obj_set_style_border_color(bm, lv_color_hex(nemo_ui::edge), LV_PART_ITEMS);
        lv_obj_set_style_text_color(bm, lv_color_hex(nemo_ui::text), LV_PART_ITEMS);
        lv_obj_set_style_text_font(bm, text_sm, LV_PART_ITEMS);

        lv_obj_set_style_bg_color(bm, lv_color_hex(nemo_ui::accent), static_cast<lv_style_selector_t>(LV_PART_ITEMS) | LV_STATE_PRESSED);
        lv_obj_set_style_text_color(bm, lv_color_hex(nemo_ui::ink), static_cast<lv_style_selector_t>(LV_PART_ITEMS) | LV_STATE_PRESSED);

        lv_obj_add_event_cb(bm, RowEventCb, LV_EVENT_PRESSED, this);
        lv_obj_add_event_cb(bm, RowEventCb, LV_EVENT_RELEASED, this);
        lv_obj_add_event_cb(bm, RowEventCb, LV_EVENT_PRESS_LOST, this);
        lv_obj_add_event_cb(bm, RowEventCb, LV_EVENT_VALUE_CHANGED, this);
    }

    ApplyPageMaps();

    // Bottom action row (y = 344..394 in screen coordinates -> y = 214 in container_)
    cancel_btn_ = lv_button_create(container_);
    nemo_ui::Button(cancel_btn_);
    lv_obj_set_size(cancel_btn_, 106, 46);
    lv_obj_set_pos(cancel_btn_, 98, 214);
    lv_obj_set_style_radius(cancel_btn_, 23, 0);
    lv_obj_set_style_bg_color(cancel_btn_, lv_color_hex(nemo_ui::control), 0);
    lv_obj_set_style_bg_color(cancel_btn_, lv_color_hex(nemo_ui::pressed), LV_STATE_PRESSED);
    lv_obj_set_style_border_width(cancel_btn_, 1, 0);
    lv_obj_set_style_border_color(cancel_btn_, lv_color_hex(nemo_ui::edge), 0);
    lv_obj_add_event_cb(cancel_btn_, ActionBtnEventCb, LV_EVENT_CLICKED, this);

    cancel_lbl_ = lv_label_create(cancel_btn_);
    lv_label_set_text(cancel_lbl_, cancel_text ? cancel_text : "Hủy");
    lv_obj_set_style_text_font(cancel_lbl_, text_sm, 0);
    lv_obj_set_style_text_color(cancel_lbl_, lv_color_hex(nemo_ui::secondary), 0);
    lv_obj_center(cancel_lbl_);

    confirm_btn_ = lv_button_create(container_);
    nemo_ui::Button(confirm_btn_);
    lv_obj_set_size(confirm_btn_, 148, 46);
    lv_obj_set_pos(confirm_btn_, 218, 214);
    lv_obj_set_style_radius(confirm_btn_, 23, 0);
    lv_obj_set_style_bg_color(confirm_btn_, lv_color_hex(nemo_ui::accent), 0);
    lv_obj_set_style_bg_color(confirm_btn_, lv_color_hex(nemo_ui::highlight), LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(confirm_btn_, lv_color_hex(nemo_ui::control), LV_STATE_DISABLED);
    lv_obj_add_event_cb(confirm_btn_, ActionBtnEventCb, LV_EVENT_CLICKED, this);

    confirm_lbl_ = lv_label_create(confirm_btn_);
    lv_label_set_text(confirm_lbl_, confirm_text ? confirm_text : "Kết nối");
    lv_obj_set_style_text_font(confirm_lbl_, text_sm, 0);
    lv_obj_set_style_text_color(confirm_lbl_, lv_color_hex(nemo_ui::ink), 0);
    lv_obj_center(confirm_lbl_);

    // Key-press magnifier bubble (created on parent so it can float above row 0 if needed)
    magnifier_ = lv_obj_create(parent);
    lv_obj_remove_style_all(magnifier_);
    lv_obj_clear_flag(magnifier_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(magnifier_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(magnifier_, 54, 50);
    lv_obj_set_style_radius(magnifier_, 12, 0);
    lv_obj_set_style_bg_color(magnifier_, lv_color_hex(nemo_ui::accent), 0);
    lv_obj_set_style_bg_opa(magnifier_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(magnifier_, 2, 0);
    lv_obj_set_style_border_color(magnifier_, lv_color_hex(nemo_ui::secondary), 0);
    lv_obj_add_flag(magnifier_, LV_OBJ_FLAG_HIDDEN);

    magnifier_lbl_ = lv_label_create(magnifier_);
    lv_label_set_text(magnifier_lbl_, "");
    lv_obj_set_style_text_font(magnifier_lbl_, text_md, 0);
    lv_obj_set_style_text_color(magnifier_lbl_, lv_color_hex(nemo_ui::ink), 0);
    lv_obj_center(magnifier_lbl_);

    SetConfirmEnabled(confirm_enabled_);
}

void DeskbotRoundKeyboard::Destroy() {
    if (magnifier_ != nullptr) {
        lv_obj_delete(magnifier_);
        magnifier_ = nullptr;
        magnifier_lbl_ = nullptr;
    }
    if (container_ != nullptr) {
        lv_obj_delete(container_);
        container_ = nullptr;
    }
    for (auto& bm : row_btnm_) {
        bm = nullptr;
    }
    cancel_btn_ = nullptr;
    cancel_lbl_ = nullptr;
    confirm_btn_ = nullptr;
    confirm_lbl_ = nullptr;
    textarea_ = nullptr;
}

void DeskbotRoundKeyboard::SetTargetTextarea(lv_obj_t* ta) {
    textarea_ = ta;
}

void DeskbotRoundKeyboard::SetConfirmText(const char* text) {
    if (confirm_lbl_ != nullptr && text != nullptr) {
        lv_label_set_text(confirm_lbl_, text);
    }
}

void DeskbotRoundKeyboard::SetConfirmEnabled(bool enabled) {
    confirm_enabled_ = enabled;
    if (confirm_btn_ == nullptr || confirm_lbl_ == nullptr) {
        return;
    }
    if (enabled) {
        lv_obj_clear_state(confirm_btn_, LV_STATE_DISABLED);
        lv_obj_set_style_text_color(confirm_lbl_, lv_color_hex(nemo_ui::ink), 0);
    } else {
        lv_obj_add_state(confirm_btn_, LV_STATE_DISABLED);
        lv_obj_set_style_text_color(confirm_lbl_, lv_color_hex(nemo_ui::muted), 0);
    }
}

void DeskbotRoundKeyboard::SetPage(KeyboardPage page) {
    page_ = page;
    ApplyPageMaps();
}

void DeskbotRoundKeyboard::SetCallbacks(ConfirmCallback on_confirm,
                                        CancelCallback on_cancel,
                                        ChangedCallback on_changed) {
    on_confirm_ = std::move(on_confirm);
    on_cancel_ = std::move(on_cancel);
    on_changed_ = std::move(on_changed);
}

void DeskbotRoundKeyboard::ApplyPageMaps() {
    if (row_btnm_[0] == nullptr) {
        return;
    }
    switch (page_) {
        case KeyboardPage::kLower:
            lv_buttonmatrix_set_map(row_btnm_[0], kMapLowerR1);
            lv_buttonmatrix_set_map(row_btnm_[1], kMapLowerR2);
            lv_buttonmatrix_set_map(row_btnm_[2], kMapLowerR3);
            lv_buttonmatrix_set_map(row_btnm_[3], kMapAlphaR4);
            break;
        case KeyboardPage::kUpper:
            lv_buttonmatrix_set_map(row_btnm_[0], kMapUpperR1);
            lv_buttonmatrix_set_map(row_btnm_[1], kMapUpperR2);
            lv_buttonmatrix_set_map(row_btnm_[2], kMapUpperR3);
            lv_buttonmatrix_set_map(row_btnm_[3], kMapAlphaR4);
            break;
        case KeyboardPage::kDigits:
            lv_buttonmatrix_set_map(row_btnm_[0], kMapDigitsR1);
            lv_buttonmatrix_set_map(row_btnm_[1], kMapDigitsR2);
            lv_buttonmatrix_set_map(row_btnm_[2], kMapDigitsR3);
            lv_buttonmatrix_set_map(row_btnm_[3], kMapNumR4);
            break;
        case KeyboardPage::kSymbols:
            lv_buttonmatrix_set_map(row_btnm_[0], kMapSymR1);
            lv_buttonmatrix_set_map(row_btnm_[1], kMapSymR2);
            lv_buttonmatrix_set_map(row_btnm_[2], kMapSymR3);
            lv_buttonmatrix_set_map(row_btnm_[3], kMapNumR4);
            break;
    }
    lv_buttonmatrix_set_ctrl_map(row_btnm_[0], kCtrlR1);
    lv_buttonmatrix_set_ctrl_map(row_btnm_[1], kCtrlR2);
    lv_buttonmatrix_set_ctrl_map(row_btnm_[2], kCtrlR3);
    lv_buttonmatrix_set_ctrl_map(row_btnm_[3], kCtrlR4);
}

void DeskbotRoundKeyboard::ShowMagnifier(uint8_t row_idx, uint32_t btn_id) {
    if (magnifier_ == nullptr || magnifier_lbl_ == nullptr || row_idx >= 4U || row_btnm_[row_idx] == nullptr) {
        return;
    }
    const char* txt = lv_buttonmatrix_get_button_text(row_btnm_[row_idx], btn_id);
    if (txt == nullptr || txt[0] == '\0' || std::strcmp(txt, " ") == 0) {
        HideMagnifier();
        return;
    }
    if (std::strcmp(txt, LV_SYMBOL_UP) == 0 || std::strcmp(txt, LV_SYMBOL_BACKSPACE) == 0 ||
        std::strcmp(txt, "123") == 0 || std::strcmp(txt, "abc") == 0 || std::strcmp(txt, "#+=") == 0) {
        HideMagnifier();
        return;
    }
    lv_label_set_text(magnifier_lbl_, txt);

    int32_t cx = 233;
    if (lv_indev_t* indev = lv_indev_active(); indev != nullptr) {
        lv_point_t pt{};
        lv_indev_get_point(indev, &pt);
        cx = pt.x;
    }
    const int32_t my = kRowTopY[row_idx] - 54;
    const int32_t mx = std::clamp<int32_t>(cx - 27, 74, 466 - 74 - 54);
    lv_obj_set_pos(magnifier_, mx, my);
    lv_obj_clear_flag(magnifier_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(magnifier_);
}

void DeskbotRoundKeyboard::HideMagnifier() {
    if (magnifier_ != nullptr) {
        lv_obj_add_flag(magnifier_, LV_OBJ_FLAG_HIDDEN);
    }
}

void DeskbotRoundKeyboard::HandleButtonValue(uint8_t row_idx, uint32_t btn_id) {
    if (row_idx >= 4U || row_btnm_[row_idx] == nullptr || btn_id == LV_BUTTONMATRIX_BUTTON_NONE) {
        return;
    }
    const char* txt = lv_buttonmatrix_get_button_text(row_btnm_[row_idx], btn_id);
    if (txt == nullptr || txt[0] == '\0') {
        return;
    }

    if (std::strcmp(txt, LV_SYMBOL_UP) == 0) {
        SetPage(page_ == KeyboardPage::kUpper ? KeyboardPage::kLower : KeyboardPage::kUpper);
        return;
    }
    if (std::strcmp(txt, "123") == 0) {
        SetPage(KeyboardPage::kDigits);
        return;
    }
    if (std::strcmp(txt, "#+=") == 0) {
        SetPage(KeyboardPage::kSymbols);
        return;
    }
    if (std::strcmp(txt, "abc") == 0) {
        SetPage(KeyboardPage::kLower);
        return;
    }

    if (textarea_ == nullptr) {
        return;
    }
    if (std::strcmp(txt, LV_SYMBOL_BACKSPACE) == 0) {
        lv_textarea_delete_char(textarea_);
    } else {
        lv_textarea_add_text(textarea_, txt);
    }

    if (on_changed_) {
        on_changed_();
    }
}

void DeskbotRoundKeyboard::RowEventCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotRoundKeyboard*>(lv_event_get_user_data(e));
    if (self == nullptr) {
        return;
    }
    lv_obj_t* target = static_cast<lv_obj_t*>(lv_event_get_target(e));
    uint8_t row_idx = 0xFFU;
    for (uint8_t r = 0; r < 4U; ++r) {
        if (self->row_btnm_[r] == target) {
            row_idx = r;
            break;
        }
    }
    if (row_idx >= 4U) {
        return;
    }

    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) {
        const uint32_t btn_id = lv_buttonmatrix_get_selected_button(target);
        self->ShowMagnifier(row_idx, btn_id);
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        self->HideMagnifier();
    } else if (code == LV_EVENT_VALUE_CHANGED) {
        const uint32_t btn_id = lv_buttonmatrix_get_selected_button(target);
        self->HandleButtonValue(row_idx, btn_id);
    }
}

void DeskbotRoundKeyboard::ActionBtnEventCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotRoundKeyboard*>(lv_event_get_user_data(e));
    if (self == nullptr || lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    lv_obj_t* target = static_cast<lv_obj_t*>(lv_event_get_target(e));
    if (target == self->cancel_btn_) {
        if (self->on_cancel_) {
            self->on_cancel_();
        }
    } else if (target == self->confirm_btn_) {
        if (self->confirm_enabled_ && self->on_confirm_) {
            self->on_confirm_();
        }
    }
}

bool DeskbotRoundKeyboard::TriggerKeyForTest(const char* key_label) {
    if (key_label == nullptr) {
        return false;
    }
    for (uint8_t r = 0; r < 4U; ++r) {
        lv_obj_t* bm = row_btnm_[r];
        if (bm == nullptr) {
            continue;
        }
        const char* const* map = lv_buttonmatrix_get_map(bm);
        if (map == nullptr) {
            continue;
        }
        uint32_t btn_id = 0;
        for (size_t i = 0; map[i] != nullptr && map[i][0] != '\0'; ++i) {
            if (std::strcmp(map[i], "\n") == 0) {
                continue;
            }
            if (std::strcmp(map[i], key_label) == 0) {
                HandleButtonValue(r, btn_id);
                return true;
            }
            btn_id++;
        }
    }
    return false;
}

bool DeskbotRoundKeyboard::TriggerConfirmForTest() {
    if (!confirm_enabled_ || confirm_btn_ == nullptr) {
        return false;
    }
    if (on_confirm_) {
        on_confirm_();
    }
    return true;
}

bool DeskbotRoundKeyboard::TriggerCancelForTest() {
    if (cancel_btn_ == nullptr) {
        return false;
    }
    if (on_cancel_) {
        on_cancel_();
    }
    return true;
}

} // namespace deskbot
