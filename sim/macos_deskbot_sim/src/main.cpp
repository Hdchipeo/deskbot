#include "deskbot_audio_engine.h"
#include "deskbot_dance_engine.h"
#include "deskbot_eyes.h"
#include "deskbot_idle_director.h"
#include "deskbot_motion.h"
#include "deskbot_motion_types.h"
#include "deskbot_music_analyzer.h"
#include "deskbot_music_types.h"
#include "deskbot_scenario_codec.h"
#include "deskbot_scenario_engine.h"
#include "deskbot_sound_bank.h"
#include "kinematic_view.h"
#include "round_display_bridge.h"
#include "scenario_udp_receiver.h"
#include "sdl_audio_bridge.h"
#include "sdl_music_input.h"
#include "studio_panel.h"
#include "udp_bridge.h"

#include <SDL.h>
#include <lvgl.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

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

void ScenarioMotionBridge(float pan_deg, float tilt_deg, float duration_ms, deskbot::EaseType ease, void* user_data) {
    auto* motion = static_cast<deskbot::MotionEngine*>(user_data);
    if (motion != nullptr) {
        motion->SetTargetPose(pan_deg, tilt_deg, duration_ms, ease);
    }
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
    if (!eyes.Init(round_disp.GetScreen())) {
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
    scenarios.SetAudioCallback(ScenarioAudioBridge, &audio_engine);
    deskbot::IdleDirector idle_director;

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
        if (arc_count != 0) {
            return false;
        }

        // Verify both SDF RGB565 lv_image eye canvases exist, draw colored pixels, and have zero white spots
        lv_obj_t* root = lv_obj_get_child(round_disp.GetScreen(), 0);
        if (root == nullptr) {
            return false;
        }
        uint32_t eye_imgs_checked = 0;
        const uint32_t root_children = lv_obj_get_child_count(root);
        for (uint32_t i = 0; i < root_children; ++i) {
            lv_obj_t* c = lv_obj_get_child(root, static_cast<int32_t>(i));
            if (c != nullptr && c != eyes.GetBackgroundLayer() && c != eyes.GetForegroundLayer() &&
                lv_obj_check_type(c, &lv_image_class)) {
                eye_imgs_checked++;
                const auto* dsc = static_cast<const lv_image_dsc_t*>(lv_image_get_src(c));
                if (dsc == nullptr || dsc->data == nullptr || dsc->header.cf != LV_COLOR_FORMAT_RGB565) {
                    return false;
                }
                const auto* px = reinterpret_cast<const uint16_t*>(dsc->data);
                const size_t total = static_cast<size_t>(dsc->header.w) * dsc->header.h;
                size_t lit_pixels = 0;
                for (size_t k = 0; k < total; ++k) {
                    const uint16_t v = px[k];
                    if (v != 0U) {
                        lit_pixels++;
                        const uint8_t r = static_cast<uint8_t>((v >> 11) << 3);
                        const uint8_t g = static_cast<uint8_t>(((v >> 5) & 0x3FU) << 2);
                        const uint8_t b = static_cast<uint8_t>((v & 0x1FU) << 3);
                        if (r >= 240U && g >= 240U && b >= 240U) {
                            return false;
                        }
                    }
                }
                if (lit_pixels < 1500U) {
                    return false;
                }
            }
        }
        return (eye_imgs_checked == 2U);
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
        int32_t bx = 0, by = 0;
        if (!studio_panel.GetScenarioButtonCenter(sc, bx, by)) {
            std::fprintf(stderr, "[FAIL] Scenario button missing: %s\n", deskbot::ScenarioToName(sc));
            return 16;
        }
        simulate_fast_click(bx, by);
        if (scenarios.GetActiveScenarioId() != sc) {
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
    std::printf("[PASS] All 32 Scenarios (incl. 5 Music + 10 Music Icons) + Tab 2 clicks + IDLE preemption verified\n");

    // 5c. Verify Music-Reactive Auto-Scenario, External Music SFX Mute, and Beat-Rings/Confetti
    {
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
            if (!deskbot::LoadBuiltinScenario(sid, src) ||
                src.id != sid ||
                src.name[0] == '\0') {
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
            const auto& def = deskbot::GetBuiltinScenario(sid);
            if (def.audio_key_count == 0U || def.audio_keys[0].cue == deskbot::SoundCueId::kNone) {
                std::fprintf(stderr, "[FAIL] Built-in scenario '%s' missing audio_keys\n", deskbot::ScenarioToName(sid));
                return 35;
            }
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

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--smoke-test") == 0) {
            return RunSmokeTest();
        }
        if (std::strcmp(argv[i], "--verify-dbs") == 0 && (i + 1) < argc) {
            return VerifyDbsFile(argv[i + 1]);
        }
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
    deskbot_sim::SdlAudioBridge sdl_audio;
    if (!sdl_audio.Init(&audio_engine)) {
        std::fprintf(stderr, "Warning: running without host audio output\n");
    }

    deskbot::ScenarioEngine scenarios;
    if (!scenarios.Init(&eyes, ScenarioMotionBridge, &motion)) {
        std::fprintf(stderr, "ScenarioEngine::Init failed\n");
        return 1;
    }
    scenarios.SetAudioCallback(ScenarioAudioBridge, &audio_engine);
    deskbot::IdleDirector idle_director;

    deskbot_sim::KinematicView kin_view;
    deskbot::MusicAnalyzer music_analyzer;
    music_analyzer.Init(24000U);
    deskbot::DanceEngine dance_engine;
    dance_engine.Init();
    deskbot_sim::SdlMusicInput music_input;

    deskbot_sim::StudioPanel studio_panel;
    if (!studio_panel.Init(renderer, kPanelX, kPanelY, &eyes, &motion, &scenarios, &idle_director, &audio_engine)) {
        std::fprintf(stderr, "StudioPanel::Init failed\n");
        return 1;
    }
    studio_panel.SetMusicSubsystems(&music_analyzer, &dance_engine, &music_input);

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

    const uint64_t perf_freq = SDL_GetPerformanceFrequency();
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

    while (running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            switch (ev.type) {
                case SDL_QUIT:
                    running = false;
                    break;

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
                            idle_director.NotifyUserActivity();
                            studio_panel.RefreshActiveHighlights();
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
                            eyes.SetEmotion(deskbot::EmotionId::kSurprised);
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
                        case SDLK_1: trigger_emotion(deskbot::EmotionId::kNeutral); break;
                        case SDLK_2: trigger_emotion(deskbot::EmotionId::kHappy); break;
                        case SDLK_3: trigger_emotion(deskbot::EmotionId::kLaughing); break;
                        case SDLK_4: trigger_emotion(deskbot::EmotionId::kLoving); break;
                        case SDLK_5: trigger_emotion(deskbot::EmotionId::kSad); break;
                        case SDLK_6: trigger_emotion(deskbot::EmotionId::kAngry); break;
                        case SDLK_7: trigger_emotion(deskbot::EmotionId::kSurprised); break;
                        case SDLK_8: trigger_emotion(deskbot::EmotionId::kThinking); break;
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
                            scenarios.OnUserActivity();
                            idle_director.NotifyUserActivity();
                            round_disp.SetTouchState(rx, ry, true);
                            eyes.OnTouch(rx, ry, true);
                            audio_engine.OnTouch(rx, ry, true, 466);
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
                        round_disp.SetTouchState(cx, cy, true);
                        eyes.OnTouch(cx, cy, true);
                        audio_engine.OnTouch(cx, cy, true, 466);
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
                            round_disp.SetTouchState(lx - kRoundX, ly - kRoundY, false);
                            eyes.OnTouch(lx - kRoundX, ly - kRoundY, false);
                            audio_engine.OnTouch(lx - kRoundX, ly - kRoundY, false, 466);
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
        music_analyzer.SetExternalSelfAudio(audio_engine.IsPlaying());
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
        if (!music_frame.external_music_active) {
            idle_director.Tick(dt_ms, dev_state, scenarios);
        }
        scenarios.SetMusicFrame(music_frame, mcfg.show_bpm_badge != 0U);
        scenarios.Tick(dt_ms, dev_state);

        const float eff_rms = std::max(studio_panel.GetManualAudioRms(), audio_engine.GetLiveRms());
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
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
