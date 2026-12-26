#pragma once
#include <atomic>
#include <cstdint>

namespace deskbot_fw {
class CloudHeartbeat {
public:
    enum class Action { kNone, kPing, kReconnect };
    void Reset(int64_t now_us) {
        pong_us_.store(now_us, std::memory_order_release);
        sent_us_ = 0;
        last_ping_us_ = now_us;
    }
    void OnTraffic(int64_t now_us) { pong_us_.store(now_us, std::memory_order_release); }
    void OnPong(int64_t now_us) { OnTraffic(now_us); }
    Action Tick(int64_t now_us) {
        if (sent_us_ != 0) {
            if (pong_us_.load(std::memory_order_acquire) >= sent_us_) sent_us_ = 0;
            else if (now_us - sent_us_ >= 45000000LL) return Action::kReconnect;
        }
        if (sent_us_ == 0 && now_us - last_ping_us_ >= 15000000LL) {
            sent_us_ = last_ping_us_ = now_us;
            return Action::kPing;
        }
        return Action::kNone;
    }
private:
    std::atomic<int64_t> pong_us_{0};
    int64_t sent_us_ = 0;
    int64_t last_ping_us_ = 0;
};
} // namespace deskbot_fw
