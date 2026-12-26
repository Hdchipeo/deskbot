#include "deskbot_nemo_ui.h"
#include "deskbot_imu_monitor_ui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace deskbot {

namespace {

constexpr int32_t kDialSizePx = 100;
constexpr int32_t kDialCenterOffset = kDialSizePx / 2;
constexpr int32_t kBubbleSizePx = 16;
constexpr float kMaxBubbleOffsetPx = 34.0f;
constexpr float kGravityHighlightThresholdG = 0.75f;

void StyleAxisCard(lv_obj_t* card, lv_obj_t* val_lbl, bool gravity_dominant) {
    if (card == nullptr || val_lbl == nullptr) {
        return;
    }
    if (gravity_dominant) {
        lv_obj_set_style_bg_color(card, lv_color_hex(nemo_ui::online), 0);
        lv_obj_set_style_border_color(card, lv_color_hex(nemo_ui::good), 0);
        lv_obj_set_style_text_color(val_lbl, lv_color_hex(nemo_ui::good), 0);
    } else {
        lv_obj_set_style_bg_color(card, lv_color_hex(nemo_ui::card), 0);
        lv_obj_set_style_border_color(card, lv_color_hex(nemo_ui::edge), 0);
        lv_obj_set_style_text_color(val_lbl, lv_color_hex(nemo_ui::text), 0);
    }
}

void CreateAxisCard(lv_obj_t* parent,
                    int32_t x,
                    int32_t y,
                    const char* title,
                    const lv_font_t* font_sm,
                    lv_obj_t*& out_card,
                    lv_obj_t*& out_val_lbl) {
    out_card = lv_obj_create(parent);
    lv_obj_remove_style_all(out_card);
    lv_obj_clear_flag(out_card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(out_card, 108, 56);
    lv_obj_set_pos(out_card, x, y);
    lv_obj_set_style_bg_color(out_card, lv_color_hex(nemo_ui::card), 0);
    lv_obj_set_style_bg_opa(out_card, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(out_card, 12, 0);
    lv_obj_set_style_border_width(out_card, 1, 0);
    lv_obj_set_style_border_color(out_card, lv_color_hex(nemo_ui::edge), 0);

    lv_obj_t* title_lbl = lv_label_create(out_card);
    lv_label_set_text(title_lbl, title);
    lv_obj_set_style_text_font(title_lbl, font_sm, 0);
    lv_obj_set_style_text_color(title_lbl, lv_color_hex(nemo_ui::muted), 0);
    lv_obj_align(title_lbl, LV_ALIGN_TOP_MID, 0, 5);

    out_val_lbl = lv_label_create(out_card);
    lv_label_set_text(out_val_lbl, "+0.00g");
    lv_obj_set_style_text_font(out_val_lbl, font_sm, 0);
    lv_obj_set_style_text_color(out_val_lbl, lv_color_hex(nemo_ui::text), 0);
    lv_obj_align(out_val_lbl, LV_ALIGN_BOTTOM_MID, 0, -6);
}

} // namespace

void DeskbotImuMonitorUi::Open(lv_obj_t* parent,
                               const DeskbotUiFonts& fonts,
                               const IImuMonitorCallbacks& callbacks) {
    Close();
    if (parent == nullptr) {
        return;
    }

    fonts_ = fonts;
    cbs_ = callbacks;
    last_snap_ = ImuLiveSnapshot{};

    const lv_font_t* text_sm = fonts_.text_sm ? fonts_.text_sm : lv_font_get_default();
    const lv_font_t* text_md = fonts_.text_md ? fonts_.text_md : text_sm;

    root_ = lv_obj_create(parent);
    lv_obj_remove_style_all(root_);
    lv_obj_clear_flag(root_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(root_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(root_, 466, 466);
    lv_obj_set_pos(root_, 0, 0);
    lv_obj_set_style_bg_color(root_, lv_color_hex(nemo_ui::canvas), 0);
    lv_obj_set_style_bg_opa(root_, LV_OPA_COVER, 0);

    // Header (y=22..68, safe inside R_safe=222)
    lv_obj_t* title_lbl = lv_label_create(root_);
    lv_label_set_text(title_lbl, cbs_.automatic ? "IMU và servo" : "Cảm biến IMU");
    lv_obj_set_style_text_font(title_lbl, text_md, 0);
    lv_obj_set_style_text_color(title_lbl, lv_color_hex(nemo_ui::text), 0);
    lv_obj_align(title_lbl, LV_ALIGN_TOP_MID, 0, 22);

    status_lbl_ = lv_label_create(root_);
    lv_label_set_text(status_lbl_, "QMI8658: Đang đọc...");
    lv_obj_set_style_text_font(status_lbl_, text_sm, 0);
    lv_obj_set_style_text_color(status_lbl_, lv_color_hex(nemo_ui::muted), 0);
    lv_obj_align(status_lbl_, LV_ALIGN_TOP_MID, 0, 48);

    // Circular spirit-level reticle (y=74..174, 100x100 px)
    lv_obj_t* dial = lv_obj_create(root_);
    lv_obj_remove_style_all(dial);
    lv_obj_clear_flag(dial, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(dial, kDialSizePx, kDialSizePx);
    lv_obj_set_pos(dial, (466 - kDialSizePx) / 2, 74);
    lv_obj_set_style_radius(dial, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(dial, lv_color_hex(nemo_ui::card), 0);
    lv_obj_set_style_bg_opa(dial, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(dial, 2, 0);
    lv_obj_set_style_border_color(dial, lv_color_hex(nemo_ui::edge), 0);

    lv_obj_t* h_line = lv_obj_create(dial);
    lv_obj_remove_style_all(h_line);
    lv_obj_set_size(h_line, kDialSizePx - 14, 1);
    lv_obj_set_style_bg_color(h_line, lv_color_hex(nemo_ui::track), 0);
    lv_obj_set_style_bg_opa(h_line, LV_OPA_COVER, 0);
    lv_obj_center(h_line);

    lv_obj_t* v_line = lv_obj_create(dial);
    lv_obj_remove_style_all(v_line);
    lv_obj_set_size(v_line, 1, kDialSizePx - 14);
    lv_obj_set_style_bg_color(v_line, lv_color_hex(nemo_ui::track), 0);
    lv_obj_set_style_bg_opa(v_line, LV_OPA_COVER, 0);
    lv_obj_center(v_line);

    lv_obj_t* center_ring = lv_obj_create(dial);
    lv_obj_remove_style_all(center_ring);
    lv_obj_set_size(center_ring, 24, 24);
    lv_obj_set_style_radius(center_ring, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(center_ring, 1, 0);
    lv_obj_set_style_border_color(center_ring, lv_color_hex(nemo_ui::track), 0);
    lv_obj_center(center_ring);

    bubble_dot_ = lv_obj_create(dial);
    lv_obj_remove_style_all(bubble_dot_);
    lv_obj_set_size(bubble_dot_, kBubbleSizePx, kBubbleSizePx);
    lv_obj_set_style_radius(bubble_dot_, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(bubble_dot_, lv_color_hex(nemo_ui::good), 0);
    lv_obj_set_style_bg_opa(bubble_dot_, LV_OPA_COVER, 0);
    lv_obj_set_pos(bubble_dot_,
                   kDialCenterOffset - (kBubbleSizePx / 2),
                   kDialCenterOffset - (kBubbleSizePx / 2));

    // Three axis readout cards (y=182..238, total width = 340 px -> x=63)
    CreateAxisCard(root_, 63, 182, "AX", text_sm, ax_card_, ax_val_lbl_);
    CreateAxisCard(root_, 179, 182, "AY", text_sm, ay_card_, ay_val_lbl_);
    CreateAxisCard(root_, 295, 182, "AZ", text_sm, az_card_, az_val_lbl_);

    // Telemetry card (y=246..336, 340x90 px -> x=63)
    lv_obj_t* info_card = lv_obj_create(root_);
    lv_obj_remove_style_all(info_card);
    lv_obj_clear_flag(info_card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(info_card, 340, 90);
    lv_obj_set_pos(info_card, 63, 246);
    lv_obj_set_style_bg_color(info_card, lv_color_hex(nemo_ui::card), 0);
    lv_obj_set_style_bg_opa(info_card, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(info_card, 14, 0);
    lv_obj_set_style_border_width(info_card, 1, 0);
    lv_obj_set_style_border_color(info_card, lv_color_hex(nemo_ui::edge), 0);
    lv_obj_set_style_pad_hor(info_card, 12, 0);
    lv_obj_set_style_pad_ver(info_card, 8, 0);

    gyro_lbl_ = lv_label_create(info_card);
    lv_label_set_text(gyro_lbl_, "G: +0.0 / +0.0 / +0.0 dps");
    lv_obj_set_style_text_font(gyro_lbl_, text_sm, 0);
    lv_obj_set_style_text_color(gyro_lbl_, lv_color_hex(nemo_ui::secondary), 0);
    lv_obj_set_pos(gyro_lbl_, 0, 2);

    pose_lbl_ = lv_label_create(info_card);
    lv_label_set_text(pose_lbl_, "P: +0.0°   R: +0.0°   0.0°C");
    lv_obj_set_style_text_font(pose_lbl_, text_sm, 0);
    lv_obj_set_style_text_color(pose_lbl_, lv_color_hex(nemo_ui::highlight), 0);
    lv_obj_set_pos(pose_lbl_, 0, 26);

    event_lbl_ = lv_label_create(info_card);
    lv_label_set_text(event_lbl_, "Sự kiện: none");
    lv_obj_set_style_text_font(event_lbl_, text_sm, 0);
    lv_obj_set_style_text_color(event_lbl_, lv_color_hex(nemo_ui::warn), 0);
    lv_obj_set_pos(event_lbl_, 0, 50);

    for (auto* label : {gyro_lbl_, pose_lbl_, event_lbl_}) {
        lv_obj_set_width(label, 314);
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    }

    // Bottom action row (y=354..400, total width = 260 px -> x=103)
    cal_btn_ = lv_button_create(root_);
    nemo_ui::Button(cal_btn_);
    lv_obj_set_size(cal_btn_, 140, 46);
    lv_obj_set_pos(cal_btn_, 103, 354);
    lv_obj_set_style_radius(cal_btn_, 23, 0);
    lv_obj_set_style_bg_color(cal_btn_, lv_color_hex(nemo_ui::accent), 0);
    lv_obj_set_style_bg_color(cal_btn_, lv_color_hex(nemo_ui::highlight), LV_STATE_PRESSED);
    lv_obj_set_style_border_width(cal_btn_, 1, 0);
    lv_obj_set_style_border_color(cal_btn_, lv_color_hex(nemo_ui::highlight), 0);
    lv_obj_set_style_border_color(cal_btn_, lv_color_hex(nemo_ui::edge), LV_STATE_DISABLED);
    lv_obj_add_event_cb(cal_btn_, CalibrateBtnEventCb, LV_EVENT_CLICKED, this);

    cal_btn_lbl_ = lv_label_create(cal_btn_);
    lv_label_set_text(cal_btn_lbl_, "Hiệu chuẩn");
    lv_obj_set_style_text_font(cal_btn_lbl_, text_sm, 0);
    lv_obj_set_style_text_color(cal_btn_lbl_, lv_color_hex(nemo_ui::ink), 0);
    lv_obj_center(cal_btn_lbl_);

    close_btn_ = lv_button_create(root_);
    nemo_ui::Button(close_btn_);
    lv_obj_set_size(close_btn_, 108, 46);
    lv_obj_set_pos(close_btn_, 255, 354);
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

    if (cbs_.on_servo_limits || cbs_.automatic) {
        guide_ = lv_obj_create(root_);
        lv_obj_remove_style_all(guide_);
        lv_obj_remove_flag(guide_, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(guide_, 340, 164);
        lv_obj_set_pos(guide_, 63, 76);
        lv_obj_set_style_bg_color(guide_, lv_color_hex(nemo_ui::card), 0);
        lv_obj_set_style_bg_opa(guide_, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(guide_, 18, 0);
        guidance_ = lv_label_create(guide_);
        lv_obj_set_width(guidance_, 320);
        lv_obj_set_style_text_align(guidance_, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(guidance_, text_sm, 0);
        lv_obj_set_style_text_color(guidance_, lv_color_white(), 0);
        lv_obj_align(guidance_, LV_ALIGN_TOP_MID, 0, 18);
        measurement_ = lv_label_create(guide_);
        lv_obj_set_style_text_font(measurement_, text_sm, 0);
        lv_obj_set_style_text_color(measurement_, lv_color_hex(nemo_ui::good), 0);
        lv_obj_align(measurement_, LV_ALIGN_BOTTOM_MID, 0, -18);
        lv_obj_add_flag(guide_, LV_OBJ_FLAG_HIDDEN);
        servo_btn_ = lv_button_create(root_);
        nemo_ui::Button(servo_btn_);
        lv_obj_set_size(servo_btn_, 94, 46);
        lv_obj_set_pos(servo_btn_, 198, 352);
        lv_obj_set_style_radius(servo_btn_, 23, 0);
        lv_obj_set_style_bg_color(servo_btn_, lv_color_hex(nemo_ui::control), 0);
        auto* label = lv_label_create(servo_btn_);
        lv_label_set_text(label, "Servo");
        lv_obj_set_style_text_font(label, text_sm, 0);
        lv_obj_center(label);
        lv_obj_add_event_cb(servo_btn_, [](lv_event_t* ev) {
            auto* self = static_cast<DeskbotImuMonitorUi*>(lv_event_get_user_data(ev));
            if (self->cbs_.on_servo_limits) self->cbs_.on_servo_limits();
        }, LV_EVENT_SHORT_CLICKED, this);
    }
    nemo_ui::Grip(root_, false);
    nemo_ui::Enter(title_lbl, -6);
    PollAndRender();
    poll_timer_ = lv_timer_create(PollTimerCb, 100U, this);
    lv_obj_move_foreground(root_);
}

void DeskbotImuMonitorUi::Close() {
    if (poll_timer_ != nullptr) {
        lv_timer_delete(poll_timer_);
        poll_timer_ = nullptr;
    }
    if (root_ == nullptr) {
        return;
    }
    lv_obj_t* to_delete = root_;
    root_ = nullptr;
    has_snapshot_ = false;
    status_lbl_ = nullptr;
    bubble_dot_ = nullptr;
    ax_card_ = nullptr;
    ay_card_ = nullptr;
    az_card_ = nullptr;
    ax_val_lbl_ = nullptr;
    ay_val_lbl_ = nullptr;
    az_val_lbl_ = nullptr;
    gyro_lbl_ = nullptr;
    pose_lbl_ = nullptr;
    event_lbl_ = nullptr;
    guide_ = guidance_ = measurement_ = servo_btn_ = nullptr;
    cal_btn_ = nullptr;
    cal_btn_lbl_ = nullptr;
    close_btn_ = nullptr;
    lv_obj_delete(to_delete);

    if (cbs_.on_closed) {
        auto cb = std::move(cbs_.on_closed);
        cbs_.on_closed = nullptr;
        cb();
    }
}

void DeskbotImuMonitorUi::PollOnceForTest() {
    if (root_ != nullptr) {
        PollAndRender();
    }
}

void DeskbotImuMonitorUi::TriggerCalibrateForTest() {
    if (root_ != nullptr && cbs_.on_calibrate) {
        cbs_.on_calibrate();
    }
}

void DeskbotImuMonitorUi::TriggerServoForTest() {
    if (servo_btn_ && !lv_obj_has_flag(servo_btn_, LV_OBJ_FLAG_HIDDEN) &&
        !lv_obj_has_state(servo_btn_, LV_STATE_DISABLED)) {
        lv_obj_send_event(servo_btn_, LV_EVENT_SHORT_CLICKED, nullptr);
    }
}

void DeskbotImuMonitorUi::TriggerCloseForTest() {
    Close();
}

void DeskbotImuMonitorUi::PollTimerCb(lv_timer_t* timer) {
    auto* self = static_cast<DeskbotImuMonitorUi*>(lv_timer_get_user_data(timer));
    if (self != nullptr) {
        self->PollAndRender();
    }
}

void DeskbotImuMonitorUi::CalibrateBtnEventCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotImuMonitorUi*>(lv_event_get_user_data(e));
    if (self != nullptr && lv_event_get_code(e) == LV_EVENT_CLICKED && self->cbs_.on_calibrate) {
        self->cbs_.on_calibrate();
    }
}

void DeskbotImuMonitorUi::CloseBtnEventCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotImuMonitorUi*>(lv_event_get_user_data(e));
    if (self != nullptr && lv_event_get_code(e) == LV_EVENT_CLICKED) {
        self->Close();
    }
}

void DeskbotImuMonitorUi::PollAndRender() {
    if (root_ == nullptr || !cbs_.poll_snapshot) {
        return;
    }
    ImuLiveSnapshot snap{};
    if (cbs_.poll_snapshot(snap)) {
        ApplySnapshot(snap);
        last_snap_ = snap;
    }
}

void DeskbotImuMonitorUi::ApplySnapshot(const ImuLiveSnapshot& snap) {
    if (guide_) {
        const bool guided = snap.instruction != nullptr;
        const bool show_servo = !snap.automatic && (!guided || snap.action == nullptr);
        const bool layout_changed = !has_snapshot_ || (last_snap_.instruction != nullptr) != guided ||
                                    (last_snap_.action == nullptr) != (snap.action == nullptr);
        if (snap.automatic) {
            nemo_ui::Text(lv_obj_get_child(close_btn_, 0), snap.calibrating ? "Dừng" : "Đóng");
        }
        if (layout_changed) {
            for (auto* obj : {lv_obj_get_parent(bubble_dot_), ax_card_, ay_card_, az_card_}) {
                lv_obj_set_flag(obj, LV_OBJ_FLAG_HIDDEN, guided);
            }
            lv_obj_set_flag(guide_, LV_OBJ_FLAG_HIDDEN, !guided);
            lv_obj_set_flag(servo_btn_, LV_OBJ_FLAG_HIDDEN, !show_servo);
            lv_obj_set_pos(cal_btn_, show_servo ? 80 : 103, 352);
            lv_obj_set_width(cal_btn_, show_servo ? 112 : 140);
            lv_obj_set_flag(cal_btn_, LV_OBJ_FLAG_HIDDEN, snap.automatic);
            lv_obj_set_pos(close_btn_, snap.automatic ? 179 : (show_servo ? 298 : 255), 352);
            lv_obj_set_width(close_btn_, show_servo ? 86 : 108);
        }
        lv_obj_set_state(cal_btn_, LV_STATE_DISABLED, !snap.ready || !snap.can_confirm);
        lv_obj_set_state(servo_btn_, LV_STATE_DISABLED, !snap.ready || !snap.can_confirm);
        if (layout_changed || last_snap_.can_confirm != snap.can_confirm || last_snap_.ready != snap.ready) {
            lv_obj_set_style_text_color(cal_btn_lbl_, lv_color_hex(
                snap.ready && snap.can_confirm ? nemo_ui::ink : nemo_ui::secondary), 0);
        }
        if (guided) {
            if (last_snap_.instruction != snap.instruction) nemo_ui::Enter(guidance_, 8);
            nemo_ui::Text(guidance_, snap.instruction);
            nemo_ui::Text(measurement_, snap.measurement);
        }
    }
    char buf[72]{};

    if (!has_snapshot_ || last_snap_.ready != snap.ready || last_snap_.error_count != snap.error_count ||
        last_snap_.hint != snap.hint || last_snap_.instruction != snap.instruction || last_snap_.can_confirm != snap.can_confirm) {
        if (snap.ready) {
            const char* status = snap.can_confirm ? "Sẵn sàng" : "Chỉnh góc và giữ yên";
            if (snap.calibrating) status = "Đang đo tư thế";
            if (snap.hint) status = snap.hint;
            if (snap.action && std::strcmp(snap.action, "Lỗi lưu") == 0) status = "Chưa lưu được";
            std::snprintf(buf, sizeof(buf), "%s", snap.instruction ? status : "QMI8658 · Đã kết nối");
            lv_obj_set_style_text_color(status_lbl_, lv_color_hex(snap.instruction && !snap.can_confirm ? nemo_ui::highlight : nemo_ui::good), 0);
        } else {
            std::snprintf(buf, sizeof(buf), "QMI8658: Chưa kết nối (err=%lu)",
                          static_cast<unsigned long>(snap.error_count));
            lv_obj_set_style_text_color(status_lbl_, lv_color_hex(nemo_ui::error), 0);
        }
        nemo_ui::Text(status_lbl_, buf);
    }

    if (!snap.instruction && ax_val_lbl_ != nullptr) {
        std::snprintf(buf, sizeof(buf), "%+.2fg", static_cast<double>(snap.ax_g));
        nemo_ui::Text(ax_val_lbl_, buf);
        const bool dominant = std::fabs(snap.ax_g) >= kGravityHighlightThresholdG;
        if (!has_snapshot_ || last_snap_.instruction || dominant != (std::fabs(last_snap_.ax_g) >= kGravityHighlightThresholdG)) {
            StyleAxisCard(ax_card_, ax_val_lbl_, dominant);
        }
    }
    if (!snap.instruction && ay_val_lbl_ != nullptr) {
        std::snprintf(buf, sizeof(buf), "%+.2fg", static_cast<double>(snap.ay_g));
        nemo_ui::Text(ay_val_lbl_, buf);
        const bool dominant = std::fabs(snap.ay_g) >= kGravityHighlightThresholdG;
        if (!has_snapshot_ || last_snap_.instruction || dominant != (std::fabs(last_snap_.ay_g) >= kGravityHighlightThresholdG)) {
            StyleAxisCard(ay_card_, ay_val_lbl_, dominant);
        }
    }
    if (!snap.instruction && az_val_lbl_ != nullptr) {
        std::snprintf(buf, sizeof(buf), "%+.2fg", static_cast<double>(snap.az_g));
        nemo_ui::Text(az_val_lbl_, buf);
        const bool dominant = std::fabs(snap.az_g) >= kGravityHighlightThresholdG;
        if (!has_snapshot_ || last_snap_.instruction || dominant != (std::fabs(last_snap_.az_g) >= kGravityHighlightThresholdG)) {
            StyleAxisCard(az_card_, az_val_lbl_, dominant);
        }
    }

    if (!snap.instruction && bubble_dot_ != nullptr) {
        float dx = std::clamp(snap.ax_g, -1.0f, 1.0f) * kMaxBubbleOffsetPx;
        float dy = std::clamp(snap.ay_g, -1.0f, 1.0f) * kMaxBubbleOffsetPx;
        const float mag = std::hypotf(dx, dy);
        if (mag > kMaxBubbleOffsetPx && mag > 0.001f) {
            const float scale = kMaxBubbleOffsetPx / mag;
            dx *= scale;
            dy *= scale;
        }
        const int32_t bx = kDialCenterOffset - (kBubbleSizePx / 2) + static_cast<int32_t>(std::lround(dx));
        const int32_t by = kDialCenterOffset - (kBubbleSizePx / 2) + static_cast<int32_t>(std::lround(dy));
        lv_obj_set_pos(bubble_dot_, bx, by);
        if (!has_snapshot_ || last_snap_.instruction || last_snap_.ready != snap.ready) {
            lv_obj_set_style_bg_color(bubble_dot_, lv_color_hex(snap.ready ? nemo_ui::good : nemo_ui::error), 0);
        }
    }

    if (snap.automatic) {
        nemo_ui::Text(gyro_lbl_, snap.calibrating ? "Giữ đế cố định" : "Thả tay trước khi đóng");
        nemo_ui::Text(pose_lbl_, snap.calibrating ? "Bạn có thể dừng bất cứ lúc nào" : "");
    } else if (snap.instruction) {
        nemo_ui::Text(gyro_lbl_, "Đế cố định  ·  Chỉnh bằng tay");
        nemo_ui::Text(pose_lbl_, "Không ép sát chặn cơ khí");
    } else if (gyro_lbl_ != nullptr) {
        std::snprintf(buf, sizeof(buf), "G: %+.1f / %+.1f / %+.1f °/s",
                      static_cast<double>(snap.gx_dps),
                      static_cast<double>(snap.gy_dps),
                      static_cast<double>(snap.gz_dps));
        nemo_ui::Text(gyro_lbl_, buf);
    }

    if (!snap.instruction && pose_lbl_ != nullptr) {
        std::snprintf(buf, sizeof(buf), "P:%+.1f°   R:%+.1f°   %.1f°C",
                      static_cast<double>(snap.pitch_deg),
                      static_cast<double>(snap.roll_deg),
                      static_cast<double>(snap.temp_c));
        nemo_ui::Text(pose_lbl_, buf);
    }

    if (event_lbl_ != nullptr) {
        const char* ev = (snap.last_event[0] != '\0') ? snap.last_event : "none";
        if (snap.automatic) {
            buf[0] = 0;
        } else if (snap.instruction) {
            std::snprintf(buf, sizeof(buf), "%s", snap.ready ? "Thả tay trước khi đóng" : "Kiểm tra cảm biến");
        } else {
            std::snprintf(buf, sizeof(buf), "Sự kiện: %s", std::strcmp(ev, "none") ? ev : "Không có");
        }
        nemo_ui::Text(event_lbl_, buf);
    }

    has_snapshot_ = true;
    if (cal_btn_lbl_ != nullptr) {
        nemo_ui::Text(cal_btn_lbl_, snap.action ? snap.action : (snap.calibrating ? "Đang cân..." : "Hiệu chuẩn"));
    }
}

} // namespace deskbot
