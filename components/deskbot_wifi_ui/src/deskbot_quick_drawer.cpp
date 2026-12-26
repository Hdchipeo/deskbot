#include "deskbot_nemo_ui.h"
#include "deskbot_quick_drawer.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace deskbot {

namespace {

void StyleSlider(lv_obj_t* slider, lv_color_t active_color) {
    lv_obj_set_ext_click_area(slider, 12);
    lv_obj_set_style_height(slider, 14, LV_PART_MAIN);
    lv_obj_set_style_bg_color(slider, lv_color_hex(nemo_ui::track), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(slider, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(slider, 7, LV_PART_MAIN);

    lv_obj_set_style_bg_color(slider, active_color, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(slider, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_radius(slider, 7, LV_PART_INDICATOR);

    lv_obj_set_style_bg_color(slider, lv_color_hex(nemo_ui::text), LV_PART_KNOB);
    lv_obj_set_style_bg_opa(slider, LV_OPA_COVER, LV_PART_KNOB);
    lv_obj_set_style_pad_all(slider, 6, LV_PART_KNOB);
    lv_obj_set_style_radius(slider, LV_RADIUS_CIRCLE, LV_PART_KNOB);
    lv_obj_set_style_border_width(slider, 2, LV_PART_KNOB);
    lv_obj_set_style_border_color(slider, active_color, LV_PART_KNOB);
}

} // namespace

void DeskbotQuickDrawer::Open(lv_obj_t* parent,
                                const QuickDrawerState& initial_state,
                                const DeskbotUiFonts& fonts,
                                const IQuickDrawerCallbacks& callbacks) {
    Close();
    if (parent == nullptr) {
        return;
    }

    state_ = initial_state;
    state_.brightness_pct = std::clamp<uint8_t>(state_.brightness_pct, 10U, 100U);
    state_.volume_pct = std::min<uint8_t>(state_.volume_pct, 100U);
    fonts_ = fonts;
    cbs_ = callbacks;

    const lv_font_t* text_sm = fonts_.text_sm ? fonts_.text_sm : lv_font_get_default();
    const lv_font_t* text_md = fonts_.text_md ? fonts_.text_md : text_sm;
    const lv_font_t* icon_font = fonts_.icon ? fonts_.icon : text_sm;

    root_ = lv_obj_create(parent);
    lv_obj_remove_style_all(root_);
    lv_obj_clear_flag(root_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(root_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(root_, 466, 466);
    lv_obj_set_pos(root_, 0, 0);
    lv_obj_set_style_bg_color(root_, lv_color_hex(nemo_ui::canvas), 0);
    lv_obj_set_style_bg_opa(root_, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(root_, RootTouchEventCb, LV_EVENT_PRESSED, this);
    lv_obj_add_event_cb(root_, RootTouchEventCb, LV_EVENT_PRESSING, this);
    lv_obj_add_event_cb(root_, RootTouchEventCb, LV_EVENT_RELEASED, this);
    lv_obj_add_event_cb(root_, RootTouchEventCb, LV_EVENT_PRESS_LOST, this);

    // Header (y=24..64, chord-safe width 220 px)
    lv_obj_t* title_lbl = lv_label_create(root_);
    lv_label_set_text(title_lbl, "Cài đặt nhanh");
    lv_obj_set_style_text_font(title_lbl, text_md, 0);
    lv_obj_set_style_text_color(title_lbl, lv_color_hex(nemo_ui::text), 0);
    lv_obj_align(title_lbl, LV_ALIGN_TOP_MID, 0, 20);

    bat_lbl_ = lv_label_create(root_);
    lv_obj_set_style_text_font(bat_lbl_, text_sm, 0);
    lv_obj_set_style_text_color(bat_lbl_, lv_color_hex(nemo_ui::muted), 0);
    lv_obj_align(bat_lbl_, LV_ALIGN_TOP_MID, 0, 47);

    // WiFi Card (y=76..134, width 330 px)
    wifi_btn_ = lv_button_create(root_);
    nemo_ui::Button(wifi_btn_);
    lv_obj_set_size(wifi_btn_, 330, 58);
    lv_obj_set_pos(wifi_btn_, (466 - 330) / 2, 76);
    lv_obj_set_style_radius(wifi_btn_, 16, 0);
    lv_obj_set_style_bg_color(wifi_btn_, lv_color_hex(nemo_ui::card), 0);
    lv_obj_set_style_bg_color(wifi_btn_, lv_color_hex(nemo_ui::pressed), LV_STATE_PRESSED);
    lv_obj_set_style_border_width(wifi_btn_, 1, 0);
    lv_obj_set_style_border_color(wifi_btn_, lv_color_hex(nemo_ui::edge), 0);
    lv_obj_set_style_pad_hor(wifi_btn_, 14, 0);
    lv_obj_add_event_cb(wifi_btn_, WifiBtnEventCb, LV_EVENT_CLICKED, this);

    wifi_icon_lbl_ = lv_label_create(wifi_btn_);
    lv_label_set_text(wifi_icon_lbl_, LV_SYMBOL_WIFI);
    lv_obj_set_style_text_font(wifi_icon_lbl_, icon_font, 0);
    lv_obj_set_style_text_color(wifi_icon_lbl_, lv_color_hex(nemo_ui::accent), 0);
    lv_obj_align(wifi_icon_lbl_, LV_ALIGN_LEFT_MID, 0, 0);

    wifi_ssid_lbl_ = lv_label_create(wifi_btn_);
    lv_obj_set_width(wifi_ssid_lbl_, 190);
    lv_label_set_long_mode(wifi_ssid_lbl_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(wifi_ssid_lbl_, text_sm, 0);
    lv_obj_set_style_text_color(wifi_ssid_lbl_, lv_color_hex(nemo_ui::text), 0);
    lv_obj_align(wifi_ssid_lbl_, LV_ALIGN_LEFT_MID, 28, 0);

    wifi_action_lbl_ = lv_label_create(wifi_btn_);
    lv_label_set_text(wifi_action_lbl_, "Wi-Fi  >");
    lv_obj_set_style_text_font(wifi_action_lbl_, text_sm, 0);
    lv_obj_set_style_text_color(wifi_action_lbl_, lv_color_hex(nemo_ui::highlight), 0);
    lv_obj_align(wifi_action_lbl_, LV_ALIGN_RIGHT_MID, 0, 0);

    // Brightness card (y=144..208, width 356 px)
    lv_obj_t* bright_card = lv_obj_create(root_);
    lv_obj_remove_style_all(bright_card);
    lv_obj_clear_flag(bright_card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(bright_card, 356, 62);
    lv_obj_set_pos(bright_card, (466 - 356) / 2, 144);
    lv_obj_set_style_bg_color(bright_card, lv_color_hex(nemo_ui::card), 0);
    lv_obj_set_style_bg_opa(bright_card, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(bright_card, 14, 0);
    lv_obj_set_style_pad_hor(bright_card, 14, 0);

    lv_obj_t* bright_title = lv_label_create(bright_card);
    lv_label_set_text(bright_title, "Độ sáng");
    lv_obj_set_style_text_font(bright_title, text_sm, 0);
    lv_obj_set_style_text_color(bright_title, lv_color_hex(nemo_ui::secondary), 0);
    lv_obj_set_pos(bright_title, 0, 6);

    bright_val_lbl_ = lv_label_create(bright_card);
    lv_obj_set_style_text_font(bright_val_lbl_, text_sm, 0);
    lv_obj_set_style_text_color(bright_val_lbl_, lv_color_hex(nemo_ui::highlight), 0);
    lv_obj_align(bright_val_lbl_, LV_ALIGN_TOP_RIGHT, 0, 6);

    bright_slider_ = lv_slider_create(bright_card);
    lv_slider_set_range(bright_slider_, 10, 100);
    lv_obj_set_size(bright_slider_, 320, 14);
    lv_obj_set_pos(bright_slider_, 4, 36);
    StyleSlider(bright_slider_, lv_color_hex(nemo_ui::accent));
    lv_obj_add_event_cb(bright_slider_, BrightnessEventCb, LV_EVENT_VALUE_CHANGED, this);
    lv_obj_add_event_cb(bright_slider_, BrightnessEventCb, LV_EVENT_RELEASED, this);

    // Volume card (y=214..278, width 356 px)
    lv_obj_t* vol_card = lv_obj_create(root_);
    lv_obj_remove_style_all(vol_card);
    lv_obj_clear_flag(vol_card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(vol_card, 356, 62);
    lv_obj_set_pos(vol_card, (466 - 356) / 2, 214);
    lv_obj_set_style_bg_color(vol_card, lv_color_hex(nemo_ui::card), 0);
    lv_obj_set_style_bg_opa(vol_card, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(vol_card, 14, 0);
    lv_obj_set_style_pad_hor(vol_card, 14, 0);

    lv_obj_t* vol_title = lv_label_create(vol_card);
    lv_label_set_text(vol_title, "Âm lượng");
    lv_obj_set_style_text_font(vol_title, text_sm, 0);
    lv_obj_set_style_text_color(vol_title, lv_color_hex(nemo_ui::secondary), 0);
    lv_obj_set_pos(vol_title, 0, 6);

    vol_val_lbl_ = lv_label_create(vol_card);
    lv_obj_set_style_text_font(vol_val_lbl_, text_sm, 0);
    lv_obj_set_style_text_color(vol_val_lbl_, lv_color_hex(nemo_ui::highlight), 0);
    lv_obj_align(vol_val_lbl_, LV_ALIGN_TOP_RIGHT, 0, 6);

    vol_slider_ = lv_slider_create(vol_card);
    lv_slider_set_range(vol_slider_, 0, 100);
    lv_obj_set_size(vol_slider_, 320, 14);
    lv_obj_set_pos(vol_slider_, 4, 36);
    StyleSlider(vol_slider_, lv_color_hex(nemo_ui::accent));
    lv_obj_add_event_cb(vol_slider_, VolumeEventCb, LV_EVENT_VALUE_CHANGED, this);
    lv_obj_add_event_cb(vol_slider_, VolumeEventCb, LV_EVENT_RELEASED, this);

    // Subtitle switch row (y=286..340, width 320 px)
    lv_obj_t* sub_card = lv_obj_create(root_);
    lv_obj_remove_style_all(sub_card);
    lv_obj_clear_flag(sub_card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(sub_card, cbs_.on_auto_calibrate ? 194 : 320, 52);
    lv_obj_set_pos(sub_card, (466 - 320) / 2, 286);
    lv_obj_set_style_bg_color(sub_card, lv_color_hex(nemo_ui::card), 0);
    lv_obj_set_style_bg_opa(sub_card, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(sub_card, 14, 0);
    lv_obj_set_style_pad_hor(sub_card, 14, 0);

    lv_obj_t* sub_title = lv_label_create(sub_card);
    lv_label_set_text(sub_title, cbs_.on_auto_calibrate ? "Phụ đề" : "Phụ đề hội thoại");
    lv_obj_set_style_text_font(sub_title, text_sm, 0);
    lv_obj_set_style_text_color(sub_title, lv_color_hex(nemo_ui::secondary), 0);
    lv_obj_align(sub_title, LV_ALIGN_LEFT_MID, 0, 0);

    sub_switch_ = lv_switch_create(sub_card);
    lv_obj_set_size(sub_switch_, 58, 30);
    lv_obj_set_style_bg_color(sub_switch_, lv_color_hex(nemo_ui::track), LV_PART_MAIN);
    lv_obj_set_style_bg_color(sub_switch_, lv_color_hex(nemo_ui::accent), static_cast<lv_style_selector_t>(LV_PART_INDICATOR) | LV_STATE_CHECKED);
    lv_obj_align(sub_switch_, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_add_event_cb(sub_switch_, SubtitleEventCb, LV_EVENT_VALUE_CHANGED, this);

    if (cbs_.on_auto_calibrate) {
        auto_cal_btn_ = lv_button_create(root_);
        nemo_ui::Button(auto_cal_btn_);
        lv_obj_set_size(auto_cal_btn_, 116, 52);
        lv_obj_set_pos(auto_cal_btn_, 277, 286);
        lv_obj_set_style_radius(auto_cal_btn_, 14, 0);
        lv_obj_set_style_bg_color(auto_cal_btn_, lv_color_hex(nemo_ui::warm), 0);
        lv_obj_set_style_shadow_width(auto_cal_btn_, 0, 0);
        lv_obj_set_style_pad_all(auto_cal_btn_, 0, 0);
        lv_obj_t* label = lv_label_create(auto_cal_btn_);
        lv_label_set_text(label, "Hiệu chuẩn");
        lv_obj_set_style_text_font(label, text_sm, 0);
        lv_obj_set_style_text_color(label, lv_color_hex(nemo_ui::highlight), 0);
        lv_obj_center(label);
        lv_obj_add_event_cb(auto_cal_btn_, [](lv_event_t* e) {
            auto* drawer = static_cast<DeskbotQuickDrawer*>(lv_event_get_user_data(e));
            auto start = drawer->cbs_.on_auto_calibrate;
            drawer->Close();
            if (start) start();
        }, LV_EVENT_SHORT_CLICKED, this);
    }

    // Bottom action row (y=356..402): [ Ghép Nemo ] [ IMU ] [ Đóng ]
    if (cbs_.on_open_app_pairing && cbs_.on_open_imu_monitor) {
        pair_btn_ = lv_button_create(root_);
        nemo_ui::Button(pair_btn_);
        lv_obj_set_size(pair_btn_, 104, 46);
        lv_obj_set_pos(pair_btn_, 87, 356);
        lv_obj_set_style_radius(pair_btn_, 23, 0);
        lv_obj_set_style_bg_color(pair_btn_, lv_color_hex(nemo_ui::accent), 0);
        lv_obj_set_style_bg_color(pair_btn_, lv_color_hex(nemo_ui::highlight), LV_STATE_PRESSED);
        lv_obj_set_style_border_width(pair_btn_, 1, 0);
        lv_obj_set_style_border_color(pair_btn_, lv_color_hex(nemo_ui::highlight), 0);
        lv_obj_add_event_cb(pair_btn_, AppPairingBtnEventCb, LV_EVENT_CLICKED, this);

        lv_obj_t* pair_lbl = lv_label_create(pair_btn_);
        lv_label_set_text(pair_lbl, "Ghép Nemo");
        lv_obj_set_style_text_font(pair_lbl, text_sm, 0);
        lv_obj_set_style_text_color(pair_lbl, lv_color_hex(nemo_ui::ink), 0);
        lv_obj_center(pair_lbl);

        imu_btn_ = lv_button_create(root_);
        nemo_ui::Button(imu_btn_);
        lv_obj_set_size(imu_btn_, 76, 46);
        lv_obj_set_pos(imu_btn_, 199, 356);
        lv_obj_set_style_radius(imu_btn_, 23, 0);
        lv_obj_set_style_bg_color(imu_btn_, lv_color_hex(nemo_ui::control), 0);
        lv_obj_set_style_bg_color(imu_btn_, lv_color_hex(nemo_ui::pressed), LV_STATE_PRESSED);
        lv_obj_set_style_border_width(imu_btn_, 1, 0);
        lv_obj_set_style_border_color(imu_btn_, lv_color_hex(nemo_ui::highlight), 0);
        lv_obj_add_event_cb(imu_btn_, ImuBtnEventCb, LV_EVENT_CLICKED, this);

        lv_obj_t* imu_lbl = lv_label_create(imu_btn_);
        lv_label_set_text(imu_lbl, "IMU");
        lv_obj_set_style_text_font(imu_lbl, text_sm, 0);
        lv_obj_set_style_text_color(imu_lbl, lv_color_hex(nemo_ui::highlight), 0);
        lv_obj_center(imu_lbl);

        close_btn_ = lv_button_create(root_);
        nemo_ui::Button(close_btn_);
        lv_obj_set_size(close_btn_, 96, 46);
        lv_obj_set_pos(close_btn_, 283, 356);
    } else if (cbs_.on_open_imu_monitor) {
        imu_btn_ = lv_button_create(root_);
        nemo_ui::Button(imu_btn_);
        lv_obj_set_size(imu_btn_, 116, 46);
        lv_obj_set_pos(imu_btn_, 107, 356);
        lv_obj_set_style_radius(imu_btn_, 23, 0);
        lv_obj_set_style_bg_color(imu_btn_, lv_color_hex(nemo_ui::control), 0);
        lv_obj_set_style_bg_color(imu_btn_, lv_color_hex(nemo_ui::pressed), LV_STATE_PRESSED);
        lv_obj_set_style_border_width(imu_btn_, 1, 0);
        lv_obj_set_style_border_color(imu_btn_, lv_color_hex(nemo_ui::highlight), 0);
        lv_obj_add_event_cb(imu_btn_, ImuBtnEventCb, LV_EVENT_CLICKED, this);

        lv_obj_t* imu_lbl = lv_label_create(imu_btn_);
        lv_label_set_text(imu_lbl, "IMU");
        lv_obj_set_style_text_font(imu_lbl, text_sm, 0);
        lv_obj_set_style_text_color(imu_lbl, lv_color_hex(nemo_ui::highlight), 0);
        lv_obj_center(imu_lbl);

        close_btn_ = lv_button_create(root_);
        nemo_ui::Button(close_btn_);
        lv_obj_set_size(close_btn_, 124, 46);
        lv_obj_set_pos(close_btn_, 235, 356);
    } else if (cbs_.on_open_app_pairing) {
        pair_btn_ = lv_button_create(root_);
        nemo_ui::Button(pair_btn_);
        lv_obj_set_size(pair_btn_, 132, 46);
        lv_obj_set_pos(pair_btn_, 101, 356);
        lv_obj_set_style_radius(pair_btn_, 23, 0);
        lv_obj_set_style_bg_color(pair_btn_, lv_color_hex(nemo_ui::accent), 0);
        lv_obj_set_style_bg_color(pair_btn_, lv_color_hex(nemo_ui::highlight), LV_STATE_PRESSED);
        lv_obj_set_style_border_width(pair_btn_, 1, 0);
        lv_obj_set_style_border_color(pair_btn_, lv_color_hex(nemo_ui::highlight), 0);
        lv_obj_add_event_cb(pair_btn_, AppPairingBtnEventCb, LV_EVENT_CLICKED, this);

        lv_obj_t* pair_lbl = lv_label_create(pair_btn_);
        lv_label_set_text(pair_lbl, "Ghép Nemo");
        lv_obj_set_style_text_font(pair_lbl, text_sm, 0);
        lv_obj_set_style_text_color(pair_lbl, lv_color_hex(nemo_ui::ink), 0);
        lv_obj_center(pair_lbl);

        close_btn_ = lv_button_create(root_);
        nemo_ui::Button(close_btn_);
        lv_obj_set_size(close_btn_, 120, 46);
        lv_obj_set_pos(close_btn_, 245, 356);
    } else {
        close_btn_ = lv_button_create(root_);
        nemo_ui::Button(close_btn_);
        lv_obj_set_size(close_btn_, 156, 46);
        lv_obj_set_pos(close_btn_, (466 - 156) / 2, 356);
    }
    lv_obj_set_style_radius(close_btn_, 23, 0);
    lv_obj_set_style_bg_color(close_btn_, lv_color_hex(nemo_ui::control), 0);
    lv_obj_set_style_bg_color(close_btn_, lv_color_hex(nemo_ui::pressed), LV_STATE_PRESSED);
    lv_obj_set_style_border_width(close_btn_, 1, 0);
    lv_obj_set_style_border_color(close_btn_, lv_color_hex(nemo_ui::edge), 0);
    lv_obj_add_event_cb(close_btn_, CloseBtnEventCb, LV_EVENT_CLICKED, this);

    lv_obj_t* close_lbl = lv_label_create(close_btn_);
    lv_label_set_text(close_lbl, "Đóng");
    lv_obj_set_style_text_font(close_lbl, text_sm, 0);
    lv_obj_set_style_text_color(close_lbl, lv_color_hex(nemo_ui::text), 0);
    lv_obj_center(close_lbl);

    // The card backgrounds forward gestures. Sliders and switches keep their own input.
    for (auto* card : {bright_card, vol_card, sub_card}) {
        lv_obj_remove_flag(card, LV_OBJ_FLAG_CLICKABLE);
    }
    grip_ = nemo_ui::Grip(root_);
    nemo_ui::Enter(title_lbl, -12);
    RefreshStateWidgets();
    lv_obj_move_foreground(root_);
}

void DeskbotQuickDrawer::UpdateState(const QuickDrawerState& state) {
    state_ = state;
    state_.brightness_pct = std::clamp<uint8_t>(state_.brightness_pct, 10U, 100U);
    state_.volume_pct = std::min<uint8_t>(state_.volume_pct, 100U);
    if (root_ != nullptr) {
        RefreshStateWidgets();
    }
}

void DeskbotQuickDrawer::Close() {
    if (root_ == nullptr) {
        return;
    }
    lv_obj_t* to_delete = root_;
    root_ = nullptr;
    grip_ = nullptr;
    bat_lbl_ = nullptr;
    wifi_btn_ = nullptr;
    wifi_icon_lbl_ = nullptr;
    wifi_ssid_lbl_ = nullptr;
    wifi_action_lbl_ = nullptr;
    bright_val_lbl_ = nullptr;
    bright_slider_ = nullptr;
    vol_val_lbl_ = nullptr;
    vol_slider_ = nullptr;
    auto_cal_btn_ = nullptr;
    sub_switch_ = nullptr;
    pair_btn_ = nullptr;
    imu_btn_ = nullptr;
    close_btn_ = nullptr;
    swipe_tracking_ = false;
    lv_obj_delete(to_delete);

    if (cbs_.on_closed) {
        auto cb = std::move(cbs_.on_closed);
        cbs_.on_closed = nullptr;
        cb();
    }
}

void DeskbotQuickDrawer::RefreshStateWidgets() {
    if (bat_lbl_ != nullptr) {
        char buf[40]{};
        if (state_.battery_pct >= 0) {
            const char* sym = LV_SYMBOL_BATTERY_FULL;
            if (state_.battery_charging) {
                sym = LV_SYMBOL_CHARGE;
            } else if (state_.battery_pct < 20) {
                sym = LV_SYMBOL_BATTERY_EMPTY;
            } else if (state_.battery_pct < 45) {
                sym = LV_SYMBOL_BATTERY_1;
            } else if (state_.battery_pct < 75) {
                sym = LV_SYMBOL_BATTERY_2;
            } else if (state_.battery_pct < 92) {
                sym = LV_SYMBOL_BATTERY_3;
            }
            std::snprintf(buf, sizeof(buf), "%s %d%%%s", sym, static_cast<int>(state_.battery_pct),
                          state_.battery_charging ? " (Đang sạc)" : "");
        } else {
            std::snprintf(buf, sizeof(buf), "Nguồn USB");
        }
        lv_label_set_text(bat_lbl_, buf);
    }

    if (wifi_ssid_lbl_ != nullptr && wifi_icon_lbl_ != nullptr) {
        if (state_.wifi_connected && state_.wifi_ssid[0] != '\0') {
            lv_label_set_text(wifi_ssid_lbl_, state_.wifi_ssid);
            lv_obj_set_style_text_color(wifi_icon_lbl_, lv_color_hex(nemo_ui::good), 0);
        } else {
            lv_label_set_text(wifi_ssid_lbl_, "Chưa kết nối");
            lv_obj_set_style_text_color(wifi_icon_lbl_, lv_color_hex(nemo_ui::error), 0);
        }
    }

    if (bright_slider_ != nullptr && bright_val_lbl_ != nullptr) {
        lv_slider_set_value(bright_slider_, state_.brightness_pct, LV_ANIM_OFF);
        char buf[16]{};
        std::snprintf(buf, sizeof(buf), "%u%%", static_cast<unsigned>(state_.brightness_pct));
        lv_label_set_text(bright_val_lbl_, buf);
    }

    if (vol_slider_ != nullptr && vol_val_lbl_ != nullptr) {
        lv_slider_set_value(vol_slider_, state_.volume_pct, LV_ANIM_OFF);
        char buf[16]{};
        std::snprintf(buf, sizeof(buf), "%u%%", static_cast<unsigned>(state_.volume_pct));
        lv_label_set_text(vol_val_lbl_, buf);
    }

    if (sub_switch_ != nullptr) {
        if (state_.subtitle_enabled) {
            lv_obj_add_state(sub_switch_, LV_STATE_CHECKED);
        } else {
            lv_obj_clear_state(sub_switch_, LV_STATE_CHECKED);
        }
    }
}

void DeskbotQuickDrawer::RootTouchEventCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotQuickDrawer*>(lv_event_get_user_data(e));
    if (self == nullptr) {
        return;
    }
    lv_indev_t* indev = lv_indev_active();
    if (indev == nullptr) {
        return;
    }
    lv_point_t pt{};
    lv_indev_get_point(indev, &pt);
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) {
        self->swipe_tracking_ = true;
        self->swipe_start_x_ = pt.x;
        self->swipe_start_y_ = pt.y;
    } else if (code == LV_EVENT_PRESSING && self->swipe_tracking_) {
        const int rise = self->swipe_start_y_ - pt.y;
        const int dx = pt.x - self->swipe_start_x_;
        const int lift = nemo_ui::Vertical(dx, rise, 6) ? std::min(18, rise / 3) : 0;
        lv_obj_set_style_translate_y(self->grip_, -lift, 0);
    } else if (code == LV_EVENT_RELEASED && self->swipe_tracking_) {
        self->swipe_tracking_ = false;
        if (nemo_ui::Vertical(pt.x - self->swipe_start_x_, self->swipe_start_y_ - pt.y, 48)) {
            self->Close();
        } else {
            lv_obj_set_style_translate_y(self->grip_, 0, 0);
        }
    } else if (code == LV_EVENT_PRESS_LOST) {
        lv_obj_set_style_translate_y(self->grip_, 0, 0);
        self->swipe_tracking_ = false;
    }
}

void DeskbotQuickDrawer::WifiBtnEventCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotQuickDrawer*>(lv_event_get_user_data(e));
    if (self == nullptr || lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    auto open_cb = self->cbs_.on_open_wifi_config;
    self->Close();
    if (open_cb) {
        open_cb();
    }
}

void DeskbotQuickDrawer::BrightnessEventCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotQuickDrawer*>(lv_event_get_user_data(e));
    if (self == nullptr || self->bright_slider_ == nullptr) {
        return;
    }
    const int32_t raw = lv_slider_get_value(self->bright_slider_);
    const auto val = static_cast<uint8_t>(std::clamp<int32_t>(raw, 10, 100));
    self->state_.brightness_pct = val;
    if (self->bright_val_lbl_ != nullptr) {
        char buf[16]{};
        std::snprintf(buf, sizeof(buf), "%u%%", static_cast<unsigned>(val));
        nemo_ui::Text(self->bright_val_lbl_, buf);
    }

    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_VALUE_CHANGED) {
        if (self->cbs_.on_brightness_preview) {
            self->cbs_.on_brightness_preview(val);
        }
    } else if (code == LV_EVENT_RELEASED) {
        if (self->cbs_.on_brightness_commit) {
            self->cbs_.on_brightness_commit(val);
        }
    }
}

void DeskbotQuickDrawer::VolumeEventCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotQuickDrawer*>(lv_event_get_user_data(e));
    if (self == nullptr || self->vol_slider_ == nullptr) {
        return;
    }
    const int32_t raw = lv_slider_get_value(self->vol_slider_);
    const auto val = static_cast<uint8_t>(std::clamp<int32_t>(raw, 0, 100));
    self->state_.volume_pct = val;
    if (self->vol_val_lbl_ != nullptr) {
        char buf[16]{};
        std::snprintf(buf, sizeof(buf), "%u%%", static_cast<unsigned>(val));
        nemo_ui::Text(self->vol_val_lbl_, buf);
    }

    if (lv_event_get_code(e) == LV_EVENT_RELEASED && self->cbs_.on_volume_commit) {
        self->cbs_.on_volume_commit(val);
    }
}

void DeskbotQuickDrawer::SubtitleEventCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotQuickDrawer*>(lv_event_get_user_data(e));
    if (self == nullptr || self->sub_switch_ == nullptr || lv_event_get_code(e) != LV_EVENT_VALUE_CHANGED) {
        return;
    }
    const bool checked = lv_obj_has_state(self->sub_switch_, LV_STATE_CHECKED);
    self->state_.subtitle_enabled = checked;
    if (self->cbs_.on_subtitle_toggle) {
        self->cbs_.on_subtitle_toggle(checked);
    }
}

void DeskbotQuickDrawer::ImuBtnEventCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotQuickDrawer*>(lv_event_get_user_data(e));
    if (self == nullptr || lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    auto open_cb = self->cbs_.on_open_imu_monitor;
    self->Close();
    if (open_cb) {
        open_cb();
    }
}

void DeskbotQuickDrawer::AppPairingBtnEventCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotQuickDrawer*>(lv_event_get_user_data(e));
    if (self == nullptr || lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    auto open_cb = self->cbs_.on_open_app_pairing;
    self->Close();
    if (open_cb) {
        open_cb();
    }
}

void DeskbotQuickDrawer::CloseBtnEventCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotQuickDrawer*>(lv_event_get_user_data(e));
    if (self != nullptr && lv_event_get_code(e) == LV_EVENT_CLICKED) {
        self->Close();
    }
}

void DeskbotQuickDrawer::TriggerWifiCardForTest() {
    auto open_cb = cbs_.on_open_wifi_config;
    Close();
    if (open_cb) {
        open_cb();
    }
}

void DeskbotQuickDrawer::SetBrightnessForTest(uint8_t pct, bool commit) {
    const auto val = std::clamp<uint8_t>(pct, 10U, 100U);
    state_.brightness_pct = val;
    if (bright_slider_ != nullptr) {
        lv_slider_set_value(bright_slider_, val, LV_ANIM_OFF);
    }
    if (bright_val_lbl_ != nullptr) {
        char buf[16]{};
        std::snprintf(buf, sizeof(buf), "%u%%", static_cast<unsigned>(val));
        lv_label_set_text(bright_val_lbl_, buf);
    }
    if (cbs_.on_brightness_preview) {
        cbs_.on_brightness_preview(val);
    }
    if (commit && cbs_.on_brightness_commit) {
        cbs_.on_brightness_commit(val);
    }
}

void DeskbotQuickDrawer::SetVolumeForTest(uint8_t pct, bool commit) {
    const auto val = std::min<uint8_t>(pct, 100U);
    state_.volume_pct = val;
    if (vol_slider_ != nullptr) {
        lv_slider_set_value(vol_slider_, val, LV_ANIM_OFF);
    }
    if (vol_val_lbl_ != nullptr) {
        char buf[16]{};
        std::snprintf(buf, sizeof(buf), "%u%%", static_cast<unsigned>(val));
        lv_label_set_text(vol_val_lbl_, buf);
    }
    if (commit && cbs_.on_volume_commit) {
        cbs_.on_volume_commit(val);
    }
}

void DeskbotQuickDrawer::SetSubtitleForTest(bool enabled) {
    state_.subtitle_enabled = enabled;
    if (sub_switch_ != nullptr) {
        if (enabled) {
            lv_obj_add_state(sub_switch_, LV_STATE_CHECKED);
        } else {
            lv_obj_clear_state(sub_switch_, LV_STATE_CHECKED);
        }
    }
    if (cbs_.on_subtitle_toggle) {
        cbs_.on_subtitle_toggle(enabled);
    }
}

void DeskbotQuickDrawer::TriggerAutoCalibrationForTest() {
    if (auto_cal_btn_) lv_obj_send_event(auto_cal_btn_, LV_EVENT_SHORT_CLICKED, nullptr);
}

void DeskbotQuickDrawer::TriggerImuBtnForTest() {
    auto open_cb = cbs_.on_open_imu_monitor;
    Close();
    if (open_cb) {
        open_cb();
    }
}

void DeskbotQuickDrawer::TriggerAppPairingBtnForTest() {
    auto open_cb = cbs_.on_open_app_pairing;
    Close();
    if (open_cb) {
        open_cb();
    }
}

void DeskbotQuickDrawer::TriggerCloseForTest() {
    Close();
}

} // namespace deskbot
