#pragma once
#include "deskbot_scenario_engine.h"
#include "deskbot_autoplay.h"
#include <cstdint>

namespace deskbot {
// One canonical scheduler for Idle, next gestures and manual playback history.
class IdleDirector {
public:
    void Attach(ScenarioEngine& engine);
    void SetEnabled(bool enabled) { enabled_ = enabled; idle_timer_ms_ = 0; }
    bool IsEnabled() const { return enabled_; }
    void SetSeed(uint32_t seed);
    void SetIntervalRange(float min_s, float max_s);
    void NotifyUserActivity() { idle_timer_ms_ = 0; }
    ScenarioId TriggerNext(ScenarioEngine& engine, AutoplayTrigger trigger = AutoplayTrigger::kNext);
    void Tick(uint32_t elapsed_ms, DeviceUiState state, ScenarioEngine& engine);
    AutoplayScheduler& Scheduler() { return scheduler_; }
    const AutoplayScheduler& Scheduler() const { return scheduler_; }
private:
    static void Playback(const char* name, bool started, bool completed, uint8_t priority, void* user);
    uint32_t NextRest(bool after_long);
    bool enabled_ = true;
    uint32_t interval_min_ms_ = 20000, interval_max_ms_ = 45000;
    uint64_t idle_timer_ms_ = 0;
    uint32_t next_trigger_ms_ = 20000;
    int pending_scene_ = -1;
    AutoplayTrigger pending_trigger_ = AutoplayTrigger::kIdle;
    AutoplayScheduler scheduler_{};
    ScenarioDef next_def_{};
};
} // namespace deskbot
