#pragma once

#include "deskbot_wifi_ui_backend.h"
#include "deskbot_wifi_ui_types.h"
#include <lvgl.h>

namespace deskbot {

// 466x466 round AMOLED live QMI8658 IMU monitor overlay.
// Renders live AX/AY/AZ (highlighting the ±1g gravity axis), GX/GY/GZ, Pitch/Roll,
// temperature, last classified event, a moving spirit-level bubble, and 1-button calibration.
class DeskbotImuMonitorUi {
public:
    DeskbotImuMonitorUi() = default;
    ~DeskbotImuMonitorUi() { Close(); }

    DeskbotImuMonitorUi(const DeskbotImuMonitorUi&) = delete;
    DeskbotImuMonitorUi& operator=(const DeskbotImuMonitorUi&) = delete;

    void Open(lv_obj_t* parent, const DeskbotUiFonts& fonts, const IImuMonitorCallbacks& callbacks);
    void Close();
    bool IsOpen() const { return root_ != nullptr; }

    // Deterministic helpers for host smoke tests.
    void PollOnceForTest();
    void TriggerCalibrateForTest();
    void TriggerServoForTest();
    void TriggerCloseForTest();

private:
    static void PollTimerCb(lv_timer_t* timer);
    static void CalibrateBtnEventCb(lv_event_t* e);
    static void CloseBtnEventCb(lv_event_t* e);

    void PollAndRender();
    void ApplySnapshot(const ImuLiveSnapshot& snap);

    lv_obj_t* root_ = nullptr;
    lv_timer_t* poll_timer_ = nullptr;
    lv_obj_t* status_lbl_ = nullptr;
    lv_obj_t* bubble_dot_ = nullptr;
    lv_obj_t* ax_card_ = nullptr;
    lv_obj_t* ay_card_ = nullptr;
    lv_obj_t* az_card_ = nullptr;
    lv_obj_t* ax_val_lbl_ = nullptr;
    lv_obj_t* ay_val_lbl_ = nullptr;
    lv_obj_t* az_val_lbl_ = nullptr;
    lv_obj_t* gyro_lbl_ = nullptr;
    lv_obj_t* pose_lbl_ = nullptr;
    lv_obj_t* event_lbl_ = nullptr;
    lv_obj_t* guide_ = nullptr;
    lv_obj_t* guidance_ = nullptr;
    lv_obj_t* measurement_ = nullptr;
    lv_obj_t* servo_btn_ = nullptr;
    lv_obj_t* cal_btn_ = nullptr;
    lv_obj_t* cal_btn_lbl_ = nullptr;
    lv_obj_t* close_btn_ = nullptr;

    DeskbotUiFonts fonts_{};
    IImuMonitorCallbacks cbs_{};
    bool has_snapshot_ = false;
    ImuLiveSnapshot last_snap_{};
};

} // namespace deskbot
