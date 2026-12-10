#include "deskbot_idle_director.h"

#include <algorithm>

namespace deskbot {

namespace {

struct IdleCandidate {
    ScenarioId id;
    uint8_t    weight;
};

static constexpr IdleCandidate kIdlePool[] = {
    {ScenarioId::kIdleButterfly,    28},
    {ScenarioId::kIdleCatWalk,      26},
    {ScenarioId::kIdleDogPlay,      26},
    {ScenarioId::kIdleFishSwim,     22},
    {ScenarioId::kIdleGaming,       22},
    {ScenarioId::kIdleBouncingBall, 24},
    {ScenarioId::kIdlePeekaboo,     22},
    {ScenarioId::kIdleYawnStretch,  18},
    {ScenarioId::kMusicGroove,      18},
    {ScenarioId::kCoffeeBreak,      16},
    {ScenarioId::kBeachChill,       14},
    {ScenarioId::kMovieNight,       14},
    {ScenarioId::kSpaMassage,       14},
    {ScenarioId::kYummyFood,        12},
    {ScenarioId::kChristmas,        10},
};

} // namespace

uint32_t IdleDirector::NextRand() {
    rng_state_ = rng_state_ * 1664525U + 1013904223U;
    return rng_state_;
}

void IdleDirector::SetIntervalRange(float min_s, float max_s) {
    interval_min_s_ = std::max(3.0f, min_s);
    interval_max_s_ = std::max(interval_min_s_, max_s);
    if (next_trigger_s_ > interval_max_s_) {
        next_trigger_s_ = interval_max_s_;
    }
}

void IdleDirector::SetExternalScenarioPicker(ExternalScenarioPickerFn picker,
                                             void* user_data,
                                             uint8_t external_chance_pct) {
    ext_picker_ = picker;
    ext_user_data_ = user_data;
    ext_chance_pct_ = std::min<uint8_t>(external_chance_pct, 100U);
}

void IdleDirector::NotifyUserActivity() {
    idle_timer_s_ = 0.0f;
}

ScenarioId IdleDirector::PickNextScenario(const ScenarioEngine& engine) {
    // 25% chance to showcase current weather if weather has been synced
    const WeatherCondition wc = engine.GetWeatherCondition();
    if (wc != WeatherCondition::kUnknown && (NextRand() % 4U) == 0U) {
        const ScenarioId wid = ScenarioIdForWeather(wc, engine.GetWeatherTempC());
        if (wid != ScenarioId::kNone && wid != last_picked_) {
            last_picked_ = wid;
            return wid;
        }
    }

    uint32_t total_weight = 0;
    for (const auto& c : kIdlePool) {
        if (c.id != last_picked_) {
            total_weight += c.weight;
        }
    }
    if (total_weight == 0U) {
        return ScenarioId::kIdleButterfly;
    }

    uint32_t pick = NextRand() % total_weight;
    for (const auto& c : kIdlePool) {
        if (c.id == last_picked_) {
            continue;
        }
        if (pick < c.weight) {
            last_picked_ = c.id;
            return c.id;
        }
        pick -= c.weight;
    }
    return ScenarioId::kIdleButterfly;
}

ScenarioId IdleDirector::TriggerNext(ScenarioEngine& engine) {
    if (ext_picker_ != nullptr && ext_chance_pct_ > 0U && (NextRand() % 100U) < ext_chance_pct_) {
        if (ext_picker_(NextRand(), ext_tmp_def_, ext_user_data_)) {
            if (ext_tmp_def_.duration_ms == 0U || ext_tmp_def_.duration_ms > 14000U || ext_tmp_def_.loop) {
                ext_tmp_def_.duration_ms = 14000U;
                ext_tmp_def_.loop = false;
            }
            if (engine.PlayCustomScenario(ext_tmp_def_, 10)) {
                idle_timer_s_ = 0.0f;
                const float r01 = static_cast<float>(NextRand() & 0xFFFFU) / 65535.0f;
                next_trigger_s_ = interval_min_s_ + r01 * (interval_max_s_ - interval_min_s_);
                return kCustomScenarioId;
            }
        }
    }

    const ScenarioId next_id = PickNextScenario(engine);
    // Cap auto-IDLE scenarios at 14s so looping entries rotate naturally back to calm IDLE
    engine.PlayScenario(next_id, 14000U, 10);
    idle_timer_s_ = 0.0f;
    const float r01 = static_cast<float>(NextRand() & 0xFFFFU) / 65535.0f;
    next_trigger_s_ = interval_min_s_ + r01 * (interval_max_s_ - interval_min_s_);
    return next_id;
}

void IdleDirector::Tick(uint32_t dt_ms, DeviceUiState state, ScenarioEngine& engine) {
    if (!enabled_ || state != DeviceUiState::kIdle || engine.IsActive()) {
        if (state != DeviceUiState::kIdle) {
            idle_timer_s_ = 0.0f;
        }
        return;
    }

    const float dt_s = std::clamp(static_cast<float>(dt_ms) * 0.001f, 0.001f, 0.050f);
    idle_timer_s_ += dt_s;
    if (idle_timer_s_ >= next_trigger_s_) {
        TriggerNext(engine);
    }
}

} // namespace deskbot
