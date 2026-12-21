#include "deskbot_touch_gesture.h"

#include <algorithm>
#include <cstdlib>

namespace deskbot {

void DeskbotTouchGesture::Reset() {
    touch_active_ = false;
    petting_active_ = false;
    pending_tap_valid_ = false;
    last_single_tap_ms_ = 0U;
    tap_combo_ = 0U;
    max_move_sq_ = 0;
}

bool DeskbotTouchGesture::IsInsideSafeCircle(int32_t x, int32_t y) const {
    const int32_t half = cfg_.screen_size_px / 2;
    const int32_t dx = x - half;
    const int32_t dy = y - half;
    return (dx * dx + dy * dy) <= (cfg_.safe_radius_px * cfg_.safe_radius_px);
}

TouchZone DeskbotTouchGesture::ClassifyZone(int32_t x, int32_t y) const {
    if (y < 145) {
        return TouchZone::kForehead;
    }
    if (y <= 305) {
        return (x < (cfg_.screen_size_px / 2)) ? TouchZone::kEyeLeft : TouchZone::kEyeRight;
    }
    return TouchZone::kLowerFace;
}

TouchGestureEvent DeskbotTouchGesture::OnTouch(int32_t x, int32_t y, bool pressed, uint32_t now_ms) {
    TouchGestureEvent out{};

    if (pressed) {
        if (!touch_active_) {
            if (!IsInsideSafeCircle(x, y)) {
                return out;
            }
            touch_active_ = true;
            petting_active_ = false;
            start_x_ = x;
            start_y_ = y;
            last_x_ = x;
            last_y_ = y;
            start_ms_ = now_ms;
            max_move_sq_ = 0;
            start_zone_ = ClassifyZone(x, y);
            return out;
        }

        const int32_t dx_start = x - start_x_;
        const int32_t dy_start = y - start_y_;
        const int32_t move_sq = dx_start * dx_start + dy_start * dy_start;
        if (move_sq > max_move_sq_) {
            max_move_sq_ = move_sq;
        }

        const int32_t step_dx = x - last_x_;
        last_x_ = x;
        last_y_ = y;

        const uint32_t elapsed = now_ms - start_ms_;
        if (start_zone_ == TouchZone::kForehead) {
            if (!petting_active_ && elapsed >= 160U && max_move_sq_ >= (18 * 18)) {
                petting_active_ = true;
                pending_tap_valid_ = false;
                out.type = TouchGestureType::kPettingStart;
                out.zone = TouchZone::kForehead;
                out.x = x;
                out.y = y;
                return out;
            }
            if (petting_active_ && std::abs(step_dx) >= 4) {
                out.type = TouchGestureType::kPettingMove;
                out.zone = TouchZone::kForehead;
                out.x = x;
                out.y = y;
                return out;
            }
        }
        return out;
    }

    // Release path
    if (!touch_active_) {
        return out;
    }
    touch_active_ = false;

    if (petting_active_) {
        petting_active_ = false;
        out.type = TouchGestureType::kPettingEnd;
        out.zone = TouchZone::kForehead;
        out.x = x;
        out.y = y;
        return out;
    }

    const uint32_t dur = now_ms - start_ms_;
    const int32_t dx = x - start_x_;
    const int32_t dy = y - start_y_;
    const int32_t abs_dx = std::abs(dx);
    const int32_t abs_dy = std::abs(dy);

    if (dur <= cfg_.swipe_max_dur_ms &&
        abs_dx >= cfg_.swipe_min_dx_px &&
        static_cast<float>(abs_dx) >= cfg_.swipe_axis_ratio * static_cast<float>(std::max<int32_t>(1, abs_dy))) {
        pending_tap_valid_ = false;
        tap_combo_ = 0U;
        out.type = (dx < 0) ? TouchGestureType::kSwipeLeft : TouchGestureType::kSwipeRight;
        out.zone = start_zone_;
        out.x = x;
        out.y = y;
        out.tap_combo = 0U;
        return out;
    }

    if (dur <= cfg_.tap_max_dur_ms && max_move_sq_ <= (cfg_.tap_max_move_px * cfg_.tap_max_move_px)) {
        if (pending_tap_valid_ && (now_ms - pending_tap_ms_) <= cfg_.double_tap_win_ms) {
            const int32_t pdx = x - pending_tap_x_;
            const int32_t pdy = y - pending_tap_y_;
            if ((pdx * pdx + pdy * pdy) <= (cfg_.double_tap_max_dist_px * cfg_.double_tap_max_dist_px)) {
                pending_tap_valid_ = false;
                tap_combo_ = 0U;
                out.type = TouchGestureType::kDoubleTap;
                out.zone = start_zone_;
                out.x = x;
                out.y = y;
                out.tap_combo = 2U;
                return out;
            }
        }

        if (last_single_tap_ms_ != 0U && (now_ms - last_single_tap_ms_) <= cfg_.combo_reset_ms) {
            tap_combo_ = static_cast<uint8_t>(std::min<int>(255, static_cast<int>(tap_combo_) + 1));
        } else {
            tap_combo_ = 1U;
        }
        last_single_tap_ms_ = now_ms;

        pending_tap_valid_ = true;
        pending_tap_zone_ = start_zone_;
        pending_tap_x_ = x;
        pending_tap_y_ = y;
        pending_tap_ms_ = now_ms;
    }

    return out;
}

TouchGestureEvent DeskbotTouchGesture::Tick(uint32_t now_ms) {
    TouchGestureEvent out{};
    if (pending_tap_valid_ && !touch_active_ && (now_ms - pending_tap_ms_) >= cfg_.double_tap_win_ms) {
        pending_tap_valid_ = false;
        out.type = TouchGestureType::kSingleTap;
        out.zone = pending_tap_zone_;
        out.x = pending_tap_x_;
        out.y = pending_tap_y_;
        out.tap_combo = tap_combo_;
    }
    return out;
}

} // namespace deskbot
