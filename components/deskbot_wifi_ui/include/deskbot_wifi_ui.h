#pragma once

#include "deskbot_round_keyboard.h"
#include "deskbot_wifi_ui_backend.h"
#include "deskbot_wifi_ui_types.h"
#include <cstdint>
#include <functional>
#include <lvgl.h>

namespace deskbot {

enum class WifiUiScreen : uint8_t {
    kScanList = 0,
    kSavedChoice = 1,
    kPasswordInput = 2,
    kManualSsid = 3,
    kConnecting = 4,
    kError = 5,
    kSavedList = 6,
    kFallbackAp = 7,
};

// Full-screen (466x466 circular AMOLED) Vietnamese Touch WiFi Provisioning UI.
// Lazy-creates LVGL widgets on Open() and destroys them completely on Close().
class DeskbotWifiUi {
public:
    using ClosedCallback = std::function<void(bool connected)>;

    DeskbotWifiUi() = default;
    ~DeskbotWifiUi() { Close(); }

    DeskbotWifiUi(const DeskbotWifiUi&) = delete;
    DeskbotWifiUi& operator=(const DeskbotWifiUi&) = delete;

    void Open(lv_obj_t* parent,
              IWifiConfigBackend* backend,
              const DeskbotUiFonts& fonts,
              ClosedCallback on_closed = nullptr);
    void Close();
    bool IsOpen() const { return root_ != nullptr; }

    WifiUiScreen GetCurrentScreen() const { return screen_; }
    const WifiUiSnapshot& GetSnapshot() const { return snapshot_; }

    // Force immediate poll & state update (useful for deterministic smoke tests).
    void PollNowForTest();
    DeskbotRoundKeyboard& GetKeyboardForTest() { return keyboard_; }
    void SelectScanEntryForTest(uint8_t idx);
    void OpenManualSsidForTest();
    void OpenSavedListForTest();
    void OpenFallbackApForTest();
    void RetryPasswordForTest();
    void BackToListForTest();
    void TriggerSavedConnectNowForTest();

private:
    static void PollTimerCb(lv_timer_t* timer);
    static void SpinnerAnimExecCb(void* var, int32_t v);

    void ShowScreen(WifiUiScreen scr);
    void RebuildScanList();
    void RebuildSavedList();
    void SyncFromSnapshot();
    void UpdatePasswordConfirmState();
    void UpdateManualConfirmState();

    void BuildScanListScreen();
    void BuildSavedChoiceScreen();
    void BuildPasswordScreen();
    void BuildManualSsidScreen();
    void BuildConnectingScreen();
    void ShowConnected();
    void BuildErrorScreen();
    void BuildSavedListScreen();
    void BuildFallbackApScreen();

    void StartConnectTarget(const char* ssid, const char* password, uint8_t channel, bool use_saved);
    void ClearActiveView();

    lv_obj_t* parent_ = nullptr;
    lv_obj_t* root_ = nullptr;
    lv_obj_t* view_ = nullptr;
    lv_timer_t* poll_timer_ = nullptr;

    // Pointers belonging to current view_ (reset in ClearActiveView)
    lv_obj_t* scan_list_cont_ = nullptr;
    lv_obj_t* scan_status_lbl_ = nullptr;
    lv_obj_t* refresh_btn_ = nullptr;
    lv_obj_t* scan_arc_ = nullptr;
    lv_obj_t* close_btn_ = nullptr;
    lv_obj_t* saved_list_cont_ = nullptr;
    lv_obj_t* pass_ta_ = nullptr;
    lv_obj_t* pass_eye_lbl_ = nullptr;
    lv_obj_t* manual_ta_ = nullptr;
    lv_obj_t* manual_sec_lbl_ = nullptr;
    lv_obj_t* conn_arc_ = nullptr;
    lv_obj_t* conn_icon_lbl_ = nullptr;
    lv_obj_t* conn_status_lbl_ = nullptr;
    lv_obj_t* conn_detail_lbl_ = nullptr;
    lv_obj_t* conn_cancel_btn_ = nullptr;
    lv_obj_t* err_retry_btn_ = nullptr;
    void UpdateApQr(const char* ssid);
    char qr_ssid_[33]{};
#ifdef ESP_PLATFORM
    uint8_t ap_qr_[212]{}; // QR v6, 41 x 41 packed bits + size
#endif
    lv_obj_t* qr_obj_ = nullptr;
    lv_obj_t* ap_ssid_lbl_ = nullptr;
    lv_obj_t* ap_url_lbl_ = nullptr;

    DeskbotRoundKeyboard keyboard_{};
    IWifiConfigBackend* backend_ = nullptr;
    DeskbotUiFonts fonts_{};
    ClosedCallback on_closed_{};

    WifiUiSnapshot snapshot_{};
    uint32_t last_gen_ = 0U;
    WifiUiScreen screen_ = WifiUiScreen::kScanList;

    char selected_ssid_[33]{};
    uint8_t selected_channel_ = 0U;
    bool selected_secured_ = true;
    bool selected_is_saved_ = false;
    bool password_visible_ = false;
    bool manual_secured_ = true;
    char typed_password_[65]{};
    bool came_from_password_ = false;
    bool auto_close_armed_ = false;
    uint32_t auto_close_at_ms_ = 0U;
    bool exit_notified_ = false;
};

} // namespace deskbot
