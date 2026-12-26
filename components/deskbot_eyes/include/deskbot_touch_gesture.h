#pragma once

#include <cstdint>

namespace deskbot {

enum class TouchGestureType : uint8_t {
    kNone = 0,
    kSingleTap,
    kDoubleTap,
    kSwipeLeft,
    kSwipeRight,
    kPettingStart,
    kPettingMove,
    kPettingEnd,
};

enum class TouchZone : uint8_t {
    kForehead = 0,
    kEyeLeft,
    kEyeRight,
    kLowerFace,
};

struct TouchGestureEvent {
    TouchGestureType type = TouchGestureType::kNone;
    TouchZone zone = TouchZone::kForehead;
    int32_t x = 233;
    int32_t y = 233;
    uint8_t tap_combo = 1U;
};

struct TouchGestureConfig {
    int32_t screen_size_px = 466;
    int32_t safe_radius_px = 226;
    int32_t tap_max_move_px = 22;
    uint32_t tap_max_dur_ms = 260U;
    uint32_t double_tap_win_ms = 280U;
    int32_t double_tap_max_dist_px = 55;
    int32_t swipe_min_dx_px = 95;
    uint32_t swipe_max_dur_ms = 380U;
    float swipe_axis_ratio = 1.6f;
    uint32_t combo_reset_ms = 3000U;
};

// Deterministic zero-allocation touch gesture classifier for 466x466 round AMOLED.
// Distinguishes Single Tap (with zone + combo), Double Tap, Swipe Left/Right, and Forehead Petting.
class DeskbotTouchGesture {
public:
    explicit DeskbotTouchGesture(const TouchGestureConfig& cfg = TouchGestureConfig{}) : cfg_(cfg) {}

    void SetConfig(const TouchGestureConfig& cfg) { cfg_ = cfg; }
    const TouchGestureConfig& GetConfig() const { return cfg_; }

    void Reset();
    TouchGestureEvent OnTouch(int32_t x, int32_t y, bool pressed, uint32_t now_ms);
    TouchGestureEvent Tick(uint32_t now_ms);

private:
    TouchZone ClassifyZone(int32_t x, int32_t y) const;
    bool IsInsideSafeCircle(int32_t x, int32_t y) const;

    TouchGestureConfig cfg_{};

    bool touch_active_ = false;
    bool petting_active_ = false;
    TouchZone start_zone_ = TouchZone::kForehead;
    int32_t start_x_ = 0;
    int32_t start_y_ = 0;
    int32_t last_x_ = 0;
    int32_t last_y_ = 0;
    uint32_t start_ms_ = 0U;
    int32_t max_move_sq_ = 0;

    bool pending_tap_valid_ = false;
    TouchZone pending_tap_zone_ = TouchZone::kForehead;
    int32_t pending_tap_x_ = 0;
    int32_t pending_tap_y_ = 0;
    uint32_t pending_tap_ms_ = 0U;

    uint32_t last_single_tap_ms_ = 0U;
    uint8_t tap_combo_ = 0U;
};

} // namespace deskbot
