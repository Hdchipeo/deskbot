#include "deskbot_autoplay.h"
#include <algorithm>
#include <cstring>

namespace deskbot {
namespace {
unsigned Count(uint64_t mask) {
    unsigned n = 0;
    while (mask) { mask &= mask - 1; ++n; }
    return n;
}
bool Named(size_t i, const char* name) { return std::strcmp(RigRecipeAt(i).name, name) == 0; }
}

void AutoplayScheduler::SetSeed(uint32_t seed) {
    rng_ = seed ? seed : 0x9e3779b9U;
    next_long_after_ = 4 + DrawBounded(3);
}
uint32_t AutoplayScheduler::NextRand() {
    rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
    return rng_;
}
uint32_t AutoplayScheduler::DrawBounded(uint32_t bound) {
    if (!bound) return 0;
    const uint32_t threshold = (0U - bound) % bound;
    uint32_t value;
    do { value = NextRand(); } while (value < threshold);
    return value % bound;
}
void AutoplayScheduler::UpdateEnvironment(int8_t hour, bool charging) {
    context_.local_hour = hour >= 0 && hour < 24 ? hour : -1;
    context_.charging = charging;
}
void AutoplayScheduler::UpdateWeather(WeatherCondition weather) {
    weather_ = weather; weather_updated_ = now_ms_;
    weather_known_ = weather != WeatherCondition::kUnknown;
}
AutoplayGroup AutoplayScheduler::GroupFor(size_t i) {
    const auto& r = RigRecipeAt(i);
    if (r.action == RigAction::Actor) return AutoplayGroup::kLong;
    if (r.action == RigAction::Wake || r.action == RigAction::Drink ||
        r.action == RigAction::Focus || r.action == RigAction::Charge || r.action == RigAction::Weather)
        return AutoplayGroup::kContext;
    return r.idle_weight ? AutoplayGroup::kShort : AutoplayGroup::kDisabled;
}
int AutoplayScheduler::IndexOf(const char* name) {
    const char* canonical = name ? ResolveLibraryName(name) : nullptr;
    if (canonical) for (size_t i = 0; i < kLibrarySceneCount; ++i)
        if (!std::strcmp(canonical, RigRecipeAt(i).name)) return static_cast<int>(i);
    return -1;
}
bool AutoplayScheduler::ContextAllows(size_t i) const {
    if (context_.quiet || context_.external_music) return false;
    const auto& r = RigRecipeAt(i);
    const auto group = GroupFor(i);
    if (group == AutoplayGroup::kDisabled) return false;
    if (context_.focus && group == AutoplayGroup::kLong) return false;
    if (context_.focus && group == AutoplayGroup::kShort && r.action != RigAction::Stretch) return false;
    const int h = context_.local_hour;
    const bool morning = h >= 6 && h < 11;
    if (r.action == RigAction::Wake || Named(i, "act_breakfast")) return morning;
    if (Named(i, "act_sleep_poke")) return h >= 21 || (h >= 0 && h < 6);
    if (Named(i, "act_bartender")) return h >= 17 && h < 24;
    if (Named(i, "act_birthday")) return context_.birthday;
    if (r.action == RigAction::Charge) return context_.charging;
    if (r.action == RigAction::Focus) return context_.focus;
    if (r.action == RigAction::Drink) return h >= 8 && h < 22;
    if (r.action == RigAction::Weather) {
        if (!weather_known_ || now_ms_ - weather_updated_ >= 3600000) return false;
        const bool sun = weather_ == WeatherCondition::kSunny || weather_ == WeatherCondition::kHot;
        const bool rain = weather_ == WeatherCondition::kRain || weather_ == WeatherCondition::kStorm;
        return r.variant == 1 ? sun : rain;
    }
    return true;
}
uint64_t AutoplayScheduler::EligibleMask(AutoplayGroup group) const {
    uint64_t mask = 0;
    for (size_t i = 0; i < kLibrarySceneCount; ++i)
        if ((available_ & (uint64_t{1} << i)) && GroupFor(i) == group && ContextAllows(i)) mask |= uint64_t{1} << i;
    return mask;
}
uint64_t AutoplayScheduler::PlayedMask(AutoplayGroup g) const {
    return g == AutoplayGroup::kDisabled ? 0 : played_[static_cast<size_t>(g)];
}
uint32_t AutoplayScheduler::Round(AutoplayGroup g) const {
    return g == AutoplayGroup::kDisabled ? 0 : rounds_[static_cast<size_t>(g)];
}
int AutoplayScheduler::Choose(AutoplayGroup group) {
    const uint64_t base = EligibleMask(group);
    uint64_t candidates = base & ~PlayedMask(group);
    if (!candidates) candidates = base; // Round reset is committed only on acceptance.
    const size_t recent_limit = std::min<size_t>(recent_count_, Count(base) > 0 ? Count(base) - 1 : 0);
    for (size_t j = 0; j < recent_limit; ++j) {
        const auto i = recent_[(recent_head_ + recent_.size() - 1 - j) % recent_.size()];
        candidates &= ~(uint64_t{1} << i);
    }
    uint64_t alternative_category = 0;
    for (size_t i = 0; i < kLibrarySceneCount; ++i) {
        const uint64_t bit = uint64_t{1} << i;
        const uint64_t cooldown = group == AutoplayGroup::kLong ? 1200000 : group == AutoplayGroup::kContext ? 900000 : 300000;
        if ((seen_ & bit) && now_ms_ - last_start_[i] < cooldown) candidates &= ~bit;
        if (RigRecipeAt(i).category != last_category_) alternative_category |= bit;
    }
    if (same_category_ >= 2 && (candidates & alternative_category)) candidates &= alternative_category;
    std::array<uint32_t, kLibrarySceneCount> weights{};
    uint32_t total = 0;
    for (size_t i = 0; i < kLibrarySceneCount; ++i) if (candidates & (uint64_t{1} << i)) {
        const uint32_t age = (seen_ & (uint64_t{1} << i)) ? static_cast<uint32_t>(std::min<uint64_t>(3, (now_ms_ - last_start_[i]) / 600000)) : 3;
        weights[i] = static_cast<uint32_t>(std::clamp<int>(RigRecipeAt(i).idle_weight, 6, 12)) * (1 + age);
        total += weights[i];
    }
    if (!total) return -1;
    uint32_t pick = DrawBounded(total);
    for (size_t i = 0; i < weights.size(); ++i) {
        if (pick < weights[i]) return static_cast<int>(i);
        pick -= weights[i];
    }
    return -1;
}
int AutoplayScheduler::Propose() {
    if (context_.quiet || context_.external_music) return -1;
    if (!context_.focus && short_since_long_ >= next_long_after_ &&
        (!long_seen_ || now_ms_ - last_long_ >= 300000)) {
        const int i = Choose(AutoplayGroup::kLong);
        if (i >= 0) return i;
    }
    if ((non_context_ >= 3 || context_.focus) && (!context_seen_ || now_ms_ - last_context_ >= 180000) &&
        (non_context_ >= 6 || context_.focus || DrawBounded(5) == 0)) {
        const int i = Choose(AutoplayGroup::kContext);
        if (i >= 0) return i;
    }
    const int short_scene = Choose(AutoplayGroup::kShort);
    if (short_scene >= 0) return short_scene;
    if (!EligibleMask(AutoplayGroup::kShort)) {
        if (!context_seen_ || now_ms_ - last_context_ >= 180000) {
            const int contextual = Choose(AutoplayGroup::kContext);
            if (contextual >= 0) return contextual;
        }
        if (!context_.focus && (!long_seen_ || now_ms_ - last_long_ >= 300000)) return Choose(AutoplayGroup::kLong);
    }
    return -1;
}
void AutoplayScheduler::Accepted(const char* name, AutoplayTrigger trigger) {
    const int index = IndexOf(name);
    if (index < 0) return;
    const auto i = static_cast<size_t>(index);
    const auto g = GroupFor(i);
    if (g != AutoplayGroup::kDisabled) {
        auto& bag = played_[static_cast<size_t>(g)];
        const uint64_t base = EligibleMask(g);
        if (base && !(base & ~bag)) { bag &= ~base; ++rounds_[static_cast<size_t>(g)]; }
        bag |= uint64_t{1} << i;
    }
    seen_ |= uint64_t{1} << i; last_start_[i] = now_ms_; last_trigger_[i] = trigger;
    recent_[recent_head_] = static_cast<uint8_t>(i); recent_head_ = (recent_head_ + 1) % recent_.size();
    recent_count_ = std::min(recent_count_ + 1, recent_.size());
    if (RigRecipeAt(i).category == last_category_) same_category_ = std::min<int>(3, same_category_ + 1);
    else { last_category_ = RigRecipeAt(i).category; same_category_ = 1; }
    if (g == AutoplayGroup::kLong) {
        last_long_ = now_ms_; long_seen_ = true; short_since_long_ = 0; next_long_after_ = 4 + DrawBounded(3);
    } else if (g == AutoplayGroup::kShort) ++short_since_long_;
    if (g == AutoplayGroup::kContext) { non_context_ = 0; last_context_ = now_ms_; context_seen_ = true; }
    else if (g != AutoplayGroup::kDisabled) ++non_context_;
    Log(index, trigger, AutoplayEventKind::kStarted);
}
void AutoplayScheduler::Ended(const char* name, bool completed) {
    const int i = IndexOf(name);
    if (i >= 0) Log(i, last_trigger_[static_cast<size_t>(i)], completed ? AutoplayEventKind::kCompleted : AutoplayEventKind::kInterrupted);
}
void AutoplayScheduler::Rejected(int scene, AutoplayTrigger trigger) { Log(scene, trigger, scene < 0 ? AutoplayEventKind::kWaiting : AutoplayEventKind::kRejected); }
uint32_t AutoplayScheduler::RestMs(bool after_long) {
    if (context_.focus) return 60000 + DrawBounded(60001);
    return after_long ? 45000 + DrawBounded(45001) : 20000 + DrawBounded(25001);
}
void AutoplayScheduler::Log(int scene, AutoplayTrigger trigger, AutoplayEventKind kind) {
    ++total_events_;
    auto& e = log_[log_head_]; e.at_ms = now_ms_; e.scene = scene < 0 ? 255 : static_cast<uint8_t>(scene);
    e.group = scene < 0 ? AutoplayGroup::kDisabled : GroupFor(static_cast<size_t>(scene)); e.trigger = trigger; e.kind = kind;
    log_head_ = (log_head_ + 1) % log_.size(); log_count_ = std::min(log_count_ + 1, log_.size());
}
const AutoplayEvent& AutoplayScheduler::EventAt(size_t i) const {
    return log_[(log_head_ + log_.size() - log_count_ + std::min(i, log_count_ ? log_count_ - 1 : 0)) % log_.size()];
}
const char* AutoplayScheduler::GroupName(AutoplayGroup g) { const char* n[] = {"short", "long", "context", "disabled"}; return n[static_cast<size_t>(g)]; }
const char* AutoplayScheduler::TriggerName(AutoplayTrigger t) { const char* n[] = {"idle", "next", "manual", "reactive"}; return n[static_cast<size_t>(t)]; }
const char* AutoplayScheduler::EventName(AutoplayEventKind k) { const char* n[] = {"started", "completed", "interrupted", "rejected", "waiting"}; return n[static_cast<size_t>(k)]; }
const char* AutoplayScheduler::EventReason(const AutoplayEvent& e) {
    switch (e.kind) {
        case AutoplayEventKind::kStarted: return e.trigger == AutoplayTrigger::kManual ? "explicit" : e.trigger == AutoplayTrigger::kReactive ? "device_context" : "shuffle_bag";
        case AutoplayEventKind::kCompleted: return "authored_end";
        case AutoplayEventKind::kInterrupted: return "preempt_stop_or_budget";
        case AutoplayEventKind::kRejected: return "load_or_priority";
        case AutoplayEventKind::kWaiting: return "state_context_cooldown_or_recent";
    }
    return "unknown";
}
} // namespace deskbot
