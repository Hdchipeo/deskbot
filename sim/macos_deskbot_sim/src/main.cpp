#include "deskbot_audio_engine.h"
#include "deskbot_dance_engine.h"
#include "deskbot_eyes.h"
#include "deskbot_idle_director.h"
#include "deskbot_imu_engine.h"
#include "deskbot_imu_monitor_ui.h"
#include "deskbot_imu_reactions.h"
#include "deskbot_motion.h"
#include "deskbot_motion_types.h"
#include "deskbot_music_analyzer.h"
#include "deskbot_music_types.h"
#include "deskbot_quick_drawer.h"
#include "deskbot_nemo_ui.h"
#include "deskbot_scenario_codec.h"
#include "deskbot_scenario_engine.h"
#include "deskbot_sound_bank.h"
#include "deskbot_touch_gesture.h"
#include "deskbot_wifi_ui.h"
#include "kinematic_view.h"
#include "round_display_bridge.h"
#include "scenario_udp_receiver.h"
#include "sdl_audio_bridge.h"
#include "sd_voice_audio.h"
#include "sdl_music_input.h"
#include "studio_panel.h"
#include "udp_bridge.h"

#include <SDL.h>
#include <lvgl.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <random>
#include <ctime>

namespace {

class SimServoHal : public deskbot::IServoHal {
public:
    uint16_t pulse_us[2] = {1500, 1500};
    bool attached[2] = {false, false};
    uint32_t detach_count = 0;

    void SetPulseUs(deskbot::ServoAxis axis, uint16_t us) override {
        const auto i = static_cast<size_t>(axis);
        if (i < 2) {
            pulse_us[i] = us;
            attached[i] = true;
        }
    }
    void Detach(deskbot::ServoAxis axis) override {
        const auto i = static_cast<size_t>(axis);
        if (i < 2) {
            attached[i] = false;
            detach_count++;
        }
    }
};

class MockWifiConfigBackend : public deskbot::IWifiConfigBackend {
public:
    uint32_t scan_calls = 0;
    uint32_t connect_calls = 0;
    uint32_t exit_calls = 0;
    bool last_exit_connected = false;
    bool connected_state = true;
    char active_ssid[33] = "Home_2.4G";

    MockWifiConfigBackend() {
        snap_.generation = 1;
        snap_.phase = deskbot::WifiUiPhase::kScanReady;
        snap_.can_cancel_to_idle = true;
        PopulateScanAndSaved();
    }

    void PopulateScanAndSaved() {
        snap_.scan_count = 5;
        auto set_scan = [&](uint8_t idx, const char* ssid, int8_t rssi, uint8_t ch,
                            bool sec, bool ent, bool saved, bool active) {
            auto& e = snap_.scan_list[idx];
            std::snprintf(e.ssid, sizeof(e.ssid), "%s", ssid);
            e.rssi = rssi;
            e.channel = ch;
            e.secured = sec;
            e.enterprise = ent;
            e.is_saved = saved;
            e.is_active = active;
        };
        set_scan(0, "Home_2.4G", -52, 6, true, false, true, connected_state);
        set_scan(1, "Deskbot_Lab", -61, 1, true, false, false, false);
        set_scan(2, "Guest_Free", -68, 11, false, false, false, false);
        set_scan(3, "Corp_8021X", -74, 3, true, true, false, false);
        set_scan(4, "Cafe_Slow", -82, 9, true, false, false, false);

        snap_.saved_count = 1;
        std::snprintf(snap_.saved_list[0].ssid, sizeof(snap_.saved_list[0].ssid), "%s", "Home_2.4G");
        snap_.saved_list[0].channel = 6;
        snap_.saved_list[0].index = 0;
    }

    void RequestScan() override {
        scan_calls++;
        snap_.phase = deskbot::WifiUiPhase::kScanReady;
        PopulateScanAndSaved();
        snap_.generation++;
    }

    void RequestConnect(const char* ssid, const char* password, uint8_t, bool use_saved) override {
        connect_calls++;
        std::snprintf(snap_.target_ssid, sizeof(snap_.target_ssid), "%s", ssid ? ssid : "");
        const char* pw = password ? password : "";
        if ((ssid && std::strcmp(ssid, "Guest_Free") == 0) ||
            (use_saved && ssid && std::strcmp(ssid, "Home_2.4G") == 0) ||
            (ssid && std::strcmp(ssid, "Deskbot_Lab") == 0 && std::strcmp(pw, "Deskbot123") == 0)) {
            snap_.phase = deskbot::WifiUiPhase::kConnected;
            snap_.last_error = deskbot::WifiConnectError::kNone;
            std::snprintf(snap_.connected_ip, sizeof(snap_.connected_ip), "192.168.1.42");
            std::snprintf(active_ssid, sizeof(active_ssid), "%s", snap_.target_ssid);
            connected_state = true;
        } else {
            snap_.phase = deskbot::WifiUiPhase::kFailed;
            snap_.last_error = (ssid && std::strcmp(ssid, "Cafe_Slow") == 0)
                                   ? deskbot::WifiConnectError::kApNotFound
                                   : deskbot::WifiConnectError::kWrongPassword;
            snap_.connected_ip[0] = '\0';
        }
        snap_.generation++;
    }

    void RequestCancelConnect() override {
        snap_.phase = deskbot::WifiUiPhase::kScanReady;
        snap_.last_error = deskbot::WifiConnectError::kCancelled;
        snap_.generation++;
    }

    void RequestRemoveSaved(int index) override {
        if (index == 0 && snap_.saved_count > 0) {
            snap_.saved_count = 0;
            snap_.scan_list[0].is_saved = false;
            snap_.generation++;
        }
    }

    void RequestSetDefaultSaved(int) override {
        snap_.generation++;
    }

    void RequestStartFallbackAp() override {
        snap_.phase = deskbot::WifiUiPhase::kFallbackAp;
        std::snprintf(snap_.fallback_ap_ssid, sizeof(snap_.fallback_ap_ssid), "Xiaozhi-SIM1");
        std::snprintf(snap_.fallback_ap_url, sizeof(snap_.fallback_ap_url), "http://192.168.4.1");
        snap_.generation++;
    }

    void RequestStopFallbackAp() override {
        snap_.phase = deskbot::WifiUiPhase::kScanReady;
        snap_.generation++;
    }

    void RequestExit(bool connected) override {
        exit_calls++;
        last_exit_connected = connected;
    }

    bool PollSnapshot(uint32_t last_gen, deskbot::WifiUiSnapshot& out) override {
        if (snap_.generation != last_gen) {
            out = snap_;
            return true;
        }
        return false;
    }

    deskbot::WifiUiSnapshot snap_{};
};

void ScenarioMotionBridge(float pan_deg, float tilt_deg, float duration_ms, deskbot::EaseType ease, void* user_data) {
    auto* motion = static_cast<deskbot::MotionEngine*>(user_data);
    if (motion != nullptr) {
        motion->SetTargetPose(pan_deg, tilt_deg, duration_ms, ease);
    }
}

void BindSceneServo(deskbot::ScenarioEngine& scenes, deskbot::MotionEngine& motion) {
    scenes.SetServoCallbacks([](const deskbot::SceneServoReference& ref,void* user) {
        static_cast<deskbot::MotionEngine*>(user)->SetSceneReference(ref);
    },[](float& pan,float& tilt,float& pan_velocity,float& tilt_velocity,void* user) {
        const auto& pose=static_cast<deskbot::MotionEngine*>(user)->GetTelemetry();pan=pose.pan_deg;tilt=pose.tilt_deg;pan_velocity=pose.pan_vel_dps;tilt_velocity=pose.tilt_vel_dps;
    },&motion);
}

void ScenarioAudioBridge(deskbot::SoundCueId cue, uint8_t volume_pct, int8_t pitch_semitones,
                         bool is_idle_scenario, void* user_data) {
    auto* audio = static_cast<deskbot::AudioEngine*>(user_data);
    if (audio != nullptr) {
        const uint8_t prio = is_idle_scenario ? 12U : 20U;
        audio->PlayCue(cue, volume_pct, pitch_semitones, is_idle_scenario, prio);
    }
}

int RunSmokeTest() {
    std::printf("[SMOKE] Starting Deskbot-2 Phase 1..4 headless verification...\n");

    // 1. Verify NVS Servo & Weather Calibration CRC32 & corruption detection
    auto cal = deskbot::MakeDefaultServoCalibration();
    if (!deskbot::ValidateServoCalibration(cal)) {
        std::fprintf(stderr, "[FAIL] Default ServoCalibrationNvs failed validation\n");
        return 1;
    }
    auto corrupted = cal;
    corrupted.pan_center_us ^= 0x0001U;
    if (deskbot::ValidateServoCalibration(corrupted)) {
        std::fprintf(stderr, "[FAIL] Corrupted ServoCalibrationNvs was not rejected\n");
        return 2;
    }

    auto weather_nvs = deskbot::MakeDefaultWeatherState();
    weather_nvs.condition = static_cast<uint8_t>(deskbot::WeatherCondition::kRain);
    weather_nvs.temp_c = 22;
    deskbot::FinalizeWeatherState(weather_nvs);
    if (!deskbot::ValidateWeatherState(weather_nvs)) {
        std::fprintf(stderr, "[FAIL] Valid WeatherStateNvs failed validation\n");
        return 3;
    }
    auto bad_weather = weather_nvs;
    bad_weather.temp_c ^= 0x01;
    if (deskbot::ValidateWeatherState(bad_weather)) {
        std::fprintf(stderr, "[FAIL] Corrupted WeatherStateNvs was not rejected\n");
        return 4;
    }
    std::printf("[PASS] ServoCalibrationNvs & WeatherStateNvs CRC32 validation\n");

    // 2. Initialize LVGL + Round Display + Studio Panel + Eyes + Motion + Scenarios + IdleDirector
    lv_init();
    deskbot_sim::RoundDisplayBridge round_disp;
    if (!round_disp.Init(nullptr, 0, 0)) {
        std::fprintf(stderr, "[FAIL] RoundDisplayBridge headless init failed\n");
        return 5;
    }

    deskbot::DeskbotEyes eyes;
    deskbot::EyesConfig smoke_cfg{};
    smoke_cfg.enable_inner_depth=false;
    if (!eyes.Init(round_disp.GetScreen(),smoke_cfg)) {
        std::fprintf(stderr, "[FAIL] DeskbotEyes init failed\n");
        return 6;
    }

    SimServoHal hal;
    deskbot::MotionEngine motion;
    motion.Init(&hal, cal);

    deskbot::ScenarioEngine scenarios;
    if (!scenarios.Init(&eyes, ScenarioMotionBridge, &motion)) {
        std::fprintf(stderr, "[FAIL] ScenarioEngine init failed\n");
        return 7;
    }
    deskbot::AudioEngine audio_engine;
    audio_engine.Init();
    BindSceneServo(scenarios,motion);
    scenarios.SetAudioCallback(ScenarioAudioBridge, &audio_engine);
    deskbot::IdleDirector idle_director;
    idle_director.Attach(scenarios);

    deskbot_sim::StudioPanel studio_panel;
    if (!studio_panel.Init(nullptr, 0, 0, &eyes, &motion, &scenarios, &idle_director, &audio_engine)) {
        std::fprintf(stderr, "[FAIL] StudioPanel headless init failed\n");
        return 8;
    }

    lv_tick_inc(20);
    lv_timer_handler();

    // 3. Automated Click Regression Test (Tab 0 Emotions + Quiet-Listen PWM Auto-Detach)
    auto simulate_fast_click = [&](int32_t x, int32_t y) {
        studio_panel.SetPointerState(x, y, true);
        studio_panel.SetPointerState(x, y, false);
        lv_tick_inc(16);
        lv_timer_handler();
    };

    static constexpr deskbot::EmotionId kClickTests[] = {
        deskbot::EmotionId::kHappy,
        deskbot::EmotionId::kAngry,
        deskbot::EmotionId::kCrying,
        deskbot::EmotionId::kLoving,
        deskbot::EmotionId::kSleepy,
        deskbot::EmotionId::kConfused
    };
    for (auto expected_emo : kClickTests) {
        int32_t bx = 0, by = 0;
        if (!studio_panel.GetEmotionButtonCenter(expected_emo, bx, by)) {
            std::fprintf(stderr, "[FAIL] Emotion button missing: %s\n", deskbot::EmotionToName(expected_emo));
            return 9;
        }
        simulate_fast_click(bx, by);
        if (eyes.GetEmotion() != expected_emo) {
            std::fprintf(stderr, "[FAIL] Fast click on '%s' (%d,%d) did not trigger callback (got '%s')\n",
                         deskbot::EmotionToName(expected_emo), bx, by,
                         deskbot::EmotionToName(eyes.GetEmotion()));
            return 10;
        }
    }

    int32_t sx = 0, sy = 0;
    if (!studio_panel.GetStateButtonCenter(deskbot::DeviceUiState::kListening, sx, sy)) {
        std::fprintf(stderr, "[FAIL] Listening state button missing\n");
        return 11;
    }
    simulate_fast_click(sx, sy);
    if (eyes.GetDeviceState() != deskbot::DeviceUiState::kListening) {
        std::fprintf(stderr, "[FAIL] Listening button click failed\n");
        return 12;
    }
    for (int i = 0; i < 60; ++i) {
        motion.Tick(20);
    }
    if (hal.attached[0] || hal.attached[1] || hal.detach_count == 0) {
        std::fprintf(stderr, "[FAIL] Quiet-Listen did not detach MG90S PWM after settling\n");
        return 13;
    }
    std::printf("[PASS] Event-driven StudioPanel fast-click test (6 emotions + Quiet-Listen PWM auto-detach)\n");

    // 4. Verify border ring & white highlight removal even with bg/fg scenario layers present
    auto verify_no_border_or_white_highlight = [&]() -> bool {
        auto walk_arcs = [](auto& self_ref, lv_obj_t* obj, int& arc_count) -> void {
            if (lv_obj_check_type(obj, &lv_arc_class)) {
                arc_count++;
            }
            const uint32_t cnt = lv_obj_get_child_count(obj);
            for (uint32_t i = 0; i < cnt; ++i) {
                lv_obj_t* child = lv_obj_get_child(obj, static_cast<int32_t>(i));
                if (child != nullptr) {
                    self_ref(self_ref, child, arc_count);
                }
            }
        };
        int arc_count = 0;
        walk_arcs(walk_arcs, round_disp.GetScreen(), arc_count);
        if (arc_count != 0) {std::fprintf(stderr,"[SMOKE] arcs=%d\n",arc_count);
            return false;
        }

        // The native renderer may draw SDF spans directly instead of lv_image
        // nodes. Check the real RGB565 framebuffer, not its private widget tree.
        lv_refr_now(lv_obj_get_display(round_disp.GetScreen()));
        const auto& pixels=round_disp.Framebuffer();
        const auto face=eyes.GetFaceLayout();const auto pose=eyes.GetCurrentPose();
        for(int eye=0;eye<2;++eye) {
            const float cx=eye?face.right_x:face.left_x;
            const float width=eye?pose.right_width_px:pose.left_width_px;
            const float height=eye?pose.right_height_px:pose.left_height_px;
            size_t lit=0;
            for(int y=std::max(0,int(face.eye_y-height/2));y<std::min(466,int(face.eye_y+height/2));++y)
                for(int x=std::max(0,int(cx-width/2));x<std::min(466,int(cx+width/2));++x){
                    const uint16_t v=pixels[size_t(y)*466+size_t(x)];if(!v)continue;++lit;
                    const unsigned r=((v>>11)&31)*255/31,g=((v>>5)&63)*255/63,b=(v&31)*255/31;
                    if(r>=240 && g>=240 && b>=240)return false;
                }
            if(lit<1500)return false;
        }
        return true;
    };

    eyes.SetDeviceState(deskbot::DeviceUiState::kIdle);
    eyes.SetEmotion(deskbot::EmotionId::kNeutral);
    eyes.Tick(16);
    lv_timer_handler();
    if (!verify_no_border_or_white_highlight()) {
        std::fprintf(stderr, "[FAIL] Unexpected status_arc or visible highlight/pupil found in kNeutral\n");
        return 14;
    }
    eyes.SetEmotion(deskbot::EmotionId::kLoving);
    eyes.Tick(16);
    lv_timer_handler();
    if (!verify_no_border_or_white_highlight()) {
        std::fprintf(stderr, "[FAIL] Unexpected visible interior spot found in kLoving\n");
        return 15;
    }
    std::printf("[PASS] Border ring & white interior highlight removed (checked kNeutral & kLoving)\n");

    // 5. Verify Tab 1 Scenario buttons + IDLE preemption + all 25 scenarios
    studio_panel.SetActiveTab(1);
    lv_tick_inc(20);
    lv_timer_handler();

    static constexpr deskbot::ScenarioId kScenClicks[] = {
        deskbot::ScenarioId::kChristmas,
        deskbot::ScenarioId::kWebSearch,
        deskbot::ScenarioId::kIdleButterfly
    };
    for (auto sc : kScenClicks) {
        deskbot::ScenarioDef prior{};
        deskbot::LoadLibraryScenario("act_breakfast",prior);
        scenarios.PlayCustomScenario(prior,30); // Manual selection must replace an SD-priority actor.
        int32_t bx = 0, by = 0;
        if (!studio_panel.GetScenarioButtonCenter(sc, bx, by)) {
            std::fprintf(stderr, "[FAIL] Scenario button missing: %s\n", deskbot::ScenarioToName(sc));
            return 16;
        }
        simulate_fast_click(bx, by);
        if (std::strcmp(scenarios.GetActiveScenarioName(),deskbot::LibraryBuiltinName(sc))) {
            std::fprintf(stderr, "[FAIL] Scenario click failed for %s\n", deskbot::ScenarioToName(sc));
            return 17;
        }
    }

    // Verify IDLE scenario preemption on user touch/activity
    scenarios.StopScenario(false);
    scenarios.PlayScenario(deskbot::ScenarioId::kIdleCatWalk, 0, 10);
    scenarios.Tick(16, deskbot::DeviceUiState::kIdle);
    if (!scenarios.IsActive()) {
        std::fprintf(stderr, "[FAIL] IDLE scenario did not start\n");
        return 18;
    }
    scenarios.OnUserActivity();
    if (scenarios.IsActive()) {
        std::fprintf(stderr, "[FAIL] IDLE scenario was not preempted by OnUserActivity()\n");
        return 19;
    }

    for (uint8_t i = 1; i < static_cast<uint8_t>(deskbot::ScenarioId::kCount); ++i) {
        const auto sc = static_cast<deskbot::ScenarioId>(i);
        scenarios.PlayScenario(sc, 0, 25);
        for (int f = 0; f < 10; ++f) {
            lv_tick_inc(16);
            scenarios.Tick(16, deskbot::DeviceUiState::kIdle);
            motion.Tick(16);
            eyes.Tick(16);
            lv_timer_handler();

            const auto& pose = eyes.GetCurrentPose();
            if (!std::isfinite(pose.left_width_px) || !std::isfinite(pose.left_height_px) ||
                !std::isfinite(pose.gaze_x) || !std::isfinite(pose.gaze_y)) {
                std::fprintf(stderr, "[FAIL] Non-finite EyePose during scenario %s\n", deskbot::ScenarioToName(sc));
                return 20;
            }
        }
    }
    scenarios.StopScenario(true);
    std::printf("[PASS] Library50 canonical buttons + compatibility adapters + IDLE preemption verified\n");

    // 5c. Verify Music-Reactive Auto-Scenario, External Music SFX Mute, and Beat-Rings/Confetti
    {
        motion.SetDeviceState(deskbot::DeviceUiState::kIdle);
        for (int i = 0; i < 150; ++i) motion.Tick(20);
        deskbot::DanceEngine smoke_dance;
        smoke_dance.Init();
        deskbot::MusicAnalyzer smoke_az;
        smoke_az.Init(24000U);
        smoke_az.SetManualTestBeat(true, 128.0f, deskbot::MusicVibe::kDiscoFunk, 0.85f);
        for (int f = 0; f < 16; ++f) {
            smoke_az.StepManualTestBeat(20U);
            const auto& mf = smoke_az.GetFrame();
            audio_engine.SetExternalMusicActive(mf.external_music_active);
            scenarios.SetMusicFrame(mf, true);
            eyes.SetMusicReactive(mf.external_music_active, mf.bass_pulse, mf.beat_phase, mf.bands[2], mf.energy);
            lv_tick_inc(20);
            scenarios.Tick(20, deskbot::DeviceUiState::kIdle);
            const auto nod = smoke_dance.Step(mf, motion.GetEstimatedCurrentMa(), 20);
            motion.SetMusicDanceOverride(true, nod.pan_deg, nod.tilt_deg, 0, 0, nod.blend_alpha);
            motion.Tick(20);
            if (!motion.IsMusicDanceActive()) {
                std::fprintf(stderr, "[FAIL] Auto music scene blocked Beat Nod (owned=%d)\n", motion.IsSceneOwned());
                return 38;
            }
            eyes.Tick(20);
            lv_timer_handler();
        }
        if (!scenarios.IsActive() ||
            scenarios.GetActiveScenarioId() != deskbot::ScenarioId::kMusicDiscoRetro ||
            !scenarios.IsExternalMusicMode()) {
            std::fprintf(stderr, "[FAIL] External music did not auto-trigger music_disco_retro scenario\n");
            return 38;
        }
        if (audio_engine.PlayCue(deskbot::SoundCueId::kEmoHappy, 90U, 0, false, 20U)) {
            std::fprintf(stderr, "[FAIL] AudioEngine did not mute EMO SFX during external music mode\n");
            return 39;
        }
        if (!verify_no_border_or_white_highlight()) {
            std::fprintf(stderr, "[FAIL] Music-reactive eye pulse violated border/white-highlight check\n");
            return 40;
        }
        smoke_az.SetManualTestBeat(false, 120.0f, deskbot::MusicVibe::kNone, 0.0f);
        audio_engine.SetExternalMusicActive(false);
        scenarios.SetMusicFrame(smoke_az.GetFrame(), true);
        eyes.SetMusicReactive(false, 0.0f, 0.0f, 0.0f, 0.0f);
        scenarios.Tick(20, deskbot::DeviceUiState::kIdle);
        scenarios.StopScenario(true);
        std::printf("[PASS] Music-Reactive Auto-Scenario + External Music SFX Mute + Beat-Thump Eyes\n");
    }

    // 5b. Verify binary .dbs v1 & v2 codec round-trip, corruption rejection, LoadBuiltinScenario, and custom playback
    {
        deskbot::ScenarioDef src{};
        for (uint8_t i = 0; i < static_cast<uint8_t>(deskbot::ScenarioId::kCount); ++i) {
            const auto sid = static_cast<deskbot::ScenarioId>(i);
            const bool available=deskbot::LibraryBuiltinName(sid)!=nullptr;
            const bool loaded=deskbot::LoadBuiltinScenario(sid, src);
            if (loaded != available || (loaded && (src.id != sid || src.name[0] == '\0'))) {
                std::fprintf(stderr, "[FAIL] LoadBuiltinScenario failed at index %u\n", static_cast<unsigned>(i));
                return 25;
            }
        }
        src = deskbot::GetBuiltinScenario(deskbot::ScenarioId::kChristmas);
        std::snprintf(src.tags, sizeof(src.tags), "%s", "holiday,winter,sd");
        std::snprintf(src.audio_keys[0].asset, sizeof(src.audio_keys[0].asset), "%s", "sfx/jingle.ogg");

        // Verify v2 without media trailer (flags_v2 == 0)
        uint8_t dbs_buf[deskbot::kDbsMaxPacketSize]{};
        const size_t dbs_nomedia_len = deskbot::EncodeBinaryScenario(src, dbs_buf, sizeof(dbs_buf));
        deskbot::ScenarioDef decoded_nomedia{};
        if (dbs_nomedia_len < deskbot::kDbsHeaderBytes + 78U ||
            !deskbot::DecodeBinaryScenario(dbs_buf, dbs_nomedia_len, decoded_nomedia) ||
            decoded_nomedia.media_asset[0] != '\0') {
            std::fprintf(stderr, "[FAIL] DecodeBinaryScenario v2 (flags_v2=0) failed\n");
            return 25;
        }

        // Verify v2 with optional media trailer (flags_v2 == kDbsV2FlagHasMedia)
        std::snprintf(src.media_asset, sizeof(src.media_asset), "%s", "gifs/santa.gif");
        src.media_placement = 1U;
        const size_t dbs_len = deskbot::EncodeBinaryScenario(src, dbs_buf, sizeof(dbs_buf));
        if (dbs_len != dbs_nomedia_len + 36U) {
            std::fprintf(stderr, "[FAIL] EncodeBinaryScenario v2 media trailer size mismatch\n");
            return 25;
        }
        deskbot::ScenarioDef decoded{};
        if (!deskbot::DecodeBinaryScenario(dbs_buf, dbs_len, decoded) ||
            std::strcmp(decoded.name, src.name) != 0 ||
            std::strcmp(decoded.tags, "holiday,winter,sd") != 0 ||
            decoded.prop_count != src.prop_count ||
            decoded.eye_key_count != src.eye_key_count ||
            decoded.audio_key_count != src.audio_key_count ||
            std::strcmp(decoded.audio_keys[0].asset, "sfx/jingle.ogg") != 0 ||
            std::strcmp(decoded.media_asset, "gifs/santa.gif") != 0 ||
            decoded.media_placement != 1U) {
            std::fprintf(stderr, "[FAIL] DecodeBinaryScenario v2 media round-trip mismatch\n");
            return 26;
        }

        // Verify v1 backward compatibility
        uint8_t dbs_v1_buf[deskbot::kDbsMaxPacketSize]{};
        const size_t dbs_v1_len = deskbot::EncodeBinaryScenarioV1(src, dbs_v1_buf, sizeof(dbs_v1_buf));
        deskbot::ScenarioDef decoded_v1{};
        if (dbs_v1_len < deskbot::kDbsHeaderBytes + 78U ||
            !deskbot::DecodeBinaryScenario(dbs_v1_buf, dbs_v1_len, decoded_v1) ||
            std::strcmp(decoded_v1.name, src.name) != 0 ||
            decoded_v1.prop_count != src.prop_count ||
            decoded_v1.audio_key_count != 0U) {
            std::fprintf(stderr, "[FAIL] DecodeBinaryScenario v1 backward compatibility failed\n");
            return 26;
        }

        uint8_t bad_buf[deskbot::kDbsMaxPacketSize]{};
        std::memcpy(bad_buf, dbs_buf, dbs_len);
        bad_buf[dbs_len - 1] ^= 0x55U;
        if (deskbot::DecodeBinaryScenario(bad_buf, dbs_len, decoded)) {
            std::fprintf(stderr, "[FAIL] Corrupted .dbs packet was not rejected\n");
            return 27;
        }
        decoded.id = deskbot::kCustomScenarioId;
        if (!scenarios.PlayCustomScenario(decoded, 30)) {
            std::fprintf(stderr, "[FAIL] PlayCustomScenario failed on decoded .dbs v2\n");
            return 28;
        }
        scenarios.Tick(16, deskbot::DeviceUiState::kIdle);
        scenarios.StopScenario(true);
        std::printf("[PASS] Binary .dbs v1/v2 scenario codec round-trip + CRC32 corruption rejection (v2=%zuB, v1=%zuB)\n",
                    dbs_len, dbs_v1_len);
    }

    // 6. Verify all 21 emotions + MotionEngine soft-limit bounds + CO5300 2px rounder
    motion.SetDeviceState(deskbot::DeviceUiState::kIdle);
    motion.SetTargetPose(120.0f, -80.0f, 100.0f);
    motion.Tick(20);
    if (!motion.GetTelemetry().soft_limit_clamped) {
        std::fprintf(stderr, "[FAIL] MotionEngine failed to clamp out-of-bounds target\n");
        return 21;
    }

    for (uint8_t i = 0; i < static_cast<uint8_t>(deskbot::EmotionId::kCount); ++i) {
        const auto emo = static_cast<deskbot::EmotionId>(i);
        eyes.SetEmotion(emo);
        motion.PlayEmotion(emo);
        for (int f = 0; f < 12; ++f) {
            lv_tick_inc(16);
            motion.Tick(16);
            eyes.Tick(16);
            lv_timer_handler();

            const auto& pose = eyes.GetCurrentPose();
            const bool finite = std::isfinite(pose.left_width_px) && std::isfinite(pose.left_height_px) &&
                                std::isfinite(pose.right_width_px) && std::isfinite(pose.right_height_px) &&
                                std::isfinite(pose.gaze_x) && std::isfinite(pose.gaze_y) &&
                                pose.left_width_px >= 20.0f && pose.left_height_px >= 20.0f &&
                                pose.right_width_px >= 20.0f && pose.right_height_px >= 20.0f;
            if (!finite) {
                std::fprintf(stderr, "[FAIL] Non-finite or out-of-range EyePose on %s\n", deskbot::EmotionToName(emo));
                return 22;
            }
        }
        const auto& tel = motion.GetTelemetry();
        if (std::fabs(tel.pan_vel_dps) > 165.0f || std::fabs(tel.tilt_vel_dps) > 165.0f) {
            std::fprintf(stderr, "[FAIL] Velocity limit exceeded on %s\n", deskbot::EmotionToName(emo));
            return 23;
        }
    }

    const auto& stats = round_disp.GetStats();
    if (!stats.all_aligned_2px || stats.flushes_in_window == 0) {
        std::fprintf(stderr, "[FAIL] CO5300 2px alignment failed\n");
        return 24;
    }

    std::printf("[PASS] All 21 Xiaozhi emotions + Spring Eyes + 2-DOF Min-Jerk Motion + CO5300 2px rounder (%u flushes)\n",
                stats.flushes_in_window);

    // 7. Verify deskbot_audio NVS CRC32, all SoundCueIds, Arbitration & 28 Scenario Audio Timelines
    {
        auto acfg = deskbot::MakeDefaultAudioConfig();
        if (!deskbot::ValidateAudioConfig(acfg)) {
            std::fprintf(stderr, "[FAIL] Default AudioConfigNvs failed validation\n");
            return 29;
        }
        auto bad_acfg = acfg;
        bad_acfg.volume_pct ^= 0x01U;
        if (deskbot::ValidateAudioConfig(bad_acfg)) {
            std::fprintf(stderr, "[FAIL] Corrupted AudioConfigNvs was not rejected\n");
            return 30;
        }

        deskbot::AudioEngine test_audio;
        test_audio.Init(acfg);
        int16_t pcm[480]{};
        int worst_tail_step = 0;
        int worst_tail_peak = 0;
        for (uint8_t c = 1; c < static_cast<uint8_t>(deskbot::SoundCueId::kCount); ++c) {
            const auto cue = static_cast<deskbot::SoundCueId>(c);
            test_audio.Init(acfg);
            if (!test_audio.PlayCue(cue, 100U, 0, false, 20U)) {
                std::fprintf(stderr, "[FAIL] AudioEngine::PlayCue rejected valid cue %s\n", deskbot::SoundCueToName(cue));
                return 31;
            }
            double sum_abs = 0.0;
            bool ended = false;
            int tail_peak = 0;
            int end_blk = 0;
            int prev_sample = 0;
            int blk_max_step[300]{};
            for (int blk = 0; blk < 300; ++blk) { // Max 6.0 seconds including 280 ms velvet tail
                test_audio.RenderBlock(pcm, 480);
                int max_step = 0;
                for (int k = 0; k < 480; ++k) {
                    const int s_val = static_cast<int>(pcm[k]);
                    sum_abs += std::abs(s_val);
                    const int step = std::abs(s_val - prev_sample);
                    if (step > max_step) {
                        max_step = step;
                    }
                    prev_sample = s_val;
                }
                blk_max_step[blk] = max_step;
                if (blk > 0 && !test_audio.IsPlaying()) {
                    for (int k = 464; k < 480; ++k) {
                        tail_peak = std::max(tail_peak, std::abs(static_cast<int>(pcm[k])));
                    }
                    end_blk = blk;
                    ended = true;
                    break;
                }
            }
            // Check continuity across the last 400 ms (20 blocks), covering syllable->tail boundary and end fade
            int tail_window_step = 0;
            const int win_start = std::max(1, end_blk - 19);
            for (int b = win_start; b <= end_blk; ++b) {
                tail_window_step = std::max(tail_window_step, blk_max_step[b]);
            }
            worst_tail_step = std::max(worst_tail_step, tail_window_step);
            worst_tail_peak = std::max(worst_tail_peak, tail_peak);

            const bool is_scenario_cue =
                (c >= static_cast<uint8_t>(deskbot::SoundCueId::kHolidayJingle) &&
                 c <= static_cast<uint8_t>(deskbot::SoundCueId::kDizzySpin));
            if (!ended || sum_abs <= 100.0 || tail_peak >= 350 || tail_window_step >= 4000 ||
                (is_scenario_cue && end_blk < 45)) {
                std::fprintf(stderr,
                             "[FAIL] Cue %s failed synthesis (ended=%d, blocks=%d, energy=%.1f, tail_peak=%d, tail_step=%d)\n",
                             deskbot::SoundCueToName(cue), ended ? 1 : 0, end_blk, sum_abs, tail_peak, tail_window_step);
                return 32;
            }
        }

        // Verify all 4 EMO-style wakeup vocal-tract variants ("Huuuh?", "Wha-aat?", "Ye-aaah?", "Mmm-hmmm?")
        const uint8_t wake_vars = deskbot::GetPhraseVariantCount(deskbot::SoundCueId::kWakeAck);
        if (wake_vars != 4U) {
            std::fprintf(stderr, "[FAIL] Expected 4 wakeup voice variants, got %u\n", static_cast<unsigned>(wake_vars));
            return 36;
        }
        deskbot::R2D2Synth wake_synth;
        for (uint8_t v = 0; v < wake_vars; ++v) {
            wake_synth.Reset();
            wake_synth.StartPhrase(deskbot::SelectPhraseVariant(deskbot::SoundCueId::kWakeAck, v),
                                   0.90f, 1.0f, 1.0f, static_cast<uint32_t>(v + 1U), false);
            double w_energy = 0.0;
            bool w_ended = false;
            int w_tail_peak = 0;
            int w_end_blk = 0;
            int prev_sample = 0;
            int blk_max_step[180]{};
            for (int blk = 0; blk < 180; ++blk) {
                wake_synth.RenderBlock(pcm, 480);
                int max_step = 0;
                for (int k = 0; k < 480; ++k) {
                    const int s_val = static_cast<int>(pcm[k]);
                    w_energy += std::abs(s_val);
                    max_step = std::max(max_step, std::abs(s_val - prev_sample));
                    prev_sample = s_val;
                }
                blk_max_step[blk] = max_step;
                if (blk > 0 && !wake_synth.IsActive()) {
                    for (int k = 464; k < 480; ++k) {
                        w_tail_peak = std::max(w_tail_peak, std::abs(static_cast<int>(pcm[k])));
                    }
                    w_end_blk = blk;
                    w_ended = true;
                    break;
                }
            }
            int w_tail_step = 0;
            const int win_start = std::max(1, w_end_blk - 19);
            for (int b = win_start; b <= w_end_blk; ++b) {
                w_tail_step = std::max(w_tail_step, blk_max_step[b]);
            }
            worst_tail_step = std::max(worst_tail_step, w_tail_step);
            worst_tail_peak = std::max(worst_tail_peak, w_tail_peak);
            if (!w_ended || w_energy <= 1000.0 || w_tail_peak >= 350 || w_tail_step >= 4000) {
                std::fprintf(stderr,
                             "[FAIL] Wakeup variant %u failed vocal formant synthesis (tail_peak=%d, tail_step=%d)\n",
                             static_cast<unsigned>(v), w_tail_peak, w_tail_step);
                return 37;
            }
        }

        // Verify Listening preemption & Power-Save Sleepy idle muting
        test_audio.Init(acfg);
        test_audio.PlayCue(deskbot::SoundCueId::kBootGreeting, 100U, 0, false, 25U);
        test_audio.RenderBlock(pcm, 480);
        test_audio.SetDeviceState(deskbot::DeviceUiState::kListening);
        for (int blk = 0; blk < 3; ++blk) {
            test_audio.RenderBlock(pcm, 480);
        }
        if (test_audio.IsPlaying() || test_audio.PlayCue(deskbot::SoundCueId::kEmoHappy, 100U, 0, false, 25U)) {
            std::fprintf(stderr, "[FAIL] AudioEngine did not preempt/block SFX in Listening state\n");
            return 33;
        }
        test_audio.SetDeviceState(deskbot::DeviceUiState::kSpeaking);
        if (test_audio.PlayCue(deskbot::SoundCueId::kEmoHappy, 100U, 0, false, 25U, false)) {
            std::fprintf(stderr, "[FAIL] AudioEngine did not block non-explicit SFX in Speaking state\n");
            return 33;
        }
        if (!test_audio.PlayCue(deskbot::SoundCueId::kEmoHappy, 100U, 0, false, 28U, true)) {
            std::fprintf(stderr, "[FAIL] AudioEngine rejected explicit bypass_state_gate=true in Speaking state\n");
            return 33;
        }
        test_audio.StopAll();
        test_audio.SetDeviceState(deskbot::DeviceUiState::kSleepy);
        if (test_audio.PlayCue(deskbot::SoundCueId::kBounceBoing, 90U, 0, true, 12U)) {
            std::fprintf(stderr, "[FAIL] AudioEngine did not mute idle SFX in Sleepy power-save state\n");
            return 34;
        }

        // Verify all 28 built-in scenarios have audio keyframes and trigger AudioEngine
        uint32_t scen_audio_count = 0U;
        for (uint8_t s = 1; s < static_cast<uint8_t>(deskbot::ScenarioId::kCount); ++s) {
            const auto sid = static_cast<deskbot::ScenarioId>(s);
            if(!deskbot::LibraryBuiltinName(sid)) continue;
            const auto& def = deskbot::GetBuiltinScenario(sid);
            if (def.context_mode==deskbot::ScenarioContextMode::kListenQuiet && def.audio_key_count!=0) return 35;
            for(unsigned k=0;k<def.audio_key_count;++k)
                if(def.audio_keys[k].cue==deskbot::SoundCueId::kNone)return 35;
            scen_audio_count += def.audio_key_count;
        }
        std::printf("[PASS] EMO Voice DSP Audio (%u cues, max_tail_step=%d, max_tail_peak=%d, NVS CRC32, %u scenario audio keys)\n",
                    static_cast<unsigned>(deskbot::SoundCueId::kCount) - 1U,
                    worst_tail_step,
                    worst_tail_peak,
                    scen_audio_count);
    }

    // 8. Phase 1 checks: BlinkCallback, EyeThemes, .dbs v3, ContextMode, kEyeBlink 5 variants
    {
        if (deskbot::GetPhraseVariantCount(deskbot::SoundCueId::kEyeBlink) != 5U) {
            std::fprintf(stderr, "[FAIL] Expected 5 kEyeBlink variants\n");
            return 38;
        }
        for (uint8_t v = 0; v < 5U; ++v) {
            const auto ph = deskbot::SelectPhraseVariant(deskbot::SoundCueId::kEyeBlink, v);
            if (ph.syllables == nullptr || ph.count == 0U) {
                std::fprintf(stderr, "[FAIL] Null kEyeBlink variant %u\n", static_cast<unsigned>(v));
                return 38;
            }
        }
        for (uint8_t e = static_cast<uint8_t>(deskbot::EmotionId::kHappy);
             e <= static_cast<uint8_t>(deskbot::EmotionId::kConfused); ++e) {
            const auto emo = static_cast<deskbot::EmotionId>(e);
            const auto cue = deskbot::SoundCueForEmotion(emo);
            const uint8_t vc = deskbot::GetPhraseVariantCount(cue);
            if (vc < 3U) {
                std::fprintf(stderr, "[FAIL] Emotion %u cue %u has only %u variants (< 3)\n",
                             static_cast<unsigned>(e), static_cast<unsigned>(cue),
                             static_cast<unsigned>(vc));
                return 39;
            }
        }

        scenarios.StopScenario(false);
        for(int f=0;f<30;++f)eyes.Tick(20); // Finish the preceding scenario's native blink.
        int blink_cb_count = 0;
        deskbot::BlinkKind last_blink = deskbot::BlinkKind::kNormal;
        struct BlinkCtx { int* cnt; deskbot::BlinkKind* kind; } bctx{&blink_cb_count, &last_blink};
        eyes.SetBlinkCallback([](deskbot::BlinkKind kind, void* ud) {
            auto* c = static_cast<BlinkCtx*>(ud);
            (*c->cnt)++;
            *c->kind = kind;
        }, &bctx);
        eyes.TriggerBlink(deskbot::BlinkKind::kWinkLeft);
        eyes.Tick(33);
        if (blink_cb_count != 1 || last_blink != deskbot::BlinkKind::kWinkLeft) {
            std::fprintf(stderr, "[FAIL] BlinkCallback did not fire on kWinkLeft (cnt=%d)\n", blink_cb_count);
            return 39;
        }
        eyes.SetBlinkCallback(nullptr, nullptr);
        for (int f = 0; f < 16; ++f) {
            eyes.Tick(20);
        }

        eyes.ApplyEyeTheme(deskbot::GetBuiltinEyeTheme("matrix_pixel"));
        eyes.Tick(33);
        if (std::strcmp(eyes.GetEyeTheme().name, "matrix_pixel") != 0 || !eyes.GetEyeTheme().scanline_fx) {
            std::fprintf(stderr, "[FAIL] EyeTheme matrix_pixel failed to apply\n");
            return 40;
        }
        eyes.ApplyEyeTheme(deskbot::GetBuiltinEyeTheme("emo_classic"));
        eyes.Tick(33);

        deskbot::ScenarioDef v3_src = deskbot::GetBuiltinScenario(deskbot::ScenarioId::kBirthday);
        std::snprintf(v3_src.name,sizeof(v3_src.name),"context_fixture");
        std::snprintf(v3_src.name, sizeof(v3_src.name), "%s", "celebrate_win__v3");
        deskbot::ExtractScenarioFamily(v3_src.name, v3_src.family, sizeof(v3_src.family));
        if (std::strcmp(v3_src.family, "celebrate_win") != 0) {
            std::fprintf(stderr, "[FAIL] ExtractScenarioFamily got '%s'\n", v3_src.family);
            return 41;
        }
        v3_src.context_mode = deskbot::ScenarioContextMode::kTalkOverlay;
        std::snprintf(v3_src.bg_media_asset, sizeof(v3_src.bg_media_asset), "%s", "gifs/bg/stars.gif");
        v3_src.bg_media_opacity = 180U;
        v3_src.emitters[0].type = deskbot::ParticleType::kSakuraPetals;
        v3_src.emitter_count = 1U;
        v3_src.audio_key_count = 1U;
        v3_src.audio_keys[0].t_ms = 0U;
        v3_src.audio_keys[0].cue = deskbot::SoundCueId::kTaDa;

        uint8_t v3_buf[deskbot::kDbsMaxPacketSize]{};
        const size_t v3_len = deskbot::EncodeBinaryScenario(v3_src, v3_buf, sizeof(v3_buf));
        deskbot::ScenarioDef v3_dec{};
        if (v3_len == 0U || !deskbot::DecodeBinaryScenario(v3_buf, v3_len, v3_dec) ||
            std::strcmp(v3_dec.family, "celebrate_win") != 0 ||
            v3_dec.context_mode != deskbot::ScenarioContextMode::kTalkOverlay ||
            std::strcmp(v3_dec.bg_media_asset, "gifs/bg/stars.gif") != 0 ||
            v3_dec.bg_media_opacity != 180U ||
            v3_dec.emitters[0].type != deskbot::ParticleType::kSakuraPetals) {
            std::fprintf(stderr, "[FAIL] .dbs v3 round-trip mismatch\n");
            return 42;
        }
        uint8_t v3_bad[deskbot::kDbsMaxPacketSize]{};
        std::memcpy(v3_bad, v3_buf, v3_len);
        v3_bad[v3_len - 3] ^= 0x3CU;
        if (deskbot::DecodeBinaryScenario(v3_bad, v3_len, v3_dec)) {
            std::fprintf(stderr, "[FAIL] Corrupted .dbs v3 was not rejected\n");
            return 43;
        }

        std::snprintf(v3_dec.name,sizeof(v3_dec.name),"context_fixture");
        // Verify ContextMode::kTalkOverlay stays active during kSpeaking and suppresses audio_keys
        int talk_audio_calls = 0;
        int talk_bg_calls = 0;
        scenarios.SetAudioAssetCallback([](deskbot::SoundCueId, const char*, uint8_t, int8_t, bool, void* ud) {
            (*static_cast<int*>(ud))++;
        }, &talk_audio_calls);
        scenarios.SetBgMediaCallback([](const char*, uint8_t, bool active, void* ud) {
            if (active) {
                (*static_cast<int*>(ud))++;
            }
        }, &talk_bg_calls);

        if (!scenarios.PlayCustomScenario(v3_dec, 15, 2000U)) {
            std::fprintf(stderr, "[FAIL] PlayCustomScenario failed for v3 talk_overlay\n");
            return 44;
        }
        scenarios.Tick(20, deskbot::DeviceUiState::kSpeaking);
        if (!scenarios.IsActive() || talk_audio_calls != 0 || talk_bg_calls != 1) {
            std::fprintf(stderr, "[FAIL] kTalkOverlay failed during kSpeaking (active=%d, audio=%d, bg=%d)\n",
                         scenarios.IsActive() ? 1 : 0, talk_audio_calls, talk_bg_calls);
            return 45;
        }
        scenarios.StopScenario(false);

        // Verify ContextMode::kListenQuiet stays active during kListening and suppresses motion + audio
        v3_dec.context_mode = deskbot::ScenarioContextMode::kListenQuiet;
        int listen_audio_calls = 0;
        scenarios.SetAudioAssetCallback([](deskbot::SoundCueId, const char*, uint8_t, int8_t, bool, void* ud) {
            (*static_cast<int*>(ud))++;
        }, &listen_audio_calls);
        scenarios.PlayCustomScenario(v3_dec, 15, 2000U);
        scenarios.Tick(20, deskbot::DeviceUiState::kListening);
        if (!scenarios.IsActive() || listen_audio_calls != 0) {
            std::fprintf(stderr, "[FAIL] kListenQuiet failed during kListening\n");
            return 46;
        }
        scenarios.StopScenario(true);
        scenarios.SetAudioAssetCallback(nullptr, nullptr);
        scenarios.SetBgMediaCallback(nullptr, nullptr);
        std::printf("[PASS] Phase 1: BlinkCallback, 8 EyeThemes, .dbs v3 (%zuB), kTalkOverlay/kListenQuiet, 5 kEyeBlink variants\n",
                    v3_len);
    }

    // 9. Quick Settings Drawer + Touch WiFi Config UI + Round Keyboard verification
    {
        deskbot::DeskbotUiFonts ui_fonts{&lv_font_montserrat_14, &lv_font_montserrat_16, &lv_font_montserrat_16};
        deskbot::DeskbotQuickDrawer drawer;
        deskbot::DeskbotWifiUi wifi_ui;
        MockWifiConfigBackend mock_wifi;

        uint8_t preview_b = 0;
        uint8_t commit_b = 0;
        uint8_t commit_v = 0;
        bool sub_state = true;
        bool opened_wifi = false;
        bool drawer_closed = false;

        deskbot::QuickDrawerState init_st{};
        init_st.brightness_pct = 75;
        init_st.volume_pct = 65;
        init_st.subtitle_enabled = true;
        init_st.wifi_connected = true;
        init_st.wifi_rssi = -54;
        std::snprintf(init_st.wifi_ssid, sizeof(init_st.wifi_ssid), "%s", "Home_2.4G");
        init_st.battery_pct = 88;
        init_st.battery_charging = false;

        deskbot::IQuickDrawerCallbacks qcbs{};
        qcbs.on_brightness_preview = [&](uint8_t v) { preview_b = v; };
        qcbs.on_brightness_commit = [&](uint8_t v) { commit_b = v; };
        qcbs.on_volume_commit = [&](uint8_t v) { commit_v = v; };
        qcbs.on_subtitle_toggle = [&](bool en) { sub_state = en; };
        qcbs.on_open_wifi_config = [&]() { opened_wifi = true; };
        qcbs.on_closed = [&]() { drawer_closed = true; };

        drawer.Open(round_disp.GetScreen(), init_st, ui_fonts, qcbs);
        drawer.SetBrightnessForTest(42, true);
        drawer.SetVolumeForTest(80, true);
        drawer.SetSubtitleForTest(false);
        lv_tick_inc(20);
        lv_timer_handler();
        if (preview_b != 42 || commit_b != 42 || commit_v != 80 || sub_state) {
            std::fprintf(stderr, "[FAIL] QuickDrawer callbacks mismatch\n");
            return 47;
        }
        drawer.TriggerWifiCardForTest();
        if (!opened_wifi || !drawer_closed || drawer.IsOpen()) {
            std::fprintf(stderr, "[FAIL] QuickDrawer -> WiFi transition failed\n");
            return 48;
        }

        // Open Touch WiFi UI, verify Enterprise guard, RoundKeyboard pages, wrong pass -> retry -> success
        bool wifi_closed_cb = false;
        bool wifi_closed_ok = false;
        wifi_ui.Open(round_disp.GetScreen(), &mock_wifi, ui_fonts, [&](bool ok) {
            wifi_closed_cb = true;
            wifi_closed_ok = ok;
        });
        lv_tick_inc(20);
        lv_timer_handler();

        // Index 3 is Corp_8021X (Enterprise)
        wifi_ui.SelectScanEntryForTest(3);
        if (wifi_ui.GetCurrentScreen() != deskbot::WifiUiScreen::kError ||
            wifi_ui.GetSnapshot().last_error != deskbot::WifiConnectError::kEnterpriseUnsupported) {
            std::fprintf(stderr, "[FAIL] Enterprise WiFi should show unsupported error\n");
            return 49;
        }

        // Back to list and select Deskbot_Lab (index 1, WPA2)
        wifi_ui.BackToListForTest();
        wifi_ui.SelectScanEntryForTest(1);
        if (wifi_ui.GetCurrentScreen() != deskbot::WifiUiScreen::kPasswordInput) {
            std::fprintf(stderr, "[FAIL] Secured WiFi did not open PasswordInput\n");
            return 50;
        }

        auto& kb = wifi_ui.GetKeyboardForTest();
        if (kb.IsConfirmEnabled()) {
            std::fprintf(stderr, "[FAIL] Confirm button must be disabled for empty password\n");
            return 51;
        }
        // Type wrong password "abc12345" across pages + Backspace test
        kb.TriggerKeyForTest("a");
        kb.TriggerKeyForTest("b");
        kb.TriggerKeyForTest("c");
        kb.TriggerKeyForTest("d");
        kb.TriggerKeyForTest(LV_SYMBOL_BACKSPACE); // now "abc"
        kb.TriggerKeyForTest("123");
        kb.TriggerKeyForTest("1");
        kb.TriggerKeyForTest("2");
        kb.TriggerKeyForTest("3");
        kb.TriggerKeyForTest("4");
        kb.TriggerKeyForTest("5");
        if (!kb.IsConfirmEnabled()) {
            std::fprintf(stderr, "[FAIL] Confirm button should enable at length >= 8\n");
            return 52;
        }
        kb.TriggerConfirmForTest();
        wifi_ui.PollNowForTest();
        if (wifi_ui.GetCurrentScreen() != deskbot::WifiUiScreen::kError ||
            wifi_ui.GetSnapshot().last_error != deskbot::WifiConnectError::kWrongPassword) {
            std::fprintf(stderr, "[FAIL] Wrong password did not transition to kError\n");
            return 53;
        }

        // Retry keeping password, clear & type "Deskbot123" using Shift + digits
        wifi_ui.RetryPasswordForTest();
        auto& kb2 = wifi_ui.GetKeyboardForTest();
        for (int c = 0; c < 8; ++c) {
            kb2.TriggerKeyForTest(LV_SYMBOL_BACKSPACE);
        }
        kb2.TriggerKeyForTest(LV_SYMBOL_UP);
        kb2.TriggerKeyForTest("D");
        kb2.TriggerKeyForTest(LV_SYMBOL_UP);
        for (const char* ch : {"e", "s", "k", "b", "o", "t"}) {
            kb2.TriggerKeyForTest(ch);
        }
        kb2.TriggerKeyForTest("123");
        kb2.TriggerKeyForTest("1");
        kb2.TriggerKeyForTest("2");
        kb2.TriggerKeyForTest("3");
        kb2.TriggerConfirmForTest();
        wifi_ui.PollNowForTest();
        if (wifi_ui.GetSnapshot().phase != deskbot::WifiUiPhase::kConnected) {
            std::fprintf(stderr, "[FAIL] Valid password 'Deskbot123' did not connect\n");
            return 54;
        }
        lv_tick_inc(1200);
        lv_timer_handler();
        if (!wifi_closed_cb || !wifi_closed_ok || wifi_ui.IsOpen()) {
            std::fprintf(stderr, "[FAIL] Connected WiFi UI did not auto-close cleanly\n");
            return 55;
        }

        // Stress test 10 open/fallback/saved/close cycles
        for (int cyc = 0; cyc < 10; ++cyc) {
            wifi_ui.Open(round_disp.GetScreen(), &mock_wifi, ui_fonts);
            wifi_ui.OpenFallbackApForTest();
            wifi_ui.PollNowForTest();
            wifi_ui.OpenSavedListForTest();
            wifi_ui.OpenManualSsidForTest();
            lv_tick_inc(16);
            lv_timer_handler();
            wifi_ui.Close();
        }
        if (!round_disp.GetStats().all_aligned_2px) {
            std::fprintf(stderr, "[FAIL] CO5300 2px rounder check failed during WiFi UI render\n");
            return 56;
        }
        std::printf("[PASS] QuickSettingsDrawer + DeskbotRoundKeyboard + DeskbotWifiUi (10 cycles, CO5300 2px PASS)\n");
    }

    // 10. DeskbotTouchGesture classifier verification (SingleTap, Combo, DoubleTap, Swipe L/R, Petting, Out-of-circle)
    {
        deskbot::DeskbotTouchGesture g;
        uint32_t t = 1000U;

        // Out-of-circle (corner 5,5) must be ignored
        auto ev = g.OnTouch(5, 5, true, t);
        if (ev.type != deskbot::TouchGestureType::kNone) return 57;
        ev = g.OnTouch(5, 5, false, t + 50U);
        if (ev.type != deskbot::TouchGestureType::kNone) return 57;
        if (g.Tick(t + 500U).type != deskbot::TouchGestureType::kNone) return 57;

        // Single tap on left eye (155, 230) -> deferred until 280 ms window expires
        t = 2000U;
        if (g.OnTouch(155, 230, true, t).type != deskbot::TouchGestureType::kNone) return 58;
        if (g.OnTouch(157, 232, false, t + 60U).type != deskbot::TouchGestureType::kNone) return 58;
        if (g.Tick(t + 200U).type != deskbot::TouchGestureType::kNone) return 58;
        ev = g.Tick(t + 350U);
        if (ev.type != deskbot::TouchGestureType::kSingleTap ||
            ev.zone != deskbot::TouchZone::kEyeLeft ||
            ev.tap_combo != 1U) {
            std::fprintf(stderr, "[FAIL] SingleTap left eye failed (type=%d, zone=%d, combo=%u)\n",
                         static_cast<int>(ev.type), static_cast<int>(ev.zone), ev.tap_combo);
            return 59;
        }

        // 3 more quick-confirmed single taps on forehead to reach tap_combo == 4
        for (int k = 2; k <= 4; ++k) {
            t += 400U;
            g.OnTouch(233, 95, true, t);
            g.OnTouch(234, 96, false, t + 50U);
            ev = g.Tick(t + 340U);
            if (ev.type != deskbot::TouchGestureType::kSingleTap ||
                ev.zone != deskbot::TouchZone::kForehead ||
                ev.tap_combo != static_cast<uint8_t>(k)) {
                std::fprintf(stderr, "[FAIL] Combo tap %d failed (got combo=%u)\n", k, ev.tap_combo);
                return 60;
            }
        }

        // Double tap within 150 ms -> emits kDoubleTap immediately and NO trailing kSingleTap
        t += 500U;
        g.OnTouch(233, 233, true, t);
        g.OnTouch(234, 233, false, t + 40U);
        g.OnTouch(236, 235, true, t + 140U);
        ev = g.OnTouch(236, 235, false, t + 180U);
        if (ev.type != deskbot::TouchGestureType::kDoubleTap) {
            std::fprintf(stderr, "[FAIL] DoubleTap not detected\n");
            return 61;
        }
        if (g.Tick(t + 600U).type != deskbot::TouchGestureType::kNone) {
            std::fprintf(stderr, "[FAIL] DoubleTap leaked trailing SingleTap\n");
            return 62;
        }

        // Swipe Left (310 -> 170 in 120 ms)
        t += 700U;
        g.OnTouch(310, 233, true, t);
        g.OnTouch(240, 236, true, t + 60U);
        ev = g.OnTouch(170, 238, false, t + 120U);
        if (ev.type != deskbot::TouchGestureType::kSwipeLeft ||
            g.Tick(t + 500U).type != deskbot::TouchGestureType::kNone) {
            std::fprintf(stderr, "[FAIL] SwipeLeft failed\n");
            return 63;
        }

        // Swipe Right (160 -> 300 in 120 ms)
        t += 600U;
        g.OnTouch(160, 240, true, t);
        ev = g.OnTouch(300, 235, false, t + 120U);
        if (ev.type != deskbot::TouchGestureType::kSwipeRight ||
            g.Tick(t + 500U).type != deskbot::TouchGestureType::kNone) {
            std::fprintf(stderr, "[FAIL] SwipeRight failed\n");
            return 64;
        }

        // Forehead Petting (hold & rub at y=90 for > 180 ms) -> kPettingStart / kPettingMove / kPettingEnd
        t += 600U;
        g.OnTouch(200, 90, true, t);
        ev = g.OnTouch(228, 92, true, t + 190U);
        if (ev.type != deskbot::TouchGestureType::kPettingStart) {
            std::fprintf(stderr, "[FAIL] PettingStart not detected\n");
            return 65;
        }
        ev = g.OnTouch(244, 91, true, t + 240U);
        if (ev.type != deskbot::TouchGestureType::kPettingMove) {
            std::fprintf(stderr, "[FAIL] PettingMove not detected\n");
            return 66;
        }
        ev = g.OnTouch(244, 91, false, t + 280U);
        if (ev.type != deskbot::TouchGestureType::kPettingEnd) {
            std::fprintf(stderr, "[FAIL] PettingEnd not detected\n");
            return 67;
        }

        std::printf("[PASS] DeskbotTouchGesture (SingleTap, Combo x4, DoubleTap, Swipe L/R, Petting, Circle Guard)\n");
    }

    // 11. DeskbotImuEngine verification (CRC32, Self-Motion Suppression, 10-scenario classifiers, Calibration)
    {
        auto imu_cal = deskbot::MakeDefaultImuCalibration();
        if (!deskbot::ValidateImuCalibration(imu_cal)) {
            std::fprintf(stderr, "[FAIL] Default ImuCalibrationNvs invalid\n");
            return 68;
        }
        auto bad_imu_cal = imu_cal;
        bad_imu_cal.gx_bias_dps += 0.25f;
        if (deskbot::ValidateImuCalibration(bad_imu_cal)) {
            std::fprintf(stderr, "[FAIL] Corrupted ImuCalibrationNvs was not rejected\n");
            return 69;
        }

        deskbot::DeskbotImuEngine imu;
        imu.Init(imu_cal);

        // 11a. Stationary calibration (50 samples with +3.5 dps gyro bias)
        imu.BeginCalibration(50U);
        deskbot::ImuServoHint idle_hint{};
        for (int i = 0; i < 50; ++i) {
            deskbot::ImuRawSample s{0.0f, 0.0f, 1.0f, 3.5f, -1.5f, 2.0f, 32.0f, static_cast<uint32_t>(i * 20)};
            imu.Update(s, idle_hint, 20U);
        }
        if (!imu.ConsumeCalibrationFinished() ||
            std::fabs(imu.GetCalibration().gx_bias_dps - 3.5f) > 0.05f ||
            std::fabs(imu.GetCalibration().gz_bias_dps - 2.0f) > 0.05f) {
            std::fprintf(stderr, "[FAIL] IMU calibration did not converge\n");
            return 70;
        }

        // 11b. Self-motion suppression during fast DanceEngine servo sweep (0 false-positives)
        imu.Init(deskbot::MakeDefaultImuCalibration());
        deskbot::ImuServoHint dance_hint{};
        dance_hint.pan_attached = true;
        dance_hint.tilt_attached = true;
        dance_hint.pan_vel_dps = 180.0f;
        for (int i = 0; i < 100; ++i) {
            deskbot::ImuRawSample s{0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 180.0f, 30.0f, static_cast<uint32_t>(i * 20)};
            const auto ev = imu.Update(s, dance_hint, 20U);
            if (ev.type != deskbot::ImuEventType::kNone) {
                std::fprintf(stderr, "[FAIL] Self-motion false positive: %s\n", deskbot::ImuEventToName(ev.type));
                return 71;
            }
        }

        // 11c. FreeFall + ImpactShock + ServoStall
        imu.Init(deskbot::MakeDefaultImuCalibration());
        bool saw_freefall = false;
        for (int i = 0; i < 10; ++i) {
            deskbot::ImuRawSample s{0.0f, 0.0f, 0.10f, 0.0f, 0.0f, 0.0f, 28.0f, 0U};
            if (imu.Update(s, idle_hint, 20U).type == deskbot::ImuEventType::kFreeFall) saw_freefall = true;
        }
        if (!saw_freefall) return 72;

        if (imu.Update({0.0f, 0.0f, 3.6f, 0.0f, 0.0f, 0.0f, 28.0f, 0U}, idle_hint, 20U).type !=
            deskbot::ImuEventType::kImpactShock) {
            return 73;
        }

        deskbot::ImuServoHint stall_hint{};
        stall_hint.pan_attached = true;
        stall_hint.pan_vel_dps = 100.0f;
        bool saw_stall = false;
        for (int i = 0; i < 25; ++i) {
            if (imu.Update({0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 28.0f, 0U}, stall_hint, 20U).type ==
                deskbot::ImuEventType::kServoStall) {
                saw_stall = true;
            }
        }
        if (!saw_stall) return 74;

        // 11d. DizzyShake & QuickShakeRoll
        imu.Init(deskbot::MakeDefaultImuCalibration());
        bool saw_dizzy = false;
        for (int i = 0; i < 55; ++i) {
            if (imu.Update({0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 300.0f, 28.0f, 0U}, idle_hint, 20U).type ==
                deskbot::ImuEventType::kDizzyShake) {
                saw_dizzy = true;
            }
        }
        if (!saw_dizzy) return 75;

        // 11e. UpsideDown & TiltedSide
        imu.Init(deskbot::MakeDefaultImuCalibration());
        bool saw_upside = false;
        for (int i = 0; i < 30; ++i) {
            if (imu.Update({0.0f, 0.0f, -0.95f, 0.0f, 0.0f, 0.0f, 28.0f, 0U}, idle_hint, 20U).type ==
                deskbot::ImuEventType::kUpsideDown) {
                saw_upside = true;
            }
        }
        if (!saw_upside) return 76;

        imu.Init(deskbot::MakeDefaultImuCalibration());
        bool saw_tilt = false;
        for (int i = 0; i < 65; ++i) {
            if (imu.Update({0.62f, 0.0f, 0.78f, 0.0f, 0.0f, 0.0f, 28.0f, 0U}, idle_hint, 20U).type ==
                deskbot::ImuEventType::kTiltedSide) {
                saw_tilt = true;
            }
        }
        if (!saw_tilt) return 77;

        // 11f. DeskDoubleKnock (blocked when audio_playing=true, emitted when false)
        imu.Init(deskbot::MakeDefaultImuCalibration());
        for (int i = 0; i < 10; ++i) {
            imu.Update({0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 28.0f, 0U}, idle_hint, 20U);
        }
        deskbot::ImuServoHint audio_hint = idle_hint;
        audio_hint.audio_playing = true;
        imu.Update({0.0f, 0.0f, 1.55f, 0.0f, 0.0f, 0.0f, 28.0f, 0U}, audio_hint, 20U);
        for (int i = 0; i < 8; ++i) imu.Update({0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 28.0f, 0U}, audio_hint, 20U);
        if (imu.Update({0.0f, 0.0f, 1.55f, 0.0f, 0.0f, 0.0f, 28.0f, 0U}, audio_hint, 20U).type !=
            deskbot::ImuEventType::kNone) {
            return 78;
        }
        // Now silent
        for (int i = 0; i < 10; ++i) imu.Update({0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 28.0f, 0U}, idle_hint, 20U);
        imu.Update({0.0f, 0.0f, 1.55f, 0.0f, 0.0f, 0.0f, 28.0f, 0U}, idle_hint, 20U);
        for (int i = 0; i < 8; ++i) imu.Update({0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 28.0f, 0U}, idle_hint, 20U);
        if (imu.Update({0.0f, 0.0f, 1.55f, 0.0f, 0.0f, 0.0f, 28.0f, 0U}, idle_hint, 20U).type !=
            deskbot::ImuEventType::kDeskDoubleKnock) {
            return 79;
        }

        // 11g. ManualHeadNudge when servos are detached
        imu.Init(deskbot::MakeDefaultImuCalibration());
        for (int i = 0; i < 15; ++i) {
            imu.Update({0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 45.0f, 28.0f, 0U}, idle_hint, 20U);
        }
        const auto nudge_ev = imu.Update({0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 28.0f, 0U}, idle_hint, 20U);
        if (nudge_ev.type != deskbot::ImuEventType::kManualHeadNudge || nudge_ev.angle_deg < 10.0f) {
            std::fprintf(stderr, "[FAIL] ManualHeadNudge failed (type=%d, ang=%.1f)\n",
                         static_cast<int>(nudge_ev.type), static_cast<double>(nudge_ev.angle_deg));
            return 80;
        }

        std::printf("[PASS] DeskbotImuEngine (CRC32, Calib, Self-Motion Gate, FreeFall, Shock, Stall, Dizzy, Tilt, Knock, Nudge)\n");
    }

    // 12. DeskbotQuickDrawer IMU hook + DeskbotImuMonitorUi verification
    {
        deskbot::DeskbotUiFonts ui_fonts{&lv_font_montserrat_14, &lv_font_montserrat_16, &lv_font_montserrat_16};
        deskbot::DeskbotQuickDrawer drawer;
        deskbot::DeskbotImuMonitorUi imu_ui;

        bool opened_imu_from_drawer = false;
        bool imu_polled = false;
        bool imu_calibrated = false;
        bool imu_closed = false;
        int servo_actions = 0;

        deskbot::QuickDrawerState init_st{};
        init_st.brightness_pct = 80;
        init_st.volume_pct = 75;
        init_st.wifi_connected = true;
        std::snprintf(init_st.wifi_ssid, sizeof(init_st.wifi_ssid), "%s", "Deskbot_Lab");

        deskbot::IQuickDrawerCallbacks qcbs{};
        qcbs.on_open_imu_monitor = [&]() { opened_imu_from_drawer = true; };

        drawer.Open(round_disp.GetScreen(), init_st, ui_fonts, qcbs);
        drawer.TriggerAutoCalibrationForTest();
        if (!drawer.IsOpen()) return 81;
        drawer.TriggerImuBtnForTest();
        if (!opened_imu_from_drawer || drawer.IsOpen()) {
            std::fprintf(stderr, "[FAIL] QuickDrawer IMU button did not trigger callback/close cleanly\n");
            return 81;
        }

        int starts = 0;
        qcbs.on_auto_calibrate = [&]() { ++starts; };
        qcbs.on_open_app_pairing = []() {};
        drawer.Open(round_disp.GetScreen(), init_st, ui_fonts, qcbs);
        lv_refr_now(round_disp.GetDisplay());
        round_disp.SetTouchState(233, 436, true);
        round_disp.SetTouchState(233, 370, true);
        round_disp.SetTouchState(233, 370, false);
        if (drawer.IsOpen() || starts || nemo_ui::Vertical(90, 60, 48) ||
            !nemo_ui::Vertical(-12, 49, 48)) {
            std::fprintf(stderr, "[FAIL] Drawer swipe direction or accidental tap\n");
            return 81;
        }
        std::printf("[PASS] Drawer upward swipe, diagonal rejection and no accidental calibration\n");
        for (int i = 1; i <= 4; ++i) {
            drawer.Open(round_disp.GetScreen(), init_st, ui_fonts, qcbs);
            drawer.TriggerAutoCalibrationForTest();
            if (drawer.IsOpen() || starts != i) return 81;
        }
        std::printf("[PASS] QuickDrawer one-touch calibration and close\n");

        deskbot::IImuMonitorCallbacks icbs{};
        icbs.poll_snapshot = [&](deskbot::ImuLiveSnapshot& out) -> bool {
            imu_polled = true;
            out.ready = true;
            out.i2c_addr = 0x6B;
            out.error_count = 0U;
            out.ax_g = 0.04f;
            out.ay_g = 0.99f;
            out.az_g = -0.05f;
            out.gx_dps = 0.5f;
            out.gy_dps = -0.2f;
            out.gz_dps = 0.1f;
            out.pitch_deg = 2.5f;
            out.roll_deg = -1.1f;
            out.temp_c = 31.4f;
            out.calibrating = imu_calibrated;
            out.can_confirm = true;
            if (servo_actions) {
                out.instruction = "Giữ đầu thẳng và ngang";
                out.action = "Ghi tâm";
            }
            std::snprintf(out.last_event, sizeof(out.last_event), "%s", "table_knock");
            return true;
        };
        icbs.on_servo_limits = [&]() { ++servo_actions; };
        icbs.on_calibrate = [&]() { imu_calibrated = true; };
        icbs.on_closed = [&]() { imu_closed = true; };

        imu_ui.Open(round_disp.GetScreen(), ui_fonts, icbs);
        if (!imu_ui.IsOpen() || !imu_polled) {
            std::fprintf(stderr, "[FAIL] DeskbotImuMonitorUi did not open and poll initial snapshot\n");
            return 82;
        }
        imu_ui.TriggerServoForTest();
        imu_ui.PollOnceForTest();
        imu_ui.TriggerServoForTest();
        if (servo_actions != 1) return 83;
        imu_ui.TriggerCalibrateForTest();
        imu_ui.PollOnceForTest();
        lv_tick_inc(110);
        lv_timer_handler();
        imu_ui.TriggerCloseForTest();
        if (!imu_calibrated || !imu_closed || imu_ui.IsOpen()) {
            std::fprintf(stderr, "[FAIL] DeskbotImuMonitorUi calibrate/close cycle failed\n");
            return 83;
        }
        imu_closed = false;
        icbs.automatic = true;
        icbs.on_servo_limits = {};
        icbs.poll_snapshot = [](deskbot::ImuLiveSnapshot& out) {
            out.automatic = out.ready = out.calibrating = true;
            out.instruction = "Đang thử xoay ngang";
            out.hint = "Đang hiệu chuẩn";
            return true;
        };
        imu_ui.Open(round_disp.GetScreen(), ui_fonts, icbs);
        lv_refr_now(round_disp.GetDisplay());
        round_disp.SetTouchState(233, 375, true);
        round_disp.SetTouchState(233, 375, false);
        if (imu_ui.IsOpen() || !imu_closed) return 83;
        std::printf("[PASS] Automatic calibration stop button\n");
        if (!round_disp.GetStats().all_aligned_2px) {
            std::fprintf(stderr, "[FAIL] CO5300 2px rounder check failed during IMU Monitor UI render\n");
            return 84;
        }
        std::printf("[PASS] QuickDrawer IMU hook + DeskbotImuMonitorUi (10Hz poll, calibrate, close, CO5300 2px PASS)\n");
    }

    // 13. Phase 3 PlanImuReaction verification (safety override, alarm dismiss, gates, dice, compliant nudge)
    {
        deskbot::ImuReactionContext busy_ctx{};
        busy_ctx.overlay_active = true;
        busy_ctx.voice_busy = true;

        // 13a. Safety reactions MUST fire even when overlay_active and voice_busy are true
        for (const auto stype : {deskbot::ImuEventType::kFreeFall,
                                 deskbot::ImuEventType::kImpactShock,
                                 deskbot::ImuEventType::kServoStall}) {
            const deskbot::ImuEvent ev{stype, 1.0f, 0.0f, 100U};
            const auto plan = deskbot::PlanImuReaction(ev, busy_ctx);
            if (!plan.valid || !plan.emergency_detach_servos || plan.detach_hold_ms < 1500U ||
                plan.emotion_name == nullptr) {
                std::fprintf(stderr, "[FAIL] Safety IMU reaction failed under busy gate (type=%d)\n",
                             static_cast<int>(stype));
                return 85;
            }
        }

        // 13b. Playful reactions MUST be suppressed when overlay_active or voice_busy
        for (const auto ptype : {deskbot::ImuEventType::kDizzyShake,
                                 deskbot::ImuEventType::kQuickShakeRoll,
                                 deskbot::ImuEventType::kDeskDoubleKnock}) {
            const deskbot::ImuEvent ev{ptype, 1.0f, 0.0f, 120U};
            const auto suppressed = deskbot::PlanImuReaction(ev, busy_ctx);
            if (suppressed.valid) {
                std::fprintf(stderr, "[FAIL] Playful IMU reaction not gated during overlay/voice (type=%d)\n",
                             static_cast<int>(ptype));
                return 86;
            }
        }

        // 13c. Alarm shake dismissal only fires when alarm_ringing=true
        deskbot::ImuReactionContext idle_ctx{};
        const deskbot::ImuEvent alarm_ev{deskbot::ImuEventType::kAlarmShake, 1.0f, 0.0f, 140U};
        if (deskbot::PlanImuReaction(alarm_ev, idle_ctx).valid) {
            return 87;
        }
        deskbot::ImuReactionContext alarm_ctx{};
        alarm_ctx.alarm_ringing = true;
        alarm_ctx.overlay_active = true;
        const auto alarm_plan = deskbot::PlanImuReaction(alarm_ev, alarm_ctx);
        if (!alarm_plan.valid || !alarm_plan.dismiss_alarm) {
            std::fprintf(stderr, "[FAIL] AlarmShake did not dismiss active alarm\n");
            return 88;
        }

        // 13d. QuickShakeRoll dice formatting & ManualHeadNudge zero servo command
        idle_ctx.entropy = 4U; // (4 % 6) + 1 = 5
        const auto dice_plan = deskbot::PlanImuReaction(
            {deskbot::ImuEventType::kQuickShakeRoll, 1.0f, 0.0f, 160U}, idle_ctx);
        if (!dice_plan.valid || std::strcmp(dice_plan.subtitle, "Xúc xắc: 5 nút!") != 0) {
            std::fprintf(stderr, "[FAIL] QuickShakeRoll dice subtitle mismatch: '%s'\n", dice_plan.subtitle);
            return 89;
        }

        const auto nudge_plan = deskbot::PlanImuReaction(
            {deskbot::ImuEventType::kManualHeadNudge, 15.0f, 15.0f, 180U}, idle_ctx);
        if (!nudge_plan.valid || nudge_plan.gesture != deskbot::ImuReactionGesture::kNone ||
            nudge_plan.set_target_pose || nudge_plan.sound != deskbot::ImuReactionSound::kEyeWink) {
            std::fprintf(stderr, "[FAIL] ManualHeadNudge reaction plan unexpected\n");
            return 90;
        }

        const auto upside_plan = deskbot::PlanImuReaction(
            {deskbot::ImuEventType::kUpsideDown, 0.95f, 170.0f, 200U}, idle_ctx);
        if (!upside_plan.valid || !upside_plan.emergency_detach_servos) {
            return 91;
        }

        // 13e. Chained Dizzy -> Spiral vs Recently-Dizzy -> Nauseous Vomit variants
        idle_ctx.recently_dizzy = false;
        const auto dizzy1 = deskbot::PlanImuReaction(
            {deskbot::ImuEventType::kDizzyShake, 1.4f, 0.0f, 220U}, idle_ctx);
        if (!dizzy1.valid || dizzy1.visual_variant != deskbot::ImuVisualVariant::kDizzySpiral) {
            std::fprintf(stderr, "[FAIL] First DizzyShake did not pick kDizzySpiral\n");
            return 92;
        }
        idle_ctx.recently_dizzy = true;
        const auto dizzy2 = deskbot::PlanImuReaction(
            {deskbot::ImuEventType::kDizzyShake, 1.5f, 0.0f, 240U}, idle_ctx);
        if (!dizzy2.valid || dizzy2.visual_variant != deskbot::ImuVisualVariant::kNauseousVomit ||
            !dizzy2.set_target_pose || dizzy2.sound != deskbot::ImuReactionSound::kNauseaGag) {
            std::fprintf(stderr, "[FAIL] Second DizzyShake did not escalate to kNauseousVomit\n");
            return 93;
        }

        // 13f. DeskbotEyes spiral SDF, vomit droplets, and gravity drop/float rendering
        eyes.SetEmotion(deskbot::EmotionId::kNeutral);
        eyes.ClearGazeOverride();
        eyes.SetImuGravity(0.70f, 0.0f, 0.70f, false);
        eyes.TriggerImuEyeEffect(deskbot::ImuEyeEffect::kDizzySpiral, 500U);
        for (int f = 0; f < 16; ++f) {
            eyes.Tick(33);
            lv_tick_inc(33);
            lv_timer_handler();
        }
        if (eyes.GetFaceLayout().mouth_x <= 245.0f) {
            std::fprintf(stderr, "[FAIL] Gravity tilt did not shift eyes right (mouth_x=%.1f)\n",
                         static_cast<double>(eyes.GetFaceLayout().mouth_x));
            return 94;
        }
        // Switch to NauseousVomit + Free-fall float
        eyes.SetImuGravity(0.0f, 0.0f, 0.10f, true);
        eyes.TriggerImuEyeEffect(deskbot::ImuEyeEffect::kNauseousVomit, 400U);
        for (int f = 0; f < 15; ++f) {
            eyes.Tick(33);
            lv_tick_inc(33);
            lv_timer_handler();
        }
        if (eyes.GetFaceLayout().eye_y >= 218.0f ||
            eyes.GetActiveImuEyeEffect() != deskbot::ImuEyeEffect::kNone) {
            std::fprintf(stderr, "[FAIL] Free-fall float or vomit auto-expiry failed (eye_y=%.1f, fx=%d)\n",
                         static_cast<double>(eyes.GetFaceLayout().eye_y),
                         static_cast<int>(eyes.GetActiveImuEyeEffect()));
            return 95;
        }
        eyes.SetImuGravity(0.0f, 0.0f, 1.0f, false);
        for (int f = 0; f < 10; ++f) {
            eyes.Tick(33);
        }
        if (!round_disp.GetStats().all_aligned_2px) {
            std::fprintf(stderr, "[FAIL] CO5300 2px rounder check failed during IMU eye variants\n");
            return 96;
        }

        std::printf("[PASS] Phase 3 PlanImuReaction + Spiral/Vomit/Gravity Eyes (Dice 1..6, CO5300 2px PASS)\n");
    }

    // 14. Per-Emotion Micro-Variants + Wake-Up Expression Cycling (Surprised / Thinking / Confused x 3)
    {
        if (deskbot::DeskbotEyes::GetEmotionVariantCount(deskbot::EmotionId::kSurprised) != 3U ||
            deskbot::DeskbotEyes::GetEmotionVariantCount(deskbot::EmotionId::kThinking) != 3U ||
            deskbot::DeskbotEyes::GetEmotionVariantCount(deskbot::EmotionId::kConfused) != 3U ||
            deskbot::DeskbotEyes::GetEmotionVariantCount(deskbot::EmotionId::kHappy) != 5U ||
            deskbot::DeskbotEyes::GetEmotionVariantCount(deskbot::EmotionId::kLaughing) != 4U ||
            deskbot::DeskbotEyes::GetEmotionVariantCount(deskbot::EmotionId::kLoving) != 4U) {
            std::fprintf(stderr, "[FAIL] Emotion variant counts mismatch\n");
            return 97;
        }

        // Verify SetEmotion(kThinking) cycles through v0 -> v1 (flipped gaze_x) -> v2 -> v0
        eyes.ClearImuEyeEffect();
        eyes.SetImuGravity(0.0f, 0.0f, 1.0f, false);
        eyes.SetEmotionVariant(deskbot::EmotionId::kThinking, 2U); // Start at v2 so next SetEmotion resets to v0? Wait: check explicit cycling
        eyes.SetEmotion(deskbot::EmotionId::kThinking);
        const uint8_t v0 = eyes.GetEmotionVariant();
        eyes.Tick(20);
        const float gx0 = eyes.GetCurrentPose().gaze_x;
        eyes.SetEmotion(deskbot::EmotionId::kThinking);
        const uint8_t v1 = eyes.GetEmotionVariant();
        for (int i = 0; i < 15; ++i) eyes.Tick(25);
        const float gx1 = eyes.GetCurrentPose().gaze_x;
        eyes.SetEmotion(deskbot::EmotionId::kThinking);
        const uint8_t v2 = eyes.GetEmotionVariant();
        if (v0 != 0U || v1 != 1U || v2 != 2U || !(gx0 > 0.0f && gx1 < 0.0f)) {
            std::fprintf(stderr, "[FAIL] Thinking variant cycling failed (v=%u,%u,%u gx0=%.2f gx1=%.2f)\n",
                         v0, v1, v2, static_cast<double>(gx0), static_cast<double>(gx1));
            return 98;
        }

        // Verify 9 consecutive TriggerWakeExpression calls visit Surprised/Thinking/Confused x 3 variants
        bool seen[3][3]{};
        deskbot::EmotionId prev_wake_emo = deskbot::EmotionId::kNeutral;
        for (int w = 0; w < 9; ++w) {
            const deskbot::EmotionId we = eyes.TriggerWakeExpression();
            const uint8_t wv = eyes.GetEmotionVariant();
            if (w > 0 && we == prev_wake_emo) {
                std::fprintf(stderr, "[FAIL] Consecutive wake expression repeated emotion %d\n",
                             static_cast<int>(we));
                return 99;
            }
            prev_wake_emo = we;
            int fam = -1;
            if (we == deskbot::EmotionId::kSurprised) fam = 0;
            else if (we == deskbot::EmotionId::kThinking) fam = 1;
            else if (we == deskbot::EmotionId::kConfused) fam = 2;
            if (fam < 0 || wv >= 3U) {
                std::fprintf(stderr, "[FAIL] Unexpected wake emotion (%d) or variant (%u)\n",
                             static_cast<int>(we), wv);
                return 100;
            }
            seen[fam][wv] = true;
            for (int t = 0; t < 4; ++t) {
                eyes.Tick(33);
                lv_tick_inc(33);
                lv_timer_handler();
            }
        }
        for (int f = 0; f < 3; ++f) {
            for (int v = 0; v < 3; ++v) {
                if (!seen[f][v]) {
                    std::fprintf(stderr, "[FAIL] Wake expression missed family=%d variant=%d\n", f, v);
                    return 101;
                }
            }
        }
        for (uint8_t lv = 0U; lv < 4U; ++lv) {
            eyes.SetEmotionVariant(deskbot::EmotionId::kLaughing, lv);
            if (eyes.GetEmotionVariant() != lv ||
                eyes.GetCurrentPose().accent != deskbot::EyeAccent::kNone) {
                std::fprintf(stderr, "[FAIL] kLaughing variant %u must be eyes-only\n", lv);
                return 97;
            }
            for (int f = 0; f < 16; ++f) eyes.Tick(25);
            if (eyes.GetCurrentPose().cheek_blush_alpha > 0.01f) {
                std::fprintf(stderr, "[FAIL] kLaughing variant %u blush did not clear (%.3f)\n",
                             lv, static_cast<double>(eyes.GetCurrentPose().cheek_blush_alpha));
                return 97;
            }
        }
        for (uint8_t lv = 0U; lv < 4U; ++lv) {
            eyes.SetEmotionVariant(deskbot::EmotionId::kLoving, lv);
            if (eyes.GetEmotionVariant() != lv ||
                eyes.GetCurrentPose().accent != deskbot::EyeAccent::kNone) {
                std::fprintf(stderr, "[FAIL] kLoving variant %u must be eyes-only\n", lv);
                return 97;
            }
            for (int f = 0; f < 16; ++f) eyes.Tick(25);
            if (eyes.GetCurrentPose().cheek_blush_alpha > 0.01f) {
                std::fprintf(stderr, "[FAIL] kLoving variant %u blush did not clear (%.3f)\n",
                             lv, static_cast<double>(eyes.GetCurrentPose().cheek_blush_alpha));
                return 97;
            }
        }
        if (!round_disp.GetStats().all_aligned_2px) {
            std::fprintf(stderr, "[FAIL] CO5300 2px rounder check failed during wake variant render\n");
            return 102;
        }
        std::printf("[PASS] Per-Emotion Variants + 9 Wake Expressions (Surprised/Thinking/Confused x 3, CO5300 2px PASS)\n");
    }
    return 0;
}

int VerifyDbsFile(const char* path) {
    if (path == nullptr) {
        std::fprintf(stderr, "[VERIFY-DBS] Missing file path\n");
        return 1;
    }
    FILE* fp = std::fopen(path, "rb");
    if (fp == nullptr) {
        std::fprintf(stderr, "[VERIFY-DBS] Cannot open file: %s\n", path);
        return 2;
    }
    std::vector<uint8_t> data(deskbot::kDbsMaxPacketSize + 1U, 0U);
    const size_t n = std::fread(data.data(), 1, data.size(), fp);
    std::fclose(fp);
    if (n == 0 || n > deskbot::kDbsMaxPacketSize) {
        std::fprintf(stderr, "[VERIFY-DBS] Invalid file size (%zu bytes)\n", n);
        return 3;
    }

    deskbot::ScenarioDef def{};
    if (!deskbot::DecodeBinaryScenario(data.data(), n, def)) {
        std::fprintf(stderr, "[VERIFY-DBS] Decode/CRC32 failed for: %s\n", path);
        return 4;
    }

    lv_init();
    deskbot_sim::RoundDisplayBridge round_disp;
    if (!round_disp.Init(nullptr, 0, 0)) return 5;
    deskbot::DeskbotEyes eyes;
    if (!eyes.Init(round_disp.GetScreen())) return 6;
    SimServoHal hal;
    deskbot::MotionEngine motion;
    motion.Init(&hal);
    deskbot::ScenarioEngine scenarios;
    if (!scenarios.Init(&eyes, ScenarioMotionBridge, &motion)) return 7;
    BindSceneServo(scenarios,motion);
    if (!scenarios.PlayCustomScenario(def, 30)) return 8;

    for (int f = 0; f < 15; ++f) {
        lv_tick_inc(16);
        scenarios.Tick(16, deskbot::DeviceUiState::kIdle);
        motion.Tick(16);
        eyes.Tick(16);
        lv_timer_handler();
        const auto& pose = eyes.GetCurrentPose();
        if (!std::isfinite(pose.left_width_px) || !std::isfinite(pose.left_height_px)) {
            return 9;
        }
    }
    if (!round_disp.GetStats().all_aligned_2px) {
        return 10;
    }
    std::printf("[PASS] Verified .dbs '%s' (%zu bytes, dur=%u ms, props=%u, CO5300 2px PASS)\n",
                def.name, n, def.duration_ms, def.prop_count);
    return 0;
}


// Native LVGL framebuffer exporter and full-performance integration audit.
// --render-acting writes RGB24 at 10fps to stdout for an ffmpeg pipe.
bool SameConfig(const deskbot::EyesConfig& a,const deskbot::EyesConfig& b) {
    return a.screen_size_px==b.screen_size_px && a.safe_radius_px==b.safe_radius_px &&
        a.enable_auto_blink==b.enable_auto_blink && a.enable_idle_saccade==b.enable_idle_saccade &&
        a.enable_kawaii_face==b.enable_kawaii_face && a.enable_neon_glow==b.enable_neon_glow &&
        a.enable_inner_depth==b.enable_inner_depth && a.enable_soft_shadow==b.enable_soft_shadow;
}
bool SameTheme(const deskbot::EyeThemeDef& a,const deskbot::EyeThemeDef& b) {
    return !std::strcmp(a.name,b.name) && a.primary_hex==b.primary_hex && a.glow_hex==b.glow_hex &&
        a.blush_hex==b.blush_hex && a.override_emotion_color==b.override_emotion_color &&
        a.corner_scale==b.corner_scale && a.scanline_fx==b.scanline_fx && a.blink_sound==b.blink_sound && a.blink_vol_pct==b.blink_vol_pct;
}
bool SameNativePose(const deskbot::EyePose& a,const deskbot::EyePose& b) {
#define SAME(field) if(a.field!=b.field)return false
    SAME(left_width_px);SAME(right_width_px);SAME(left_height_px);SAME(right_height_px);
    SAME(corner_radius_px);SAME(bottom_radius_px);SAME(eye_spacing_px);
    SAME(left_upper_lid);SAME(right_upper_lid);SAME(left_lower_lid);SAME(right_lower_lid);
    SAME(left_brow_angle);SAME(right_brow_angle);SAME(upper_fillet_px);SAME(lower_fillet_px);
    SAME(gaze_x);SAME(gaze_y);SAME(cheek_blush_alpha);SAME(eye_color_hex);SAME(glow_color_hex);SAME(accent);
#undef SAME
    return true;
}
// Render the real RGB565 eye pipeline at rational 60 Hz frame timestamps.
int ReviewEyeMotion(bool render) {
    lv_init();
    deskbot_sim::RoundDisplayBridge display;
    deskbot::DeskbotEyes eyes;
    if (!display.Init(nullptr, 0, 0) || !eyes.Init(display.GetScreen())) return 1;
    const auto config = eyes.GetConfig();
    const auto theme = eyes.GetEyeTheme();
    std::vector<uint8_t> rgb(466U * 466U * 3U);
    // Preview each clip on its intended preset.
    constexpr deskbot::EmotionId presets[] = {
        deskbot::EmotionId::kConfused, deskbot::EmotionId::kThinking,
        deskbot::EmotionId::kRelaxed, deskbot::EmotionId::kNeutral,
        deskbot::EmotionId::kSilly, deskbot::EmotionId::kSurprised
    };
    if (eyes.EyeMotionCount() != sizeof(presets) / sizeof(*presets)) return 6;
    for (size_t i = 0; i < deskbot::DeskbotEyes::EyeMotionCount(); ++i) {
        const char* name = eyes.EyeMotionName(i);
        const auto preset = presets[i];
        eyes.SetEmotion(preset);
        if (!eyes.PlayEyeMotion(name) || eyes.PlayEyeMotion(name)) return 2;
        const unsigned duration = eyes.EyeMotionDurationMs(i);
        uint64_t previous_hash = 0;
        unsigned changed = 0;
        for (unsigned frame = 0; frame <= (duration + 400) * 60 / 1000; ++frame) {
            const unsigned dt = (frame + 1) * 1000 / 60 - frame * 1000 / 60;
            eyes.Tick(dt);
            lv_tick_inc(dt);
            lv_timer_handler();
            lv_refr_now(display.GetDisplay());
            const auto& pixels = display.Framebuffer();
            uint64_t hash = 1469598103934665603ULL;
            for (size_t n = 0; n < pixels.size(); ++n) {
                const uint16_t value = pixels[n];
                hash = (hash ^ value) * 1099511628211ULL;
                if (render) {
                    rgb[n * 3] = static_cast<uint8_t>(((value >> 11) & 31) * 255 / 31);
                    rgb[n * 3 + 1] = static_cast<uint8_t>(((value >> 5) & 63) * 255 / 63);
                    rgb[n * 3 + 2] = static_cast<uint8_t>((value & 31) * 255 / 31);
                }
            }
            changed += hash != previous_hash;
            previous_hash = hash;
            if (render && std::fwrite(rgb.data(), 1, rgb.size(), stdout) != rgb.size()) return 3;
        }
        if (changed < duration * 30 / 1000 || !SameConfig(config, eyes.GetConfig()) ||
            !SameTheme(theme, eyes.GetEyeTheme()) || eyes.GetEmotion() != preset) return 4;
        std::fprintf(stderr, "PASS %s (%s): %u distinct frame transitions\n",
                     name, deskbot::EmotionToName(preset), changed);
    }
    eyes.SetDeviceState(deskbot::DeviceUiState::kListening);
    if (eyes.PlayEyeMotion(eyes.EyeMotionName(0))) return 5;
    return 0;
}

int VerifyNativeEyes() {
    lv_init();
    deskbot_sim::RoundDisplayBridge display,reference_display;
    if(!display.Init(nullptr,0,0)||!reference_display.Init(nullptr,0,0))return 1;
    unsigned combinations=0;
    for(unsigned theme_index=0;theme_index<8;++theme_index){
        deskbot::EyesConfig cfg{};
        cfg.enable_auto_blink=(theme_index&1)==0;cfg.enable_idle_saccade=(theme_index&2)==0;
        cfg.enable_inner_depth=(theme_index&4)==0;cfg.enable_soft_shadow=(theme_index&1)!=0;
        cfg.enable_neon_glow=(theme_index&2)!=0;
        deskbot::DeskbotEyes eyes,reference;
        if(!eyes.Init(display.GetScreen(),cfg)||!reference.Init(reference_display.GetScreen(),cfg))return 2;
        unsigned motions=0,audio=0;
        deskbot::ScenarioEngine engine;
        if(!engine.Init(&eyes,[](float,float,float,deskbot::EaseType,void* p){++*static_cast<unsigned*>(p);},&motions))return 3;
        engine.SetAudioCallback([](deskbot::SoundCueId,uint8_t,int8_t,bool,void* p){++*static_cast<unsigned*>(p);},&audio);
        for(unsigned emotion=0;emotion<21;++emotion){
            auto theme=deskbot::GetBuiltinEyeThemeByIndex(theme_index);
            eyes.ApplyEyeTheme(theme);reference.ApplyEyeTheme(theme);
            const auto e=static_cast<deskbot::EmotionId>(emotion);
            eyes.SetEmotion(e);reference.SetEmotion(e);
            eyes.SetDeviceState(deskbot::DeviceUiState::kListening);reference.SetDeviceState(deskbot::DeviceUiState::kListening);
            deskbot::ScenarioDef def{};if(!deskbot::LoadLibraryScenario("listen_attentive__v1",def)||!engine.PlayCustomScenario(def,30))return 4;
            for(int frame=0;frame<30;++frame){
                if(frame==15){ // A live change must survive scene cancellation/completion.
                    theme=deskbot::GetBuiltinEyeThemeByIndex((theme_index+1)%8);
                    eyes.ApplyEyeTheme(theme);reference.ApplyEyeTheme(theme);
                    eyes.SetKawaiiFaceEnabled((emotion&1)!=0);reference.SetKawaiiFaceEnabled((emotion&1)!=0);
                }
                engine.Tick(20,deskbot::DeviceUiState::kListening);eyes.Tick(20);reference.Tick(20);
                if(!SameConfig(eyes.GetConfig(),reference.GetConfig()) || !SameTheme(eyes.GetEyeTheme(),theme) ||
                   !SameNativePose(eyes.GetCurrentPose(),reference.GetCurrentPose())) {
                    std::fprintf(stderr,"[FAIL] native eyes theme=%u emotion=%u frame=%d\n",theme_index,emotion,frame);return 5;
                }
                const auto& a=eyes.GetFaceLayout();const auto& b=reference.GetFaceLayout();
                if(a.eye_y!=b.eye_y||a.left_x!=b.left_x||a.right_x!=b.right_x||a.mouth_y!=b.mouth_y)return 6;
            }
            engine.StopScenario(true);
            if(motions||audio||!SameConfig(eyes.GetConfig(),reference.GetConfig())||!SameTheme(eyes.GetEyeTheme(),theme)||eyes.GetEmotion()!=e)return 7;
            ++combinations;
        }
    }
    std::fprintf(stderr,"[PASS] native eye contract: %u preset/theme combinations, config flags, live changes, exact pose/layout vs native control, quiet enter/tick/cancel (zero servo/SFX)\n",combinations);
    return 0;
}

int RunActing(const char* selected, bool render, int game_result=0, bool servo_review=false, const char* voice_root=nullptr, const char* pcm_path=nullptr) {
    lv_init();
    lv_log_register_print_cb([](lv_log_level_t, const char* message) { std::fprintf(stderr, "%s", message); });
    SDL_Surface* surface=servo_review ? SDL_CreateRGBSurfaceWithFormat(0,726,680,32,SDL_PIXELFORMAT_ARGB8888) : nullptr;
    SDL_Renderer* review_renderer=surface ? SDL_CreateSoftwareRenderer(surface) : nullptr;
    if(servo_review && !review_renderer)return 22;
    deskbot::AudioEngine review_synth;review_synth.Init();
    deskbot_sim::SdVoiceAudio review_voice;
    FILE* voice_pcm=pcm_path ? std::fopen(pcm_path,"wb") : nullptr;
    if(voice_root && (!voice_pcm || !review_voice.Init(voice_root)))return 23;
    deskbot_sim::KinematicView kinematic_review;
    deskbot_sim::RoundDisplayBridge display;
    deskbot::DeskbotEyes eyes;
    if (!display.Init(review_renderer,0,servo_review?107:0) || !eyes.Init(display.GetScreen())) return 1;
    SimServoHal hal;
    struct Probe { deskbot::MotionEngine motion; unsigned commands=0, audio=0; } probe;
    probe.motion.Init(&hal);
    deskbot::ScenarioEngine engine;
    if (!engine.Init(&eyes,[](float pan,float tilt,float duration,deskbot::EaseType ease,void* user) {
        auto& p=*static_cast<Probe*>(user);++p.commands;p.motion.SetTargetPose(pan,tilt,duration,ease);
    },&probe)) return 2;
    engine.SetServoCallbacks([](const deskbot::SceneServoReference& ref,void* user){
        auto& p=*static_cast<Probe*>(user);if(ref.mode==deskbot::SceneServoMode::kTrack)++p.commands;p.motion.SetSceneReference(ref);
    },[](float& pan,float& tilt,float& pan_velocity,float& tilt_velocity,void* user){const auto& p=static_cast<Probe*>(user)->motion.GetTelemetry();pan=p.pan_deg;tilt=p.tilt_deg;pan_velocity=p.pan_vel_dps;tilt_velocity=p.tilt_vel_dps;},&probe);
    engine.SetAudioCallback([](deskbot::SoundCueId,uint8_t,int8_t,bool,void* p){++static_cast<Probe*>(p)->audio;},&probe);
    if(voice_root) {
        engine.SetAudioCallback([](deskbot::SoundCueId cue,uint8_t volume,int8_t pitch,bool idle,void* p){static_cast<deskbot::AudioEngine*>(p)->PlayCue(cue,volume,pitch,idle,20);},&review_synth);
        engine.SetVoiceCallback([](const deskbot::VoiceCommand& c,void* p){
            std::fprintf(stderr,"VOICE,%u,%u,%u,%s,%s\n",c.generation,c.scene_ms,static_cast<unsigned>(c.kind),c.cue?c.cue->asset:"",c.reason);
            return static_cast<deskbot_sim::SdVoiceAudio*>(p)->Command(c);
        },&review_voice);
    }

    deskbot::ActingRig::Inputs rig_inputs{};rig_inputs.game_result=static_cast<uint8_t>(game_result);engine.SetRigInputs(rig_inputs);
    std::vector<uint8_t> rgb((servo_review?726U*680U:466U*466U)*3U,0);
    unsigned tested=0;
    for(size_t index=0;index<(selected?deskbot::kPreviewSceneCount:deskbot::ActingRig::Count());++index) {
        const auto* name=deskbot::RigRecipeAt(index).name;
        if(selected && std::strcmp(selected,name))continue;
        deskbot::ScenarioDef def{};
        if(!deskbot::LoadLibraryScenario(name,def))return 3;
        const bool authored_loop=def.loop;
        def.loop=false;
        const auto dur=def.duration_ms;
        probe.motion.Init(&hal);
        eyes.SetDeviceState(deskbot::DeviceUiState::kIdle);
        auto old_cfg=eyes.GetConfig();
        auto old_theme=eyes.GetEyeTheme();
        if(!engine.PlayCustomScenario(def,30)||!engine.IsActing())return 3;
        const bool motionless=engine.IsActingMotionless();
        const auto* recipe=deskbot::FindRigRecipe(name);
        uint32_t seen_poses=0,hold_poses=0,seen_emotions=0;uint64_t seen_symbols=0;
        unsigned max_hands=0;float min_span=1000,max_span=0;
        probe.commands=0;
        uint64_t previous_hash=0;unsigned changed=0;
        for(uint32_t ms=0;ms<dur;ms+=20) {
            if(!render && ms/20==dur/40) {
                eyes.SetKawaiiFaceEnabled(!old_cfg.enable_kawaii_face);
                old_cfg=eyes.GetConfig();
                old_theme=deskbot::GetBuiltinEyeThemeByIndex((index+1)%8);
                eyes.ApplyEyeTheme(old_theme);
            }
            engine.Tick(20,deskbot::DeviceUiState::kIdle);probe.motion.Tick(20);
            if(voice_pcm) {
                int16_t pcm[480];review_synth.RenderBlock(pcm,480);review_voice.Render(pcm,480);
                if(std::fwrite(pcm,sizeof(int16_t),480,voice_pcm)!=480)return 24;
                const float rms=std::max(review_synth.GetLiveRms(),review_voice.Rms());eyes.SetSceneVoiceActive(review_voice.IsPlaying());eyes.SetAudioRms(rms);engine.SetAudioRms(rms);
            }

            if(servo_review)kinematic_review.PushSample(probe.motion.GetTelemetry(),probe.motion.GetEstimatedCurrentMa());
            eyes.Tick(20);lv_tick_inc(20);lv_timer_handler();
            if(engine.IsActing()) {
                const auto& d=engine.GetActingDiagnostics();
                seen_poses|=d.poses;seen_symbols|=d.symbols;max_hands=std::max<unsigned>(max_hands,d.hands);
                seen_emotions|=1U<<static_cast<unsigned>(eyes.GetEmotion());
                if(ms>dur*.70f)hold_poses|=d.poses;
                if(d.hands==2){const float span=d.max_hand_x-d.min_hand_x;min_span=std::min(min_span,span);max_span=std::max(max_span,span);}
                if(motionless && ms<dur*.76f && d.hands)return 17;
            }
            const auto& tel=probe.motion.GetTelemetry();const auto& pose=eyes.GetCurrentPose();
            if(engine.ActingHasOverflow()||!std::isfinite(pose.left_height_px)||
               !std::isfinite(tel.pan_deg)||!std::isfinite(tel.tilt_deg)||
               !SameConfig(eyes.GetConfig(),old_cfg)||!SameTheme(eyes.GetEyeTheme(),old_theme)||
               std::fabs(tel.pan_deg)>22.1f||std::fabs(tel.tilt_deg)>12.1f)return 4;
            const bool singing = recipe->action == deskbot::RigAction::Music && recipe->variant >= 10;
            if (singing && voice_root) std::fprintf(stderr,"SING_SERVO,%u,%.4f,%.4f,%.4f,%.4f\n",ms+20,tel.pan_deg,tel.tilt_deg,tel.pan_vel_dps,tel.tilt_vel_dps);
            if(ms%(singing?40:100)==0){
                lv_refr_now(display.GetDisplay());
                const auto& pixels=display.Framebuffer();uint64_t hash=1469598103934665603ULL;
                for(size_t n=0;n<pixels.size();++n){
                    const int x=static_cast<int>(n%466)-233,y=static_cast<int>(n/466)-233;
                    const auto value=x*x+y*y<=233*233?pixels[n]:0;
                    rgb[n*3]=static_cast<uint8_t>(((value>>11)&31)*255/31);
                    rgb[n*3+1]=static_cast<uint8_t>(((value>>5)&63)*255/63);
                    rgb[n*3+2]=static_cast<uint8_t>((value&31)*255/31);
                    hash=(hash^value)*1099511628211ULL;
                }
                if(hash!=previous_hash)++changed;previous_hash=hash;
                if(servo_review) {
                    SDL_SetRenderDrawColor(review_renderer,14,18,25,255);SDL_RenderClear(review_renderer);
                    display.RenderToSdl(review_renderer,false);
                    kinematic_review.RenderToSdl(review_renderer,466,0,probe.motion.GetTelemetry(),probe.motion.GetEstimatedCurrentMa());
                    SDL_RenderReadPixels(review_renderer,nullptr,SDL_PIXELFORMAT_RGB24,rgb.data(),726*3);
                }
                if(render&&std::fwrite(rgb.data(),1,rgb.size(),stdout)!=rgb.size())return 5;
            }
        }
        if(engine.IsActive()||engine.IsActing()||
           eyes.GetConfig().enable_kawaii_face!=old_cfg.enable_kawaii_face||
           eyes.GetConfig().enable_inner_depth!=old_cfg.enable_inner_depth||changed<dur/200||
           ((def.context_mode==deskbot::ScenarioContextMode::kListenQuiet || motionless) ? probe.commands!=0 : probe.commands<dur/1500))return 6;
        using HP=deskbot::ActingRig::HandPose;using RA=deskbot::RigAction;using SV=deskbot::RigSvgId;
        auto has_pose=[&](HP p){return (seen_poses&(1U<<static_cast<unsigned>(p)))!=0;};
        auto has_svg=[&](SV v){return (seen_symbols&(uint64_t{1}<<static_cast<unsigned>(v)))!=0;};
        bool choreography=true;
        switch(recipe->action){
          case RA::Nod:choreography=max_hands==1&&has_pose(HP::ThumbUp);break;
          case RA::Shake:choreography=max_hands==0;break;
          case RA::Idea:choreography=max_hands==0&&has_svg(SV::kBulb);break;
          case RA::Win:choreography=max_hands==2&&has_pose(HP::Clap)&&min_span<45&&max_span>100;break;
          case RA::Weather:choreography=recipe->variant?(has_svg(SV::kSunglasses)&&has_pose(HP::Pinch)):(has_svg(SV::kUmbrella)&&max_hands==1);break;
          case RA::Coin:choreography=max_hands==1&&has_svg(SV::kCoin)&&has_pose(HP::PalmUp)&&has_pose(HP::Handle);break;
          case RA::Dice:choreography=max_hands==1&&has_svg(SV::kDice)&&has_pose(HP::PalmUp);break;
          case RA::Rps:
            choreography=game_result?(hold_poses==(1U<<static_cast<unsigned>(game_result==1?HP::Fist:game_result==2?HP::Open:HP::Scissors))):(has_pose(HP::Fist)&&has_pose(HP::Open)&&has_pose(HP::Scissors));break;
          case RA::Pet:
            choreography=max_hands==1&&has_pose(HP::Open);
            if(recipe->variant)choreography=choreography&&motionless&&((seen_emotions&(1U<<static_cast<unsigned>(deskbot::EmotionId::kSurprised)))!=0)&&((seen_emotions&(1U<<static_cast<unsigned>(deskbot::EmotionId::kConfused)))!=0)&&((seen_emotions&(1U<<static_cast<unsigned>(deskbot::EmotionId::kThinking)))!=0)&&((seen_emotions&(1U<<static_cast<unsigned>(deskbot::EmotionId::kHappy)))!=0);break;
          case RA::Heart:choreography=max_hands==1&&has_pose(HP::PalmUp);break;
          case RA::Silly:choreography=max_hands==1&&has_pose(HP::Point);break;
          case RA::Music:
            if(recipe->variant==1)choreography=has_svg(SV::kGuitar)&&has_pose(HP::Handle)&&has_pose(HP::Pluck);
            if(recipe->variant==2)choreography=has_pose(HP::Scratch)&&has_pose(HP::Pinch);
            if(recipe->variant==3)choreography=has_pose(HP::Type)&&!has_pose(HP::Fist);break;
          case RA::Lantern:choreography=has_svg(SV::kLanternStar)&&has_pose(HP::Handle);break;
          case RA::Pumpkin:choreography=has_svg(SV::kPumpkin)&&has_svg(SV::kBat)&&has_svg(SV::kGhost);break;
          case RA::Actor:
            if(recipe->variant==5)choreography=has_pose(HP::Type);
            if(recipe->variant==6)choreography=has_pose(HP::Pinch)&&has_pose(HP::Handle);break;
          default:break;
        }
        if(!choreography){std::fprintf(stderr,"[FAIL] hand feedback %s: hands=%u poses=%x span=%.1f..%.1f\n",name,max_hands,seen_poses,min_span,max_span);return 18;}
        if(!display.GetStats().all_aligned_2px)return 7;
        if(authored_loop&&!render) {
            def.loop=true;
            if(!engine.PlayCustomScenario(def,30))return 13;
            for(uint32_t ms=0;ms<dur*2+80;ms+=20){
                engine.Tick(20,deskbot::DeviceUiState::kIdle);eyes.Tick(20);probe.motion.Tick(20);
                if(!engine.IsActing()||engine.ActingHasOverflow()||!SameConfig(eyes.GetConfig(),old_cfg)||!SameTheme(eyes.GetEyeTheme(),old_theme))return 14;
            }
            engine.StopScenario(false);def.loop=false;
        }
        for(auto state:{deskbot::DeviceUiState::kListening,deskbot::DeviceUiState::kSpeaking,deskbot::DeviceUiState::kThinking}) {
            eyes.SetDeviceState(state);
            if(!engine.PlayCustomScenario(def,30))return 8;
            const unsigned before_motion=probe.commands,before_audio=probe.audio;
            for(int f=0;f<30;++f){engine.Tick(20,state);eyes.Tick(20);probe.motion.Tick(20);}
            if((state==deskbot::DeviceUiState::kListening || state==deskbot::DeviceUiState::kSpeaking) && probe.audio!=before_audio)return 15;
            if(def.context_mode==deskbot::ScenarioContextMode::kListenQuiet && probe.commands!=before_motion)return 16;
            const bool allowed=(def.context_mode==deskbot::ScenarioContextMode::kTalkOverlay && state==deskbot::DeviceUiState::kSpeaking) ||
                               (def.context_mode==deskbot::ScenarioContextMode::kListenQuiet && (state==deskbot::DeviceUiState::kListening || state==deskbot::DeviceUiState::kThinking));
            if(def.context_mode==deskbot::ScenarioContextMode::kFull && engine.IsActing() && state!=deskbot::DeviceUiState::kThinking)return 9;
            if(allowed&&!engine.IsActing())return 9;
            engine.StopScenario(false);
            eyes.SetDeviceState(deskbot::DeviceUiState::kIdle);
        }
        if(!engine.PlayCustomScenario(def,30))return 10;
        engine.Tick(20,deskbot::DeviceUiState::kIdle);engine.OnUserActivity();
        if(engine.IsActive())return 11;
        ++tested;
        std::fprintf(stderr,"[PASS] %s: %ums, %u changing frames, fixed pools, native eyes, finite servo, context/touch PASS\n",name,dur,changed);
    }
    if(!render) {
        const std::array<std::pair<deskbot::ScenarioId,deskbot::RigSvgId>,4> adapters={{{deskbot::ScenarioId::kIdleCatWalk,deskbot::RigSvgId::kCat},{deskbot::ScenarioId::kIdleDogPlay,deskbot::RigSvgId::kDog},{deskbot::ScenarioId::kIdleButterfly,deskbot::RigSvgId::kCount},{deskbot::ScenarioId::kIdleFishSwim,deskbot::RigSvgId::kFish}}};
        for(const auto& adapter:adapters){
            engine.StopScenario(false);eyes.SetDeviceState(deskbot::DeviceUiState::kIdle);
            if(!engine.PlayScenario(adapter.first,0,30))return 19;
            for(unsigned f=0;engine.IsPreparingServo() && f<300;++f){engine.Tick(20,deskbot::DeviceUiState::kIdle);probe.motion.Tick(20);eyes.Tick(20);}
            engine.Tick(40,deskbot::DeviceUiState::kIdle);eyes.Tick(40);
            const auto symbols=engine.GetActingDiagnostics().symbols;
            if(adapter.second!=deskbot::RigSvgId::kCount && !(symbols&(uint64_t{1}<<static_cast<unsigned>(adapter.second))))return 20;
            if(adapter.first!=deskbot::ScenarioId::kIdleCatWalk && (symbols&(uint64_t{1}<<static_cast<unsigned>(deskbot::RigSvgId::kCat))))return 21;
        }
        engine.StopScenario(false);
    }
    if(voice_pcm)std::fclose(voice_pcm);
    if(!tested)return 12;
    std::fprintf(stderr,"[PASS] %u acting performances; native LVGL eyes + hands + props + servo\n",tested);
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::strcmp(argv[1], "--verify-eye-motion") == 0) return ReviewEyeMotion(false);
    if (argc == 2 && std::strcmp(argv[1], "--render-eye-motion") == 0) return ReviewEyeMotion(true);
    if(argc>=5 && std::strcmp(argv[1],"--render-voice")==0) return RunActing(argv[2],true,0,true,argv[3],argv[4]);
    if (argc >= 2 && std::strcmp(argv[1], "--verify-native-eyes") == 0) return VerifyNativeEyes();
    if (argc >= 2 && std::strcmp(argv[1], "--verify-acting") == 0) return RunActing(nullptr, false);
    if (argc >= 3 && std::strcmp(argv[1], "--render-servo") == 0) return RunActing(argv[2],true,argc>=5 && std::strcmp(argv[3],"--game-result")==0?std::atoi(argv[4]):0,true);
    if (argc >= 3 && std::strcmp(argv[1], "--render-acting") == 0) return RunActing(argv[2], true, argc>=5 && std::strcmp(argv[3],"--game-result")==0?std::atoi(argv[4]):0);
    if(argc>=3 && std::strcmp(argv[1],"--verify-library-bundle")==0) {
        lv_init();deskbot_sim::RoundDisplayBridge display;deskbot::DeskbotEyes eyes;deskbot_sim::SdBundleMedia sd;
        if(!display.Init(nullptr,0,0)||!eyes.Init(display.GetScreen())||!sd.Init(argv[2],eyes)||!sd.IsRegistryCompatible())return 1;
        std::puts("[PASS] Compatible library50 registry and 50 exact canonical packets");return 0;
    }
    if(argc>=3 && std::strcmp(argv[1],"--resolve-scenario")==0) {
        const auto* name=deskbot::ResolveLibraryName(argv[2]);
        std::puts(name?name:"not_available");return 0;
    }
    const char* sd_root = std::getenv("DESKBOT_SD_ROOT");
    if (!sd_root) sd_root = DESKBOT_DEFAULT_SD_ROOT;
    const char* play_sd = nullptr;
    uint32_t exit_after_ms=0;
    uint32_t autoplay_seed = std::random_device{}();
    bool autoplay_trace = false;
    bool eye_demo = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--smoke-test") == 0) {
            return RunSmokeTest();
        }
        if (std::strcmp(argv[i], "--verify-dbs") == 0 && (i + 1) < argc) {
            return VerifyDbsFile(argv[i + 1]);
        }
        if (std::strcmp(argv[i], "--verify-sd-media") == 0 && (i + 1) < argc) {
            return deskbot_sim::VerifySdMedia(argv[i + 1]);
        }
        if (std::strcmp(argv[i], "--sd-root") == 0 && (i + 1) < argc) sd_root = argv[++i];
        else if (std::strcmp(argv[i], "--play-sd") == 0 && (i + 1) < argc) play_sd = argv[++i];
        else if (std::strcmp(argv[i], "--eye-demo") == 0) eye_demo = true;
        else if (std::strcmp(argv[i], "--autoplay-trace") == 0) autoplay_trace = true;
        else if (std::strcmp(argv[i], "--autoplay-seed") == 0 && (i + 1) < argc) autoplay_seed = static_cast<uint32_t>(std::strtoul(argv[++i], nullptr, 0));
        else if (std::strcmp(argv[i], "--exit-after-ms") == 0 && (i + 1) < argc) exit_after_ms=static_cast<uint32_t>(std::min<unsigned long>(600000,std::strtoul(argv[++i],nullptr,10)));
    }

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER | SDL_INIT_AUDIO) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    constexpr int32_t kWinW = 1296;
    constexpr int32_t kWinH = 720;
    constexpr int32_t kRoundX = 32;
    constexpr int32_t kRoundY = 127;
    constexpr int32_t kKinX   = 516;
    constexpr int32_t kKinY   = 20;
    constexpr int32_t kPanelX = 786;
    constexpr int32_t kPanelY = 20;

    SDL_Window* window = SDL_CreateWindow(
        "Deskbot-2 Studio — 1.75\" Round AMOLED (LVGL 9.5) + Scenarios + 2-DOF MG90S + MuJoCo UDP",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        kWinW, kWinH,
        SDL_WINDOW_SHOWN | SDL_WINDOW_ALLOW_HIGHDPI);
    if (window == nullptr) {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    bool using_vsync = true;
    SDL_Renderer* renderer = SDL_CreateRenderer(
        window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (renderer == nullptr) {
        using_vsync = false;
        renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
    }
    if (renderer == nullptr) {
        std::fprintf(stderr, "SDL_CreateRenderer failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    SDL_RenderSetLogicalSize(renderer, kWinW, kWinH);
    lv_init();

    deskbot_sim::RoundDisplayBridge round_disp;
    if (!round_disp.Init(renderer, kRoundX, kRoundY)) {
        std::fprintf(stderr, "RoundDisplayBridge::Init failed\n");
        return 1;
    }

    deskbot::DeskbotEyes eyes;
    if (!eyes.Init(round_disp.GetScreen())) {
        std::fprintf(stderr, "DeskbotEyes::Init failed\n");
        return 1;
    }

    SimServoHal servo_hal;
    deskbot::MotionEngine motion;
    motion.Init(&servo_hal);

    deskbot::AudioEngine audio_engine;
    audio_engine.Init();
    deskbot_sim::SdVoiceAudio voice_audio;
    deskbot_sim::SdlAudioBridge sdl_audio;

    deskbot::ScenarioEngine scenarios;
    if (!scenarios.Init(&eyes, ScenarioMotionBridge, &motion)) {
        std::fprintf(stderr, "ScenarioEngine::Init failed\n");
        return 1;
    }
    BindSceneServo(scenarios,motion);
    scenarios.SetAudioCallback(ScenarioAudioBridge, &audio_engine);
    deskbot_sim::SdBundleMedia sd_media;
    const bool sd_ready = sd_media.Init(sd_root, eyes);
    if (sd_ready) sd_media.Bind(scenarios);
    else std::fprintf(stderr, "[SD] %s\n", sd_media.Status());
    if(sd_ready && sd_media.IsRegistryCompatible() && voice_audio.Init(sd_root)) scenarios.SetVoiceCallback(deskbot_sim::SdVoiceAudio::Bridge,&voice_audio);
    if(!sdl_audio.Init(&audio_engine,&voice_audio))std::fprintf(stderr,"Warning: running without host audio output\n");
    deskbot::IdleDirector idle_director;
    idle_director.Attach(scenarios);

    idle_director.SetSeed(autoplay_seed);
    const std::time_t autoplay_time = std::time(nullptr) + 7 * 3600;
    const std::tm* autoplay_local = std::gmtime(&autoplay_time);
    idle_director.Scheduler().UpdateEnvironment(autoplay_local ? static_cast<int8_t>(autoplay_local->tm_hour) : -1, false);
    deskbot_sim::KinematicView kin_view;
    deskbot::MusicAnalyzer music_analyzer;
    music_analyzer.Init(24000U);
    deskbot::DanceEngine dance_engine;
    dance_engine.Init();
    deskbot_sim::SdlMusicInput music_input;

    deskbot_sim::StudioPanel studio_panel;
    if (!studio_panel.Init(renderer, kPanelX, kPanelY, &eyes, &motion, &scenarios, &idle_director, &audio_engine,
                           sd_ready ? &sd_media : nullptr)) {
        std::fprintf(stderr, "StudioPanel::Init failed\n");
        return 1;
    }
    studio_panel.SetMusicSubsystems(&music_analyzer, &dance_engine, &music_input);
    if (play_sd) {
        if (!sd_ready || !sd_media.PlayScenario(play_sd, scenarios)) {
            std::fprintf(stderr, "[SD] Failed to play '%s': %s\n", play_sd, sd_media.Status());
            return 1;
        }
        idle_director.SetEnabled(false);
        studio_panel.SetActiveTab(3);
    }

    audio_engine.PlayCue(deskbot::SoundCueId::kBootGreeting, 90U, 0, false, 20U);

    deskbot_sim::UdpPoseBroadcaster udp;
    udp.Init("127.0.0.1", 19876);

    deskbot_sim::ScenarioUdpReceiver scenario_rx;
    if (!scenario_rx.Init(19877)) {
        std::fprintf(stderr, "Warning: ScenarioUdpReceiver failed to bind port 19877\n");
    }

    bool running = true;
    bool mouse_down_in_circle = false;
    bool mouse_down_in_panel = false;
    bool top_swipe_armed = false;
    int32_t top_swipe_start_y = 0;

    uint8_t sim_brightness_pct = 75;
    uint8_t sim_volume_pct = 70;
    bool sim_subtitle_enabled = true;
    MockWifiConfigBackend sim_wifi_backend;
    deskbot::DeskbotQuickDrawer sim_quick_drawer;
    deskbot::DeskbotWifiUi sim_wifi_ui;
    deskbot::DeskbotImuMonitorUi sim_imu_monitor;
    bool sim_imu_calibrating = false;
    uint32_t sim_imu_cal_end_ms = 0;
    deskbot::DeskbotTouchGesture sim_gesture;
    const deskbot::DeskbotUiFonts sim_ui_fonts{&lv_font_montserrat_14, &lv_font_montserrat_16, &lv_font_montserrat_16};

    auto handle_sim_gesture = [&](const deskbot::TouchGestureEvent& gev) {
        if (gev.type == deskbot::TouchGestureType::kNone) {
            return;
        }
        const auto dev_st = eyes.GetDeviceState();
        switch (gev.type) {
            case deskbot::TouchGestureType::kSingleTap:
                if (dev_st == deskbot::DeviceUiState::kIdle) {
                    if (gev.tap_combo >= 4U) {
                        eyes.SetEmotion(deskbot::EmotionId::kAngry);
                        motion.PlayGesture(deskbot::GestureId::kShakeNo);
                        audio_engine.PlayCue(deskbot::SoundCueId::kEmoAngry, 88U, 0, false, 22U);
                    } else if (gev.zone == deskbot::TouchZone::kEyeLeft || gev.zone == deskbot::TouchZone::kEyeRight) {
                        eyes.TriggerBlink(gev.zone == deskbot::TouchZone::kEyeLeft
                                              ? deskbot::BlinkKind::kWinkLeft
                                              : deskbot::BlinkKind::kWinkRight);
                        eyes.SetEmotion(deskbot::EmotionId::kSurprised);
                        motion.SetTargetPose(gev.zone == deskbot::TouchZone::kEyeLeft ? 10.0f : -10.0f, 6.0f, 220.0f);
                        audio_engine.PlayCue(deskbot::SoundCueId::kPokeReact, 88U, 0, false, 22U);
                    } else {
                        eyes.SetEmotion(deskbot::EmotionId::kHappy);
                        motion.PlayGesture(deskbot::GestureId::kNodYes);
                        audio_engine.PlayCue(deskbot::SoundCueId::kPetStart, 86U, 0, false, 22U);
                    }
                    studio_panel.RefreshActiveHighlights();
                }
                break;

            case deskbot::TouchGestureType::kDoubleTap:
                if (dev_st == deskbot::DeviceUiState::kIdle && scenarios.IsActive()) {
                    scenarios.StopScenario(true);
                    sd_media.HideAll();
                    eyes.SetEmotion(deskbot::EmotionId::kNeutral);
                    motion.PlayGesture(deskbot::GestureId::kHome);
                    audio_engine.PlayCue(deskbot::SoundCueId::kAckYes, 78U, 0, false, 22U);
                } else if (dev_st == deskbot::DeviceUiState::kIdle) {
                    eyes.SetDeviceState(deskbot::DeviceUiState::kListening);
                    motion.SetDeviceState(deskbot::DeviceUiState::kListening);
                    motion.PlayGesture(deskbot::GestureId::kWakeUp);
                    audio_engine.PlayCue(deskbot::SoundCueId::kWakeAck, 90U, 0, false, 22U);
                } else {
                    eyes.SetDeviceState(deskbot::DeviceUiState::kIdle);
                    motion.SetDeviceState(deskbot::DeviceUiState::kIdle);
                }
                studio_panel.RefreshActiveHighlights();
                break;

            case deskbot::TouchGestureType::kSwipeLeft:
                if (dev_st == deskbot::DeviceUiState::kIdle) {
                    eyes.SetGazeTarget(-0.9f, 0.0f, true);
                    eyes.TriggerBlink();
                    idle_director.TriggerNext(scenarios);
                    motion.SetTargetPose(-18.0f, 0.0f, 220.0f);
                    audio_engine.PlayCue(deskbot::SoundCueId::kEyeLook, 80U, 0, false, 20U);
                    studio_panel.RefreshActiveHighlights();
                }
                break;

            case deskbot::TouchGestureType::kSwipeRight:
                if (dev_st == deskbot::DeviceUiState::kIdle) {
                    eyes.SetGazeTarget(0.9f, 0.0f, true);
                    eyes.TriggerBlink();
                    if (scenarios.IsActive()) {
                        scenarios.StopScenario(true);
                        eyes.SetEmotion(deskbot::EmotionId::kNeutral);
                    } else {
                        const auto cur = eyes.GetEyeTheme();
                        const size_t total = deskbot::GetBuiltinEyeThemeCount();
                        size_t idx = 0U;
                        for (size_t i = 0U; i < total; ++i) {
                            if (std::strcmp(deskbot::GetBuiltinEyeThemeByIndex(i).name, cur.name) == 0) {
                                idx = i;
                                break;
                            }
                        }
                        eyes.ApplyEyeTheme(deskbot::GetBuiltinEyeThemeByIndex((idx + 1U) % total));
                    }
                    motion.SetTargetPose(18.0f, 0.0f, 220.0f);
                    audio_engine.PlayCue(deskbot::SoundCueId::kEyeLook, 80U, 0, false, 20U);
                    studio_panel.RefreshActiveHighlights();
                }
                break;

            case deskbot::TouchGestureType::kPettingStart:
            case deskbot::TouchGestureType::kPettingMove:
                if (dev_st == deskbot::DeviceUiState::kIdle) {
                    eyes.SetEmotion(deskbot::EmotionId::kLoving);
                    audio_engine.PlayCue(deskbot::SoundCueId::kPetPurr, 86U, 0, false, 20U);
                }
                break;

            default:
                break;
        }
    };

    auto open_sim_quick_drawer = [&]() {
        if (sim_quick_drawer.IsOpen() || sim_wifi_ui.IsOpen() || sim_imu_monitor.IsOpen()) {
            return;
        }
        deskbot::QuickDrawerState st{};
        st.brightness_pct = sim_brightness_pct;
        st.volume_pct = sim_volume_pct;
        st.subtitle_enabled = sim_subtitle_enabled;
        st.wifi_connected = sim_wifi_backend.connected_state;
        st.wifi_rssi = -52;
        std::snprintf(st.wifi_ssid, sizeof(st.wifi_ssid), "%s", sim_wifi_backend.active_ssid);
        st.battery_pct = 88;
        st.battery_charging = false;

        deskbot::IQuickDrawerCallbacks qcbs{};
        qcbs.on_brightness_preview = [&](uint8_t pct) { sim_brightness_pct = pct; };
        qcbs.on_brightness_commit = [&](uint8_t pct) { sim_brightness_pct = pct; };
        qcbs.on_volume_commit = [&](uint8_t pct) { sim_volume_pct = pct; };
        qcbs.on_subtitle_toggle = [&](bool en) { sim_subtitle_enabled = en; };
        qcbs.on_open_wifi_config = [&]() {
            sim_wifi_backend.RequestScan();
            sim_wifi_ui.Open(round_disp.GetScreen(), &sim_wifi_backend, sim_ui_fonts, nullptr);
        };
        qcbs.on_auto_calibrate = [&]() {
            deskbot::IImuMonitorCallbacks cb{};
            cb.automatic = true;
            cb.poll_snapshot = [start = SDL_GetTicks()](deskbot::ImuLiveSnapshot& out) {
                const auto ms = SDL_GetTicks() - start;
                out.automatic = out.ready = true;
                out.calibrating = ms < 4000;
                out.hint = "Mô phỏng";
                out.instruction = ms < 3000 ? "Đặt Nemo trên mặt phẳng.\nThả tay và để đầu xoay tự do." :
                    ms < 4000 ? "Đang đo IMU" : "Đã mô phỏng đo IMU.\nChưa có servo thật để thử.";
                if (ms < 3000) std::snprintf(out.measurement, sizeof(out.measurement),
                                             "Bắt đầu sau %u giây", unsigned(3 - ms/1000));
                return true;
            };
            sim_imu_monitor.Open(round_disp.GetScreen(), sim_ui_fonts, cb);
        };
        qcbs.on_open_imu_monitor = [&]() {
            deskbot::IImuMonitorCallbacks icbs{};
            icbs.poll_snapshot = [&](deskbot::ImuLiveSnapshot& out) -> bool {
                const float t = static_cast<float>(SDL_GetTicks()) * 0.002f;
                const auto& mot = motion.GetTelemetry();
                out.ready = true;
                out.i2c_addr = 0x6B;
                out.error_count = 0U;
                out.ax_g = 0.25f * std::sin(t);
                out.ay_g = 0.94f + 0.05f * std::cos(t * 0.7f);
                out.az_g = 0.15f * std::cos(t);
                out.gx_dps = 2.5f * std::cos(t);
                out.gy_dps = mot.pan_vel_dps;
                out.gz_dps = 1.2f * std::sin(t);
                out.pitch_deg = mot.tilt_deg + 8.0f * std::cos(t);
                out.roll_deg = 12.0f * std::sin(t);
                out.temp_c = 32.5f;
                if (sim_imu_calibrating && SDL_GetTicks() >= sim_imu_cal_end_ms) {
                    sim_imu_calibrating = false;
                }
                out.calibrating = sim_imu_calibrating;
                std::snprintf(out.last_event, sizeof(out.last_event), "%s", "none");
                return true;
            };
            icbs.on_calibrate = [&]() {
                sim_imu_calibrating = true;
                sim_imu_cal_end_ms = SDL_GetTicks() + 1000U;
            };
            sim_imu_monitor.Open(round_disp.GetScreen(), sim_ui_fonts, icbs);
        };
        sim_quick_drawer.Open(round_disp.GetScreen(), st, sim_ui_fonts, qcbs);
    };

    const uint64_t perf_freq = SDL_GetPerformanceFrequency();
    if (eye_demo) studio_panel.ToggleEyeDemo();
    uint64_t autoplay_clock = SDL_GetTicks(), autoplay_events = 0;
    uint64_t last_perf = SDL_GetPerformanceCounter();
    double dt_accum_ms = 0.0;
    uint32_t fps_timer_ms = SDL_GetTicks();
    uint32_t udp_timer_ms = fps_timer_ms;
    uint32_t frame_count = 0;
    uint32_t current_fps = 60;

    auto to_logical = [&](int win_x, int win_y, int32_t& lx, int32_t& ly) {
        float fx = 0.0f, fy = 0.0f;
        SDL_RenderWindowToLogical(renderer, win_x, win_y, &fx, &fy);
        lx = static_cast<int32_t>(std::lround(fx));
        ly = static_cast<int32_t>(std::lround(fy));
    };

    auto trigger_emotion = [&](deskbot::EmotionId emo) {
        scenarios.OnUserActivity();
        idle_director.NotifyUserActivity();
        eyes.SetEmotion(emo);
        motion.PlayEmotion(emo);
        audio_engine.PlayEmotion(emo);
        studio_panel.RefreshActiveHighlights();
    };

    const uint32_t playback_started_ms=SDL_GetTicks();
    while (running) {
        if(exit_after_ms && SDL_GetTicks()-playback_started_ms>=exit_after_ms)break;
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            switch (ev.type) {
                case SDL_QUIT:
                    running = false;
                    break;

                case SDL_MOUSEWHEEL: {
                    int px=0,py=0;SDL_GetMouseState(&px,&py);
                    int32_t x=0,y=0;to_logical(px,py,x,y);
                    if(x>=kPanelX && y>=100 && y<=350)studio_panel.ScrollLibrary(ev.wheel.y*35);
                    break;
                }
                case SDL_KEYDOWN:
                    switch (ev.key.keysym.sym) {
                        case SDLK_ESCAPE:
                        case SDLK_q:
                            running = false;
                            break;
                        case SDLK_SPACE:
                            scenarios.OnUserActivity();
                            idle_director.NotifyUserActivity();
                            eyes.TriggerBlink();
                            break;
                        case SDLK_s:
                            idle_director.TriggerNext(scenarios);
                            studio_panel.RefreshActiveHighlights();
                            break;
                        case SDLK_x:
                            scenarios.StopScenario(true);
                            sd_media.HideAll();
                            idle_director.NotifyUserActivity();
                            studio_panel.RefreshActiveHighlights();
                            break;
                        case SDLK_F4:
                            studio_panel.SetActiveTab(3);
                            break;
                        case SDLK_i:
                            idle_director.SetEnabled(!idle_director.IsEnabled());
                            break;
                        case SDLK_k:
                            studio_panel.SetKawaiiFaceEnabled(!eyes.IsKawaiiFaceEnabled());
                            break;
                        case SDLK_d:
                            studio_panel.SetDebugOverlayEnabled(!studio_panel.IsDebugOverlayEnabled());
                            break;
                        case SDLK_m:
                            studio_panel.SetSfxEnabled(!audio_engine.IsEnabled());
                            break;
                        case SDLK_w:
                            scenarios.OnUserActivity();
                            idle_director.NotifyUserActivity();
                            eyes.SetDeviceState(deskbot::DeviceUiState::kIdle);
                            eyes.TriggerWakeExpression();
                            motion.SetTargetPose(0.0f, 10.0f, 220.0f);
                            audio_engine.PlayCue(deskbot::SoundCueId::kWakeAck, 96U, 0, false, 24U);
                            studio_panel.RefreshActiveHighlights();
                            break;
                        case SDLK_b:
                            audio_engine.PlayCue(deskbot::SoundCueId::kBootGreeting, 95U, 0, false, 22U);
                            break;
                        case SDLK_p:
                            audio_engine.PlayCue(deskbot::SoundCueId::kPetPurr, 95U, 0, false, 22U);
                            break;
                        case SDLK_u:
                            if (sim_quick_drawer.IsOpen()) sim_quick_drawer.Close();
                            else open_sim_quick_drawer();
                            break;
                        case SDLK_1: trigger_emotion(deskbot::EmotionId::kNeutral); break;
                        case SDLK_2: trigger_emotion(deskbot::EmotionId::kHappy); break;
                        case SDLK_3: trigger_emotion(deskbot::EmotionId::kLaughing); break;
                        case SDLK_4: trigger_emotion(deskbot::EmotionId::kLoving); break;
                        case SDLK_5: trigger_emotion(deskbot::EmotionId::kSad); break;
                        case SDLK_6: trigger_emotion(deskbot::EmotionId::kAngry); break;
                        case SDLK_7: trigger_emotion(deskbot::EmotionId::kSurprised); break;
                        case SDLK_8: trigger_emotion(deskbot::EmotionId::kThinking); break;
                        case SDLK_e:
                            if (!ev.key.repeat) studio_panel.ToggleEyeDemo();
                            break;
                        case SDLK_9: trigger_emotion(deskbot::EmotionId::kSleepy); break;
                        case SDLK_0: trigger_emotion(deskbot::EmotionId::kCrying); break;
                        default: break;
                    }
                    break;

                case SDL_MOUSEBUTTONDOWN:
                    if (ev.button.button == SDL_BUTTON_LEFT) {
                        int32_t lx = 0, ly = 0, rx = 0, ry = 0;
                        to_logical(ev.button.x, ev.button.y, lx, ly);
                        if (round_disp.HitTestCircle(lx, ly, rx, ry)) {
                            mouse_down_in_circle = true;
                            const bool overlay_open =
                                sim_quick_drawer.IsOpen() || sim_wifi_ui.IsOpen() || sim_imu_monitor.IsOpen();
                            if (!overlay_open && ry <= 56) {
                                top_swipe_armed = true;
                                top_swipe_start_y = ry;
                            } else {
                                top_swipe_armed = false;
                            }
                            round_disp.SetTouchState(rx, ry, true);
                            if (!overlay_open) {
                                scenarios.OnUserActivity();
                                idle_director.NotifyUserActivity();
                                eyes.OnTouch(rx, ry, true);
                                handle_sim_gesture(sim_gesture.OnTouch(rx, ry, true, SDL_GetTicks()));
                            } else {
                                sim_gesture.Reset();
                            }
                        } else if (studio_panel.HitTest(lx, ly, rx, ry)) {
                            mouse_down_in_panel = true;
                            studio_panel.SetPointerState(rx, ry, true);
                        }
                    }
                    break;

                case SDL_MOUSEMOTION: {
                    int32_t lx = 0, ly = 0, rx = 0, ry = 0;
                    to_logical(ev.motion.x, ev.motion.y, lx, ly);
                    if (mouse_down_in_circle) {
                        const int32_t cx = lx - kRoundX;
                        const int32_t cy = ly - kRoundY;
                        if (top_swipe_armed && (cy - top_swipe_start_y) >= 90) {
                            top_swipe_armed = false;
                            sim_gesture.Reset();
                            round_disp.SetTouchState(cx, cy, false);
                            open_sim_quick_drawer();
                        } else {
                            round_disp.SetTouchState(cx, cy, true);
                            if (!sim_quick_drawer.IsOpen() && !sim_wifi_ui.IsOpen() && !sim_imu_monitor.IsOpen()) {
                                eyes.OnTouch(cx, cy, true);
                                handle_sim_gesture(sim_gesture.OnTouch(cx, cy, true, SDL_GetTicks()));
                            }
                        }
                    } else if (mouse_down_in_panel || studio_panel.HitTest(lx, ly, rx, ry)) {
                        studio_panel.SetPointerState(lx - kPanelX, ly - kPanelY, mouse_down_in_panel);
                    }
                    break;
                }

                case SDL_MOUSEBUTTONUP:
                    if (ev.button.button == SDL_BUTTON_LEFT) {
                        int32_t lx = 0, ly = 0;
                        to_logical(ev.button.x, ev.button.y, lx, ly);
                        if (mouse_down_in_circle) {
                            mouse_down_in_circle = false;
                            const int32_t cx = lx - kRoundX;
                            const int32_t cy = ly - kRoundY;
                            if (top_swipe_armed && (cy - top_swipe_start_y) >= 75) {
                                top_swipe_armed = false;
                                sim_gesture.Reset();
                                round_disp.SetTouchState(cx, cy, false);
                                open_sim_quick_drawer();
                            } else {
                                top_swipe_armed = false;
                                round_disp.SetTouchState(cx, cy, false);
                                if (!sim_quick_drawer.IsOpen() && !sim_wifi_ui.IsOpen() && !sim_imu_monitor.IsOpen()) {
                                    eyes.OnTouch(cx, cy, false);
                                    handle_sim_gesture(sim_gesture.OnTouch(cx, cy, false, SDL_GetTicks()));
                                }
                            }
                        }
                        if (mouse_down_in_panel) {
                            mouse_down_in_panel = false;
                            studio_panel.SetPointerState(lx - kPanelX, ly - kPanelY, false);
                        }
                    }
                    break;

                default:
                    break;
            }
        }

        const uint64_t now_perf = SDL_GetPerformanceCounter();
        const double elapsed_ms = static_cast<double>(now_perf - last_perf) * 1000.0 / static_cast<double>(perf_freq);
        last_perf = now_perf;
        dt_accum_ms += std::min(elapsed_ms, 50.0);
        const uint32_t dt_ms = static_cast<uint32_t>(dt_accum_ms);
        if (dt_ms == 0) {
            SDL_Delay(1);
            continue;
        }
        dt_accum_ms -= static_cast<double>(dt_ms);
        const uint32_t now_ms = SDL_GetTicks();

        scenario_rx.Poll(eyes, scenarios, idle_director, studio_panel);
        const auto dev_state = eyes.GetDeviceState();
        audio_engine.SetDeviceState(dev_state);

        // Music Detection & Beat-Locked 2-DOF Dance pipeline (runs identically to ESP32-S3)
        const auto& mot_pre = motion.GetTelemetry();
        const float servo_act = std::min(1.0f, (std::fabs(mot_pre.pan_vel_dps) + std::fabs(mot_pre.tilt_vel_dps)) / 200.0f);
        music_analyzer.SetSuspended(dev_state != deskbot::DeviceUiState::kIdle);
        music_analyzer.SetExternalSelfAudio(audio_engine.IsPlaying() || voice_audio.IsPlaying());
        music_analyzer.SetServoActivity(servo_act);
        music_input.PumpToAnalyzer(music_analyzer, dt_ms);

        const auto& music_frame = music_analyzer.GetFrame();
        audio_engine.SetExternalMusicActive(music_frame.external_music_active);
        const auto& mcfg = studio_panel.GetMusicConfig();
        if (dev_state == deskbot::DeviceUiState::kIdle &&
            mcfg.enabled != 0U && studio_panel.IsAutoDanceEnabled()) {
            const auto dpose = dance_engine.Step(music_frame, motion.GetEstimatedCurrentMa(), dt_ms);
            motion.SetMusicDanceOverride(dpose.blend_alpha > 0.001f,
                                         dpose.pan_deg, dpose.tilt_deg,
                                         dpose.gaze_x, dpose.gaze_y, dpose.blend_alpha);
        } else {
            dance_engine.Reset(false);
            motion.ClearMusicDanceOverride();
        }

        motion.Tick(dt_ms);
        scenarios.SetMusicFrame(music_frame, mcfg.show_bpm_badge != 0U);
        studio_panel.TickEyeDemo();
        const uint64_t autoplay_now = SDL_GetTicks();
        idle_director.Tick(static_cast<uint32_t>(autoplay_now - autoplay_clock), dev_state, scenarios);
        autoplay_clock = autoplay_now;
        voice_audio.SetIdleEnabled(audio_engine.IsIdleSfxEnabled());
        voice_audio.SetAllowed(dev_state==deskbot::DeviceUiState::kIdle && !music_frame.external_music_active && audio_engine.IsEnabled());
        scenarios.SetMusicFrame(music_frame, mcfg.show_bpm_badge != 0U);
        scenarios.Tick(sd_media.ScenarioDelta(dt_ms, scenarios.GetActiveScenarioName()), dev_state);
        if (autoplay_trace) {
            const auto& scheduler = idle_director.Scheduler();
            const auto added = std::min<uint64_t>(scheduler.TotalEvents() - autoplay_events, scheduler.EventCount());
            for (size_t j = scheduler.EventCount() - added; j < scheduler.EventCount(); ++j) {
                const auto& e = scheduler.EventAt(j);
                std::printf("[Autoplay] %llu %s %s %s %s\n", static_cast<unsigned long long>(e.at_ms),
                            deskbot::AutoplayScheduler::EventName(e.kind), deskbot::AutoplayScheduler::TriggerName(e.trigger),
                            deskbot::AutoplayScheduler::GroupName(e.group), e.scene < deskbot::kLibrarySceneCount ? deskbot::RigRecipeAt(e.scene).name : "none");
                std::fflush(stdout);
            }
            autoplay_events = scheduler.TotalEvents();
        }

        const float eff_rms = std::max(studio_panel.GetManualAudioRms(), std::max(audio_engine.GetLiveRms(),voice_audio.Rms()));
        eyes.SetSceneVoiceActive(voice_audio.IsPlaying());
        eyes.SetAudioRms(eff_rms);
        eyes.SetMusicReactive(music_frame.external_music_active,
                              music_frame.bass_pulse,
                              music_frame.beat_phase,
                              music_frame.bands[2],
                              music_frame.energy);
        scenarios.SetAudioRms(eff_rms);

        if (!mouse_down_in_circle && !scenarios.IsControllingGaze()) {
            if (motion.HasGazeLead()) {
                eyes.SetGazeTarget(motion.GetCoupledGazeX(), motion.GetCoupledGazeY(), true);
            } else {
                eyes.ClearGazeOverride();
            }
        }

        lv_tick_inc(dt_ms);
        if (!sim_quick_drawer.IsOpen() && !sim_wifi_ui.IsOpen()) {
            handle_sim_gesture(sim_gesture.Tick(now_ms));
        }
        eyes.Tick(dt_ms);
        lv_timer_handler();

        const auto& mot_tel = motion.GetTelemetry();
        const float cur_ma = motion.GetEstimatedCurrentMa();
        kin_view.PushSample(mot_tel, cur_ma);

        // Stream 50 Hz live pose packet to MuJoCo 3D viewer on localhost:19876
        if (now_ms - udp_timer_ms >= 20) {
            udp_timer_ms = now_ms;
            udp.SendPose(mot_tel.pan_deg, mot_tel.tilt_deg,
                         mot_tel.pan_pulse_us, mot_tel.tilt_pulse_us,
                         mot_tel.pan_attached, mot_tel.tilt_attached,
                         cur_ma,
                         deskbot::EmotionToName(eyes.GetEmotion()),
                         deskbot::DeviceUiStateToName(eyes.GetDeviceState()));
        }

        frame_count++;
        if (now_ms - fps_timer_ms >= 500) {
            current_fps = (frame_count * 1000U) / (now_ms - fps_timer_ms);
            frame_count = 0;
            fps_timer_ms = now_ms;
            if (now_ms % 1000 < 500) {
                round_disp.UpdatePerSecondStats();
            }
            studio_panel.RefreshActiveHighlights();
            studio_panel.UpdateTelemetry(current_fps,
                                         round_disp.GetStats(),
                                         mot_tel, cur_ma,
                                         studio_panel.IsDebugOverlayEnabled());
        }

        SDL_SetRenderDrawColor(renderer, 16, 19, 26, 255);
        SDL_RenderClear(renderer);
        round_disp.RenderToSdl(renderer, studio_panel.IsDebugOverlayEnabled());
        kin_view.RenderToSdl(renderer, kKinX, kKinY, mot_tel, cur_ma);
        studio_panel.RenderToSdl(renderer);
        SDL_RenderPresent(renderer);

        if (!using_vsync) {
            SDL_Delay(8);
        }
    }

    music_input.Shutdown();
    sdl_audio.Shutdown();
    std::fprintf(stderr,"[VOICE] host driver=%s played_samples=%llu\n",SDL_GetCurrentAudioDriver()?SDL_GetCurrentAudioDriver():"none",static_cast<unsigned long long>(voice_audio.PlayedSamples()));
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
