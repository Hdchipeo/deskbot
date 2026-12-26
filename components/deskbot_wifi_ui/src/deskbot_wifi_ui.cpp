#include "deskbot_nemo_ui.h"
#ifdef ESP_PLATFORM
#include "deskbot_nemo_qr.h"
#endif
#include "deskbot_wifi_ui.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace deskbot {

namespace {

const char* ErrorToVietnamese(WifiConnectError err) {
    switch (err) {
        case WifiConnectError::kWrongPassword:
            return "Mật khẩu không đúng.\nVui lòng kiểm tra lại.";
        case WifiConnectError::kApNotFound:
            return "Không tìm thấy mạng WiFi.\nChỉ hỗ trợ băng tần 2.4 GHz.";
        case WifiConnectError::kDhcpTimeout:
            return "Không nhận được địa chỉ IP\ntừ bộ phát WiFi.";
        case WifiConnectError::kEnterpriseUnsupported:
            return "Chưa hỗ trợ mạng\nWPA-Enterprise (802.1X).";
        case WifiConnectError::kCancelled:
            return "Đã hủy kết nối.";
        case WifiConnectError::kDriverError:
        default:
            return "Kết nối thất bại.\nVui lòng thử lại.";
    }
}

uint32_t SignalColorHex(int8_t rssi) {
    if (rssi >= -62) return nemo_ui::good;
    if (rssi >= -76) return nemo_ui::warn;
    return nemo_ui::error;
}

lv_obj_t* CreatePillButton(lv_obj_t* parent,
                           int32_t w,
                           int32_t h,
                           uint32_t bg_hex,
                           uint32_t pressed_hex,
                           const char* text,
                           const lv_font_t* font,
                           uint32_t text_hex) {
    lv_obj_t* btn = lv_button_create(parent);
    nemo_ui::Button(btn);
    lv_obj_set_size(btn, w, h);
    lv_obj_set_style_radius(btn, h / 2, 0);
    lv_obj_set_style_bg_color(btn, lv_color_hex(bg_hex), 0);
    lv_obj_set_style_bg_color(btn, lv_color_hex(pressed_hex), LV_STATE_PRESSED);
    lv_obj_set_style_border_width(btn, 1, 0);
    lv_obj_set_style_border_color(btn, lv_color_hex(nemo_ui::edge), 0);

    lv_obj_t* lbl = lv_label_create(btn);
    lv_label_set_text(lbl, text);
    lv_obj_set_style_text_font(lbl, font, 0);
    lv_obj_set_style_text_color(lbl, lv_color_hex(text_hex), 0);
    lv_obj_center(lbl);
    return btn;
}

lv_obj_t* CreateSpinnerArc(lv_obj_t* parent, int32_t size, int32_t width, uint32_t color_hex, lv_anim_exec_xcb_t exec_cb) {
    lv_obj_t* arc = lv_arc_create(parent);
    lv_obj_set_size(arc, size, size);
    lv_arc_set_bg_angles(arc, 0, 360);
    lv_arc_set_angles(arc, 0, 110);
    lv_obj_remove_style(arc, nullptr, LV_PART_KNOB);
    lv_obj_clear_flag(arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(arc, width, LV_PART_MAIN);
    lv_obj_set_style_arc_color(arc, lv_color_hex(0x1E293B), LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc, width, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc, lv_color_hex(color_hex), LV_PART_INDICATOR);

    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, arc);
    lv_anim_set_exec_cb(&a, exec_cb);
    lv_anim_set_values(&a, 0, 360);
    lv_anim_set_duration(&a, 900);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&a);
    return arc;
}

} // namespace

void DeskbotWifiUi::SpinnerAnimExecCb(void* var, int32_t v) {
    if (var && !lv_obj_has_flag(static_cast<lv_obj_t*>(var), LV_OBJ_FLAG_HIDDEN)) {
        lv_arc_set_rotation(static_cast<lv_obj_t*>(var), v);
    }
}

void DeskbotWifiUi::Open(lv_obj_t* parent,
                         IWifiConfigBackend* backend,
                         const DeskbotUiFonts& fonts,
                         ClosedCallback on_closed) {
    Close();
    if (parent == nullptr) {
        return;
    }

    parent_ = parent;
    backend_ = backend;
    fonts_ = fonts;
    on_closed_ = std::move(on_closed);

    snapshot_ = WifiUiSnapshot{};
    last_gen_ = 0U;
    selected_ssid_[0] = '\0';
    typed_password_[0] = '\0';
    password_visible_ = false;
    manual_secured_ = true;
    came_from_password_ = false;
    auto_close_armed_ = false;
    exit_notified_ = false;

    root_ = lv_obj_create(parent_);
    lv_obj_remove_style_all(root_);
    lv_obj_clear_flag(root_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(root_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(root_, 466, 466);
    lv_obj_set_pos(root_, 0, 0);
    lv_obj_set_style_bg_color(root_, lv_color_hex(nemo_ui::canvas), 0);
    lv_obj_set_style_bg_opa(root_, LV_OPA_COVER, 0);

    if (backend_ != nullptr) {
        backend_->PollSnapshot(0U, snapshot_);
        last_gen_ = snapshot_.generation;
    }

    ShowScreen(WifiUiScreen::kScanList);
    poll_timer_ = lv_timer_create(PollTimerCb, 50, this);
    lv_obj_move_foreground(root_);
}

void DeskbotWifiUi::Close() {
    if (poll_timer_ != nullptr) {
        lv_timer_delete(poll_timer_);
        poll_timer_ = nullptr;
    }
    ClearActiveView();
    if (root_ != nullptr) {
        lv_obj_delete(root_);
        root_ = nullptr;
    }
    parent_ = nullptr;
    backend_ = nullptr;
    auto_close_armed_ = false;
}

void DeskbotWifiUi::ClearActiveView() {
    keyboard_.Destroy();
    if (scan_arc_ != nullptr) {
        lv_anim_delete(scan_arc_, nullptr);
        scan_arc_ = nullptr;
    }
    if (conn_arc_ != nullptr) {
        lv_anim_delete(conn_arc_, nullptr);
        conn_arc_ = nullptr;
    }
    if (view_ != nullptr) {
        lv_obj_delete(view_);
        view_ = nullptr;
    }
    scan_list_cont_ = nullptr;
    scan_status_lbl_ = nullptr;
    close_btn_ = refresh_btn_ = nullptr;
    saved_list_cont_ = nullptr;
    pass_ta_ = nullptr;
    pass_eye_lbl_ = nullptr;
    manual_ta_ = nullptr;
    manual_sec_lbl_ = nullptr;
    conn_icon_lbl_ = nullptr;
    conn_status_lbl_ = nullptr;
    conn_detail_lbl_ = nullptr;
    conn_cancel_btn_ = nullptr;
    err_retry_btn_ = nullptr;
    qr_obj_ = nullptr;
    qr_ssid_[0] = 0;
    ap_ssid_lbl_ = nullptr;
    ap_url_lbl_ = nullptr;
}

void DeskbotWifiUi::ShowScreen(WifiUiScreen scr) {
    ClearActiveView();
    if (root_ == nullptr) {
        return;
    }
    screen_ = scr;
    view_ = lv_obj_create(root_);
    lv_obj_remove_style_all(view_);
    lv_obj_clear_flag(view_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(view_, 466, 466);
    lv_obj_set_pos(view_, 0, 0);

    nemo_ui::Grip(view_, false);
    switch (scr) {
        case WifiUiScreen::kScanList: BuildScanListScreen(); break;
        case WifiUiScreen::kSavedChoice: BuildSavedChoiceScreen(); break;
        case WifiUiScreen::kPasswordInput: BuildPasswordScreen(); break;
        case WifiUiScreen::kManualSsid: BuildManualSsidScreen(); break;
        case WifiUiScreen::kConnecting: BuildConnectingScreen(); break;
        case WifiUiScreen::kError: BuildErrorScreen(); break;
        case WifiUiScreen::kSavedList: BuildSavedListScreen(); break;
        case WifiUiScreen::kFallbackAp: BuildFallbackApScreen(); break;
    }
}

void DeskbotWifiUi::BuildScanListScreen() {
    const lv_font_t* text_sm = fonts_.text_sm ? fonts_.text_sm : lv_font_get_default();
    const lv_font_t* text_md = fonts_.text_md ? fonts_.text_md : text_sm;
    const lv_font_t* icon_font = fonts_.icon ? fonts_.icon : text_sm;

    lv_obj_t* title = lv_label_create(view_);
    lv_label_set_text(title, "Wi-Fi 2.4 GHz");
    lv_obj_set_style_text_font(title, text_md, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(nemo_ui::text), 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 22);
    nemo_ui::Enter(title, -6);

    // Sub-toolbar inside chord at y=52 (chord width ~256 px)
    if (snapshot_.can_cancel_to_idle) {
        close_btn_ = CreatePillButton(view_, 44, 44, nemo_ui::control, nemo_ui::pressed, LV_SYMBOL_CLOSE, icon_font, nemo_ui::secondary);
        lv_obj_set_pos(close_btn_, 99, 48);
        lv_obj_add_event_cb(close_btn_, [](lv_event_t* e) {
            auto* self = static_cast<DeskbotWifiUi*>(lv_event_get_user_data(e));
            if (self != nullptr && lv_event_get_code(e) == LV_EVENT_CLICKED) {
                if (self->backend_ != nullptr && !self->exit_notified_) {
                    self->exit_notified_ = true;
                    self->backend_->RequestExit(false);
                }
                auto cb = std::move(self->on_closed_);
                self->on_closed_ = nullptr;
                self->Close();
                if (cb) cb(false);
            }
        }, LV_EVENT_CLICKED, this);
    }

    scan_status_lbl_ = lv_label_create(view_);
    lv_obj_set_style_text_font(scan_status_lbl_, text_sm, 0);
    lv_obj_set_style_text_color(scan_status_lbl_, lv_color_hex(nemo_ui::muted), 0);
    lv_obj_align(scan_status_lbl_, LV_ALIGN_TOP_MID, 0, 58);

    scan_arc_ = CreateSpinnerArc(view_, 22, 3, nemo_ui::accent, SpinnerAnimExecCb);
    lv_obj_set_pos(scan_arc_, 284, 58);

    refresh_btn_ = CreatePillButton(view_, 44, 44, nemo_ui::control, nemo_ui::pressed, LV_SYMBOL_REFRESH, icon_font, nemo_ui::highlight);
    lv_obj_set_pos(refresh_btn_, 323, 48);
    lv_obj_add_event_cb(refresh_btn_, [](lv_event_t* e) {
        auto* self = static_cast<DeskbotWifiUi*>(lv_event_get_user_data(e));
        if (self != nullptr && lv_event_get_code(e) == LV_EVENT_CLICKED && self->backend_ != nullptr) {
            self->backend_->RequestScan();
        }
    }, LV_EVENT_CLICKED, this);

    // Center scrollable network list (y=94..358, width 344 px)
    scan_list_cont_ = lv_obj_create(view_);
    lv_obj_remove_style_all(scan_list_cont_);
    lv_obj_set_size(scan_list_cont_, 344, 244);
    lv_obj_set_pos(scan_list_cont_, (466 - 344) / 2, 99);
    lv_obj_set_flex_flow(scan_list_cont_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(scan_list_cont_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(scan_list_cont_, 8, 0);
    lv_obj_set_style_pad_ver(scan_list_cont_, 6, 0);
    lv_obj_set_scroll_dir(scan_list_cont_, LV_DIR_VER);
    lv_obj_add_flag(scan_list_cont_, LV_OBJ_FLAG_SCROLL_MOMENTUM);
    lv_obj_set_scrollbar_mode(scan_list_cont_, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_bg_color(scan_list_cont_, lv_color_hex(nemo_ui::accent), LV_PART_SCROLLBAR);
    lv_obj_set_style_width(scan_list_cont_, 3, LV_PART_SCROLLBAR);

    // Bottom bar (y=366..406, chord width ~258 px): 3 buttons
    const char* saved_txt = "Đã lưu";
    lv_obj_t* saved_btn = CreatePillButton(view_, 82, 46, nemo_ui::control, nemo_ui::pressed, saved_txt, text_sm, nemo_ui::secondary);
    lv_obj_set_pos(saved_btn, 101, 361);
    lv_obj_add_event_cb(saved_btn, [](lv_event_t* e) {
        auto* self = static_cast<DeskbotWifiUi*>(lv_event_get_user_data(e));
        if (self != nullptr && lv_event_get_code(e) == LV_EVENT_CLICKED) {
            self->ShowScreen(WifiUiScreen::kSavedList);
        }
    }, LV_EVENT_CLICKED, this);

    lv_obj_t* manual_btn = CreatePillButton(view_, 72, 46, nemo_ui::control, nemo_ui::pressed, "+ Mạng", text_sm, nemo_ui::highlight);
    lv_obj_set_pos(manual_btn, 190, 361);
    lv_obj_add_event_cb(manual_btn, [](lv_event_t* e) {
        auto* self = static_cast<DeskbotWifiUi*>(lv_event_get_user_data(e));
        if (self != nullptr && lv_event_get_code(e) == LV_EVENT_CLICKED) {
            self->ShowScreen(WifiUiScreen::kManualSsid);
        }
    }, LV_EVENT_CLICKED, this);

    lv_obj_t* ap_btn = CreatePillButton(view_, 94, 46, nemo_ui::control, nemo_ui::pressed, "Điện thoại", text_sm, nemo_ui::warn);
    lv_obj_set_pos(ap_btn, 269, 361);
    lv_obj_add_event_cb(ap_btn, [](lv_event_t* e) {
        auto* self = static_cast<DeskbotWifiUi*>(lv_event_get_user_data(e));
        if (self != nullptr && lv_event_get_code(e) == LV_EVENT_CLICKED && self->backend_ != nullptr) {
            self->backend_->RequestStartFallbackAp();
            self->ShowScreen(WifiUiScreen::kFallbackAp);
        }
    }, LV_EVENT_CLICKED, this);

    RebuildScanList();
}

void DeskbotWifiUi::RebuildScanList() {
    if (scan_list_cont_ == nullptr) {
        return;
    }
    const lv_font_t* text_sm = fonts_.text_sm ? fonts_.text_sm : lv_font_get_default();
    const lv_font_t* icon_font = fonts_.icon ? fonts_.icon : text_sm;

    const bool scanning = (snapshot_.phase == WifiUiPhase::kScanning);
    if (scan_status_lbl_ != nullptr) {
        if (scanning) {
            lv_label_set_text(scan_status_lbl_, "Đang quét...");
        } else {
            char buf[36]{};
            std::snprintf(buf, sizeof(buf), "Tìm thấy %u mạng", static_cast<unsigned>(snapshot_.scan_count));
            lv_label_set_text(scan_status_lbl_, buf);
        }
    }
    if (scan_arc_ != nullptr) {
        if (scanning) {
            lv_obj_clear_flag(scan_arc_, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(scan_arc_, LV_OBJ_FLAG_HIDDEN);
        }
    }

    lv_obj_set_state(refresh_btn_, LV_STATE_DISABLED, scanning);
    // Keep the current rows and scroll position until fresh results arrive.
    if (scanning && snapshot_.scan_count && lv_obj_get_child_count(scan_list_cont_)) return;
    const auto scroll = lv_obj_get_scroll_y(scan_list_cont_);
    lv_obj_clean(scan_list_cont_);

    if (snapshot_.scan_count == 0U) {
        lv_obj_t* empty_lbl = lv_label_create(scan_list_cont_);
        lv_label_set_text(empty_lbl,
                          scanning ? "Đang tìm mạng 2.4 GHz..."
                                   : "Chưa thấy mạng.\nBấm làm mới hoặc chọn \"+ Mạng\".");
        lv_obj_set_width(empty_lbl, 280);
        lv_obj_set_style_text_align(empty_lbl, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(empty_lbl, text_sm, 0);
        lv_obj_set_style_text_color(empty_lbl, lv_color_hex(nemo_ui::muted), 0);
        return;
    }

    for (uint8_t i = 0; i < snapshot_.scan_count; ++i) {
        const auto& item = snapshot_.scan_list[i];
        lv_obj_t* row = lv_button_create(scan_list_cont_);
        nemo_ui::Button(row);
        lv_obj_set_size(row, 326, 52);
        lv_obj_set_style_radius(row, 14, 0);
        lv_obj_set_style_bg_color(row, lv_color_hex(item.is_active ? nemo_ui::online : nemo_ui::card), 0);
        lv_obj_set_style_bg_color(row, lv_color_hex(nemo_ui::pressed), LV_STATE_PRESSED);
        lv_obj_set_style_border_width(row, 1, 0);
        lv_obj_set_style_border_color(row, lv_color_hex(item.is_active ? nemo_ui::good : nemo_ui::edge), 0);
        lv_obj_set_style_pad_hor(row, 12, 0);
        lv_obj_set_user_data(row, reinterpret_cast<void*>(static_cast<uintptr_t>(i)));

        lv_obj_t* wifi_ic = lv_label_create(row);
        lv_label_set_text(wifi_ic, LV_SYMBOL_WIFI);
        lv_obj_set_style_text_font(wifi_ic, icon_font, 0);
        lv_obj_set_style_text_color(wifi_ic, lv_color_hex(SignalColorHex(item.rssi)), 0);
        lv_obj_align(wifi_ic, LV_ALIGN_LEFT_MID, 0, 0);

        lv_obj_t* ssid_lbl = lv_label_create(row);
        lv_label_set_text(ssid_lbl, item.ssid);
        lv_obj_set_width(ssid_lbl, 166);
        lv_label_set_long_mode(ssid_lbl, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_font(ssid_lbl, text_sm, 0);
        lv_obj_set_style_text_color(ssid_lbl, lv_color_hex(item.enterprise ? nemo_ui::muted : nemo_ui::text), 0);
        lv_obj_align(ssid_lbl, LV_ALIGN_LEFT_MID, 28, 0);

        if (item.enterprise) {
            lv_obj_t* badge = lv_label_create(row);
            lv_label_set_text(badge, "802.1X");
            lv_obj_set_style_text_font(badge, text_sm, 0);
            lv_obj_set_style_text_color(badge, lv_color_hex(nemo_ui::error), 0);
            lv_obj_align(badge, LV_ALIGN_RIGHT_MID, -28, 0);
        } else if (item.is_active) {
            lv_obj_t* badge = lv_label_create(row);
            lv_label_set_text(badge, "Đã nối");
            lv_obj_set_style_text_font(badge, text_sm, 0);
            lv_obj_set_style_text_color(badge, lv_color_hex(nemo_ui::good), 0);
            lv_obj_align(badge, LV_ALIGN_RIGHT_MID, -28, 0);
        } else if (item.is_saved) {
            lv_obj_t* badge = lv_label_create(row);
            lv_label_set_text(badge, "Đã lưu");
            lv_obj_set_style_text_font(badge, text_sm, 0);
            lv_obj_set_style_text_color(badge, lv_color_hex(nemo_ui::highlight), 0);
            lv_obj_align(badge, LV_ALIGN_RIGHT_MID, -28, 0);
        }

        if (item.secured) {
            lv_obj_t* lock_ic = lv_obj_create(row);
            lv_obj_remove_style_all(lock_ic);
            lv_obj_remove_flag(lock_ic, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_remove_flag(lock_ic, LV_OBJ_FLAG_SCROLLABLE);
            lv_obj_set_size(lock_ic, 14, 18);
            lv_obj_add_event_cb(lock_ic, [](lv_event_t* e) {
                lv_area_t a{};
                lv_obj_get_coords(static_cast<lv_obj_t*>(lv_event_get_current_target(e)), &a);
                lv_draw_rect_dsc_t d;
                lv_draw_rect_dsc_init(&d);
                d.radius = 5;
                d.border_width = 2;
                d.border_color = lv_color_hex(nemo_ui::muted);
                d.bg_opa = LV_OPA_TRANSP;
                lv_area_t loop{a.x1 + 2, a.y1, a.x2 - 2, a.y1 + 12};
                lv_draw_rect(lv_event_get_layer(e), &d, &loop);
                d.radius = 2;
                d.bg_color = d.border_color;
                d.bg_opa = LV_OPA_COVER;
                a.y1 += 8;
                lv_draw_rect(lv_event_get_layer(e), &d, &a);
            }, LV_EVENT_DRAW_MAIN, nullptr);
            lv_obj_align(lock_ic, LV_ALIGN_RIGHT_MID, -2, 0);
        }

        lv_obj_add_event_cb(row, [](lv_event_t* e) {
            auto* self = static_cast<DeskbotWifiUi*>(lv_event_get_user_data(e));
            if (self == nullptr || lv_event_get_code(e) != LV_EVENT_CLICKED) {
                return;
            }
            auto* btn = static_cast<lv_obj_t*>(lv_event_get_target(e));
            const auto idx = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(lv_obj_get_user_data(btn)));
            self->SelectScanEntryForTest(idx);
        }, LV_EVENT_CLICKED, this);
    }

    lv_obj_t* hint = lv_label_create(scan_list_cont_);
    lv_label_set_text(hint, "Không thấy mạng? Chọn + Mạng");
    lv_obj_set_style_text_font(hint, text_sm, 0);
    lv_obj_set_style_text_color(hint, lv_color_hex(nemo_ui::muted), 0);
    if (scroll > 0) lv_obj_scroll_to_y(scan_list_cont_, scroll, LV_ANIM_OFF);
}

void DeskbotWifiUi::SelectScanEntryForTest(uint8_t idx) {
    if (idx >= snapshot_.scan_count) {
        return;
    }
    const auto& item = snapshot_.scan_list[idx];
    std::snprintf(selected_ssid_, sizeof(selected_ssid_), "%s", item.ssid);
    selected_channel_ = item.channel;
    selected_secured_ = item.secured;
    selected_is_saved_ = item.is_saved;

    if (item.enterprise) {
        snapshot_.last_error = WifiConnectError::kEnterpriseUnsupported;
        came_from_password_ = false;
        ShowScreen(WifiUiScreen::kError);
        return;
    }
    if (!item.secured) {
        typed_password_[0] = '\0';
        came_from_password_ = false;
        StartConnectTarget(selected_ssid_, "", selected_channel_, false);
        return;
    }
    if (item.is_saved) {
        ShowScreen(WifiUiScreen::kSavedChoice);
        return;
    }
    typed_password_[0] = '\0';
    came_from_password_ = true;
    ShowScreen(WifiUiScreen::kPasswordInput);
}

void DeskbotWifiUi::BuildSavedChoiceScreen() {
    const lv_font_t* text_sm = fonts_.text_sm ? fonts_.text_sm : lv_font_get_default();
    const lv_font_t* text_md = fonts_.text_md ? fonts_.text_md : text_sm;

    lv_obj_t* title = lv_label_create(view_);
    lv_label_set_text(title, selected_ssid_);
    lv_obj_set_width(title, 260);
    lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(title, text_md, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(nemo_ui::text), 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 74);
    nemo_ui::Enter(title, -6);

    lv_obj_t* sub = lv_label_create(view_);
    lv_label_set_text(sub, "Mạng này đã được lưu sẵn");
    lv_obj_set_style_text_font(sub, text_sm, 0);
    lv_obj_set_style_text_color(sub, lv_color_hex(nemo_ui::muted), 0);
    lv_obj_align(sub, LV_ALIGN_TOP_MID, 0, 110);

    lv_obj_t* conn_btn = CreatePillButton(view_, 250, 48, nemo_ui::accent, nemo_ui::highlight, "Kết nối ngay", text_sm, nemo_ui::ink);
    lv_obj_set_pos(conn_btn, (466 - 250) / 2, 152);
    lv_obj_add_event_cb(conn_btn, [](lv_event_t* e) {
        auto* self = static_cast<DeskbotWifiUi*>(lv_event_get_user_data(e));
        if (self != nullptr && lv_event_get_code(e) == LV_EVENT_CLICKED) {
            self->TriggerSavedConnectNowForTest();
        }
    }, LV_EVENT_CLICKED, this);

    lv_obj_t* edit_btn = CreatePillButton(view_, 250, 48, 0x182233, 0x2A3A54, "Nhập mật khẩu mới", text_sm, nemo_ui::text);
    lv_obj_set_pos(edit_btn, (466 - 250) / 2, 212);
    lv_obj_add_event_cb(edit_btn, [](lv_event_t* e) {
        auto* self = static_cast<DeskbotWifiUi*>(lv_event_get_user_data(e));
        if (self != nullptr && lv_event_get_code(e) == LV_EVENT_CLICKED) {
            self->typed_password_[0] = '\0';
            self->came_from_password_ = true;
            self->ShowScreen(WifiUiScreen::kPasswordInput);
        }
    }, LV_EVENT_CLICKED, this);

    lv_obj_t* forget_btn = CreatePillButton(view_, 250, 46, 0x321B22, 0x4E2732, "Quên mạng này", text_sm, nemo_ui::error);
    lv_obj_set_pos(forget_btn, (466 - 250) / 2, 272);
    lv_obj_add_event_cb(forget_btn, [](lv_event_t* e) {
        auto* self = static_cast<DeskbotWifiUi*>(lv_event_get_user_data(e));
        if (self != nullptr && lv_event_get_code(e) == LV_EVENT_CLICKED && self->backend_ != nullptr) {
            for (uint8_t i = 0; i < self->snapshot_.saved_count; ++i) {
                if (std::strcmp(self->snapshot_.saved_list[i].ssid, self->selected_ssid_) == 0) {
                    self->backend_->RequestRemoveSaved(self->snapshot_.saved_list[i].index);
                    break;
                }
            }
            self->ShowScreen(WifiUiScreen::kScanList);
        }
    }, LV_EVENT_CLICKED, this);

    lv_obj_t* back_btn = CreatePillButton(view_, 156, 44, nemo_ui::control, nemo_ui::edge, "Quay lại", text_sm, nemo_ui::secondary);
    lv_obj_set_pos(back_btn, (466 - 156) / 2, 336);
    lv_obj_add_event_cb(back_btn, [](lv_event_t* e) {
        auto* self = static_cast<DeskbotWifiUi*>(lv_event_get_user_data(e));
        if (self != nullptr && lv_event_get_code(e) == LV_EVENT_CLICKED) {
            self->ShowScreen(WifiUiScreen::kScanList);
        }
    }, LV_EVENT_CLICKED, this);
}

void DeskbotWifiUi::TriggerSavedConnectNowForTest() {
    came_from_password_ = false;
    StartConnectTarget(selected_ssid_, "", selected_channel_, true);
}

void DeskbotWifiUi::BuildPasswordScreen() {
    const lv_font_t* text_sm = fonts_.text_sm ? fonts_.text_sm : lv_font_get_default();
    const lv_font_t* icon_font = fonts_.icon ? fonts_.icon : text_sm;

    lv_obj_t* ssid_lbl = lv_label_create(view_);
    lv_label_set_text(ssid_lbl, selected_ssid_);
    lv_obj_set_width(ssid_lbl, 210);
    lv_label_set_long_mode(ssid_lbl, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(ssid_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(ssid_lbl, text_sm, 0);
    lv_obj_set_style_text_color(ssid_lbl, lv_color_hex(nemo_ui::highlight), 0);
    lv_obj_align(ssid_lbl, LV_ALIGN_TOP_MID, 0, 26);
    nemo_ui::Enter(ssid_lbl, -6);

    lv_obj_t* hint_lbl = lv_label_create(view_);
    lv_label_set_text(hint_lbl, "Nhập mật khẩu (8-63 ký tự)");
    lv_obj_set_style_text_font(hint_lbl, text_sm, 0);
    lv_obj_set_style_text_color(hint_lbl, lv_color_hex(nemo_ui::muted), 0);
    lv_obj_align(hint_lbl, LV_ALIGN_TOP_MID, 0, 52);

    // Password textarea + eye button (y=80..124, width 316 px)
    pass_ta_ = lv_textarea_create(view_);
    lv_obj_set_size(pass_ta_, 266, 44);
    lv_obj_set_pos(pass_ta_, 75, 80);
    lv_textarea_set_one_line(pass_ta_, true);
    lv_textarea_set_max_length(pass_ta_, 63);
    lv_textarea_set_password_mode(pass_ta_, !password_visible_);
    lv_textarea_set_placeholder_text(pass_ta_, "Mật khẩu Wi-Fi");
    lv_textarea_set_text(pass_ta_, typed_password_);
    lv_obj_set_style_bg_color(pass_ta_, lv_color_hex(nemo_ui::card), 0);
    lv_obj_set_style_text_color(pass_ta_, lv_color_hex(nemo_ui::text), 0);
    lv_obj_set_style_text_font(pass_ta_, text_sm, 0);
    lv_obj_set_style_radius(pass_ta_, 12, 0);
    lv_obj_set_style_border_width(pass_ta_, 1, 0);
    lv_obj_set_style_border_color(pass_ta_, lv_color_hex(nemo_ui::edge), 0);
    lv_obj_set_style_pad_ver(pass_ta_, 10, 0);

    lv_obj_t* eye_btn = lv_button_create(view_);
    nemo_ui::Button(eye_btn);
    lv_obj_set_size(eye_btn, 44, 44);
    lv_obj_set_pos(eye_btn, 347, 80);
    lv_obj_set_style_radius(eye_btn, 12, 0);
    lv_obj_set_style_bg_color(eye_btn, lv_color_hex(nemo_ui::control), 0);
    lv_obj_set_style_border_width(eye_btn, 1, 0);
    lv_obj_set_style_border_color(eye_btn, lv_color_hex(nemo_ui::edge), 0);
    pass_eye_lbl_ = lv_label_create(eye_btn);
    lv_label_set_text(pass_eye_lbl_, password_visible_ ? LV_SYMBOL_EYE_OPEN : LV_SYMBOL_EYE_CLOSE);
    lv_obj_set_style_text_font(pass_eye_lbl_, icon_font, 0);
    lv_obj_set_style_text_color(pass_eye_lbl_, lv_color_hex(nemo_ui::secondary), 0);
    lv_obj_center(pass_eye_lbl_);
    lv_obj_add_event_cb(eye_btn, [](lv_event_t* e) {
        auto* self = static_cast<DeskbotWifiUi*>(lv_event_get_user_data(e));
        if (self == nullptr || lv_event_get_code(e) != LV_EVENT_CLICKED || self->pass_ta_ == nullptr) {
            return;
        }
        self->password_visible_ = !self->password_visible_;
        lv_textarea_set_password_mode(self->pass_ta_, !self->password_visible_);
        if (self->pass_eye_lbl_ != nullptr) {
            lv_label_set_text(self->pass_eye_lbl_, self->password_visible_ ? LV_SYMBOL_EYE_OPEN : LV_SYMBOL_EYE_CLOSE);
        }
    }, LV_EVENT_CLICKED, this);

    keyboard_.Create(view_, pass_ta_, fonts_, "Kết nối", "Quay lại");
    keyboard_.SetCallbacks(
        [this]() {
            if (pass_ta_ == nullptr) return;
            const char* txt = lv_textarea_get_text(pass_ta_);
            std::snprintf(typed_password_, sizeof(typed_password_), "%s", txt ? txt : "");
            came_from_password_ = true;
            StartConnectTarget(selected_ssid_, typed_password_, selected_channel_, false);
        },
        [this]() { ShowScreen(WifiUiScreen::kScanList); },
        [this]() { UpdatePasswordConfirmState(); });

    UpdatePasswordConfirmState();
}

void DeskbotWifiUi::UpdatePasswordConfirmState() {
    if (pass_ta_ == nullptr) {
        return;
    }
    const char* txt = lv_textarea_get_text(pass_ta_);
    const size_t len = txt ? std::strlen(txt) : 0U;
    std::snprintf(typed_password_, sizeof(typed_password_), "%s", txt ? txt : "");
    const bool valid = !selected_secured_ ? true : (len >= 8U && len <= 63U);
    keyboard_.SetConfirmEnabled(valid);
}

void DeskbotWifiUi::BuildManualSsidScreen() {
    const lv_font_t* text_sm = fonts_.text_sm ? fonts_.text_sm : lv_font_get_default();

    lv_obj_t* title = lv_label_create(view_);
    lv_label_set_text(title, "Nhập tên WiFi ẩn");
    lv_obj_set_style_text_font(title, text_sm, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(nemo_ui::text), 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 24);
    nemo_ui::Enter(title, -6);

    lv_obj_t* sec_btn = lv_button_create(view_);
    nemo_ui::Button(sec_btn);
    lv_obj_set_size(sec_btn, 184, 28);
    lv_obj_set_pos(sec_btn, (466 - 184) / 2, 48);
    lv_obj_set_style_radius(sec_btn, 14, 0);
    lv_obj_set_style_bg_color(sec_btn, lv_color_hex(nemo_ui::control), 0);
    lv_obj_set_style_border_width(sec_btn, 1, 0);
    lv_obj_set_style_border_color(sec_btn, lv_color_hex(0x334663), 0);
    manual_sec_lbl_ = lv_label_create(sec_btn);
    lv_label_set_text(manual_sec_lbl_, manual_secured_ ? "Bảo mật: WPA2" : "Bảo mật: Mở (Open)");
    lv_obj_set_style_text_font(manual_sec_lbl_, text_sm, 0);
    lv_obj_set_style_text_color(manual_sec_lbl_, lv_color_hex(nemo_ui::highlight), 0);
    lv_obj_center(manual_sec_lbl_);
    lv_obj_add_event_cb(sec_btn, [](lv_event_t* e) {
        auto* self = static_cast<DeskbotWifiUi*>(lv_event_get_user_data(e));
        if (self == nullptr || lv_event_get_code(e) != LV_EVENT_CLICKED) {
            return;
        }
        self->manual_secured_ = !self->manual_secured_;
        if (self->manual_sec_lbl_ != nullptr) {
            lv_label_set_text(self->manual_sec_lbl_, self->manual_secured_ ? "Bảo mật: WPA2" : "Bảo mật: Mở (Open)");
        }
        self->keyboard_.SetConfirmText(self->manual_secured_ ? "Tiếp" : "Kết nối");
    }, LV_EVENT_CLICKED, this);

    manual_ta_ = lv_textarea_create(view_);
    lv_obj_set_size(manual_ta_, 316, 44);
    lv_obj_set_pos(manual_ta_, 75, 80);
    lv_textarea_set_one_line(manual_ta_, true);
    lv_textarea_set_max_length(manual_ta_, 32);
    lv_textarea_set_password_mode(manual_ta_, false);
    lv_textarea_set_placeholder_text(manual_ta_, "Tên mạng (SSID)...");
    lv_obj_set_style_bg_color(manual_ta_, lv_color_hex(nemo_ui::card), 0);
    lv_obj_set_style_text_color(manual_ta_, lv_color_hex(nemo_ui::text), 0);
    lv_obj_set_style_text_font(manual_ta_, text_sm, 0);
    lv_obj_set_style_radius(manual_ta_, 12, 0);
    lv_obj_set_style_border_width(manual_ta_, 1, 0);
    lv_obj_set_style_border_color(manual_ta_, lv_color_hex(nemo_ui::edge), 0);
    lv_obj_set_style_pad_ver(manual_ta_, 10, 0);

    keyboard_.Create(view_, manual_ta_, fonts_, manual_secured_ ? "Tiếp" : "Kết nối", "Quay lại");
    keyboard_.SetCallbacks(
        [this]() {
            if (manual_ta_ == nullptr) return;
            const char* txt = lv_textarea_get_text(manual_ta_);
            if (txt == nullptr || txt[0] == '\0') return;
            std::snprintf(selected_ssid_, sizeof(selected_ssid_), "%s", txt);
            selected_channel_ = 0U;
            selected_secured_ = manual_secured_;
            selected_is_saved_ = false;
            typed_password_[0] = '\0';
            if (manual_secured_) {
                came_from_password_ = true;
                ShowScreen(WifiUiScreen::kPasswordInput);
            } else {
                came_from_password_ = false;
                StartConnectTarget(selected_ssid_, "", 0U, false);
            }
        },
        [this]() { ShowScreen(WifiUiScreen::kScanList); },
        [this]() { UpdateManualConfirmState(); });

    UpdateManualConfirmState();
}

void DeskbotWifiUi::UpdateManualConfirmState() {
    if (manual_ta_ == nullptr) {
        return;
    }
    const char* txt = lv_textarea_get_text(manual_ta_);
    const size_t len = txt ? std::strlen(txt) : 0U;
    keyboard_.SetConfirmEnabled(len >= 1U && len <= 32U);
}

void DeskbotWifiUi::BuildConnectingScreen() {
    const lv_font_t* text_sm = fonts_.text_sm ? fonts_.text_sm : lv_font_get_default();
    const lv_font_t* text_md = fonts_.text_md ? fonts_.text_md : text_sm;
    const lv_font_t* icon_font = fonts_.icon ? fonts_.icon : text_md;

    conn_arc_ = CreateSpinnerArc(view_, 86, 6, nemo_ui::accent, SpinnerAnimExecCb);
    lv_obj_align(conn_arc_, LV_ALIGN_CENTER, 0, -68);

    conn_icon_lbl_ = lv_label_create(view_);
    lv_label_set_text(conn_icon_lbl_, LV_SYMBOL_WIFI);
    lv_obj_set_style_text_font(conn_icon_lbl_, icon_font, 0);
    lv_obj_set_style_text_color(conn_icon_lbl_, lv_color_hex(nemo_ui::highlight), 0);
    lv_obj_align(conn_icon_lbl_, LV_ALIGN_CENTER, 0, -68);

    conn_status_lbl_ = lv_label_create(view_);
    lv_label_set_text(conn_status_lbl_, "Đang kết nối...");
    lv_obj_set_style_text_font(conn_status_lbl_, text_md, 0);
    lv_obj_set_style_text_color(conn_status_lbl_, lv_color_hex(nemo_ui::text), 0);
    lv_obj_align(conn_status_lbl_, LV_ALIGN_CENTER, 0, 8);
    nemo_ui::Enter(conn_status_lbl_, -6);

    conn_detail_lbl_ = lv_label_create(view_);
    lv_label_set_text(conn_detail_lbl_, selected_ssid_);
    lv_obj_set_width(conn_detail_lbl_, 320);
    lv_obj_set_style_text_align(conn_detail_lbl_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(conn_detail_lbl_, text_sm, 0);
    lv_obj_set_style_text_color(conn_detail_lbl_, lv_color_hex(nemo_ui::muted), 0);
    lv_obj_align(conn_detail_lbl_, LV_ALIGN_CENTER, 0, 46);

    conn_cancel_btn_ = CreatePillButton(view_, 144, 46, nemo_ui::control, nemo_ui::edge, "Hủy", text_sm, nemo_ui::text);
    lv_obj_align(conn_cancel_btn_, LV_ALIGN_CENTER, 0, 118);
    lv_obj_add_event_cb(conn_cancel_btn_, [](lv_event_t* e) {
        auto* self = static_cast<DeskbotWifiUi*>(lv_event_get_user_data(e));
        if (self != nullptr && lv_event_get_code(e) == LV_EVENT_CLICKED) {
            if (self->backend_ != nullptr) {
                self->backend_->RequestCancelConnect();
            }
            self->ShowScreen(WifiUiScreen::kScanList);
        }
    }, LV_EVENT_CLICKED, this);

    if (snapshot_.phase == WifiUiPhase::kConnected) ShowConnected();
}

void DeskbotWifiUi::ShowConnected() {
    if (conn_arc_ != nullptr) {
        lv_anim_delete(conn_arc_, nullptr);
        lv_arc_set_angles(conn_arc_, 0, 360);
        lv_obj_set_style_arc_color(conn_arc_, lv_color_hex(nemo_ui::good), LV_PART_INDICATOR);
    }
    lv_label_set_text(conn_icon_lbl_, LV_SYMBOL_OK);
    lv_obj_set_style_text_color(conn_icon_lbl_, lv_color_hex(nemo_ui::good), 0);
    nemo_ui::Text(conn_status_lbl_, "Đã kết nối");
    nemo_ui::Enter(conn_icon_lbl_);
    char msg[80]{};
    std::snprintf(msg, sizeof(msg), "%s\nIP: %s",
                  snapshot_.target_ssid[0] ? snapshot_.target_ssid : selected_ssid_,
                  snapshot_.connected_ip[0] ? snapshot_.connected_ip : "OK");
    lv_label_set_text(conn_detail_lbl_, msg);
    if (conn_cancel_btn_ != nullptr) {
        lv_obj_add_flag(conn_cancel_btn_, LV_OBJ_FLAG_HIDDEN);
    }
}

void DeskbotWifiUi::BuildErrorScreen() {
    const lv_font_t* text_sm = fonts_.text_sm ? fonts_.text_sm : lv_font_get_default();
    const lv_font_t* text_md = fonts_.text_md ? fonts_.text_md : text_sm;
    const lv_font_t* icon_font = fonts_.icon ? fonts_.icon : text_md;

    lv_obj_t* icon = lv_label_create(view_);
    lv_label_set_text(icon, LV_SYMBOL_WARNING);
    lv_obj_set_style_text_font(icon, icon_font, 0);
    lv_obj_set_style_text_color(icon, lv_color_hex(nemo_ui::error), 0);
    lv_obj_align(icon, LV_ALIGN_CENTER, 0, -96);

    lv_obj_t* title = lv_label_create(view_);
    lv_label_set_text(title, "Không thể kết nối");
    lv_obj_set_style_text_font(title, text_md, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(nemo_ui::text), 0);
    lv_obj_align(title, LV_ALIGN_CENTER, 0, -56);
    nemo_ui::Enter(title, -6);

    lv_obj_t* msg = lv_label_create(view_);
    lv_label_set_text(msg, ErrorToVietnamese(snapshot_.last_error));
    lv_obj_set_width(msg, 320);
    lv_obj_set_style_text_align(msg, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(msg, text_sm, 0);
    lv_obj_set_style_text_color(msg, lv_color_hex(nemo_ui::error), 0);
    lv_obj_align(msg, LV_ALIGN_CENTER, 0, 2);

    const bool can_retry_pass = came_from_password_ && selected_secured_ &&
                                (snapshot_.last_error != WifiConnectError::kEnterpriseUnsupported);
    if (can_retry_pass) {
        err_retry_btn_ = CreatePillButton(view_, 144, 46, nemo_ui::accent, nemo_ui::highlight, "Nhập lại", text_sm, nemo_ui::ink);
        lv_obj_set_pos(err_retry_btn_, 82, 320);
        lv_obj_add_event_cb(err_retry_btn_, [](lv_event_t* e) {
            auto* self = static_cast<DeskbotWifiUi*>(lv_event_get_user_data(e));
            if (self != nullptr && lv_event_get_code(e) == LV_EVENT_CLICKED) {
                self->RetryPasswordForTest();
            }
        }, LV_EVENT_CLICKED, this);

        lv_obj_t* list_btn = CreatePillButton(view_, 144, 46, nemo_ui::control, nemo_ui::edge, "Chọn lại", text_sm, nemo_ui::text);
        lv_obj_set_pos(list_btn, 240, 320);
        lv_obj_add_event_cb(list_btn, [](lv_event_t* e) {
            auto* self = static_cast<DeskbotWifiUi*>(lv_event_get_user_data(e));
            if (self != nullptr && lv_event_get_code(e) == LV_EVENT_CLICKED) {
                self->BackToListForTest();
            }
        }, LV_EVENT_CLICKED, this);
    } else {
        lv_obj_t* list_btn = CreatePillButton(view_, 180, 46, nemo_ui::accent, nemo_ui::highlight, "Chọn mạng khác", text_sm, nemo_ui::ink);
        lv_obj_set_pos(list_btn, (466 - 180) / 2, 320);
        lv_obj_add_event_cb(list_btn, [](lv_event_t* e) {
            auto* self = static_cast<DeskbotWifiUi*>(lv_event_get_user_data(e));
            if (self != nullptr && lv_event_get_code(e) == LV_EVENT_CLICKED) {
                self->BackToListForTest();
            }
        }, LV_EVENT_CLICKED, this);
    }
}

void DeskbotWifiUi::BuildSavedListScreen() {
    const lv_font_t* text_sm = fonts_.text_sm ? fonts_.text_sm : lv_font_get_default();
    const lv_font_t* text_md = fonts_.text_md ? fonts_.text_md : text_sm;
    const lv_font_t* icon_font = fonts_.icon ? fonts_.icon : text_sm;

    lv_obj_t* title = lv_label_create(view_);
    lv_label_set_text(title, "Mạng đã lưu");
    lv_obj_set_style_text_font(title, text_md, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(nemo_ui::text), 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 24);
    nemo_ui::Enter(title, -6);

    lv_obj_t* back_btn = CreatePillButton(view_, 106, 36, nemo_ui::control, nemo_ui::pressed, "Quay lại", text_sm, nemo_ui::secondary);
    lv_obj_set_pos(back_btn, (466 - 106) / 2, 368);
    lv_obj_add_event_cb(back_btn, [](lv_event_t* e) {
        auto* self = static_cast<DeskbotWifiUi*>(lv_event_get_user_data(e));
        if (self != nullptr && lv_event_get_code(e) == LV_EVENT_CLICKED) {
            self->ShowScreen(WifiUiScreen::kScanList);
        }
    }, LV_EVENT_CLICKED, this);

    saved_list_cont_ = lv_obj_create(view_);
    lv_obj_remove_style_all(saved_list_cont_);
    lv_obj_set_size(saved_list_cont_, 344, 286);
    lv_obj_set_pos(saved_list_cont_, (466 - 344) / 2, 70);
    lv_obj_set_flex_flow(saved_list_cont_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(saved_list_cont_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(saved_list_cont_, 8, 0);
    lv_obj_set_style_pad_ver(saved_list_cont_, 6, 0);
    lv_obj_set_scrollbar_mode(saved_list_cont_, LV_SCROLLBAR_MODE_OFF);
    (void)icon_font;

    RebuildSavedList();
}

void DeskbotWifiUi::RebuildSavedList() {
    if (saved_list_cont_ == nullptr) {
        return;
    }
    const lv_font_t* text_sm = fonts_.text_sm ? fonts_.text_sm : lv_font_get_default();
    const lv_font_t* icon_font = fonts_.icon ? fonts_.icon : text_sm;
    lv_obj_clean(saved_list_cont_);

    if (snapshot_.saved_count == 0U) {
        lv_obj_t* empty = lv_label_create(saved_list_cont_);
        lv_label_set_text(empty, "Chưa có mạng WiFi nào được lưu.");
        lv_obj_set_style_text_font(empty, text_sm, 0);
        lv_obj_set_style_text_color(empty, lv_color_hex(nemo_ui::muted), 0);
        return;
    }

    for (uint8_t i = 0; i < snapshot_.saved_count; ++i) {
        const auto& s = snapshot_.saved_list[i];
        lv_obj_t* row = lv_obj_create(saved_list_cont_);
        lv_obj_remove_style_all(row);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(row, 326, 52);
        lv_obj_set_style_radius(row, 14, 0);
        lv_obj_set_style_bg_color(row, lv_color_hex(nemo_ui::card), 0);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(row, 1, 0);
        lv_obj_set_style_border_color(row, lv_color_hex(i == 0 ? nemo_ui::accent : nemo_ui::edge), 0);
        lv_obj_set_style_pad_hor(row, 10, 0);

        lv_obj_t* lbl = lv_label_create(row);
        lv_label_set_text(lbl, s.ssid);
        lv_obj_set_width(lbl, 168);
        lv_label_set_long_mode(lbl, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_font(lbl, text_sm, 0);
        lv_obj_set_style_text_color(lbl, lv_color_hex(nemo_ui::text), 0);
        lv_obj_align(lbl, LV_ALIGN_LEFT_MID, 0, 0);

        if (i > 0U) {
            lv_obj_t* prio_btn = CreatePillButton(row, 74, 34, 0x1B2B40, 0x294466, "Ưu tiên", text_sm, nemo_ui::highlight);
            lv_obj_align(prio_btn, LV_ALIGN_RIGHT_MID, -44, 0);
            lv_obj_set_user_data(prio_btn, reinterpret_cast<void*>(static_cast<intptr_t>(s.index)));
            lv_obj_add_event_cb(prio_btn, [](lv_event_t* e) {
                auto* self = static_cast<DeskbotWifiUi*>(lv_event_get_user_data(e));
                if (self != nullptr && lv_event_get_code(e) == LV_EVENT_CLICKED && self->backend_ != nullptr) {
                    auto* btn = static_cast<lv_obj_t*>(lv_event_get_target(e));
                    const int idx = static_cast<int>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(btn)));
                    self->backend_->RequestSetDefaultSaved(idx);
                }
            }, LV_EVENT_CLICKED, this);
        } else {
            lv_obj_t* def_lbl = lv_label_create(row);
            lv_label_set_text(def_lbl, "Mặc định");
            lv_obj_set_style_text_font(def_lbl, text_sm, 0);
            lv_obj_set_style_text_color(def_lbl, lv_color_hex(nemo_ui::good), 0);
            lv_obj_align(def_lbl, LV_ALIGN_RIGHT_MID, -46, 0);
        }

        lv_obj_t* del_btn = CreatePillButton(row, 36, 34, 0x331B22, 0x522834, LV_SYMBOL_TRASH, icon_font, nemo_ui::error);
        lv_obj_align(del_btn, LV_ALIGN_RIGHT_MID, 0, 0);
        lv_obj_set_user_data(del_btn, reinterpret_cast<void*>(static_cast<intptr_t>(s.index)));
        lv_obj_add_event_cb(del_btn, [](lv_event_t* e) {
            auto* self = static_cast<DeskbotWifiUi*>(lv_event_get_user_data(e));
            if (self != nullptr && lv_event_get_code(e) == LV_EVENT_CLICKED && self->backend_ != nullptr) {
                auto* btn = static_cast<lv_obj_t*>(lv_event_get_target(e));
                const int idx = static_cast<int>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(btn)));
                self->backend_->RequestRemoveSaved(idx);
            }
        }, LV_EVENT_CLICKED, this);
    }
}

void DeskbotWifiUi::UpdateApQr(const char* ssid) {
    if (!qr_obj_) return;
    if (!ssid[0]) {
        lv_obj_add_flag(qr_obj_, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    if (std::strcmp(qr_ssid_, ssid) == 0) return;
    char escaped[65]{};
    size_t len = 0;
    for (const char* p = ssid; *p && len + 2 < sizeof(escaped); ++p) {
        if (std::strchr("\\;,:\"", *p)) escaped[len++] = '\\';
        escaped[len++] = *p;
    }
    char payload[88]{};
    std::snprintf(payload, sizeof(payload), "WIFI:T:nopass;S:%s;;", escaped);
#ifdef ESP_PLATFORM
    uint8_t temp[212]{};
    if (!qrcodegen_encodeText(payload, temp, ap_qr_, 1, 1, 6, -1, true)) {
        lv_obj_add_flag(qr_obj_, LV_OBJ_FLAG_HIDDEN);
        return;
    }
#elif LV_USE_QRCODE
    lv_qrcode_update(qr_obj_, payload, std::strlen(payload));
#endif
    std::snprintf(qr_ssid_, sizeof(qr_ssid_), "%s", ssid);
    lv_obj_remove_flag(qr_obj_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_invalidate(qr_obj_);
}

void DeskbotWifiUi::BuildFallbackApScreen() {
    const lv_font_t* text_sm = fonts_.text_sm ? fonts_.text_sm : lv_font_get_default();
    const lv_font_t* text_md = fonts_.text_md ? fonts_.text_md : text_sm;

    lv_obj_t* title = lv_label_create(view_);
    lv_label_set_text(title, "Dùng điện thoại");
    lv_obj_set_style_text_font(title, text_md, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(nemo_ui::text), 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 26);
    nemo_ui::Enter(title, -6);

    const char* ap_ssid = snapshot_.fallback_ap_ssid[0] ? snapshot_.fallback_ap_ssid : "Đang mở Wi-Fi...";
    const char* ap_url = snapshot_.fallback_ap_url[0] ? snapshot_.fallback_ap_url : "http://192.168.4.1";

#if defined(ESP_PLATFORM) || LV_USE_QRCODE
    lv_obj_t* qr_wrap = lv_obj_create(view_);
    lv_obj_remove_style_all(qr_wrap);
    lv_obj_clear_flag(qr_wrap, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(qr_wrap, 192, 192);
    lv_obj_set_pos(qr_wrap, (466 - 192) / 2, 56);
    lv_obj_set_style_bg_color(qr_wrap, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_opa(qr_wrap, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(qr_wrap, 12, 0);

#ifdef ESP_PLATFORM
    qr_obj_ = qr_wrap;
    lv_obj_add_event_cb(qr_obj_, [](lv_event_t* e) {
        auto* self = static_cast<DeskbotWifiUi*>(lv_event_get_user_data(e));
        nemo_ui::DrawQr(e, self->ap_qr_);
    }, LV_EVENT_DRAW_MAIN, this);
#else
    qr_obj_ = lv_qrcode_create(qr_wrap);
    lv_qrcode_set_size(qr_obj_, 144);
    lv_qrcode_set_dark_color(qr_obj_, lv_color_hex(0x000000));
    lv_qrcode_set_light_color(qr_obj_, lv_color_hex(0xFFFFFF));
    lv_obj_center(qr_obj_);

#endif
    UpdateApQr(snapshot_.fallback_ap_ssid);

    ap_ssid_lbl_ = lv_label_create(view_);
    char buf1[64]{};
    std::snprintf(buf1, sizeof(buf1), "1. Kết nối: %s", ap_ssid);
    lv_label_set_text(ap_ssid_lbl_, buf1);
    lv_obj_set_style_text_font(ap_ssid_lbl_, text_sm, 0);
    lv_obj_set_style_text_color(ap_ssid_lbl_, lv_color_hex(nemo_ui::highlight), 0);
    lv_obj_align(ap_ssid_lbl_, LV_ALIGN_TOP_MID, 0, 256);

    ap_url_lbl_ = lv_label_create(view_);
    char buf2[64]{};
    std::snprintf(buf2, sizeof(buf2), "2. Truy cập: %s", ap_url);
    lv_label_set_text(ap_url_lbl_, buf2);
    lv_obj_set_style_text_font(ap_url_lbl_, text_sm, 0);
    lv_obj_set_style_text_color(ap_url_lbl_, lv_color_hex(nemo_ui::secondary), 0);
    lv_obj_align(ap_url_lbl_, LV_ALIGN_TOP_MID, 0, 286);
#else
    const lv_font_t* icon_font = fonts_.icon ? fonts_.icon : text_md;
    lv_obj_t* card = lv_obj_create(view_);
    lv_obj_remove_style_all(card);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(card, 320, 210);
    lv_obj_set_pos(card, (466 - 320) / 2, 96);
    lv_obj_set_style_bg_color(card, lv_color_hex(nemo_ui::card), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(card, 18, 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(nemo_ui::highlight), 0);
    lv_obj_set_style_pad_all(card, 16, 0);

    lv_obj_t* ap_ic = lv_label_create(card);
    lv_label_set_text(ap_ic, LV_SYMBOL_WIFI);
    lv_obj_set_style_text_font(ap_ic, icon_font, 0);
    lv_obj_set_style_text_color(ap_ic, lv_color_hex(nemo_ui::highlight), 0);
    lv_obj_align(ap_ic, LV_ALIGN_TOP_MID, 0, 4);

    ap_ssid_lbl_ = lv_label_create(card);
    char buf1[64]{};
    std::snprintf(buf1, sizeof(buf1), "1. Kết nối: %s", ap_ssid);
    lv_label_set_text(ap_ssid_lbl_, buf1);
    lv_obj_set_width(ap_ssid_lbl_, 284);
    lv_obj_set_style_text_align(ap_ssid_lbl_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(ap_ssid_lbl_, text_sm, 0);
    lv_obj_set_style_text_color(ap_ssid_lbl_, lv_color_hex(nemo_ui::highlight), 0);
    lv_obj_align(ap_ssid_lbl_, LV_ALIGN_TOP_MID, 0, 42);

    ap_url_lbl_ = lv_label_create(card);
    char buf2[64]{};
    std::snprintf(buf2, sizeof(buf2), "2. Truy cập: %s", ap_url);
    lv_label_set_text(ap_url_lbl_, buf2);
    lv_obj_set_width(ap_url_lbl_, 284);
    lv_obj_set_style_text_align(ap_url_lbl_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(ap_url_lbl_, text_sm, 0);
    lv_obj_set_style_text_color(ap_url_lbl_, lv_color_hex(nemo_ui::text), 0);
    lv_obj_align(ap_url_lbl_, LV_ALIGN_TOP_MID, 0, 86);

    lv_obj_t* step3 = lv_label_create(card);
    lv_label_set_text(step3, "3. Nhập WiFi rồi chờ tự kết nối");
    lv_obj_set_width(step3, 284);
    lv_obj_set_style_text_align(step3, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(step3, text_sm, 0);
    lv_obj_set_style_text_color(step3, lv_color_hex(nemo_ui::muted), 0);
    lv_obj_align(step3, LV_ALIGN_TOP_MID, 0, 134);
#endif

    lv_obj_t* back_btn = CreatePillButton(view_, 168, 46, nemo_ui::control, nemo_ui::edge, "Quay lại", text_sm, nemo_ui::text);
    lv_obj_set_pos(back_btn, (466 - 168) / 2, 344);
    lv_obj_add_event_cb(back_btn, [](lv_event_t* e) {
        auto* self = static_cast<DeskbotWifiUi*>(lv_event_get_user_data(e));
        if (self != nullptr && lv_event_get_code(e) == LV_EVENT_CLICKED) {
            if (self->backend_ != nullptr) {
                self->backend_->RequestStopFallbackAp();
            }
            self->ShowScreen(WifiUiScreen::kScanList);
        }
    }, LV_EVENT_CLICKED, this);
}

void DeskbotWifiUi::StartConnectTarget(const char* ssid, const char* password, uint8_t channel, bool use_saved) {
    auto_close_armed_ = false;
    if (backend_ != nullptr) {
        backend_->RequestConnect(ssid, password, channel, use_saved);
    }
    ShowScreen(WifiUiScreen::kConnecting);
}

void DeskbotWifiUi::SyncFromSnapshot() {
    if (root_ == nullptr) {
        return;
    }

    if (snapshot_.phase != WifiUiPhase::kConnected) auto_close_armed_ = false;
    switch (snapshot_.phase) {
        case WifiUiPhase::kScanning:
        case WifiUiPhase::kScanReady:
            if (screen_ == WifiUiScreen::kScanList) {
                RebuildScanList();
            } else if (screen_ == WifiUiScreen::kSavedList) {
                RebuildSavedList();
            }
            break;

        case WifiUiPhase::kConnecting:
            if (screen_ != WifiUiScreen::kConnecting) {
                ShowScreen(WifiUiScreen::kConnecting);
            }
            break;

        case WifiUiPhase::kConnected:
            if (screen_ != WifiUiScreen::kConnecting) {
                ShowScreen(WifiUiScreen::kConnecting);
            } else {
                ShowConnected();
            }
            if (!auto_close_armed_) {
                auto_close_armed_ = true;
                auto_close_at_ms_ = lv_tick_get() + 1100U;
            }
            break;

        case WifiUiPhase::kFailed:
            if (screen_ != WifiUiScreen::kError) {
                ShowScreen(WifiUiScreen::kError);
            }
            break;

        case WifiUiPhase::kFallbackAp:
            if (screen_ == WifiUiScreen::kFallbackAp) {
                if (ap_ssid_lbl_ != nullptr && snapshot_.fallback_ap_ssid[0] != '\0') {
                    char buf1[64]{};
                    std::snprintf(buf1, sizeof(buf1), "1. Kết nối: %s", snapshot_.fallback_ap_ssid);
                    lv_label_set_text(ap_ssid_lbl_, buf1);
                }
                if (ap_url_lbl_ != nullptr && snapshot_.fallback_ap_url[0] != '\0') {
                    char buf2[64]{};
                    std::snprintf(buf2, sizeof(buf2), "2. Truy cập: %s", snapshot_.fallback_ap_url);
                    lv_label_set_text(ap_url_lbl_, buf2);
                }
#if defined(ESP_PLATFORM) || LV_USE_QRCODE
                if (qr_obj_ != nullptr && snapshot_.fallback_ap_ssid[0] != '\0') {
                    UpdateApQr(snapshot_.fallback_ap_ssid);
                }
#endif
            }
            break;

        case WifiUiPhase::kClosed:
        default:
            break;
    }
}

void DeskbotWifiUi::PollTimerCb(lv_timer_t* timer) {
    auto* self = static_cast<DeskbotWifiUi*>(lv_timer_get_user_data(timer));
    if (self != nullptr) {
        self->PollNowForTest();
    }
}

void DeskbotWifiUi::PollNowForTest() {
    if (root_ == nullptr) {
        return;
    }
    if (backend_ != nullptr && backend_->PollSnapshot(last_gen_, snapshot_)) {
        last_gen_ = snapshot_.generation;
        SyncFromSnapshot();
    }
    if (auto_close_armed_ && static_cast<int32_t>(lv_tick_get() - auto_close_at_ms_) >= 0) {
        auto_close_armed_ = false;
        if (backend_ != nullptr && !exit_notified_) {
            exit_notified_ = true;
            backend_->RequestExit(true);
        }
        auto cb = std::move(on_closed_);
        on_closed_ = nullptr;
        Close();
        if (cb) cb(true);
    }
}

void DeskbotWifiUi::OpenManualSsidForTest() {
    ShowScreen(WifiUiScreen::kManualSsid);
}

void DeskbotWifiUi::OpenSavedListForTest() {
    ShowScreen(WifiUiScreen::kSavedList);
}

void DeskbotWifiUi::OpenFallbackApForTest() {
    if (backend_ != nullptr) {
        backend_->RequestStartFallbackAp();
    }
    ShowScreen(WifiUiScreen::kFallbackAp);
}

void DeskbotWifiUi::RetryPasswordForTest() {
    ShowScreen(WifiUiScreen::kPasswordInput);
}

void DeskbotWifiUi::BackToListForTest() {
    if (backend_ != nullptr) {
        backend_->RequestScan();
    }
    ShowScreen(WifiUiScreen::kScanList);
}

} // namespace deskbot
