#ifndef _DESKBOT_VOICE_STALL_GUARD_H_
#define _DESKBOT_VOICE_STALL_GUARD_H_

#include <atomic>
#include <cstdint>

namespace deskbot_fw {

// Pure zero-allocation monotonic watchdog for kDeviceStateSpeaking.
// Uses caller-supplied monotonic microseconds (e.g. esp_timer_get_time()) so
// blocking socket sends that coalesce FreeRTOS tick bits cannot stretch the
// effective recovery deadline.
class SpeakingStallWatchdog {
public:
    static constexpr int64_t kNormalStallTimeoutUs = 12'000'000LL;
    static constexpr int64_t kAbortedStallTimeoutUs = 3'000'000LL;

    void Clear() noexcept { last_activity_us_.store(0, std::memory_order_release); }

    void Reset(int64_t now_us) noexcept {
        last_activity_us_.store(now_us > 0 ? now_us : 1, std::memory_order_release);
    }

    void Touch(int64_t now_us) noexcept {
        last_activity_us_.store(now_us > 0 ? now_us : 1, std::memory_order_release);
    }

    int64_t last_activity_us() const noexcept {
        return last_activity_us_.load(std::memory_order_acquire);
    }

    bool CheckExpired(int64_t now_us, bool playback_idle, bool aborted) noexcept {
        const int64_t safe_now = now_us > 0 ? now_us : 1;
        if (!playback_idle && !aborted) {
            last_activity_us_.store(safe_now, std::memory_order_release);
            return false;
        }
        int64_t prev = last_activity_us_.load(std::memory_order_acquire);
        if (prev == 0) {
            last_activity_us_.compare_exchange_strong(prev, safe_now, std::memory_order_acq_rel);
            return false;
        }
        const int64_t timeout_us = aborted ? kAbortedStallTimeoutUs : kNormalStallTimeoutUs;
        return (safe_now - prev) >= timeout_us;
    }

private:
    std::atomic<int64_t> last_activity_us_{0};
};

// Thread-safe consecutive/hard-timeout tracker for outbound audio sends.
// Safe to reset from ReceiveTask (OnData) while SendAudio runs on Main Task.
class SendFailureTracker {
public:
    static constexpr int kMaxConsecutiveFailures = 2;
    static constexpr int64_t kHardTimeoutUs = 5'000'000LL;

    void RecordSuccess() noexcept { streak_.store(0, std::memory_order_release); }

    bool RecordFailure(int64_t send_elapsed_us) noexcept {
        const int new_streak = streak_.fetch_add(1, std::memory_order_acq_rel) + 1;
        if (new_streak >= kMaxConsecutiveFailures || send_elapsed_us >= kHardTimeoutUs) {
            streak_.store(0, std::memory_order_release);
            return true;
        }
        return false;
    }

    int streak() const noexcept { return streak_.load(std::memory_order_acquire); }

private:
    std::atomic<int> streak_{0};
};

// Guarantees that an opened audio channel emits its close callback exactly once
// and prevents duplicate deferred closes from non-owning tasks.
class IdempotentCloseGate {
public:
    void MarkOpened() noexcept {
        close_scheduled_.store(false, std::memory_order_release);
        opened_.store(true, std::memory_order_release);
    }

    bool ConsumeClosedOnce() noexcept {
        return opened_.exchange(false, std::memory_order_acq_rel);
    }

    bool TryScheduleDeferredClose() noexcept {
        return !close_scheduled_.exchange(true, std::memory_order_acq_rel);
    }

    void ClearScheduledClose() noexcept {
        close_scheduled_.store(false, std::memory_order_release);
    }

    bool is_opened() const noexcept { return opened_.load(std::memory_order_acquire); }

private:
    std::atomic<bool> opened_{false};
    std::atomic<bool> close_scheduled_{false};
};

}  // namespace deskbot_fw

#endif  // _DESKBOT_VOICE_STALL_GUARD_H_
