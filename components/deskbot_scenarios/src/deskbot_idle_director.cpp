#include "deskbot_idle_director.h"
#include <algorithm>
#include <cmath>

namespace deskbot {
void IdleDirector::Attach(ScenarioEngine& engine) { engine.SetPlaybackObserver(Playback, this); }
void IdleDirector::SetSeed(uint32_t seed) {
    scheduler_.SetSeed(seed); next_trigger_ms_ = NextRest(false); idle_timer_ms_ = 0;
}
void IdleDirector::SetIntervalRange(float min_s, float max_s) {
    if (!std::isfinite(min_s) || !std::isfinite(max_s)) return;
    interval_min_ms_ = static_cast<uint32_t>(std::clamp(min_s, 3.0f, 3600.0f) * 1000);
    interval_max_ms_ = static_cast<uint32_t>(std::clamp(max_s, interval_min_ms_ * .001f, 3600.0f) * 1000);
    next_trigger_ms_ = NextRest(false);
}
uint32_t IdleDirector::NextRest(bool after_long) {
    if (after_long || scheduler_.GetContext().focus) return scheduler_.RestMs(after_long);
    return interval_min_ms_ + scheduler_.DrawBounded(interval_max_ms_ - interval_min_ms_ + 1);
}
void IdleDirector::Playback(const char* name, bool started, bool completed, uint8_t priority, void* user) {
    auto& self = *static_cast<IdleDirector*>(user);
    const int i = AutoplayScheduler::IndexOf(name);
    if (started) {
        const bool reactive = priority == 16 || priority == 22 || priority == 24 || priority == 28;
        const auto trigger = i >= 0 && i == self.pending_scene_ ? self.pending_trigger_ : reactive ? AutoplayTrigger::kReactive : AutoplayTrigger::kManual;
        self.scheduler_.Accepted(name, trigger);
    } else {
        self.scheduler_.Ended(name, completed);
        self.next_trigger_ms_ = self.NextRest(i >= 0 && AutoplayScheduler::GroupFor(i) == AutoplayGroup::kLong);
    }
    self.idle_timer_ms_ = 0;
}
ScenarioId IdleDirector::TriggerNext(ScenarioEngine& engine, AutoplayTrigger trigger) {
    Attach(engine);
    if (!engine.CanAutoplay()) { scheduler_.Rejected(-1, trigger); return ScenarioId::kNone; }
    pending_scene_ = scheduler_.Propose(); pending_trigger_ = trigger;
    if (pending_scene_ < 0) { scheduler_.Rejected(-1, trigger); idle_timer_ms_ = 0; next_trigger_ms_ = 5000; return ScenarioId::kNone; }
    const int selected = pending_scene_;
    bool ok = LoadLibraryScenario(RigRecipeAt(selected).name, next_def_);
    if (ok) { next_def_.loop = false; ok = engine.PlayCustomScenario(next_def_, 10); }
    pending_scene_ = -1;
    if (!ok) scheduler_.Rejected(selected, trigger);
    idle_timer_ms_ = 0;
    if (!ok) next_trigger_ms_ = 5000;
    return ok ? kCustomScenarioId : ScenarioId::kNone;
}
void IdleDirector::Tick(uint32_t elapsed_ms, DeviceUiState state, ScenarioEngine& engine) {
    scheduler_.Advance(elapsed_ms);
    auto context = scheduler_.GetContext(); context.external_music = engine.IsExternalMusicMode(); scheduler_.SetContext(context);
    if (!enabled_ || state != DeviceUiState::kIdle || context.external_music) { idle_timer_ms_ = 0; return; }
    if (engine.IsActive()) return;
    idle_timer_ms_ += elapsed_ms;
    if (idle_timer_ms_ >= next_trigger_ms_) TriggerNext(engine, AutoplayTrigger::kIdle);
}
} // namespace deskbot
