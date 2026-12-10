#pragma once

#include "deskbot_scenario_engine.h"
#include <cstdint>

namespace deskbot {

// Autonomous IDLE director that picks playful, context-aware scenarios when Deskbot-2 is idle.
class IdleDirector {
public:
    using ExternalScenarioPickerFn = bool (*)(uint32_t rng_val, ScenarioDef& out_def, void* user_data);

    IdleDirector() = default;

    void SetEnabled(bool enabled) { enabled_ = enabled; }
    bool IsEnabled() const { return enabled_; }

    void SetIntervalRange(float min_s, float max_s);
    void SetExternalScenarioPicker(ExternalScenarioPickerFn picker,
                                   void* user_data = nullptr,
                                   uint8_t external_chance_pct = 50U);
    void NotifyUserActivity();

    // Immediately picks and plays the next weighted IDLE scenario (useful for demo/testing).
    ScenarioId TriggerNext(ScenarioEngine& engine);

    void Tick(uint32_t dt_ms, DeviceUiState state, ScenarioEngine& engine);

private:
    ScenarioId PickNextScenario(const ScenarioEngine& engine);
    uint32_t NextRand();

    bool       enabled_ = true;
    float      interval_min_s_ = 12.0f;
    float      interval_max_s_ = 24.0f;
    float      idle_timer_s_ = 0.0f;
    float      next_trigger_s_ = 14.0f;
    ScenarioId last_picked_ = ScenarioId::kNone;
    uint32_t   rng_state_ = 0xCAFEBABEU;
    ExternalScenarioPickerFn ext_picker_ = nullptr;
    void*      ext_user_data_ = nullptr;
    uint8_t    ext_chance_pct_ = 50U;
    ScenarioDef ext_tmp_def_{};
};

} // namespace deskbot
