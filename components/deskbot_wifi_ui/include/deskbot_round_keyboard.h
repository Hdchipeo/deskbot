#pragma once

#include "deskbot_wifi_ui_types.h"
#include <cstdint>
#include <functional>
#include <lvgl.h>

namespace deskbot {

enum class KeyboardPage : uint8_t {
    kLower = 0,
    kUpper = 1,
    kDigits = 2,
    kSymbols = 3,
};

// Circular-screen optimized 4-row + action-bar virtual keyboard for 466x466 AMOLED.
// Uses static keymaps and 4 lv_buttonmatrix rows sized to circular chords (R_safe = 222 px).
class DeskbotRoundKeyboard {
public:
    using ConfirmCallback = std::function<void()>;
    using CancelCallback = std::function<void()>;
    using ChangedCallback = std::function<void()>;

    DeskbotRoundKeyboard() = default;
    ~DeskbotRoundKeyboard() = default;

    DeskbotRoundKeyboard(const DeskbotRoundKeyboard&) = delete;
    DeskbotRoundKeyboard& operator=(const DeskbotRoundKeyboard&) = delete;

    void Create(lv_obj_t* parent,
                lv_obj_t* target_textarea,
                const DeskbotUiFonts& fonts,
                const char* confirm_text = "Kết nối",
                const char* cancel_text = "Hủy");
    void Destroy();

    void SetTargetTextarea(lv_obj_t* ta);
    void SetConfirmText(const char* text);
    void SetConfirmEnabled(bool enabled);
    bool IsConfirmEnabled() const { return confirm_enabled_; }

    void SetPage(KeyboardPage page);
    KeyboardPage GetPage() const { return page_; }

    void SetCallbacks(ConfirmCallback on_confirm, CancelCallback on_cancel, ChangedCallback on_changed = nullptr);

    // Deterministic input helper for automated smoke testing on host.
    bool TriggerKeyForTest(const char* key_label);
    bool TriggerConfirmForTest();
    bool TriggerCancelForTest();

private:
    static void RowEventCb(lv_event_t* e);
    static void ActionBtnEventCb(lv_event_t* e);

    void ApplyPageMaps();
    void HandleButtonValue(uint8_t row_idx, uint32_t btn_id);
    void ShowMagnifier(uint8_t row_idx, uint32_t btn_id);
    void HideMagnifier();

    lv_obj_t* container_ = nullptr;
    lv_obj_t* textarea_ = nullptr;
    lv_obj_t* row_btnm_[4]{};
    lv_obj_t* cancel_btn_ = nullptr;
    lv_obj_t* cancel_lbl_ = nullptr;
    lv_obj_t* confirm_btn_ = nullptr;
    lv_obj_t* confirm_lbl_ = nullptr;
    lv_obj_t* magnifier_ = nullptr;
    lv_obj_t* magnifier_lbl_ = nullptr;

    DeskbotUiFonts fonts_{};
    KeyboardPage page_ = KeyboardPage::kLower;
    bool confirm_enabled_ = true;

    ConfirmCallback on_confirm_{};
    CancelCallback on_cancel_{};
    ChangedCallback on_changed_{};
};

} // namespace deskbot
