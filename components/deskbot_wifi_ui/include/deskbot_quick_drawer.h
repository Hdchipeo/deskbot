#pragma once

#include "deskbot_wifi_ui_backend.h"
#include "deskbot_wifi_ui_types.h"
#include <cstdint>
#include <lvgl.h>

namespace deskbot {

// Top-edge pull-down Quick Settings Drawer for 466x466 round AMOLED.
// Shows WiFi status (tap to open Touch WiFi Config), AMOLED brightness slider (10..100%),
// ES8311 volume slider (0..100%), subtitle toggle switch, and battery status.
class DeskbotQuickDrawer {
public:
    DeskbotQuickDrawer() = default;
    ~DeskbotQuickDrawer() { Close(); }

    DeskbotQuickDrawer(const DeskbotQuickDrawer&) = delete;
    DeskbotQuickDrawer& operator=(const DeskbotQuickDrawer&) = delete;

    void Open(lv_obj_t* parent,
              const QuickDrawerState& initial_state,
              const DeskbotUiFonts& fonts,
              const IQuickDrawerCallbacks& callbacks);
    void UpdateState(const QuickDrawerState& state);
    void Close();
    bool IsOpen() const { return root_ != nullptr; }

    // Deterministic helpers for host smoke tests.
    void TriggerWifiCardForTest();
    void SetBrightnessForTest(uint8_t pct, bool commit);
    void SetVolumeForTest(uint8_t pct, bool commit);
    void SetSubtitleForTest(bool enabled);
    void TriggerImuBtnForTest();
    void TriggerAutoCalibrationForTest();
    void TriggerAppPairingBtnForTest();
    void TriggerCloseForTest();

private:
    static void RootTouchEventCb(lv_event_t* e);
    static void WifiBtnEventCb(lv_event_t* e);
    static void BrightnessEventCb(lv_event_t* e);
    static void VolumeEventCb(lv_event_t* e);
    static void SubtitleEventCb(lv_event_t* e);
    static void ImuBtnEventCb(lv_event_t* e);
    static void AppPairingBtnEventCb(lv_event_t* e);
    static void CloseBtnEventCb(lv_event_t* e);

    void RefreshStateWidgets();

    lv_obj_t* root_ = nullptr;
    lv_obj_t* grip_ = nullptr;
    lv_obj_t* bat_lbl_ = nullptr;
    lv_obj_t* wifi_btn_ = nullptr;
    lv_obj_t* wifi_icon_lbl_ = nullptr;
    lv_obj_t* wifi_ssid_lbl_ = nullptr;
    lv_obj_t* wifi_action_lbl_ = nullptr;
    lv_obj_t* bright_val_lbl_ = nullptr;
    lv_obj_t* bright_slider_ = nullptr;
    lv_obj_t* vol_val_lbl_ = nullptr;
    lv_obj_t* vol_slider_ = nullptr;
    lv_obj_t* auto_cal_btn_ = nullptr;
    lv_obj_t* sub_switch_ = nullptr;
    lv_obj_t* pair_btn_ = nullptr;
    lv_obj_t* imu_btn_ = nullptr;
    lv_obj_t* close_btn_ = nullptr;

    QuickDrawerState state_{};
    DeskbotUiFonts fonts_{};
    IQuickDrawerCallbacks cbs_{};

    bool swipe_tracking_ = false;
    int32_t swipe_start_x_ = 0;
    int32_t swipe_start_y_ = 0;
};

} // namespace deskbot
