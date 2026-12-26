#include "deskbot_idle_director.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <array>
#include <algorithm>
#include <new>

using namespace deskbot;
static size_t allocations = 0;
void* operator new(std::size_t n) { ++allocations; if (auto* p = std::malloc(n)) return p; throw std::bad_alloc(); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
#define REQUIRE(x) do { if (!(x)) { std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x); return 1; } } while (0)
static uint64_t Bit(const char* name) { const int i=AutoplayScheduler::IndexOf(name); return i<0?0:uint64_t{1}<<i; }
static unsigned Count(uint64_t v) { unsigned n=0;while(v){v&=v-1;++n;}return n; }
static const AutoplayEvent& Last(const AutoplayScheduler& s) { return s.EventAt(s.EventCount()-1); }
int main(int argc,char** argv) {
    // Same seed is reproducible; different seeds change an actual accepted sequence.
    AutoplayScheduler a,b,c; a.SetSeed(42);b.SetSeed(42);c.SetSeed(43);
    a.UpdateEnvironment(12,false);b.UpdateEnvironment(12,false);c.UpdateEnvironment(12,false);
    unsigned different=0;
    for(unsigned t=0;t<200;++t){
        a.Advance(90000);b.Advance(90000);c.Advance(90000);
        const int x=a.Propose(),y=b.Propose(),z=c.Propose();REQUIRE(x==y);
        different+=x!=z;
        if(x>=0){a.Accepted(RigRecipeAt(x).name,AutoplayTrigger::kIdle);b.Accepted(RigRecipeAt(y).name,AutoplayTrigger::kIdle);}
        if(z>=0)c.Accepted(RigRecipeAt(z).name,AutoplayTrigger::kIdle);
    }
    REQUIRE(different>100);
    // Policy gates, including all ten long scenes in their actual contexts.
    AutoplayScheduler gates;gates.UpdateEnvironment(12,false);
    REQUIRE(Count(gates.EligibleMask(AutoplayGroup::kShort))==12);
    REQUIRE(Count(gates.EligibleMask(AutoplayGroup::kLong))==6);
    REQUIRE(!(gates.EligibleMask(AutoplayGroup::kContext)&Bit("battery_charge__v1")));
    REQUIRE(!(gates.EligibleMask(AutoplayGroup::kLong)&Bit("act_birthday")));
    gates.UpdateEnvironment(8,true);gates.UpdateWeather(WeatherCondition::kRain);
    REQUIRE(gates.EligibleMask(AutoplayGroup::kLong)&Bit("act_breakfast"));
    REQUIRE(gates.EligibleMask(AutoplayGroup::kContext)&Bit("battery_charge__v1"));
    REQUIRE(gates.EligibleMask(AutoplayGroup::kContext)&Bit("weather_rainy__v1"));
    REQUIRE(!(gates.EligibleMask(AutoplayGroup::kContext)&Bit("weather_sunny__v1")));
    gates.Advance(3600000);REQUIRE(!(gates.EligibleMask(AutoplayGroup::kContext)&Bit("weather_rainy__v1")));
    uint64_t all_long=gates.EligibleMask(AutoplayGroup::kLong);
    gates.UpdateEnvironment(12,false);all_long|=gates.EligibleMask(AutoplayGroup::kLong);
    gates.UpdateEnvironment(22,false);REQUIRE(gates.EligibleMask(AutoplayGroup::kLong)&Bit("act_sleep_poke"));
    REQUIRE(gates.EligibleMask(AutoplayGroup::kLong)&Bit("act_bartender"));
    auto context=gates.GetContext();context.birthday=true;gates.SetContext(context);
    REQUIRE(gates.EligibleMask(AutoplayGroup::kLong)&Bit("act_birthday"));
    all_long|=gates.EligibleMask(AutoplayGroup::kLong);REQUIRE(Count(all_long)==10);
    context.focus=true;gates.SetContext(context);REQUIRE(!gates.EligibleMask(AutoplayGroup::kLong));
    context.quiet=true;gates.SetContext(context);REQUIRE(gates.Propose()<0);
    context.quiet=false;context.external_music=true;gates.SetContext(context);REQUIRE(gates.Propose()<0);
    // 0/1 pools, cooldown does not get relaxed and failed starts do not consume a bag.
    AutoplayScheduler one;one.SetAvailableMask(0);REQUIRE(one.Propose()<0);
    one.SetAvailableMask(Bit("game_pet_play__v1"));const int pet=one.Propose();REQUIRE(pet>=0);
    const auto bag=one.PlayedMask(AutoplayGroup::kShort);
    one.Rejected(pet,AutoplayTrigger::kIdle);REQUIRE(one.PlayedMask(AutoplayGroup::kShort)==bag);
    one.Accepted(RigRecipeAt(pet).name,AutoplayTrigger::kManual);REQUIRE(one.Propose()<0);
    one.Advance(300000);REQUIRE(one.Propose()==pet);
    AutoplayScheduler contextual;contextual.UpdateEnvironment(12,true);contextual.SetAvailableMask(Bit("battery_charge__v1"));
    REQUIRE(contextual.Propose()==AutoplayScheduler::IndexOf("battery_charge__v1"));
    // A short-only pool must cover every eligible scene exactly once per bag.
    AutoplayScheduler bagged;bagged.SetSeed(2026);bagged.UpdateEnvironment(12,false);
    const auto short_mask=bagged.EligibleMask(AutoplayGroup::kShort);bagged.SetAvailableMask(short_mask);
    for(unsigned round=0;round<10;++round){uint64_t visited=0;
        for(unsigned k=0;k<Count(short_mask);++k){bagged.Advance(300000);const int i=bagged.Propose();REQUIRE(i>=0);
            REQUIRE(!(visited&(uint64_t{1}<<i)));visited|=uint64_t{1}<<i;bagged.Accepted(RigRecipeAt(i).name,AutoplayTrigger::kIdle);}
        REQUIRE(visited==short_mask);
    }
    // 100 seeds, 1000 accepted performances each: real scheduler, no renderer/time sleeps.
    FILE* csv=argc>1?std::fopen(argv[1],"w"):nullptr;
    if(csv)std::fputs("seed,turn,at_ms,scene,group\n",csv);
    uint64_t total_long=0,total_short=0,total_context=0;unsigned min_unique=50;
    const size_t before_allocations=allocations;
    for(uint32_t seed=1;seed<=100;++seed){
        AutoplayScheduler s;s.SetSeed(seed);s.UpdateEnvironment(12,false);
        std::array<uint64_t,kLibrarySceneCount> last{};uint64_t seen=0;
        std::array<int,8> history{};history.fill(-1);
        unsigned accepted=0,attempts=0,shorts=0;uint64_t previous_long=0;bool long_seen=false;
        while(accepted<1000&&++attempts<10000){s.Advance(40000);const int i=s.Propose();if(i<0)continue;
            for(int old:history)REQUIRE(old!=i);
            for(size_t h=history.size()-1;h>0;--h)history[h]=history[h-1];history[0]=i;
            const auto g=AutoplayScheduler::GroupFor(i);REQUIRE(g!=AutoplayGroup::kDisabled);
            const uint64_t cooldown=g==AutoplayGroup::kLong?1200000:g==AutoplayGroup::kContext?900000:300000;
            if(seen&(uint64_t{1}<<i))REQUIRE(s.NowMs()-last[i]>=cooldown);
            if(g==AutoplayGroup::kLong){REQUIRE(shorts>=4);if(long_seen)REQUIRE(s.NowMs()-previous_long>=300000);previous_long=s.NowMs();long_seen=true;shorts=0;++total_long;}
            if(g==AutoplayGroup::kShort){++shorts;++total_short;}if(g==AutoplayGroup::kContext)++total_context;
            seen|=uint64_t{1}<<i;last[i]=s.NowMs();s.Accepted(RigRecipeAt(i).name,AutoplayTrigger::kIdle);
            s.Ended(RigRecipeAt(i).name,true);s.Advance(g==AutoplayGroup::kLong?48000:6500);
            if(csv&&seed==1)std::fprintf(csv,"%u,%u,%llu,%s,%s\n",seed,accepted,static_cast<unsigned long long>(last[i]),RigRecipeAt(i).name,AutoplayScheduler::GroupName(g));
            ++accepted;
        }
        REQUIRE(accepted==1000);REQUIRE(Count(seen)==19);min_unique=std::min(min_unique,Count(seen)); // 12 short + 6 long + water at noon.
    }
    REQUIRE(allocations==before_allocations);REQUIRE(total_long>10000);
    if(csv)std::fclose(csv);
    // Actual LVGL engine acceptance / manual SD-equivalent definition / preemption.
    lv_init();auto* display=lv_display_create(466,466);DeskbotEyes eyes;REQUIRE(eyes.Init(lv_display_get_screen_active(display)));
    ScenarioEngine engine;REQUIRE(engine.Init(&eyes));IdleDirector director;director.Attach(engine);director.SetSeed(77);
    director.Scheduler().UpdateEnvironment(12,false);
    const auto config=eyes.GetConfig();const auto theme=eyes.GetEyeTheme();
    ScenarioDef def{};REQUIRE(LoadLibraryScenario("game_pet_play__v1",def));def.loop=false;
    REQUIRE(engine.PlayCustomScenario(def,25));REQUIRE(Last(director.Scheduler()).kind==AutoplayEventKind::kStarted);
    REQUIRE(Last(director.Scheduler()).trigger==AutoplayTrigger::kManual);
    const auto played=director.Scheduler().PlayedMask(AutoplayGroup::kShort);
    REQUIRE(director.TriggerNext(engine)==ScenarioId::kNone);REQUIRE(Last(director.Scheduler()).kind==AutoplayEventKind::kRejected);
    REQUIRE(director.Scheduler().PlayedMask(AutoplayGroup::kShort)==played);
    engine.Tick(20,DeviceUiState::kListening);REQUIRE(!engine.IsActive());REQUIRE(Last(director.Scheduler()).kind==AutoplayEventKind::kInterrupted);
    for(unsigned i=0;i<2000;++i){director.Tick(20,DeviceUiState::kListening,engine);engine.Tick(20,DeviceUiState::kListening);}
    REQUIRE(!engine.IsActive());
    eyes.SetDeviceState(DeviceUiState::kIdle);
    REQUIRE(director.TriggerNext(engine)!=ScenarioId::kNone);REQUIRE(std::strcmp(engine.GetActiveScenarioName(),"game_pet_play__v1"));
    for(unsigned i=0;i<4000&&engine.IsActive();++i){director.Tick(20,DeviceUiState::kIdle,engine);engine.Tick(20,DeviceUiState::kIdle);}
    REQUIRE(!engine.IsActive());REQUIRE(Last(director.Scheduler()).kind==AutoplayEventKind::kCompleted);
    REQUIRE(LoadLibraryScenario("act_read_work",def));def.loop=false;
    REQUIRE(engine.PlayCustomScenario(def,25,1000));
    for(unsigned i=0;i<100&&engine.IsActive();++i)engine.Tick(20,DeviceUiState::kIdle);
    REQUIRE(!engine.IsActive());REQUIRE(Last(director.Scheduler()).kind==AutoplayEventKind::kInterrupted);
    // Advance the actual timeline engine through 45 virtual minutes, including full long performances.
    IdleDirector journey;journey.Attach(engine);journey.SetSeed(2026);journey.Scheduler().UpdateEnvironment(12,false);
    uint64_t journey_events=0,journey_long=0,journey_seen=0;unsigned actual_starts=0,actual_completed=0;
    FILE* engine_csv=argc>2?std::fopen(argv[2],"w"):nullptr;
    if(engine_csv)std::fputs("at_ms,event,scene,group\n",engine_csv);
    for(unsigned tick=0;tick<54000;++tick){
        journey.Tick(50,DeviceUiState::kIdle,engine);engine.Tick(50,DeviceUiState::kIdle);
        const auto& scheduler=journey.Scheduler();
        const auto added=std::min<uint64_t>(scheduler.TotalEvents()-journey_events,scheduler.EventCount());
        for(size_t j=scheduler.EventCount()-added;j<scheduler.EventCount();++j){
            const auto& event=scheduler.EventAt(j);
            if(event.kind==AutoplayEventKind::kStarted){
                ++actual_starts;journey_seen|=uint64_t{1}<<event.scene;
                if(event.group==AutoplayGroup::kLong){journey_long|=uint64_t{1}<<event.scene;REQUIRE(engine.GetAuthoredDurationMs()==48000);}
            }
            if(event.kind==AutoplayEventKind::kCompleted)++actual_completed;
            if(engine_csv)std::fprintf(engine_csv,"%llu,%s,%s,%s\n",static_cast<unsigned long long>(event.at_ms),AutoplayScheduler::EventName(event.kind),event.scene<kLibrarySceneCount?RigRecipeAt(event.scene).name:"none",AutoplayScheduler::GroupName(event.group));
        }
        journey_events=scheduler.TotalEvents();
    }
    if(engine_csv)std::fclose(engine_csv);
    REQUIRE(actual_starts>40);REQUIRE(actual_completed>=actual_starts-1);
    REQUIRE(Count(journey_seen)==19);REQUIRE(Count(journey_long)==6);
    engine.StopScenario(false);
    std::printf("PASS actual engine: 45 virtual minutes, %u starts / %u completed, 19 scenes including all 6 noon-eligible long scenes\n",actual_starts,actual_completed);
    REQUIRE(std::memcmp(&config,&eyes.GetConfig(),sizeof(config))==0);REQUIRE(!std::strcmp(theme.name,eyes.GetEyeTheme().name));
    std::printf("PASS autoplay: 100000 accepted starts, %llu short / %llu long / %llu contextual; min coverage %u; no scheduler allocations; actual engine/manual/preemption/eyes PASS\n",static_cast<unsigned long long>(total_short),static_cast<unsigned long long>(total_long),static_cast<unsigned long long>(total_context),min_unique);
    return 0;
}
