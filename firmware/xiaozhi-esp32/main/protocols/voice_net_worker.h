#ifndef _DESKBOT_VOICE_NET_WORKER_H_
#define _DESKBOT_VOICE_NET_WORKER_H_

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>

#ifdef DESKBOT_VOICE_NET_HOST_TEST
#include <vector>
struct AudioStreamPacket {
    int sample_rate = 0;
    int frame_duration = 0;
    uint32_t timestamp = 0;
    uint32_t playback_id = 0;
    uint32_t media_position_ms = 0;
    std::vector<uint8_t> payload;
};
enum AbortReason { kAbortReasonNone, kAbortReasonWakeWordDetected };
enum ListeningMode { kListeningModeAutoStop, kListeningModeManualStop, kListeningModeRealtime };
#else
#include "protocol.h"
#endif

namespace deskbot_fw {

enum class VoiceNetCmdType : uint8_t {
    kNone = 0,
    kOpen = 1,
    kClose = 2,
    kStartListening = 3,
    kWakeDetected = 4,
    kStopListening = 5,
    kAbort = 6,
    kMcp = 7,
    kShutdown = 8,
    kStandby = 9,
    kPreconnect = 10,
    kHeartbeat = 11,
};

struct VoiceNetControlCmd {
    VoiceNetCmdType type = VoiceNetCmdType::kNone;
    uint32_t generation = 0;
    ListeningMode listen_mode = kListeningModeAutoStop;
    AbortReason abort_reason = kAbortReasonNone;
    bool greeting_enabled = false;
    bool send_goodbye = true;
    int64_t created_us = 0;
    std::string wake_id;
    std::string wake_word;
    std::string payload;
};

struct VoiceNetAudioItem {
    uint32_t generation = 0;
    int64_t captured_us = 0;
    std::unique_ptr<AudioStreamPacket> packet;
};

struct VoiceNetWorkItem {
    bool is_control = false;
    VoiceNetControlCmd control;
    VoiceNetAudioItem audio;
};

// Bounded, thread-safe dual-priority queue owned by Application and drained solely
// by the off-loop "voice_io" worker task. Control items always preempt audio items.
// When the audio queue saturates, the oldest frame is dropped so neither the main
// event loop nor the Opus encoder ever deadlocks.
class VoiceNetQueue {
public:
    static constexpr size_t kMaxControlItems = 16U;
    static constexpr size_t kMaxAudioPackets = 70U;  // ~4.2s at 60 ms Opus frames

    uint32_t BeginGeneration() noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        const uint32_t gen = ++generation_;
        first_upload_us_ = 0;
        uploaded_packets_ = 0;
        audio_queue_.clear();
        return gen;
    }

    uint32_t current_generation() const noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        return generation_;
    }

    // Invalidates any queued/in-flight audio and open operations from <= gen.
    void CancelGeneration(uint32_t gen) noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        if (gen == generation_) {
            ++generation_;
            audio_queue_.clear();
        } else {
            while (!audio_queue_.empty() && audio_queue_.front().generation <= gen) {
                audio_queue_.pop_front();
            }
        }
        cv_.notify_all();
    }

    bool IsCurrent(uint32_t gen) const noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        return gen != 0U && gen == generation_;
    }

    bool PushControl(VoiceNetControlCmd cmd) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopped_) {
            return false;
        }
        // Wake/open preempts queued background preconnect/heartbeat so user speech never waits.
        if (cmd.type == VoiceNetCmdType::kOpen) {
            for (auto it = control_queue_.begin(); it != control_queue_.end();) {
                if (it->type == VoiceNetCmdType::kPreconnect ||
                    it->type == VoiceNetCmdType::kHeartbeat) {
                    it = control_queue_.erase(it);
                } else {
                    ++it;
                }
            }
        }
        // Deduplicate queued background preconnect/heartbeat commands.
        if (cmd.type == VoiceNetCmdType::kPreconnect ||
            cmd.type == VoiceNetCmdType::kHeartbeat) {
            for (const auto& existing : control_queue_) {
                if (existing.type == cmd.type) {
                    return true;
                }
            }
        }
        // High-priority preemption: abort/close/shutdown never fail silently when queue is full.
        const bool is_urgent = (cmd.type == VoiceNetCmdType::kAbort ||
                                cmd.type == VoiceNetCmdType::kClose ||
                                cmd.type == VoiceNetCmdType::kShutdown);
        if (control_queue_.size() >= kMaxControlItems) {
            if (!is_urgent) {
                ++control_drop_count_;
                return false;
            }
            // Drop oldest non-shutdown item to guarantee urgent cancellation lands.
            bool dropped = false;
            for (auto it = control_queue_.begin(); it != control_queue_.end(); ++it) {
                if (it->type != VoiceNetCmdType::kShutdown && it->type != VoiceNetCmdType::kClose) {
                    control_queue_.erase(it);
                    dropped = true;
                    break;
                }
            }
            if (!dropped) {
                control_queue_.pop_front();
            }
            ++control_drop_count_;
        }
        if (is_urgent) {
            // Put urgent close/abort/shutdown ahead of non-urgent backlog (except earlier shutdown).
            control_queue_.push_front(std::move(cmd));
        } else {
            control_queue_.push_back(std::move(cmd));
        }
        cv_.notify_one();
        return true;
    }

    bool PushAudio(std::unique_ptr<AudioStreamPacket> packet, uint32_t gen, int64_t captured_us) {
        if (!packet) {
            return false;
        }
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopped_ || gen == 0U || gen != generation_) {
            return false;
        }
        bool dropped_oldest = false;
        if (audio_queue_.size() >= kMaxAudioPackets) {
            audio_queue_.pop_front();
            ++audio_drop_count_;
            dropped_oldest = true;
        }
        audio_queue_.push_back(VoiceNetAudioItem{gen, captured_us, std::move(packet)});
        cv_.notify_one();
        return !dropped_oldest;
    }

    // Waits until either a control command or a current-generation audio frame is ready,
    // or until Stop() is called. Returns false only when stopped and drained.
    bool WaitPop(VoiceNetWorkItem& out) {
        std::unique_lock<std::mutex> lock(mutex_);
        while (true) {
            PruneStaleAudioLocked();
            if (!control_queue_.empty()) {
                out.is_control = true;
                out.control = std::move(control_queue_.front());
                control_queue_.pop_front();
                return true;
            }
            if (!audio_queue_.empty()) {
                out.is_control = false;
                out.audio = std::move(audio_queue_.front());
                audio_queue_.pop_front();
                return true;
            }
            if (stopped_) {
                return false;
            }
            cv_.wait(lock);
        }
    }

    void ClearAudio() noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        audio_queue_.clear();
    }

    void RecordAudioUploaded(int64_t now_us) noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        if (first_upload_us_ == 0 && now_us > 0) {
            first_upload_us_ = now_us;
        }
        ++uploaded_packets_;
    }

    int64_t first_upload_us() const noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        return first_upload_us_;
    }

    uint32_t uploaded_packets() const noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        return uploaded_packets_;
    }

    uint32_t audio_drop_count() const noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        return audio_drop_count_;
    }

    uint32_t control_drop_count() const noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        return control_drop_count_;
    }

    size_t audio_depth() const noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        return audio_queue_.size();
    }

    size_t control_depth() const noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        return control_queue_.size();
    }

    void Stop() noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        stopped_ = true;
        audio_queue_.clear();
        cv_.notify_all();
    }

    void Reset() noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        stopped_ = false;
        control_queue_.clear();
        audio_queue_.clear();
        first_upload_us_ = 0;
        uploaded_packets_ = 0;
        cv_.notify_all();
    }

private:
    void PruneStaleAudioLocked() noexcept {
        while (!audio_queue_.empty() && audio_queue_.front().generation != generation_) {
            audio_queue_.pop_front();
        }
    }

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<VoiceNetControlCmd> control_queue_;
    std::deque<VoiceNetAudioItem> audio_queue_;
    uint32_t generation_ = 1U;
    uint32_t audio_drop_count_ = 0U;
    uint32_t control_drop_count_ = 0U;
    int64_t first_upload_us_ = 0;
    uint32_t uploaded_packets_ = 0U;
    bool stopped_ = false;
};

// Pure host-testable policy governing asynchronous idle control-channel preconnect,
// keepalive heartbeat, and bounded exponential reconnect backoff (2s -> 4s -> 8s -> 16s -> 30s -> 60s).
class InstantConnectPolicy {
public:
    static constexpr int64_t kDefaultHeartbeatUs = 25LL * 1000000LL;
    static constexpr int64_t kBackoffStepsUs[6] = {
        2LL * 1000000LL, 4LL * 1000000LL, 8LL * 1000000LL,
        16LL * 1000000LL, 30LL * 1000000LL, 60LL * 1000000LL,
    };

    void OnWifiConnected(int64_t now_us) noexcept {
        wifi_connected_ = true;
        fail_streak_ = 0U;
        next_retry_us_ = now_us;
    }

    void OnWifiDisconnected() noexcept {
        wifi_connected_ = false;
        in_standby_ = false;
        preconnect_in_flight_ = false;
        next_retry_us_ = 0;
        last_heartbeat_us_ = 0;
    }

    void OnPreconnectStarted() noexcept { preconnect_in_flight_ = true; }

    void OnPreconnectSuccess(int64_t now_us, int heartbeat_sec = 25) noexcept {
        preconnect_in_flight_ = false;
        in_standby_ = true;
        fail_streak_ = 0U;
        next_retry_us_ = 0;
        last_heartbeat_us_ = now_us;
        if (heartbeat_sec >= 5 && heartbeat_sec <= 60) {
            heartbeat_interval_us_ = static_cast<int64_t>(heartbeat_sec) * 1000000LL;
        }
    }

    void OnPreconnectFailure(int64_t now_us) noexcept {
        preconnect_in_flight_ = false;
        in_standby_ = false;
        const size_t idx = (fail_streak_ < 6U) ? fail_streak_ : 5U;
        if (fail_streak_ < 6U) {
            ++fail_streak_;
        }
        next_retry_us_ = now_us + kBackoffStepsUs[idx];
    }

    void OnChannelClosed(int64_t now_us) noexcept {
        in_standby_ = false;
        preconnect_in_flight_ = false;
        OnPreconnectFailure(now_us);
    }

    void OnEnteredStandby(int64_t now_us) noexcept {
        in_standby_ = true;
        preconnect_in_flight_ = false;
        fail_streak_ = 0U;
        next_retry_us_ = 0;
        last_heartbeat_us_ = now_us;
    }

    void OnExitedStandby() noexcept { in_standby_ = false; }

    bool ShouldPreconnectNow(int64_t now_us) const noexcept {
        if (!wifi_connected_ || in_standby_ || preconnect_in_flight_) {
            return false;
        }
        return now_us >= next_retry_us_;
    }

    bool ShouldHeartbeatNow(int64_t now_us) const noexcept {
        if (!wifi_connected_ || !in_standby_) {
            return false;
        }
        return (now_us - last_heartbeat_us_) >= heartbeat_interval_us_;
    }

    void MarkHeartbeatSent(int64_t now_us) noexcept { last_heartbeat_us_ = now_us; }

    bool wifi_connected() const noexcept { return wifi_connected_; }
    bool in_standby() const noexcept { return in_standby_; }
    bool preconnect_in_flight() const noexcept { return preconnect_in_flight_; }
    uint32_t fail_streak() const noexcept { return fail_streak_; }
    int64_t next_retry_us() const noexcept { return next_retry_us_; }

private:
    bool wifi_connected_ = false;
    bool in_standby_ = false;
    bool preconnect_in_flight_ = false;
    uint32_t fail_streak_ = 0U;
    int64_t next_retry_us_ = 0;
    int64_t last_heartbeat_us_ = 0;
    int64_t heartbeat_interval_us_ = kDefaultHeartbeatUs;
};

}  // namespace deskbot_fw

#endif  // _DESKBOT_VOICE_NET_WORKER_H_
