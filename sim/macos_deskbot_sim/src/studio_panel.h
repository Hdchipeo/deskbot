#pragma once

#include "deskbot_audio_engine.h"
#include "deskbot_dance_engine.h"
#include "deskbot_eyes.h"
#include "deskbot_idle_director.h"
#include "deskbot_motion.h"
#include "deskbot_music_analyzer.h"
#include "deskbot_scenario_engine.h"
#include "round_display_bridge.h"
#include "sdl_music_input.h"
#include "sd_bundle_media.h"
#include <array>

#include <SDL.h>
#include <lvgl.h>
#include <cstdint>
#include <utility>
#include <vector>

namespace deskbot_sim {

// Right-side LVGL 9.5 Studio Control Deck with 2 tabs:
// Tab 0: Emotions (21), States (7), Gestures (5), Manual Pan/Tilt/Audio sliders
// Tab 1: Scenarios (25), Weather/Temperature Simulator, Auto-IDLE Director
class StudioPanel {
public:
    static constexpr int32_t kWidth  = 500;
    static constexpr int32_t kHeight = 680;

    StudioPanel() = default;
    ~StudioPanel();

    StudioPanel(const StudioPanel&) = delete;
    StudioPanel& operator=(const StudioPanel&) = delete;

    bool Init(SDL_Renderer* renderer, int32_t window_x, int32_t window_y,
              deskbot::DeskbotEyes* eyes, deskbot::MotionEngine* motion,
              deskbot::ScenarioEngine* scenarios, deskbot::IdleDirector* idle_director,
              deskbot::AudioEngine* audio = nullptr, SdBundleMedia* sd_media = nullptr);

    void SetMusicSubsystems(deskbot::MusicAnalyzer* music_az,
                            deskbot::DanceEngine* dance,
                            SdlMusicInput* music_in) {
        music_az_ = music_az;
        dance_ = dance;
        music_in_ = music_in;
    }

    const deskbot::MusicConfigNvs& GetMusicConfig() const { return music_cfg_; }
    bool IsAutoDanceEnabled() const { return auto_dance_enabled_; }

    bool HitTest(int32_t win_x, int32_t win_y, int32_t& out_x, int32_t& out_y) const;
    void SetPointerState(int32_t local_x, int32_t local_y, bool pressed);

    void ScrollLibrary(int32_t pixels);
    void SetActiveTab(int tab_index);
    int GetActiveTab() const { return active_tab_; }

    // For automated smoke testing: returns button center coordinates.
    bool GetEmotionButtonCenter(deskbot::EmotionId emotion, int32_t& cx, int32_t& cy) const;
    bool GetStateButtonCenter(deskbot::DeviceUiState state, int32_t& cx, int32_t& cy) const;
    bool GetScenarioButtonCenter(deskbot::ScenarioId scenario, int32_t& cx, int32_t& cy) const;

    void UpdateTelemetry(uint32_t fps, const FlushStats& stats,
                         const deskbot::MotionTelemetry& mot, float current_ma,
                         bool debug_overlay);
    void RefreshActiveHighlights();
    void ToggleEyeDemo();
    void TickEyeDemo();

    bool IsDebugOverlayEnabled() const { return debug_overlay_enabled_; }
    void SetDebugOverlayEnabled(bool enabled);
    void SetKawaiiFaceEnabled(bool enabled);
    void SetSfxEnabled(bool enabled);
    float GetManualAudioRms() const { return manual_audio_rms_; }

    void RenderToSdl(SDL_Renderer* renderer);

private:
    static void FlushCb(lv_display_t* disp, const lv_area_t* area, uint8_t* px_map);
    static void PointerReadCb(lv_indev_t* indev, lv_indev_data_t* data);

    void BuildUi();
    void BuildSdPage(lv_obj_t* parent);
    void RefreshSdPage();
    void PlaySdRow(size_t row);

    bool eye_demo_enabled_ = false;
    size_t next_eye_demo_clip_ = 0;
    lv_obj_t* eye_demo_button_label_ = nullptr;
    lv_obj_t* eye_demo_status_ = nullptr;

    lv_display_t* disp_ = nullptr;
    lv_indev_t* indev_ = nullptr;
    deskbot::DeskbotEyes* eyes_ = nullptr;
    deskbot::MotionEngine* motion_ = nullptr;
    deskbot::ScenarioEngine* scenarios_ = nullptr;
    deskbot::IdleDirector* idle_director_ = nullptr;
    deskbot::AudioEngine* audio_ = nullptr;
    SdBundleMedia* sd_media_ = nullptr;
    lv_obj_t* sd_page_ = nullptr;
    lv_obj_t* sd_status_ = nullptr;
    lv_obj_t* sd_page_label_ = nullptr;
    lv_obj_t* tab_btn_3_ = nullptr;
    std::array<lv_obj_t*, 10> sd_rows_{};
    std::array<lv_obj_t*, 3> sd_modes_{};
    std::array<size_t, 10> sd_entry_indices_{};
    size_t sd_page_index_ = 0;
    int sd_mode_ = 0; // scenarios / foreground media / background media
    deskbot::MusicAnalyzer* music_az_ = nullptr;
    deskbot::DanceEngine* dance_ = nullptr;
    SdlMusicInput* music_in_ = nullptr;
    deskbot::MusicConfigNvs music_cfg_ = deskbot::MakeDefaultMusicConfig();
    bool auto_dance_enabled_ = true;
    uint8_t music_preset_idx_ = 0U; // 0=Off, 1=Mic, 2..6=Synth presets

    std::vector<uint16_t> lvgl_draw_buf_;
    std::vector<uint16_t> framebuffer_;
    SDL_Texture* tex_ = nullptr;

    int32_t win_x_ = 0;
    int32_t win_y_ = 0;
    bool tex_dirty_ = true;

    int32_t ptr_x_ = 0;
    int32_t ptr_y_ = 0;
    bool ptr_pressed_ = false;
    bool debug_overlay_enabled_ = false;
    int active_tab_ = 0;

    float manual_pan_deg_ = 0.0f;
    float manual_tilt_deg_ = 0.0f;
    float manual_audio_rms_ = 0.0f;
    int8_t sim_temp_c_ = 26;
    deskbot::WeatherCondition sim_weather_ = deskbot::WeatherCondition::kUnknown;

    lv_obj_t* tab_btn_0_ = nullptr;
    lv_obj_t* tab_btn_1_ = nullptr;
    lv_obj_t* tab_btn_2_ = nullptr;
    lv_obj_t* emotions_page_ = nullptr;
    lv_obj_t* scenario_grid_ = nullptr;
    lv_obj_t* scenarios_page_ = nullptr;
    lv_obj_t* music_page_ = nullptr;

    lv_obj_t* telemetry_label_ = nullptr;
    lv_obj_t* music_telemetry_label_ = nullptr;
    lv_obj_t* music_sens_label_ = nullptr;
    lv_obj_t* music_int_label_ = nullptr;
    lv_obj_t* music_bpm_label_ = nullptr;
    lv_obj_t* rms_value_label_ = nullptr;
    lv_obj_t* pan_value_label_ = nullptr;
    lv_obj_t* tilt_value_label_ = nullptr;
    lv_obj_t* temp_value_label_ = nullptr;
    lv_obj_t* sfx_vol_label_ = nullptr;
    lv_obj_t* debug_switch_ = nullptr;
    lv_obj_t* kawaii_switch_ = nullptr;
    lv_obj_t* sfx_switch_ = nullptr;
    lv_obj_t* idle_sfx_switch_ = nullptr;
    lv_obj_t* auto_idle_switch_ = nullptr;

    std::vector<std::pair<deskbot::EmotionId, lv_obj_t*>> emotion_buttons_;
    std::vector<std::pair<deskbot::DeviceUiState, lv_obj_t*>> state_buttons_;
    std::vector<std::pair<const char*, lv_obj_t*>> scenario_buttons_;
    std::vector<std::pair<deskbot::WeatherCondition, lv_obj_t*>> weather_buttons_;
    std::vector<std::pair<uint8_t, lv_obj_t*>> music_source_buttons_;
    std::vector<std::pair<deskbot::DanceStyle, lv_obj_t*>> dance_style_buttons_;
};

} // namespace deskbot_sim
