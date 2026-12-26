#pragma once

#include <algorithm>
#include <cstdint>

namespace deskbot_fw {

// Parse AXP2101 STATUS1 (reg 0x00) and STATUS2 (reg 0x01) for stable external VBUS power.
// STATUS1 bit 5 (0x20): VBUS_GOOD.
// STATUS2 bit 3 (0x08): VBUS_FAULT.
// STATUS2 bits 6:5 (0x60): battery current direction (0=standby/USB-only/full, 1=charging, 2=discharging).
// Fail-safe: {0x00, 0x00} (e.g., I2C read error) returns false so battery shutdown is never suppressed.
inline bool ParseAxp2101ExternalPowerGood(uint8_t status1, uint8_t status2) {
    const bool vbus_good = (status1 & 0x20U) != 0U;
    const bool vbus_fault = (status2 & 0x08U) != 0U;
    const uint8_t bat_dir = static_cast<uint8_t>((status2 & 0x60U) >> 5U);
    return vbus_good && !vbus_fault && (bat_dir == 0U || bat_dir == 1U);
}

struct PowerSavePolicyInput {
    bool external_power_good = false;
    bool charging = false;
    bool discharging = false;
    bool ui_overlay_active = false;
    bool bench_mode_active = false;
};

struct PowerSavePolicyDecision {
    bool timer_enabled = true;
    bool allow_idle_shutdown = true;
    bool effective_bench_mode = false;
};

// Strictly suppress idle shutdown only when ExternalPowerGood() confirms stable VBUS and the
// battery is not discharging. Battery idle shutdown remains intact in all other cases.
inline PowerSavePolicyDecision EvaluatePowerSavePolicy(const PowerSavePolicyInput& in) {
    const bool on_stable_vbus = in.external_power_good && !in.discharging;
    const bool effective_bench = in.bench_mode_active && on_stable_vbus;
    const bool allow_idle_shutdown = !on_stable_vbus;
    const bool timer_enabled = !in.ui_overlay_active && !on_stable_vbus;
    return PowerSavePolicyDecision{
        .timer_enabled = timer_enabled,
        .allow_idle_shutdown = allow_idle_shutdown,
        .effective_bench_mode = effective_bench,
    };
}

class BenchModeState {
public:
    static constexpr int kMinDurationMin = 1;
    static constexpr int kDefaultDurationMin = 60;
    static constexpr int kMaxDurationMin = 240;

    bool Enable(int64_t now_us, int duration_min, bool external_power_good) {
        if (!external_power_good) {
            return false;
        }
        const int clamped = (duration_min <= 0)
                                ? kDefaultDurationMin
                                : std::clamp(duration_min, kMinDurationMin, kMaxDurationMin);
        active_ = true;
        duration_min_ = clamped;
        until_us_ = now_us + static_cast<int64_t>(clamped) * 60LL * 1000000LL;
        return true;
    }

    void Disable() {
        active_ = false;
        duration_min_ = 0;
        until_us_ = 0;
    }

    bool RefreshAndIsActive(int64_t now_us,
                            bool external_power_good,
                            bool* out_expired = nullptr,
                            bool* out_vbus_lost = nullptr) {
        if (out_expired != nullptr) {
            *out_expired = false;
        }
        if (out_vbus_lost != nullptr) {
            *out_vbus_lost = false;
        }
        if (!active_) {
            return false;
        }
        if (!external_power_good) {
            Disable();
            if (out_vbus_lost != nullptr) {
                *out_vbus_lost = true;
            }
            return false;
        }
        if (now_us >= until_us_) {
            Disable();
            if (out_expired != nullptr) {
                *out_expired = true;
            }
            return false;
        }
        return true;
    }

    int64_t RemainingSeconds(int64_t now_us) const {
        if (!active_ || now_us >= until_us_) {
            return 0;
        }
        return (until_us_ - now_us + 999999LL) / 1000000LL;
    }

    int DurationMinutes() const {
        return active_ ? duration_min_ : 0;
    }

    bool IsActive() const {
        return active_;
    }

private:
    bool active_ = false;
    int duration_min_ = 0;
    int64_t until_us_ = 0;
};

enum class OtaDeferAction {
    kPollNow,
    kDeferBusy,
    kDebounceIdle,
    kDeferLowPsram,
    kCapReachedPollNow,
};

struct OtaDeferDecision {
    OtaDeferAction action = OtaDeferAction::kPollNow;
    uint32_t wait_ms = 30000U;
    bool first_defer = false;
};

// Bounded OTA poll deferral policy:
// - Defers while Graphics V2 is active (up to kMaxDeferUs = 180s).
// - After V2 goes idle, enforces a continuous 2s idle debounce before running deferred poll.
// - Preserves PSRAM largest contiguous block guard (>= 160 KiB) before allowing HTTPS poll.
// - Guarantees OTA poll runs once kMaxDeferUs expires so updates are never starved indefinitely.
class OtaDeferController {
public:
    static constexpr int64_t kMaxDeferUs = 180LL * 1000000LL;
    static constexpr int64_t kIdleDebounceUs = 2LL * 1000000LL;
    static constexpr size_t kMinPsramLargestBytes = 160U * 1024U;
    static constexpr uint32_t kDeferredRetryMs = 5000U;
    static constexpr uint32_t kDebounceCheckMs = 1000U;
    static constexpr uint32_t kNormalPollMs = 30000U;

    OtaDeferDecision Evaluate(int64_t now_us, bool v2_busy, size_t psram_largest_bytes) {
        if (v2_busy) {
            idle_since_us_ = 0;
            const bool first = (defer_since_us_ == 0);
            if (first) {
                defer_since_us_ = now_us;
            }
            if ((now_us - defer_since_us_) >= kMaxDeferUs) {
                defer_since_us_ = 0;
                idle_since_us_ = 0;
                return {OtaDeferAction::kCapReachedPollNow, kNormalPollMs, false};
            }
            return {OtaDeferAction::kDeferBusy, kDeferredRetryMs, first};
        }

        if (defer_since_us_ != 0) {
            if ((now_us - defer_since_us_) >= kMaxDeferUs) {
                defer_since_us_ = 0;
                idle_since_us_ = 0;
                return {OtaDeferAction::kCapReachedPollNow, kNormalPollMs, false};
            }
            if (idle_since_us_ == 0) {
                idle_since_us_ = now_us;
            }
            if ((now_us - idle_since_us_) < kIdleDebounceUs) {
                return {OtaDeferAction::kDebounceIdle, kDebounceCheckMs, false};
            }
            if (psram_largest_bytes < kMinPsramLargestBytes) {
                return {OtaDeferAction::kDeferLowPsram, kDeferredRetryMs, false};
            }
            defer_since_us_ = 0;
            idle_since_us_ = 0;
            return {OtaDeferAction::kPollNow, kNormalPollMs, false};
        }

        if (psram_largest_bytes < kMinPsramLargestBytes) {
            defer_since_us_ = now_us;
            idle_since_us_ = now_us;
            return {OtaDeferAction::kDeferLowPsram, kDeferredRetryMs, true};
        }
        return {OtaDeferAction::kPollNow, kNormalPollMs, false};
    }

    bool IsDeferred() const { return defer_since_us_ != 0; }

private:
    int64_t defer_since_us_ = 0;
    int64_t idle_since_us_ = 0;
};

}  // namespace deskbot_fw
