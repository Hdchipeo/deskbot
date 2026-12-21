#include "deskbot_scenario_engine.h"
#include "deskbot_motion.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
using namespace deskbot;
struct Hal : IServoHal { void SetPulseUs(ServoAxis,uint16_t us) override {if(us<500||us>2500)std::abort();} void Detach(ServoAxis) override {} };
struct Harness {
    MotionEngine motion; SceneServoReference ref{}; unsigned tracks=0;
    static void Apply(const SceneServoReference& r,void* u){auto& h=*static_cast<Harness*>(u);h.ref=r;if(r.mode==SceneServoMode::kTrack)++h.tracks;h.motion.SetSceneReference(r);}
    static void Pose(float& p,float& t,float& pv,float& tv,void* u){const auto& v=static_cast<Harness*>(u)->motion.GetTelemetry();p=v.pan_deg;t=v.tilt_deg;pv=v.pan_vel_dps;tv=v.tilt_vel_dps;}
};
int main(int argc,char** argv) {
    lv_init();auto* display=lv_display_create(466,466);DeskbotEyes eyes;
    if(!eyes.Init(lv_display_get_screen_active(display)))return 1;
    Hal hal;Harness h;h.motion.Init(&hal);ScenarioEngine engine;
    if(!engine.Init(&eyes))return 2;
    engine.SetServoCallbacks(Harness::Apply,Harness::Pose,&h);
    FILE* csv=argc>1?std::fopen(argv[1],"w"):nullptr;
    if(csv)std::fputs("scene,ms,ref_pan,ref_tilt,pan,tilt,pan_velocity,tilt_velocity,pan_accel,tilt_accel\n",csv);
    for(size_t i=0;i<kLibrarySceneCount;++i){
        const auto& recipe=RigRecipeAt(i);const auto& plan=*recipe.servo;ScenarioDef def{};LoadLibraryScenario(recipe.name,def);
        const bool loop=def.loop;engine.StopScenario(false);h.motion.Init(&hal);h.tracks=0;h.ref={};
        eyes.SetDeviceState(DeviceUiState::kIdle);
        const auto cfg=eyes.GetConfig();const auto theme=eyes.GetEyeTheme();
        if(!engine.PlayCustomScenario(def,30))return 3;
        float error=0,prev_pan_vel=0,prev_tilt_vel=0;
        const uint32_t total=loop?def.duration_ms*3:def.duration_ms;
        for(uint32_t ms=0;ms<total;ms+=20){
            engine.Tick(20,DeviceUiState::kIdle);
            if(ms%200==0){h.motion.PlayEmotion(EmotionId::kAngry);h.motion.SetMusicDanceOverride(true,60,-18,1,1,1);}
            h.motion.Tick(20);
            const auto& pose=h.motion.GetTelemetry();
            const float pan_acc=(pose.pan_vel_dps-prev_pan_vel)/.02f,tilt_acc=(pose.tilt_vel_dps-prev_tilt_vel)/.02f;
            prev_pan_vel=pose.pan_vel_dps;prev_tilt_vel=pose.tilt_vel_dps;
            if(engine.IsActive() && h.ref.mode==SceneServoMode::kTrack){
                error=std::max(error,std::max(std::fabs(pose.pan_deg-h.ref.pan_deg),std::fabs(pose.tilt_deg-h.ref.tilt_deg)));
                if(std::fabs(pose.pan_vel_dps)>plan.max_vel_dps+.02f || std::fabs(pose.tilt_vel_dps)>plan.max_vel_dps+.02f ||
                   std::fabs(pan_acc)>plan.max_acc_dps2+.1f || std::fabs(tilt_acc)>plan.max_acc_dps2+.1f){
                    std::fprintf(stderr,"FAIL profile %s at %u\n",recipe.name,ms);return 4;
                }
            }
            if(!std::isfinite(pose.pan_deg)||std::fabs(pose.pan_deg)>65.001f||pose.tilt_deg< -20.001f||pose.tilt_deg>30.001f)return 5;
            if(csv)std::fprintf(csv,"%s,%u,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f\n",recipe.name,ms,h.ref.pan_deg,h.ref.tilt_deg,pose.pan_deg,pose.tilt_deg,pose.pan_vel_dps,pose.tilt_vel_dps,pan_acc,tilt_acc);
        }
        if(error>2.0f){std::fprintf(stderr,"FAIL tracking %s %.3f deg\n",recipe.name,error);return 6;}
        if(plan.mode!=SceneServoMode::kTrack && h.tracks)return 7;
        if(eyes.GetConfig().enable_kawaii_face!=cfg.enable_kawaii_face||eyes.GetConfig().enable_inner_depth!=cfg.enable_inner_depth||std::strcmp(eyes.GetEyeTheme().name,theme.name))return 8;
        engine.StopScenario(true);
        std::printf("PASS %s: %u commands, max error %.3f deg%s\n",recipe.name,h.tracks,error,loop?", 3 loops":"");
    }
    if(csv)std::fclose(csv);
    // A time budget must not accelerate the authored 48-second story.
    ScenarioDef story{};LoadLibraryScenario("act_birthday",story);h.motion.Init(&hal);
    if(!engine.PlayCustomScenario(story,30,12000))return 9;
    for(unsigned i=0;i<250;++i){engine.Tick(20,DeviceUiState::kIdle);h.motion.Tick(20);}
    const auto expected=SampleServoPlan(*FindRigRecipe("act_birthday")->servo,5000,h.ref.generation);
    if(std::fabs(h.ref.tilt_deg-expected.tilt_deg)>.1f)return 10;
    for(unsigned i=0;i<350;++i){engine.Tick(20,DeviceUiState::kIdle);h.motion.Tick(20);}
    if(engine.IsActive())return 11;
    // Large starting angles use pre-roll; stop/old generation cannot restart a scene.
    h.motion.SetTargetPose(40,-14,2500);for(unsigned i=0;i<180;++i)h.motion.Tick(20);
    LoadLibraryScenario("agree_yes__v1",story);engine.PlayCustomScenario(story,30);
    for(unsigned i=0;i<30;++i){engine.Tick(20,DeviceUiState::kIdle);h.motion.Tick(20);}
    if(!engine.IsPreparingServo())return 12;
    const auto old=h.ref;engine.StopScenario(false);h.motion.SetSceneReference(old);
    if(h.motion.IsSceneOwned())return 13;
    // Listening retains the engine's quiet posture and detaches despite stale scene samples.
    h.motion.SetDeviceState(DeviceUiState::kListening);h.motion.SetSceneReference(old);
    for(unsigned i=0;i<200;++i)h.motion.Tick(20);
    if(h.motion.GetTelemetry().pan_attached||h.motion.GetTelemetry().tilt_attached)return 14;
    // Frame jitter, real beat-phase wraps and source dropout retain bounded ownership.
    h.motion.Init(&hal);eyes.SetDeviceState(DeviceUiState::kIdle);
    LoadLibraryScenario("mus_edm_rave__v1",story);engine.PlayCustomScenario(story,30);
    float phase=0;
    for(unsigned i=0;i<800;++i){
        const uint32_t dt= i%3==0?16U:i%3==1?33U:20U;
        MusicFrame frame{};frame.external_music_active=i<500;frame.energy=.9f;frame.bpm=120;
        phase=std::fmod(phase+dt*.002f,1.0f);frame.beat_phase=phase;engine.SetMusicFrame(frame,false);
        engine.Tick(dt,DeviceUiState::kIdle);h.motion.Tick(dt);
        const auto& p=h.motion.GetTelemetry();
        if(!h.motion.IsSceneOwned()||std::fabs(p.pan_vel_dps)>65.1f||std::fabs(p.tilt_vel_dps)>65.1f)return 15;
    }
    engine.StopScenario(true);
    for(unsigned i=0;i<300;++i){h.motion.SetMusicDanceOverride(true,50,20,1,1,1);h.motion.Tick(20);if(!h.motion.IsSceneOwned())break;}
    if(h.motion.IsSceneOwned())return 16;
    // Effective weather agrees with the visual adapter, even with conflicting global weather.
    h.motion.Init(&hal);engine.SetWeather(WeatherCondition::kSunny,30);
    engine.PlayScenario(ScenarioId::kWeatherSnowCold,0,30);
    for(unsigned i=0;i<200;++i){engine.Tick(20,DeviceUiState::kIdle);h.motion.Tick(20);}
    if(h.ref.tilt_deg>0)return 17;
    engine.StopScenario(false);
    // Match the actual 16ms LVGL producer / 20ms servo consumer, including mailbox sampling.
    FILE* async_csv=argc>2?std::fopen(argv[2],"w"):nullptr;
    if(argc>2 && !async_csv)return 19;
    struct JerkStats {
        float previous = 0, previous_two = 0;
        unsigned history = 0;
        unsigned count = 0;
        double squared_sum = 0;
        void Add(float velocity) {
            if (history >= 2 && std::max({std::fabs(velocity), std::fabs(previous),
                                          std::fabs(previous_two)}) >= 1.0f) {
                const double jerk = (velocity - 2.0 * previous + previous_two) / (0.02 * 0.02);
                squared_sum += jerk * jerk;
                ++count;
            }
            previous_two = previous;
            previous = velocity;
            ++history;
        }
    };
    double jerk_squared_sum = 0;
    unsigned moving_samples = 0;
    float max_async_error = 0;
    if(async_csv)std::fputs("scene,ms,pan,tilt,pan_velocity,tilt_velocity\n",async_csv);
    for(size_t index=0;index<kLibrarySceneCount;++index){
        const auto& recipe=RigRecipeAt(index);engine.StopScenario(false);h.motion.Init(&hal);
        LoadLibraryScenario(recipe.name,story);story.loop=false;engine.PlayCustomScenario(story,30);
        float error=0;
        JerkStats pan_jerk, tilt_jerk;
        for(uint32_t ms=4;ms<=story.duration_ms;ms+=4){
            if(ms%16==0)engine.Tick(16,DeviceUiState::kIdle);
            if(ms%20==0){
                h.motion.Tick(20);const auto& p=h.motion.GetTelemetry();
                if(engine.IsActive() && h.ref.mode==SceneServoMode::kTrack) {
                    pan_jerk.Add(p.pan_vel_dps);
                    tilt_jerk.Add(p.tilt_vel_dps);
                    if(async_csv)std::fprintf(async_csv,"%s,%u,%.5f,%.5f,%.5f,%.5f\n",
                                              recipe.name,ms,p.pan_deg,p.tilt_deg,p.pan_vel_dps,p.tilt_vel_dps);
                }
                if(h.ref.mode==SceneServoMode::kTrack)error=std::max(error,std::max(std::fabs(p.pan_deg-h.ref.pan_deg),std::fabs(p.tilt_deg-h.ref.tilt_deg)));
            }
        }
        if(error>2.0f){std::fprintf(stderr,"FAIL asynchronous %s error %.3f\n",recipe.name,error);return 18;}
        max_async_error = std::max(max_async_error, error);
        jerk_squared_sum += pan_jerk.squared_sum + tilt_jerk.squared_sum;
        moving_samples += pan_jerk.count + tilt_jerk.count;
    }
    if(async_csv)std::fclose(async_csv);
    // The old newest-sample-only path measured ~9413 deg/s³ on the same catalog.
    if (moving_samples == 0) return 20;
    const double jerk_rms = std::sqrt(jerk_squared_sum / moving_samples);
    std::printf("Async tracking: peak angle error %.3f deg, moving jerk RMS %.0f deg/s^3\n",
                max_async_error, jerk_rms);
    if (jerk_rms > 6000.0) return 21;
    std::puts("PASS servo ownership, native eyes, time budget, pre-roll, stale generation, Quiet-Listen, jitter/beat/dropout/recovery weather adapters and 16ms/20ms producer/consumer");
    return 0;
}
