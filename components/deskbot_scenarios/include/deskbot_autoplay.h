#pragma once

#include "deskbot_rig_registry.h"
#include <array>
#include <cstdint>

namespace deskbot {

enum class AutoplayGroup : uint8_t { kShort, kLong, kContext, kDisabled };
enum class AutoplayTrigger : uint8_t { kIdle, kNext, kManual, kReactive };
enum class AutoplayEventKind : uint8_t { kStarted, kCompleted, kInterrupted, kRejected, kWaiting };

struct AutoplayContext {
    int8_t local_hour = -1; // Unknown time fails closed for time-specific performances.
    bool charging = false;
    bool focus = false;
    bool quiet = false;
    bool external_music = false;
    bool birthday = false;
};

struct AutoplayEvent {
    uint64_t at_ms = 0;
    uint8_t scene = 255;
    AutoplayGroup group = AutoplayGroup::kDisabled;
    AutoplayTrigger trigger = AutoplayTrigger::kManual;
    AutoplayEventKind kind = AutoplayEventKind::kWaiting;
};

// Fixed storage only. Policy deliberately does not change authored DBS/eyes/voice/servo/NVS.
class AutoplayScheduler {
public:
    static constexpr uint64_t kAllScenes = (uint64_t{1} << kLibrarySceneCount) - 1;
    static constexpr size_t kLogCapacity = 32;
    void SetSeed(uint32_t seed);
    void Advance(uint32_t elapsed_ms) { now_ms_ += elapsed_ms; }
    uint64_t NowMs() const { return now_ms_; }
    void SetContext(const AutoplayContext& context) { context_ = context; }
    const AutoplayContext& GetContext() const { return context_; }
    void UpdateEnvironment(int8_t local_hour, bool charging);
    void UpdateWeather(WeatherCondition weather);
    void SetAvailableMask(uint64_t mask) { available_ = mask & kAllScenes; }
    // Propose never consumes a bag or history. Only Accepted commits a start.
    int Propose();
    void Accepted(const char* canonical_name, AutoplayTrigger trigger);
    void Ended(const char* canonical_name, bool completed);
    void Rejected(int scene, AutoplayTrigger trigger);
    uint32_t RestMs(bool after_long = false);
    uint32_t DrawBounded(uint32_t bound);
    uint64_t EligibleMask(AutoplayGroup group) const;
    uint64_t PlayedMask(AutoplayGroup group) const;
    uint32_t Round(AutoplayGroup group) const;
    size_t EventCount() const { return log_count_; }
    uint64_t TotalEvents() const { return total_events_; }
    const AutoplayEvent& EventAt(size_t chronological_index) const;
    static AutoplayGroup GroupFor(size_t scene);
    static int IndexOf(const char* name);
    static const char* GroupName(AutoplayGroup group);
    static const char* TriggerName(AutoplayTrigger trigger);
    static const char* EventName(AutoplayEventKind kind);
    static const char* EventReason(const AutoplayEvent& event);

private:
    uint32_t NextRand();
    int Choose(AutoplayGroup group);
    bool ContextAllows(size_t scene) const;
    void Log(int scene, AutoplayTrigger trigger, AutoplayEventKind kind);
    uint64_t now_ms_ = 0, seen_ = 0, available_ = kAllScenes, total_events_ = 0;
    std::array<AutoplayTrigger, kLibrarySceneCount> last_trigger_{};
    std::array<uint64_t, kLibrarySceneCount> last_start_{};
    std::array<uint64_t, 3> played_{};
    std::array<uint32_t, 3> rounds_{};
    std::array<uint8_t, 8> recent_{};
    size_t recent_count_ = 0, recent_head_ = 0;
    std::array<AutoplayEvent, kLogCapacity> log_{};
    size_t log_count_ = 0, log_head_ = 0;
    uint32_t rng_ = 0x9e3779b9U;
    uint32_t short_since_long_ = 0, next_long_after_ = 5, non_context_ = 0;
    uint64_t last_long_ = 0, last_context_ = 0, weather_updated_ = 0;
    bool long_seen_ = false, context_seen_ = false, weather_known_ = false;
    WeatherCondition weather_ = WeatherCondition::kUnknown;
    ScenarioCategory last_category_ = ScenarioCategory::kIdlePlay;
    uint8_t same_category_ = 0;
    AutoplayContext context_{};
};
} // namespace deskbot
