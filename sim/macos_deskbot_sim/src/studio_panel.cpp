#include "studio_panel.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace deskbot_sim {

namespace {

struct EmotionBtnCtx {
    StudioPanel* panel;
    deskbot::DeskbotEyes* eyes;
    deskbot::MotionEngine* motion;
    deskbot::ScenarioEngine* scenarios;
    deskbot::IdleDirector* idle;
    deskbot::AudioEngine* audio;
    deskbot::EmotionId emotion;
};

struct StateBtnCtx {
    StudioPanel* panel;
    deskbot::DeskbotEyes* eyes;
    deskbot::MotionEngine* motion;
    deskbot::ScenarioEngine* scenarios;
    deskbot::IdleDirector* idle;
    deskbot::AudioEngine* audio;
    deskbot::DeviceUiState state;
};

struct GestureBtnCtx {
    deskbot::MotionEngine* motion;
    deskbot::ScenarioEngine* scenarios;
    deskbot::IdleDirector* idle;
    deskbot::AudioEngine* audio;
    deskbot::GestureId gesture;
};

struct ScenarioBtnCtx {
    StudioPanel* panel;
    deskbot::ScenarioEngine* scenarios;
    deskbot::IdleDirector* idle;
    const char* name;
};

struct WeatherBtnCtx {
    StudioPanel* panel;
    deskbot::WeatherCondition cond;
};

struct MusicSrcCtx {
    StudioPanel* panel;
    uint8_t idx;
    MusicInputSource src;
    float bpm;
    deskbot::MusicVibe vibe;
};

struct DanceStyleCtx {
    StudioPanel* panel;
    deskbot::DanceStyle style;
};

void MakeStaticContainer(lv_obj_t* obj) {
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_CLICKABLE);
}

void SetVis(lv_obj_t* obj, bool vis) {
    if (obj == nullptr) {
        return;
    }
    if (vis) {
        lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    }
}

} // namespace

StudioPanel::~StudioPanel() {
    if (tex_ != nullptr) {
        SDL_DestroyTexture(tex_);
        tex_ = nullptr;
    }
}

bool StudioPanel::Init(SDL_Renderer* renderer, int32_t window_x, int32_t window_y,
                       deskbot::DeskbotEyes* eyes, deskbot::MotionEngine* motion,
                       deskbot::ScenarioEngine* scenarios, deskbot::IdleDirector* idle_director,
                       deskbot::AudioEngine* audio, SdBundleMedia* sd_media) {
    win_x_ = window_x;
    win_y_ = window_y;
    eyes_ = eyes;
    motion_ = motion;
    scenarios_ = scenarios;
    idle_director_ = idle_director;
    audio_ = audio;
    sd_media_ = sd_media;

    framebuffer_.assign(static_cast<size_t>(kWidth * kHeight), 0U);
    lvgl_draw_buf_.assign(static_cast<size_t>(kWidth * 80), 0U);

    disp_ = lv_display_create(kWidth, kHeight);
    if (disp_ == nullptr) {
        return false;
    }

    lv_display_set_color_format(disp_, LV_COLOR_FORMAT_RGB565);
    lv_display_set_user_data(disp_, this);
    lv_display_set_flush_cb(disp_, FlushCb);
    lv_display_set_buffers(disp_,
                           lvgl_draw_buf_.data(),
                           nullptr,
                           static_cast<uint32_t>(lvgl_draw_buf_.size() * sizeof(uint16_t)),
                           LV_DISPLAY_RENDER_MODE_PARTIAL);

    lv_display_set_default(disp_);
    indev_ = lv_indev_create();
    lv_indev_set_type(indev_, LV_INDEV_TYPE_POINTER);
    lv_indev_set_display(indev_, disp_);
    lv_indev_set_user_data(indev_, this);
    lv_indev_set_read_cb(indev_, PointerReadCb);
    lv_indev_set_mode(indev_, LV_INDEV_MODE_EVENT);

    if (renderer != nullptr) {
        tex_ = SDL_CreateTexture(renderer,
                                 SDL_PIXELFORMAT_RGB565,
                                 SDL_TEXTUREACCESS_STREAMING,
                                 kWidth, kHeight);
        if (tex_ == nullptr) {
            return false;
        }
    }

    BuildUi();
    return true;
}

void StudioPanel::FlushCb(lv_display_t* disp, const lv_area_t* area, uint8_t* px_map) {
    auto* self = static_cast<StudioPanel*>(lv_display_get_user_data(disp));
    if (self == nullptr || area == nullptr || px_map == nullptr) {
        lv_display_flush_ready(disp);
        return;
    }

    const int32_t x1 = std::max<int32_t>(0, area->x1);
    const int32_t y1 = std::max<int32_t>(0, area->y1);
    const int32_t x2 = std::min<int32_t>(kWidth - 1, area->x2);
    const int32_t y2 = std::min<int32_t>(kHeight - 1, area->y2);

    const int32_t copy_w = x2 - x1 + 1;
    const auto* src = reinterpret_cast<const uint16_t*>(px_map);
    const int32_t src_stride = area->x2 - area->x1 + 1;

    for (int32_t y = y1; y <= y2; ++y) {
        uint16_t* dst_row = &self->framebuffer_[static_cast<size_t>(y * kWidth + x1)];
        const uint16_t* src_row = src + static_cast<size_t>((y - area->y1) * src_stride + (x1 - area->x1));
        std::memcpy(dst_row, src_row, static_cast<size_t>(copy_w) * sizeof(uint16_t));
    }

    self->tex_dirty_ = true;
    lv_display_flush_ready(disp);
}

void StudioPanel::PointerReadCb(lv_indev_t* indev, lv_indev_data_t* data) {
    auto* self = static_cast<StudioPanel*>(lv_indev_get_user_data(indev));
    if (self == nullptr) {
        return;
    }
    data->point.x = self->ptr_x_;
    data->point.y = self->ptr_y_;
    data->state = self->ptr_pressed_ ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

bool StudioPanel::HitTest(int32_t win_x, int32_t win_y, int32_t& out_x, int32_t& out_y) const {
    if (win_x >= win_x_ && win_x < (win_x_ + kWidth) &&
        win_y >= win_y_ && win_y < (win_y_ + kHeight)) {
        out_x = win_x - win_x_;
        out_y = win_y - win_y_;
        return true;
    }
    return false;
}

void StudioPanel::SetPointerState(int32_t local_x, int32_t local_y, bool pressed) {
    ptr_x_ = std::clamp<int32_t>(local_x, 0, kWidth - 1);
    ptr_y_ = std::clamp<int32_t>(local_y, 0, kHeight - 1);
    ptr_pressed_ = pressed;
    if (indev_ != nullptr) {
        lv_indev_read(indev_);
    }
}

void StudioPanel::SetActiveTab(int tab_index) {
    active_tab_ = (tab_index >= 0 && tab_index <= 3) ? tab_index : 0;
    SetVis(emotions_page_, active_tab_ == 0);
    SetVis(scenarios_page_, active_tab_ == 1);
    SetVis(music_page_, active_tab_ == 2);
    SetVis(sd_page_, active_tab_ == 3);
    if (active_tab_ == 3) RefreshSdPage();
    RefreshActiveHighlights();
}

bool StudioPanel::GetEmotionButtonCenter(deskbot::EmotionId emotion, int32_t& cx, int32_t& cy) const {
    for (const auto& [emo, btn] : emotion_buttons_) {
        if (emo == emotion) {
            lv_obj_scroll_to_view_recursive(btn,LV_ANIM_OFF);
            lv_obj_update_layout(btn);
            lv_area_t coords;
            lv_obj_get_coords(btn, &coords);
            cx = (coords.x1 + coords.x2) / 2;
            cy = (coords.y1 + coords.y2) / 2;
            return true;
        }
    }
    return false;
}

bool StudioPanel::GetStateButtonCenter(deskbot::DeviceUiState state, int32_t& cx, int32_t& cy) const {
    for (const auto& [st, btn] : state_buttons_) {
        if (st == state) {
            lv_obj_scroll_to_view_recursive(btn,LV_ANIM_OFF);
            lv_obj_update_layout(btn);
            lv_area_t coords;
            lv_obj_get_coords(btn, &coords);
            cx = (coords.x1 + coords.x2) / 2;
            cy = (coords.y1 + coords.y2) / 2;
            return true;
        }
    }
    return false;
}

void StudioPanel::ScrollLibrary(int32_t pixels) {
    if(active_tab_==1 && scenario_grid_)lv_obj_scroll_by_bounded(scenario_grid_,0,pixels,LV_ANIM_OFF);
}

bool StudioPanel::GetScenarioButtonCenter(deskbot::ScenarioId scenario, int32_t& cx, int32_t& cy) const {
    for (const auto& [sc, btn] : scenario_buttons_) {
        if (deskbot::LibraryBuiltinName(scenario) && std::strcmp(sc,deskbot::LibraryBuiltinName(scenario))==0) {
            lv_obj_scroll_to_view_recursive(btn,LV_ANIM_OFF);
            lv_obj_update_layout(btn);
            lv_area_t coords;
            lv_obj_get_coords(btn, &coords);
            cx = (coords.x1 + coords.x2) / 2;
            cy = (coords.y1 + coords.y2) / 2;
            return true;
        }
    }
    return false;
}

void StudioPanel::SetDebugOverlayEnabled(bool enabled) {
    debug_overlay_enabled_ = enabled;
    if (debug_switch_ != nullptr) {
        if (enabled) {
            lv_obj_add_state(debug_switch_, LV_STATE_CHECKED);
        } else {
            lv_obj_clear_state(debug_switch_, LV_STATE_CHECKED);
        }
    }
}

void StudioPanel::SetKawaiiFaceEnabled(bool enabled) {
    if (eyes_ != nullptr) {
        eyes_->SetKawaiiFaceEnabled(enabled);
    }
    if (kawaii_switch_ != nullptr) {
        if (enabled) {
            lv_obj_add_state(kawaii_switch_, LV_STATE_CHECKED);
        } else {
            lv_obj_clear_state(kawaii_switch_, LV_STATE_CHECKED);
        }
    }
}

void StudioPanel::SetSfxEnabled(bool enabled) {
    if (audio_ != nullptr) {
        audio_->SetEnabled(enabled);
    }
    if (sfx_switch_ != nullptr) {
        if (enabled) {
            lv_obj_add_state(sfx_switch_, LV_STATE_CHECKED);
        } else {
            lv_obj_clear_state(sfx_switch_, LV_STATE_CHECKED);
        }
    }
}

void StudioPanel::BuildUi() {
    lv_obj_t* scr = lv_display_get_screen_active(disp_);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x151924), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(scr, 12, 0);
    lv_obj_set_style_pad_row(scr, 6, 0);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);

    // Header
    lv_obj_t* title = lv_label_create(scr);
    lv_label_set_text(title, "DESKBOT-2 STUDIO  |  LVGL 9.5 + SCENARIOS + MUJOCO UDP");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(0x4CF2FF), 0);

    // Tab switcher row
    lv_obj_t* tab_row = lv_obj_create(scr);
    MakeStaticContainer(tab_row);
    lv_obj_set_size(tab_row, kWidth - 24, 28);
    lv_obj_set_flex_flow(tab_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(tab_row, 8, 0);

    auto make_tab = [&](const char* txt, int idx, lv_obj_t** out_btn) {
        lv_obj_t* btn = lv_button_create(tab_row);
        lv_obj_set_size(btn, (kWidth - 48) / 4, 26);
        lv_obj_set_style_radius(btn, 6, 0);
        lv_obj_set_style_pad_all(btn, 0, 0);
        lv_obj_t* lbl = lv_label_create(btn);
        lv_label_set_text(lbl, txt);
        lv_obj_set_style_text_font(lbl, &lv_font_montserrat_12, 0);
        lv_obj_center(lbl);
        if (idx == 0) {
            lv_obj_add_event_cb(btn, [](lv_event_t* e) {
                static_cast<StudioPanel*>(lv_event_get_user_data(e))->SetActiveTab(0);
            }, LV_EVENT_CLICKED, this);
        } else if (idx == 1) {
            lv_obj_add_event_cb(btn, [](lv_event_t* e) {
                static_cast<StudioPanel*>(lv_event_get_user_data(e))->SetActiveTab(1);
            }, LV_EVENT_CLICKED, this);
        } else if (idx == 2) {
            lv_obj_add_event_cb(btn, [](lv_event_t* e) {
                static_cast<StudioPanel*>(lv_event_get_user_data(e))->SetActiveTab(2);
            }, LV_EVENT_CLICKED, this);
        } else {
            lv_obj_add_event_cb(btn, [](lv_event_t* e) {
                static_cast<StudioPanel*>(lv_event_get_user_data(e))->SetActiveTab(3);
            }, LV_EVENT_CLICKED, this);
        }
        *out_btn = btn;
    };
    make_tab("1. Emotions", 0, &tab_btn_0_);
    make_tab("2. Built-in", 1, &tab_btn_1_);
    make_tab("3. Music", 2, &tab_btn_2_);
    make_tab("4. SD Bundle", 3, &tab_btn_3_);

    // =========================================================================
    // TAB 0: Emotions & Motion Page
    // =========================================================================
    emotions_page_ = lv_obj_create(scr);
    MakeStaticContainer(emotions_page_);
    lv_obj_set_size(emotions_page_, kWidth - 24, 526);
    lv_obj_set_flex_flow(emotions_page_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(emotions_page_, 4, 0);

    lv_obj_t* emo_hdr = lv_label_create(emotions_page_);
    lv_label_set_text(emo_hdr, "All 21 Xiaozhi Emotions (Synced Eyes + Pan/Tilt Choreography)");
    lv_obj_set_style_text_font(emo_hdr, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(emo_hdr, lv_color_hex(0x9BA8C0), 0);

    lv_obj_t* emo_grid = lv_obj_create(emotions_page_);
    MakeStaticContainer(emo_grid);
    lv_obj_set_size(emo_grid, kWidth - 24, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(emo_grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_row(emo_grid, 4, 0);
    lv_obj_set_style_pad_column(emo_grid, 5, 0);

    constexpr uint8_t kEmoCount = static_cast<uint8_t>(deskbot::EmotionId::kCount);
    static EmotionBtnCtx s_emo_ctxs[kEmoCount];
    for (uint8_t i = 0; i < kEmoCount; ++i) {
        const auto emo = static_cast<deskbot::EmotionId>(i);
        s_emo_ctxs[i] = EmotionBtnCtx{this, eyes_, motion_, scenarios_, idle_director_, audio_, emo};

        lv_obj_t* btn = lv_button_create(emo_grid);
        lv_obj_set_size(btn, 114, 24);
        lv_obj_set_style_radius(btn, 6, 0);
        lv_obj_set_style_bg_color(btn, lv_color_hex(0x232A3B), 0);
        lv_obj_set_style_border_width(btn, 1, 0);
        lv_obj_set_style_border_color(btn, lv_color_hex(0x323E57), 0);
        lv_obj_set_style_pad_all(btn, 0, 0);

        lv_obj_t* lbl = lv_label_create(btn);
        lv_label_set_text(lbl, deskbot::EmotionToName(emo));
        lv_obj_set_style_text_font(lbl, &lv_font_montserrat_12, 0);
        lv_obj_center(lbl);

        lv_obj_add_event_cb(btn, [](lv_event_t* e) {
            auto* ctx = static_cast<EmotionBtnCtx*>(lv_event_get_user_data(e));
            if (ctx->scenarios != nullptr) ctx->scenarios->OnUserActivity();
            if (ctx->idle != nullptr) ctx->idle->NotifyUserActivity();
            if (ctx->eyes != nullptr) ctx->eyes->SetEmotion(ctx->emotion);
            if (ctx->motion != nullptr) ctx->motion->PlayEmotion(ctx->emotion);
            if (ctx->audio != nullptr) ctx->audio->PlayEmotion(ctx->emotion);
            ctx->panel->RefreshActiveHighlights();
        }, LV_EVENT_CLICKED, &s_emo_ctxs[i]);

        emotion_buttons_.push_back({emo, btn});
    }

    lv_obj_t* state_hdr = lv_label_create(emotions_page_);
    lv_label_set_text(state_hdr, "Xiaozhi Device State (Listening = Quiet PWM Auto-Detach)");
    lv_obj_set_style_text_font(state_hdr, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(state_hdr, lv_color_hex(0x9BA8C0), 0);

    lv_obj_t* state_row = lv_obj_create(emotions_page_);
    MakeStaticContainer(state_row);
    lv_obj_set_size(state_row, kWidth - 24, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(state_row, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_row(state_row, 4, 0);
    lv_obj_set_style_pad_column(state_row, 5, 0);

    static constexpr deskbot::DeviceUiState kStates[] = {
        deskbot::DeviceUiState::kIdle,       deskbot::DeviceUiState::kListening,
        deskbot::DeviceUiState::kSpeaking,   deskbot::DeviceUiState::kThinking,
        deskbot::DeviceUiState::kConnecting, deskbot::DeviceUiState::kSleepy,
        deskbot::DeviceUiState::kError
    };
    static StateBtnCtx s_state_ctxs[7];
    for (size_t i = 0; i < 7; ++i) {
        s_state_ctxs[i] = StateBtnCtx{this, eyes_, motion_, scenarios_, idle_director_, audio_, kStates[i]};
        lv_obj_t* btn = lv_button_create(state_row);
        lv_obj_set_size(btn, 114, 24);
        lv_obj_set_style_radius(btn, 6, 0);
        lv_obj_set_style_bg_color(btn, lv_color_hex(0x202736), 0);
        lv_obj_set_style_pad_all(btn, 0, 0);

        lv_obj_t* lbl = lv_label_create(btn);
        lv_label_set_text(lbl, deskbot::DeviceUiStateToName(kStates[i]));
        lv_obj_set_style_text_font(lbl, &lv_font_montserrat_12, 0);
        lv_obj_center(lbl);

        lv_obj_add_event_cb(btn, [](lv_event_t* e) {
            auto* ctx = static_cast<StateBtnCtx*>(lv_event_get_user_data(e));
            if (ctx->idle != nullptr) ctx->idle->NotifyUserActivity();
            if (ctx->eyes != nullptr) ctx->eyes->SetDeviceState(ctx->state);
            if (ctx->motion != nullptr) ctx->motion->SetDeviceState(ctx->state);
            if (ctx->audio != nullptr) ctx->audio->SetDeviceState(ctx->state);
            ctx->panel->RefreshActiveHighlights();
        }, LV_EVENT_CLICKED, &s_state_ctxs[i]);

        state_buttons_.push_back({kStates[i], btn});
    }

    lv_obj_t* gest_hdr = lv_label_create(emotions_page_);
    lv_label_set_text(gest_hdr, "MCP Servo Gestures (2-DOF MG90S Choreography)");
    lv_obj_set_style_text_font(gest_hdr, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(gest_hdr, lv_color_hex(0x9BA8C0), 0);

    lv_obj_t* gest_row = lv_obj_create(emotions_page_);
    MakeStaticContainer(gest_row);
    lv_obj_set_size(gest_row, kWidth - 24, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(gest_row, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_column(gest_row, 5, 0);

    static constexpr const char* kGestNames[5] = {"Home", "Nod Yes", "Shake No", "Look Around", "Wake Up"};
    static GestureBtnCtx s_gest_ctxs[5];
    for (uint8_t i = 0; i < 5; ++i) {
        s_gest_ctxs[i] = GestureBtnCtx{motion_, scenarios_, idle_director_, audio_, static_cast<deskbot::GestureId>(i)};
        lv_obj_t* btn = lv_button_create(gest_row);
        lv_obj_set_size(btn, 90, 24);
        lv_obj_set_style_radius(btn, 6, 0);
        lv_obj_set_style_bg_color(btn, lv_color_hex(0x283552), 0);
        lv_obj_set_style_pad_all(btn, 0, 0);

        lv_obj_t* lbl = lv_label_create(btn);
        lv_label_set_text(lbl, kGestNames[i]);
        lv_obj_set_style_text_font(lbl, &lv_font_montserrat_12, 0);
        lv_obj_center(lbl);

        lv_obj_add_event_cb(btn, [](lv_event_t* e) {
            auto* ctx = static_cast<GestureBtnCtx*>(lv_event_get_user_data(e));
            if (ctx->scenarios != nullptr) ctx->scenarios->OnUserActivity();
            if (ctx->idle != nullptr) ctx->idle->NotifyUserActivity();
            if (ctx->motion != nullptr) ctx->motion->PlayGesture(ctx->gesture);
            if (ctx->audio != nullptr) {
                switch (ctx->gesture) {
                    case deskbot::GestureId::kNodYes:      ctx->audio->PlayCue(deskbot::SoundCueId::kAckYes, 90U, 0, false, 20U); break;
                    case deskbot::GestureId::kShakeNo:     ctx->audio->PlayCue(deskbot::SoundCueId::kAckNo, 90U, 0, false, 20U); break;
                    case deskbot::GestureId::kLookAround:  ctx->audio->PlayCue(deskbot::SoundCueId::kCurious, 88U, 0, false, 20U); break;
                    case deskbot::GestureId::kWakeUp:      ctx->audio->PlayCue(deskbot::SoundCueId::kBootGreeting, 92U, 0, false, 22U); break;
                    case deskbot::GestureId::kHome:
                    default: break;
                }
            }
        }, LV_EVENT_CLICKED, &s_gest_ctxs[i]);
    }

    auto add_slider = [&](lv_obj_t* parent_obj, const char* title_txt, int32_t lo, int32_t hi, int32_t init_val,
                          lv_obj_t** out_val_lbl, lv_event_cb_t cb) {
        lv_obj_t* row = lv_obj_create(parent_obj);
        MakeStaticContainer(row);
        lv_obj_set_size(row, kWidth - 24, 18);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

        lv_obj_t* lbl = lv_label_create(row);
        lv_label_set_text(lbl, title_txt);
        lv_obj_set_style_text_font(lbl, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(lbl, lv_color_hex(0x9BA8C0), 0);

        *out_val_lbl = lv_label_create(row);
        lv_label_set_text(*out_val_lbl, "0");
        lv_obj_set_style_text_font(*out_val_lbl, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(*out_val_lbl, lv_color_hex(0x4CF2FF), 0);

        lv_obj_t* s = lv_slider_create(parent_obj);
        lv_obj_set_size(s, kWidth - 32, 9);
        lv_slider_set_range(s, lo, hi);
        lv_slider_set_value(s, init_val, LV_ANIM_OFF);
        lv_obj_add_event_cb(s, cb, LV_EVENT_VALUE_CHANGED, this);
    };

    add_slider(emotions_page_, "Manual Pan (Yaw: -65..+65 deg)", -65, 65, 0, &pan_value_label_, [](lv_event_t* e) {
        auto* self = static_cast<StudioPanel*>(lv_event_get_user_data(e));
        const int32_t v = lv_slider_get_value(static_cast<lv_obj_t*>(lv_event_get_target(e)));
        self->manual_pan_deg_ = static_cast<float>(v);
        if (self->motion_ != nullptr) {
            self->motion_->SetTargetPose(self->manual_pan_deg_, self->manual_tilt_deg_, 240.0f);
        }
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%+d deg", static_cast<int>(v));
        lv_label_set_text(self->pan_value_label_, buf);
    });

    add_slider(emotions_page_, "Manual Tilt (Pitch: -20..+30 deg)", -20, 30, 0, &tilt_value_label_, [](lv_event_t* e) {
        auto* self = static_cast<StudioPanel*>(lv_event_get_user_data(e));
        const int32_t v = lv_slider_get_value(static_cast<lv_obj_t*>(lv_event_get_target(e)));
        self->manual_tilt_deg_ = static_cast<float>(v);
        if (self->motion_ != nullptr) {
            self->motion_->SetTargetPose(self->manual_pan_deg_, self->manual_tilt_deg_, 240.0f);
        }
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%+d deg", static_cast<int>(v));
        lv_label_set_text(self->tilt_value_label_, buf);
    });

    add_slider(emotions_page_, "Simulated Audio RMS (Mic / Music Equalizer)", 0, 100, 0, &rms_value_label_, [](lv_event_t* e) {
        auto* self = static_cast<StudioPanel*>(lv_event_get_user_data(e));
        const int32_t v = lv_slider_get_value(static_cast<lv_obj_t*>(lv_event_get_target(e)));
        const float rms = static_cast<float>(v) / 100.0f;
        self->manual_audio_rms_ = rms;
        if (self->eyes_ != nullptr) self->eyes_->SetAudioRms(rms);
        if (self->motion_ != nullptr) self->motion_->SetAudioRms(rms);
        if (self->scenarios_ != nullptr) self->scenarios_->SetAudioRms(rms);
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%d%%", static_cast<int>(v));
        lv_label_set_text(self->rms_value_label_, buf);
    });

    lv_obj_t* ctrl_row = lv_obj_create(emotions_page_);
    MakeStaticContainer(ctrl_row);
    lv_obj_set_size(ctrl_row, kWidth - 24, 28);
    lv_obj_set_flex_flow(ctrl_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(ctrl_row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t* blink_btn = lv_button_create(ctrl_row);
    lv_obj_set_size(blink_btn, 102, 26);
    lv_obj_set_style_bg_color(blink_btn, lv_color_hex(0x1E6C8C), 0);
    lv_obj_set_style_pad_all(blink_btn, 0, 0);
    lv_obj_t* blink_lbl = lv_label_create(blink_btn);
    lv_label_set_text(blink_lbl, "Blink [Space]");
    lv_obj_set_style_text_font(blink_lbl, &lv_font_montserrat_12, 0);
    lv_obj_center(blink_lbl);
    lv_obj_add_event_cb(blink_btn, [](lv_event_t* e) {
        auto* self = static_cast<StudioPanel*>(lv_event_get_user_data(e));
        if (self->eyes_ != nullptr) self->eyes_->TriggerBlink();
    }, LV_EVENT_CLICKED, this);

    lv_obj_t* kaw_lbl = lv_label_create(ctrl_row);
    lv_label_set_text(kaw_lbl, "Kawaii [K]");
    lv_obj_set_style_text_font(kaw_lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(kaw_lbl, lv_color_hex(0xFF9ED2), 0);

    kawaii_switch_ = lv_switch_create(ctrl_row);
    lv_obj_add_state(kawaii_switch_, LV_STATE_CHECKED);
    lv_obj_add_event_cb(kawaii_switch_, [](lv_event_t* e) {
        auto* self = static_cast<StudioPanel*>(lv_event_get_user_data(e));
        auto* sw = static_cast<lv_obj_t*>(lv_event_get_target(e));
        if (self->eyes_ != nullptr) {
            self->eyes_->SetKawaiiFaceEnabled(lv_obj_has_state(sw, LV_STATE_CHECKED));
        }
    }, LV_EVENT_VALUE_CHANGED, this);

    lv_obj_t* dbg_lbl = lv_label_create(ctrl_row);
    lv_label_set_text(dbg_lbl, "CO5300 [D]");
    lv_obj_set_style_text_font(dbg_lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(dbg_lbl, lv_color_hex(0xCDD7E8), 0);

    debug_switch_ = lv_switch_create(ctrl_row);
    lv_obj_add_event_cb(debug_switch_, [](lv_event_t* e) {
        auto* self = static_cast<StudioPanel*>(lv_event_get_user_data(e));
        auto* sw = static_cast<lv_obj_t*>(lv_event_get_target(e));
        self->debug_overlay_enabled_ = lv_obj_has_state(sw, LV_STATE_CHECKED);
    }, LV_EVENT_VALUE_CHANGED, this);

    // Compact R2-D2 x EMO SFX Audition & Volume Row
    lv_obj_t* sfx_row = lv_obj_create(emotions_page_);
    MakeStaticContainer(sfx_row);
    lv_obj_set_size(sfx_row, kWidth - 24, 28);
    lv_obj_set_flex_flow(sfx_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(sfx_row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t* sfx_lbl = lv_label_create(sfx_row);
    lv_label_set_text(sfx_lbl, "SFX [M]");
    lv_obj_set_style_text_font(sfx_lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(sfx_lbl, lv_color_hex(0x4CF2FF), 0);

    sfx_switch_ = lv_switch_create(sfx_row);
    lv_obj_add_state(sfx_switch_, LV_STATE_CHECKED);
    lv_obj_add_event_cb(sfx_switch_, [](lv_event_t* e) {
        auto* self = static_cast<StudioPanel*>(lv_event_get_user_data(e));
        auto* sw = static_cast<lv_obj_t*>(lv_event_get_target(e));
        if (self->audio_ != nullptr) {
            self->audio_->SetEnabled(lv_obj_has_state(sw, LV_STATE_CHECKED));
        }
    }, LV_EVENT_VALUE_CHANGED, this);

    lv_obj_t* vol_slider = lv_slider_create(sfx_row);
    lv_obj_set_size(vol_slider, 82, 10);
    lv_slider_set_range(vol_slider, 0, 100);
    lv_slider_set_value(vol_slider, 75, LV_ANIM_OFF);
    lv_obj_add_event_cb(vol_slider, [](lv_event_t* e) {
        auto* self = static_cast<StudioPanel*>(lv_event_get_user_data(e));
        const int32_t v = lv_slider_get_value(static_cast<lv_obj_t*>(lv_event_get_target(e)));
        if (self->audio_ != nullptr) {
            self->audio_->SetVolumePct(static_cast<uint8_t>(v));
        }
        char buf[12];
        std::snprintf(buf, sizeof(buf), "%d%%", static_cast<int>(v));
        lv_label_set_text(self->sfx_vol_label_, buf);
    }, LV_EVENT_VALUE_CHANGED, this);

    sfx_vol_label_ = lv_label_create(sfx_row);
    lv_label_set_text(sfx_vol_label_, "75%");
    lv_obj_set_style_text_font(sfx_vol_label_, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(sfx_vol_label_, lv_color_hex(0xA6F4C5), 0);

    lv_obj_t* wake_btn = lv_button_create(sfx_row);
    lv_obj_set_size(wake_btn, 66, 24);
    lv_obj_set_style_bg_color(wake_btn, lv_color_hex(0x1E6C8C), 0);
    lv_obj_set_style_pad_all(wake_btn, 0, 0);
    lv_obj_t* wake_lbl = lv_label_create(wake_btn);
    lv_label_set_text(wake_lbl, "Wake [W]");
    lv_obj_set_style_text_font(wake_lbl, &lv_font_montserrat_12, 0);
    lv_obj_center(wake_lbl);
    lv_obj_add_event_cb(wake_btn, [](lv_event_t* e) {
        auto* self = static_cast<StudioPanel*>(lv_event_get_user_data(e));
        if (self->scenarios_ != nullptr) self->scenarios_->OnUserActivity();
        if (self->idle_director_ != nullptr) self->idle_director_->NotifyUserActivity();
        if (self->eyes_ != nullptr) {
            self->eyes_->SetDeviceState(deskbot::DeviceUiState::kIdle);
            self->eyes_->SetEmotion(deskbot::EmotionId::kSurprised);
        }
        if (self->motion_ != nullptr) {
            self->motion_->SetTargetPose(0.0f, 10.0f, 220.0f);
        }
        if (self->audio_ != nullptr) {
            self->audio_->PlayCue(deskbot::SoundCueId::kWakeAck, 96U, 0, false, 24U);
        }
        self->RefreshActiveHighlights();
    }, LV_EVENT_CLICKED, this);

    lv_obj_t* boot_btn = lv_button_create(sfx_row);
    lv_obj_set_size(boot_btn, 66, 24);
    lv_obj_set_style_bg_color(boot_btn, lv_color_hex(0x283552), 0);
    lv_obj_set_style_pad_all(boot_btn, 0, 0);
    lv_obj_t* boot_lbl = lv_label_create(boot_btn);
    lv_label_set_text(boot_lbl, "Boot [B]");
    lv_obj_set_style_text_font(boot_lbl, &lv_font_montserrat_12, 0);
    lv_obj_center(boot_lbl);
    lv_obj_add_event_cb(boot_btn, [](lv_event_t* e) {
        auto* self = static_cast<StudioPanel*>(lv_event_get_user_data(e));
        if (self->audio_ != nullptr) {
            self->audio_->PlayCue(deskbot::SoundCueId::kBootGreeting, 95U, 0, false, 22U);
        }
    }, LV_EVENT_CLICKED, this);

    lv_obj_t* purr_btn = lv_button_create(sfx_row);
    lv_obj_set_size(purr_btn, 66, 24);
    lv_obj_set_style_bg_color(purr_btn, lv_color_hex(0x472852), 0);
    lv_obj_set_style_pad_all(purr_btn, 0, 0);
    lv_obj_t* purr_lbl = lv_label_create(purr_btn);
    lv_label_set_text(purr_lbl, "Purr [P]");
    lv_obj_set_style_text_font(purr_lbl, &lv_font_montserrat_12, 0);
    lv_obj_center(purr_lbl);
    lv_obj_add_event_cb(purr_btn, [](lv_event_t* e) {
        auto* self = static_cast<StudioPanel*>(lv_event_get_user_data(e));
        if (self->audio_ != nullptr) {
            self->audio_->PlayCue(deskbot::SoundCueId::kPetPurr, 95U, 0, false, 22U);
        }
    }, LV_EVENT_CLICKED, this);

    lv_obj_t* eye_demo_row = lv_obj_create(emotions_page_);
    MakeStaticContainer(eye_demo_row);
    lv_obj_set_size(eye_demo_row, kWidth - 24, 28);
    lv_obj_set_flex_flow(eye_demo_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(eye_demo_row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(eye_demo_row, 12, 0);
    auto* eye_demo_button = lv_button_create(eye_demo_row);
    lv_obj_set_size(eye_demo_button, 150, 26);
    lv_obj_set_style_bg_color(eye_demo_button, lv_color_hex(0x1E6C8C), 0);
    lv_obj_set_style_pad_all(eye_demo_button, 0, 0);
    eye_demo_button_label_ = lv_label_create(eye_demo_button);
    lv_label_set_text(eye_demo_button_label_, "Play eye demo [E]");
    lv_obj_set_style_text_font(eye_demo_button_label_, &lv_font_montserrat_12, 0);
    lv_obj_center(eye_demo_button_label_);
    lv_obj_add_event_cb(eye_demo_button, [](lv_event_t* e) {
        static_cast<StudioPanel*>(lv_event_get_user_data(e))->ToggleEyeDemo();
    }, LV_EVENT_CLICKED, this);
    eye_demo_status_ = lv_label_create(eye_demo_row);
    lv_label_set_text(eye_demo_status_, "6 animations");
    lv_obj_set_style_text_font(eye_demo_status_, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(eye_demo_status_, lv_color_hex(0x4CF2FF), 0);

    // =========================================================================
    // TAB 1: Scenarios, Weather & Auto-IDLE Page
    // =========================================================================
    scenarios_page_ = lv_obj_create(scr);
    MakeStaticContainer(scenarios_page_);
    lv_obj_set_size(scenarios_page_, kWidth - 24, 526);
    lv_obj_set_flex_flow(scenarios_page_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(scenarios_page_, 5, 0);

    lv_obj_t* scen_hdr = lv_label_create(scenarios_page_);
    lv_label_set_text(scen_hdr, "Library 50 - native Deskbot eyes + portable actor rig");
    lv_obj_set_style_text_font(scen_hdr, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(scen_hdr, lv_color_hex(0x9BA8C0), 0);

    lv_obj_t* scen_grid = lv_obj_create(scenarios_page_);
    scenario_grid_=scen_grid;
    MakeStaticContainer(scen_grid);
    lv_obj_set_size(scen_grid, kWidth - 24, 240);
    lv_obj_add_flag(scen_grid, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(scen_grid, LV_DIR_VER);
    lv_obj_set_flex_flow(scen_grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_row(scen_grid, 3, 0);
    lv_obj_set_style_pad_column(scen_grid, 4, 0);

    constexpr uint8_t kScenCount = deskbot::kLibrarySceneCount;
    static ScenarioBtnCtx s_scen_ctxs[kScenCount];
    for (uint8_t i = 0; i < kScenCount; ++i) {
        const auto* sc = deskbot::RigRecipeAt(i).name;
        s_scen_ctxs[i] = ScenarioBtnCtx{this, scenarios_, idle_director_, sc};

        lv_obj_t* btn = lv_button_create(scen_grid);
        lv_obj_set_size(btn, 155, 23);
        lv_obj_set_style_radius(btn, 6, 0);
        lv_obj_set_style_bg_color(btn, lv_color_hex(0x232A3B), 0);
        lv_obj_set_style_border_width(btn, 1, 0);
        lv_obj_set_style_border_color(btn, lv_color_hex(0x323E57), 0);
        lv_obj_set_style_pad_all(btn, 0, 0);

        lv_obj_t* lbl = lv_label_create(btn);
        lv_label_set_text(lbl, sc);
        lv_obj_set_style_text_font(lbl, &lv_font_montserrat_12, 0);
        lv_obj_center(lbl);

        lv_obj_add_event_cb(btn, [](lv_event_t* e) {
            auto* ctx = static_cast<ScenarioBtnCtx*>(lv_event_get_user_data(e));
            if (ctx->idle != nullptr) ctx->idle->NotifyUserActivity();
            if (ctx->scenarios != nullptr) {
                deskbot::ScenarioDef def{};
                if(deskbot::LoadLibraryScenario(ctx->name,def)) {
                    ctx->scenarios->StopScenario(false);
                    ctx->scenarios->PlayCustomScenario(def,30);
                }
            }
            ctx->panel->RefreshActiveHighlights();
        }, LV_EVENT_CLICKED, &s_scen_ctxs[i]);

        scenario_buttons_.push_back({sc, btn});
    }

    lv_obj_t* stop_btn = lv_button_create(scen_grid);
    lv_obj_set_size(stop_btn, 155, 23);
    lv_obj_set_style_radius(stop_btn, 6, 0);
    lv_obj_set_style_bg_color(stop_btn, lv_color_hex(0x5E2632), 0);
    lv_obj_set_style_pad_all(stop_btn, 0, 0);
    lv_obj_t* stop_lbl = lv_label_create(stop_btn);
    lv_label_set_text(stop_lbl, "Stop Scenario [X]");
    lv_obj_set_style_text_font(stop_lbl, &lv_font_montserrat_12, 0);
    lv_obj_center(stop_lbl);
    lv_obj_add_event_cb(stop_btn, [](lv_event_t* e) {
        auto* self = static_cast<StudioPanel*>(lv_event_get_user_data(e));
        if (self->scenarios_ != nullptr) self->scenarios_->StopScenario(true);
        if (self->sd_media_ != nullptr) self->sd_media_->HideAll();
        if (self->idle_director_ != nullptr) self->idle_director_->NotifyUserActivity();
        self->RefreshActiveHighlights();
    }, LV_EVENT_CLICKED, this);

    // Weather & Temperature Simulator
    lv_obj_t* w_hdr = lv_label_create(scenarios_page_);
    lv_label_set_text(w_hdr, "Weather & Temperature Sync Simulator");
    lv_obj_set_style_text_font(w_hdr, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(w_hdr, lv_color_hex(0x9BA8C0), 0);

    lv_obj_t* w_row = lv_obj_create(scenarios_page_);
    MakeStaticContainer(w_row);
    lv_obj_set_size(w_row, kWidth - 24, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(w_row, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_row(w_row, 4, 0);
    lv_obj_set_style_pad_column(w_row, 4, 0);

    static constexpr deskbot::WeatherCondition kWeatherList[] = {
        deskbot::WeatherCondition::kSunny, deskbot::WeatherCondition::kHot,
        deskbot::WeatherCondition::kCloudy, deskbot::WeatherCondition::kRain,
        deskbot::WeatherCondition::kStorm, deskbot::WeatherCondition::kSnow,
        deskbot::WeatherCondition::kCold
    };
    static WeatherBtnCtx s_weather_ctxs[7];
    for (size_t i = 0; i < 7; ++i) {
        s_weather_ctxs[i] = WeatherBtnCtx{this, kWeatherList[i]};
        lv_obj_t* btn = lv_button_create(w_row);
        lv_obj_set_size(btn, 64, 24);
        lv_obj_set_style_radius(btn, 6, 0);
        lv_obj_set_style_bg_color(btn, lv_color_hex(0x202736), 0);
        lv_obj_set_style_pad_all(btn, 0, 0);

        lv_obj_t* lbl = lv_label_create(btn);
        lv_label_set_text(lbl, deskbot::WeatherToName(kWeatherList[i]));
        lv_obj_set_style_text_font(lbl, &lv_font_montserrat_12, 0);
        lv_obj_center(lbl);

        lv_obj_add_event_cb(btn, [](lv_event_t* e) {
            auto* ctx = static_cast<WeatherBtnCtx*>(lv_event_get_user_data(e));
            auto* self = ctx->panel;
            self->sim_weather_ = ctx->cond;
            if (self->scenarios_ != nullptr) {
                self->scenarios_->SetWeather(self->sim_weather_, self->sim_temp_c_);
                if (self->idle_director_) self->idle_director_->Scheduler().UpdateWeather(self->sim_weather_);
                const auto wid = deskbot::ScenarioIdForWeather(self->sim_weather_, self->sim_temp_c_);
                if (wid != deskbot::ScenarioId::kNone) {
                    self->scenarios_->PlayScenario(wid, 0, 22);
                }
            }
            self->RefreshActiveHighlights();
        }, LV_EVENT_CLICKED, &s_weather_ctxs[i]);

        weather_buttons_.push_back({kWeatherList[i], btn});
    }

    add_slider(scenarios_page_, "Ambient Temperature (-10..+45 C)", -10, 45, 26, &temp_value_label_, [](lv_event_t* e) {
        auto* self = static_cast<StudioPanel*>(lv_event_get_user_data(e));
        const int32_t v = lv_slider_get_value(static_cast<lv_obj_t*>(lv_event_get_target(e)));
        self->sim_temp_c_ = static_cast<int8_t>(v);
        if (self->scenarios_ != nullptr) {
            self->scenarios_->SetWeather(self->sim_weather_, self->sim_temp_c_);
                if (self->idle_director_) self->idle_director_->Scheduler().UpdateWeather(self->sim_weather_);
        }
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%d C", static_cast<int>(v));
        lv_label_set_text(self->temp_value_label_, buf);
    });
    lv_label_set_text(temp_value_label_, "26 C");

    // Auto-IDLE Director row
    lv_obj_t* idle_row = lv_obj_create(scenarios_page_);
    MakeStaticContainer(idle_row);
    lv_obj_set_size(idle_row, kWidth - 24, 30);
    lv_obj_set_flex_flow(idle_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(idle_row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t* idle_lbl = lv_label_create(idle_row);
    lv_label_set_text(idle_lbl, "Auto-IDLE [I]");
    lv_obj_set_style_text_font(idle_lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(idle_lbl, lv_color_hex(0xCDD7E8), 0);

    auto_idle_switch_ = lv_switch_create(idle_row);
    lv_obj_add_state(auto_idle_switch_, LV_STATE_CHECKED);
    lv_obj_add_event_cb(auto_idle_switch_, [](lv_event_t* e) {
        auto* self = static_cast<StudioPanel*>(lv_event_get_user_data(e));
        auto* sw = static_cast<lv_obj_t*>(lv_event_get_target(e));
        const bool en = lv_obj_has_state(sw, LV_STATE_CHECKED);
        if (self->idle_director_ != nullptr) {
            self->idle_director_->SetEnabled(en);
        }
    }, LV_EVENT_VALUE_CHANGED, this);

    lv_obj_t* idle_sfx_lbl = lv_label_create(idle_row);
    lv_label_set_text(idle_sfx_lbl, "Idle SFX");
    lv_obj_set_style_text_font(idle_sfx_lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(idle_sfx_lbl, lv_color_hex(0x4CF2FF), 0);

    idle_sfx_switch_ = lv_switch_create(idle_row);
    lv_obj_add_state(idle_sfx_switch_, LV_STATE_CHECKED);
    lv_obj_add_event_cb(idle_sfx_switch_, [](lv_event_t* e) {
        auto* self = static_cast<StudioPanel*>(lv_event_get_user_data(e));
        auto* sw = static_cast<lv_obj_t*>(lv_event_get_target(e));
        if (self->audio_ != nullptr) {
            self->audio_->SetIdleSfxEnabled(lv_obj_has_state(sw, LV_STATE_CHECKED));
        }
    }, LV_EVENT_VALUE_CHANGED, this);

    lv_obj_t* next_idle_btn = lv_button_create(idle_row);
    lv_obj_set_size(next_idle_btn, 134, 26);
    lv_obj_set_style_bg_color(next_idle_btn, lv_color_hex(0x1E6C8C), 0);
    lv_obj_set_style_pad_all(next_idle_btn, 0, 0);
    lv_obj_t* next_idle_lbl = lv_label_create(next_idle_btn);
    lv_label_set_text(next_idle_lbl, "Trigger Next IDLE [S]");
    lv_obj_set_style_text_font(next_idle_lbl, &lv_font_montserrat_12, 0);
    lv_obj_center(next_idle_lbl);
    lv_obj_add_event_cb(next_idle_btn, [](lv_event_t* e) {
        auto* self = static_cast<StudioPanel*>(lv_event_get_user_data(e));
        if (self->idle_director_ != nullptr && self->scenarios_ != nullptr) {
            self->idle_director_->TriggerNext(*self->scenarios_);
        }
        self->RefreshActiveHighlights();
    }, LV_EVENT_CLICKED, this);

    // =========================================================================
    // TAB 2: Music Detection, Beat PLL & 2-DOF Dance Studio Page
    // =========================================================================
    music_page_ = lv_obj_create(scr);
    MakeStaticContainer(music_page_);
    lv_obj_set_size(music_page_, kWidth - 24, 526);
    lv_obj_set_flex_flow(music_page_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(music_page_, 6, 0);

    lv_obj_t* m_src_hdr = lv_label_create(music_page_);
    lv_label_set_text(m_src_hdr, "Audio Input Source (Feeds Live 24->12 kHz FFT + Beat PLL)");
    lv_obj_set_style_text_font(m_src_hdr, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(m_src_hdr, lv_color_hex(0x9BA8C0), 0);

    lv_obj_t* m_src_row = lv_obj_create(music_page_);
    MakeStaticContainer(m_src_row);
    lv_obj_set_size(m_src_row, kWidth - 24, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(m_src_row, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_row(m_src_row, 4, 0);
    lv_obj_set_style_pad_column(m_src_row, 5, 0);

    struct SrcPreset {
        const char* label;
        MusicInputSource src;
        float bpm;
        deskbot::MusicVibe vibe;
    };
    static constexpr SrcPreset kSrcPresets[7] = {
        {"Off",              MusicInputSource::kOff,        120.0f, deskbot::MusicVibe::kNone},
        {"Live Mac Mic",     MusicInputSource::kMacMic,     120.0f, deskbot::MusicVibe::kNone},
        {"Synth Lo-Fi (82)", MusicInputSource::kSynthTrack,  82.0f, deskbot::MusicVibe::kLofiChill},
        {"Synth Pop (116)",  MusicInputSource::kSynthTrack, 116.0f, deskbot::MusicVibe::kPopGroove},
        {"Synth Party (134)",MusicInputSource::kSynthTrack, 134.0f, deskbot::MusicVibe::kNeonParty},
        {"Synth Disco (122)",MusicInputSource::kSynthTrack, 122.0f, deskbot::MusicVibe::kDiscoFunk},
        {"Synth Rock (148)", MusicInputSource::kSynthTrack, 148.0f, deskbot::MusicVibe::kRockEnergy},
    };
    static MusicSrcCtx s_src_ctxs[7];
    for (uint8_t i = 0; i < 7; ++i) {
        s_src_ctxs[i] = MusicSrcCtx{this, i, kSrcPresets[i].src, kSrcPresets[i].bpm, kSrcPresets[i].vibe};
        lv_obj_t* btn = lv_button_create(m_src_row);
        lv_obj_set_size(btn, (i < 2) ? 114 : 155, 26);
        lv_obj_set_style_radius(btn, 6, 0);
        lv_obj_set_style_bg_color(btn, lv_color_hex(0x232A3B), 0);
        lv_obj_set_style_border_width(btn, 1, 0);
        lv_obj_set_style_border_color(btn, lv_color_hex(0x323E57), 0);
        lv_obj_set_style_pad_all(btn, 0, 0);

        lv_obj_t* lbl = lv_label_create(btn);
        lv_label_set_text(lbl, kSrcPresets[i].label);
        lv_obj_set_style_text_font(lbl, &lv_font_montserrat_12, 0);
        lv_obj_center(lbl);

        lv_obj_add_event_cb(btn, [](lv_event_t* e) {
            auto* ctx = static_cast<MusicSrcCtx*>(lv_event_get_user_data(e));
            auto* self = ctx->panel;
            self->music_preset_idx_ = ctx->idx;
            if (self->music_in_ != nullptr) {
                if (ctx->src == MusicInputSource::kSynthTrack) {
                    self->music_in_->SetSynthPreset(ctx->bpm, ctx->vibe);
                }
                self->music_in_->SetSource(ctx->src);
            }
            if (self->music_az_ != nullptr && ctx->src == MusicInputSource::kOff) {
                self->music_az_->Reset();
            }
            self->RefreshActiveHighlights();
        }, LV_EVENT_CLICKED, &s_src_ctxs[i]);
        music_source_buttons_.push_back({i, btn});
    }

    lv_obj_t* m_sty_hdr = lv_label_create(music_page_);
    lv_label_set_text(m_sty_hdr, "Dance Choreography Style Override");
    lv_obj_set_style_text_font(m_sty_hdr, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(m_sty_hdr, lv_color_hex(0x9BA8C0), 0);

    lv_obj_t* m_sty_row = lv_obj_create(music_page_);
    MakeStaticContainer(m_sty_row);
    lv_obj_set_size(m_sty_row, kWidth - 24, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(m_sty_row, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_row(m_sty_row, 4, 0);
    lv_obj_set_style_pad_column(m_sty_row, 5, 0);

    static constexpr deskbot::DanceStyle kStyles[8] = {
        deskbot::DanceStyle::kAuto,
        deskbot::DanceStyle::kLofiSway,
        deskbot::DanceStyle::kPopBounce,
        deskbot::DanceStyle::kPartyFigure8,
        deskbot::DanceStyle::kFunkDoubleTap,
        deskbot::DanceStyle::kAcousticDrift,
        deskbot::DanceStyle::kWaltzGlide,
        deskbot::DanceStyle::kSwingSway,
    };
    static DanceStyleCtx s_style_ctxs[8];
    for (size_t i = 0; i < 8; ++i) {
        s_style_ctxs[i] = DanceStyleCtx{this, kStyles[i]};
        lv_obj_t* btn = lv_button_create(m_sty_row);
        lv_obj_set_size(btn, 62, 24);
        lv_obj_set_style_radius(btn, 6, 0);
        lv_obj_set_style_bg_color(btn, lv_color_hex(0x202736), 0);
        lv_obj_set_style_pad_all(btn, 0, 0);

        lv_obj_t* lbl = lv_label_create(btn);
        lv_label_set_text(lbl, kStyles[i] == deskbot::DanceStyle::kAuto ? "Beat Nod" : deskbot::DanceStyleToName(kStyles[i]));
        lv_obj_set_style_text_font(lbl, &lv_font_montserrat_12, 0);
        lv_obj_center(lbl);

        lv_obj_add_event_cb(btn, [](lv_event_t* e) {
            auto* ctx = static_cast<DanceStyleCtx*>(lv_event_get_user_data(e));
            auto* self = ctx->panel;
            self->music_cfg_.preferred_style = static_cast<uint8_t>(ctx->style);
            deskbot::FinalizeMusicConfig(self->music_cfg_);
            if (self->music_az_ != nullptr) self->music_az_->SetConfig(self->music_cfg_);
            if (self->dance_ != nullptr) self->dance_->SetConfig(self->music_cfg_);
            self->RefreshActiveHighlights();
        }, LV_EVENT_CLICKED, &s_style_ctxs[i]);
        dance_style_buttons_.push_back({kStyles[i], btn});
    }

    add_slider(music_page_, "Music Detection Sensitivity (%)", 0, 100, 60, &music_sens_label_, [](lv_event_t* e) {
        auto* self = static_cast<StudioPanel*>(lv_event_get_user_data(e));
        const int32_t v = lv_slider_get_value(static_cast<lv_obj_t*>(lv_event_get_target(e)));
        self->music_cfg_.sensitivity_pct = static_cast<uint8_t>(v);
        deskbot::FinalizeMusicConfig(self->music_cfg_);
        if (self->music_az_ != nullptr) self->music_az_->SetConfig(self->music_cfg_);
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%d%%", static_cast<int>(v));
        lv_label_set_text(self->music_sens_label_, buf);
    });
    lv_label_set_text(music_sens_label_, "60%");

    add_slider(music_page_, "Dance Motion Intensity (%)", 0, 100, 80, &music_int_label_, [](lv_event_t* e) {
        auto* self = static_cast<StudioPanel*>(lv_event_get_user_data(e));
        const int32_t v = lv_slider_get_value(static_cast<lv_obj_t*>(lv_event_get_target(e)));
        self->music_cfg_.dance_intensity_pct = static_cast<uint8_t>(v);
        deskbot::FinalizeMusicConfig(self->music_cfg_);
        if (self->dance_ != nullptr) self->dance_->SetConfig(self->music_cfg_);
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%d%%", static_cast<int>(v));
        lv_label_set_text(self->music_int_label_, buf);
    });
    lv_label_set_text(music_int_label_, "80%");

    add_slider(music_page_, "Synth Test Tempo (60..175 BPM)", 60, 175, 120, &music_bpm_label_, [](lv_event_t* e) {
        auto* self = static_cast<StudioPanel*>(lv_event_get_user_data(e));
        const int32_t v = lv_slider_get_value(static_cast<lv_obj_t*>(lv_event_get_target(e)));
        if (self->music_in_ != nullptr) {
            self->music_in_->SetSynthPreset(static_cast<float>(v), deskbot::MusicVibe::kPopGroove);
        }
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%d BPM", static_cast<int>(v));
        lv_label_set_text(self->music_bpm_label_, buf);
    });
    lv_label_set_text(music_bpm_label_, "120 BPM");

    lv_obj_t* m_sw_row = lv_obj_create(music_page_);
    MakeStaticContainer(m_sw_row);
    lv_obj_set_size(m_sw_row, kWidth - 24, 28);
    lv_obj_set_flex_flow(m_sw_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(m_sw_row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    auto make_m_switch = [&](const char* txt, bool init_on, lv_event_cb_t cb) {
        lv_obj_t* l = lv_label_create(m_sw_row);
        lv_label_set_text(l, txt);
        lv_obj_set_style_text_font(l, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(l, lv_color_hex(0xCDD7E8), 0);
        lv_obj_t* sw = lv_switch_create(m_sw_row);
        if (init_on) lv_obj_add_state(sw, LV_STATE_CHECKED);
        lv_obj_add_event_cb(sw, cb, LV_EVENT_VALUE_CHANGED, this);
    };

    make_m_switch("Auto Detect", true, [](lv_event_t* e) {
        auto* self = static_cast<StudioPanel*>(lv_event_get_user_data(e));
        const bool on = lv_obj_has_state(static_cast<lv_obj_t*>(lv_event_get_target(e)), LV_STATE_CHECKED);
        self->music_cfg_.auto_detect = on ? 1U : 0U;
        deskbot::FinalizeMusicConfig(self->music_cfg_);
        if (self->music_az_ != nullptr) self->music_az_->SetConfig(self->music_cfg_);
    });
    make_m_switch("Auto Dance", true, [](lv_event_t* e) {
        auto* self = static_cast<StudioPanel*>(lv_event_get_user_data(e));
        self->auto_dance_enabled_ = lv_obj_has_state(static_cast<lv_obj_t*>(lv_event_get_target(e)), LV_STATE_CHECKED);
    });
    make_m_switch("BPM Badge", true, [](lv_event_t* e) {
        auto* self = static_cast<StudioPanel*>(lv_event_get_user_data(e));
        const bool on = lv_obj_has_state(static_cast<lv_obj_t*>(lv_event_get_target(e)), LV_STATE_CHECKED);
        self->music_cfg_.show_bpm_badge = on ? 1U : 0U;
        deskbot::FinalizeMusicConfig(self->music_cfg_);
    });

    lv_obj_t* m_tel_box = lv_obj_create(music_page_);
    lv_obj_clear_flag(m_tel_box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(m_tel_box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(m_tel_box, kWidth - 24, 96);
    lv_obj_set_style_bg_color(m_tel_box, lv_color_hex(0x0E1118), 0);
    lv_obj_set_style_border_color(m_tel_box, lv_color_hex(0x283247), 0);
    lv_obj_set_style_border_width(m_tel_box, 1, 0);
    lv_obj_set_style_radius(m_tel_box, 8, 0);
    lv_obj_set_style_pad_all(m_tel_box, 6, 0);

    music_telemetry_label_ = lv_label_create(m_tel_box);
    lv_obj_set_style_text_font(music_telemetry_label_, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(music_telemetry_label_, lv_color_hex(0x4CF2FF), 0);
    lv_label_set_text(music_telemetry_label_, "Music DSP ready — select Live Mac Mic or Synth preset above.");

    // =========================================================================
    BuildSdPage(scr);

    // Bottom Live Telemetry Console Box (Always visible)
    // =========================================================================
    lv_obj_t* info_box = lv_obj_create(scr);
    lv_obj_clear_flag(info_box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(info_box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(info_box, kWidth - 24, 72);
    lv_obj_set_style_bg_color(info_box, lv_color_hex(0x0E1118), 0);
    lv_obj_set_style_border_color(info_box, lv_color_hex(0x283247), 0);
    lv_obj_set_style_border_width(info_box, 1, 0);
    lv_obj_set_style_radius(info_box, 8, 0);
    lv_obj_set_style_pad_all(info_box, 6, 0);

    telemetry_label_ = lv_label_create(info_box);
    lv_obj_set_style_text_font(telemetry_label_, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(telemetry_label_, lv_color_hex(0xA6F4C5), 0);
    lv_label_set_text(telemetry_label_, "Initializing telemetry...");

    SetActiveTab(0);
}

void StudioPanel::BuildSdPage(lv_obj_t* parent) {
    sd_page_ = lv_obj_create(parent);
    MakeStaticContainer(sd_page_);
    lv_obj_set_size(sd_page_, kWidth - 24, 526);
    lv_obj_set_flex_flow(sd_page_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(sd_page_, 6, 0);
    auto* heading = lv_label_create(sd_page_);
    lv_label_set_text(heading, "SD library - select a scenario, GIF or image");
    lv_obj_set_style_text_font(heading, &lv_font_montserrat_12, 0);

    auto* modes = lv_obj_create(sd_page_);
    MakeStaticContainer(modes);
    lv_obj_set_size(modes, kWidth - 24, 28);
    lv_obj_set_flex_flow(modes, LV_FLEX_FLOW_ROW);
    for (int mode = 0; mode < 3; ++mode) {
        auto* btn = lv_button_create(modes);
        sd_modes_[static_cast<size_t>(mode)] = btn;
        lv_obj_set_size(btn, 153, 27);
        lv_obj_set_user_data(btn, reinterpret_cast<void*>(static_cast<intptr_t>(mode)));
        auto* label = lv_label_create(btn);
        lv_label_set_text(label, mode == 0 ? "Scenarios" : mode == 1 ? "Media: foreground" : "Media: background");
        lv_obj_set_style_text_font(label, &lv_font_montserrat_12, 0);
        lv_obj_center(label);
        lv_obj_add_event_cb(btn, [](lv_event_t* e) {
            auto* self = static_cast<StudioPanel*>(lv_event_get_user_data(e));
            self->sd_mode_ = static_cast<int>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(lv_event_get_target_obj(e))));
            self->sd_page_index_ = 0;
            self->RefreshSdPage();
        }, LV_EVENT_CLICKED, this);
    }
    for (size_t row = 0; row < sd_rows_.size(); ++row) {
        auto* btn = lv_button_create(sd_page_);
        sd_rows_[row] = btn;
        lv_obj_set_size(btn, kWidth - 24, 29);
        lv_obj_set_style_pad_all(btn, 4, 0);
        lv_obj_set_style_bg_color(btn, lv_color_hex(0x232A3B), 0);
        lv_obj_set_style_radius(btn, 6, 0);
        lv_obj_set_user_data(btn, reinterpret_cast<void*>(row));
        auto* label = lv_label_create(btn);
        lv_obj_set_width(label, kWidth - 38);
        lv_obj_set_style_text_font(label, &lv_font_montserrat_12, 0);
        lv_label_set_long_mode(label, LV_LABEL_LONG_SCROLL_CIRCULAR);
        lv_obj_center(label);
        lv_obj_add_event_cb(btn, [](lv_event_t* e) {
            auto* self = static_cast<StudioPanel*>(lv_event_get_user_data(e));
            self->PlaySdRow(reinterpret_cast<size_t>(lv_obj_get_user_data(lv_event_get_target_obj(e))));
        }, LV_EVENT_CLICKED, this);
    }
    auto* nav = lv_obj_create(sd_page_);
    MakeStaticContainer(nav);
    lv_obj_set_size(nav, kWidth - 24, 29);
    lv_obj_set_flex_flow(nav, LV_FLEX_FLOW_ROW);
    for (int action = 0; action < 3; ++action) {
        auto* btn = lv_button_create(nav);
        lv_obj_set_size(btn, 153, 28);
        lv_obj_set_user_data(btn, reinterpret_cast<void*>(static_cast<intptr_t>(action)));
        auto* label = lv_label_create(btn);
        lv_label_set_text(label, action == 0 ? "Previous" : action == 1 ? "Next" : "Stop / clear media");
        lv_obj_set_style_text_font(label, &lv_font_montserrat_12, 0);
        lv_obj_center(label);
        lv_obj_add_event_cb(btn, [](lv_event_t* e) {
            auto* self = static_cast<StudioPanel*>(lv_event_get_user_data(e));
            const auto action = reinterpret_cast<intptr_t>(lv_obj_get_user_data(lv_event_get_target_obj(e)));
            if (action == 0 && self->sd_page_index_) --self->sd_page_index_;
            if (action == 1) ++self->sd_page_index_;
            if (action == 2) {
                self->scenarios_->StopScenario(true);
                if (self->sd_media_) self->sd_media_->HideAll();
                self->idle_director_->NotifyUserActivity();
            }
            self->RefreshSdPage();
        }, LV_EVENT_CLICKED, this);
    }
    sd_page_label_ = lv_label_create(sd_page_);
    lv_obj_set_style_text_font(sd_page_label_, &lv_font_montserrat_12, 0);
    sd_status_ = lv_label_create(sd_page_);
    lv_obj_set_width(sd_status_, kWidth - 24);
    lv_obj_set_style_text_font(sd_status_, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(sd_status_, lv_color_hex(0x4CF2FF), 0);
    RefreshSdPage();
}

void StudioPanel::RefreshSdPage() {
    if (!sd_page_label_) return;
    for (size_t i = 0; i < sd_modes_.size(); ++i) {
        lv_obj_set_style_bg_color(sd_modes_[i], lv_color_hex(i == static_cast<size_t>(sd_mode_) ? 0x0B7DA8 : 0x232A3B), 0);
    }
    size_t count = 0;
    if (sd_media_) for (const auto& entry : sd_media_->Entries()) if (entry.scenario == (sd_mode_ == 0)) ++count;
    const size_t pages = std::max<size_t>(1, (count + sd_rows_.size() - 1) / sd_rows_.size());
    sd_page_index_ = std::min(sd_page_index_, pages - 1);
    sd_entry_indices_.fill(SIZE_MAX);
    size_t match = 0;
    if (sd_media_) {
        const auto& entries = sd_media_->Entries();
        for (size_t i = 0; i < entries.size(); ++i) {
            if (entries[i].scenario != (sd_mode_ == 0)) continue;
            if (match >= sd_page_index_ * sd_rows_.size() && match < (sd_page_index_ + 1) * sd_rows_.size()) {
                const auto row = match % sd_rows_.size();
                sd_entry_indices_[row] = i;
                lv_label_set_text(lv_obj_get_child(sd_rows_[row], 0), entries[i].path.c_str());
            }
            ++match;
        }
    }
    for (size_t row = 0; row < sd_rows_.size(); ++row) SetVis(sd_rows_[row], sd_entry_indices_[row] != SIZE_MAX);
    lv_label_set_text_fmt(sd_page_label_, "%s | %zu files | page %zu / %zu", sd_mode_ == 0 ? "Scenarios" : sd_mode_ == 1 ? "Foreground" : "Background", count, sd_page_index_ + 1, pages);
    lv_label_set_text(sd_status_, sd_media_ ? sd_media_->Status() : "SD root not found. Launch with --sd-root <bundle-directory>.");
}

void StudioPanel::PlaySdRow(size_t row) {
    if (!sd_media_ || row >= sd_entry_indices_.size() || sd_entry_indices_[row] == SIZE_MAX) return;
    const auto& entry = sd_media_->Entries()[sd_entry_indices_[row]];
    idle_director_->NotifyUserActivity();
    // Direct media inspection should remain visible until explicitly stopped.
    idle_director_->SetEnabled(false);
    lv_obj_remove_state(auto_idle_switch_, LV_STATE_CHECKED);
    if (entry.scenario) sd_media_->PlayScenario(entry.path.c_str(), *scenarios_);
    else {
        scenarios_->StopScenario(true);
        sd_media_->Show(sd_mode_ == 2, entry.path.c_str());
    }
    RefreshSdPage();
}

void StudioPanel::ToggleEyeDemo() {
    eye_demo_enabled_ = !eye_demo_enabled_;
    if (!eye_demo_enabled_) {
        eyes_->StopEyeMotion();
        lv_label_set_text(eye_demo_button_label_, "Play eye demo [E]");
        lv_label_set_text(eye_demo_status_, "6 animations");
        return;
    }
    next_eye_demo_clip_ = 0;
    lv_label_set_text(eye_demo_button_label_, "Stop eye demo [E]");
    lv_label_set_text(eye_demo_status_, "Waiting for Idle");
    TickEyeDemo();
}

void StudioPanel::TickEyeDemo() {
    if (!eye_demo_enabled_) return;
    if (idle_director_) idle_director_->NotifyUserActivity();
    if (eyes_->GetDeviceState() != deskbot::DeviceUiState::kIdle ||
        (scenarios_ && (scenarios_->IsActive() || scenarios_->IsExternalMusicMode()))) {
        eyes_->StopEyeMotion();
        lv_label_set_text(eye_demo_status_, "Waiting for Idle");
        return;
    }
    if (eyes_->IsEyeMotionPlaying()) return;
    constexpr const char* labels[] = {"Curious orbit", "Focus glance", "Wake bloom",
                                      "Pour follow", "Playful tilt", "Surprise rebound"};
    const size_t index = next_eye_demo_clip_;
    if (eyes_->PlayEyeMotion(eyes_->EyeMotionName(index))) {
        lv_label_set_text_fmt(eye_demo_status_, "%u / %u   %s", static_cast<unsigned>(index + 1),
                              static_cast<unsigned>(eyes_->EyeMotionCount()),
                              index < sizeof(labels) / sizeof(*labels) ? labels[index] : eyes_->EyeMotionName(index));
        next_eye_demo_clip_ = (index + 1) % eyes_->EyeMotionCount();
    }
}

void StudioPanel::RefreshActiveHighlights() {
    if (tab_btn_0_ != nullptr && tab_btn_1_ != nullptr && tab_btn_2_ != nullptr) {
        lv_obj_set_style_bg_color(tab_btn_0_, lv_color_hex(active_tab_ == 0 ? 0x0B7DA8 : 0x202736), 0);
        lv_obj_set_style_bg_color(tab_btn_1_, lv_color_hex(active_tab_ == 1 ? 0x0B7DA8 : 0x202736), 0);
        lv_obj_set_style_bg_color(tab_btn_2_, lv_color_hex(active_tab_ == 2 ? 0x0B7DA8 : 0x202736), 0);
        lv_obj_set_style_bg_color(tab_btn_3_, lv_color_hex(active_tab_ == 3 ? 0x0B7DA8 : 0x202736), 0);
    }
    if (eyes_ != nullptr) {
        const auto active_emo = eyes_->GetEmotion();
        for (const auto& [emo, btn] : emotion_buttons_) {
            const bool active = (emo == active_emo);
            lv_obj_set_style_bg_color(btn, lv_color_hex(active ? 0x0B7DA8 : 0x232A3B), 0);
            lv_obj_set_style_border_color(btn, lv_color_hex(active ? 0x4CF2FF : 0x323E57), 0);
        }
        const auto active_state = eyes_->GetDeviceState();
        for (const auto& [st, btn] : state_buttons_) {
            const bool active = (st == active_state);
            lv_obj_set_style_bg_color(btn, lv_color_hex(active ? 0x1F8A68 : 0x202736), 0);
        }
    }
    if (scenarios_ != nullptr) {
        const auto* active_sc = scenarios_->GetActiveScenarioName();
        for (const auto& [sc, btn] : scenario_buttons_) {
            const bool active = (std::strcmp(sc,active_sc)==0);
            lv_obj_set_style_bg_color(btn, lv_color_hex(active ? 0x0B7DA8 : 0x232A3B), 0);
            lv_obj_set_style_border_color(btn, lv_color_hex(active ? 0x4CF2FF : 0x323E57), 0);
        }
    }
    for (const auto& [wc, btn] : weather_buttons_) {
        const bool active = (wc == sim_weather_);
        lv_obj_set_style_bg_color(btn, lv_color_hex(active ? 0x1F8A68 : 0x202736), 0);
    }
    for (const auto& [idx, btn] : music_source_buttons_) {
        const bool active = (idx == music_preset_idx_);
        lv_obj_set_style_bg_color(btn, lv_color_hex(active ? 0x0B7DA8 : 0x232A3B), 0);
        lv_obj_set_style_border_color(btn, lv_color_hex(active ? 0x4CF2FF : 0x323E57), 0);
    }
    const auto pref_st = static_cast<deskbot::DanceStyle>(music_cfg_.preferred_style);
    for (const auto& [st, btn] : dance_style_buttons_) {
        const bool active = (st == pref_st);
        lv_obj_set_style_bg_color(btn, lv_color_hex(active ? 0x1F8A68 : 0x202736), 0);
    }
}

void StudioPanel::UpdateTelemetry(uint32_t fps, const FlushStats& stats,
                                  const deskbot::MotionTelemetry& mot, float current_ma,
                                  bool /*debug_overlay*/) {
    if (sd_status_ && sd_media_ && active_tab_ == 3) {
        if (scenarios_ && scenarios_->IsActing()) {
            lv_label_set_text_fmt(sd_status_, "Acting: %s", scenarios_->GetActiveScenarioName());
        } else if (scenarios_ && !scenarios_->IsActive() &&
                   std::strncmp(sd_media_->Status(), "Playing: ", 9) == 0) {
            lv_label_set_text(sd_status_, "Acting finished. Select a performance to play again.");
        } else lv_label_set_text(sd_status_, sd_media_->Status());
    }
    if (telemetry_label_ == nullptr || eyes_ == nullptr) {
        return;
    }
    const char* scen_name = (scenarios_ != nullptr) ? scenarios_->GetActiveScenarioName() : "none";
    const char* w_name = (scenarios_ != nullptr)
                             ? deskbot::WeatherToName(scenarios_->GetWeatherCondition())
                             : "unknown";
    const int temp_c = (scenarios_ != nullptr) ? static_cast<int>(scenarios_->GetWeatherTempC()) : 26;

    char buf[340];
    std::snprintf(buf, sizeof(buf),
                  "FPS:%u | CO5300 2px:%s | Flushes/s:%u | UDP->MuJoCo:19876\n"
                  "Pan:%+5.1f (%4u us %s) | Tilt:%+5.1f (%4u us %s) | Est:%4.0fmA\n"
                  "Emo:%-10s | State:%-9s | Scen:%-16s | W:%s %dC",
                  fps,
                  stats.all_aligned_2px ? "PASS" : "FAIL",
                  stats.flushes_per_sec,
                  static_cast<double>(mot.pan_deg), mot.pan_pulse_us, mot.pan_attached ? "PWM" : "OFF",
                  static_cast<double>(mot.tilt_deg), mot.tilt_pulse_us, mot.tilt_attached ? "PWM" : "OFF",
                  static_cast<double>(current_ma),
                  deskbot::EmotionToName(eyes_->GetEmotion()),
                  deskbot::DeviceUiStateToName(eyes_->GetDeviceState()),
                  scen_name,
                  w_name,
                  temp_c);
    lv_label_set_text(telemetry_label_, buf);

    if (music_telemetry_label_ != nullptr && music_az_ != nullptr) {
        const auto& mf = music_az_->GetFrame();
        const float therm = (dance_ != nullptr) ? dance_->GetThermalScale() : 1.0f;
        const char* st_name = deskbot::MusicDetectStateToName(mf.state);
        const char* v_name = deskbot::MusicVibeToName(mf.vibe);
        const char* m_name = deskbot::TimeSignatureToName(mf.meter);
        const char* sub_name = deskbot::BeatSubdivisionToName(mf.subdivision);
        char mbuf[360];
        std::snprintf(mbuf, sizeof(mbuf),
                      "State:%-12s | Score:%.2f | BPM:%5.1f (Conf:%.2f)\n"
                      "Meter:%-4s(%.2f) Bar:%u/%u%s | Sub:%-4s(%.2f) | Vibe:%s\n"
                      "FoF:%.2f BB:%.2f | 5B:[%02d %02d %02d %02d %02d] | Therm:%3d%%\n"
                      "SFX:%s",
                      st_name,
                      static_cast<double>(mf.music_score),
                      static_cast<double>(mf.bpm),
                      static_cast<double>(mf.beat_conf),
                      m_name,
                      static_cast<double>(mf.meter_conf),
                      static_cast<unsigned>(mf.bar_beat + 1U),
                      static_cast<unsigned>(mf.beats_per_bar),
                      mf.is_downbeat ? "*" : " ",
                      sub_name,
                      static_cast<double>(mf.swing_ratio),
                      v_name,
                      static_cast<double>(mf.four_on_floor),
                      static_cast<double>(mf.backbeat),
                      static_cast<int>(mf.bands[0] * 99.0f),
                      static_cast<int>(mf.bands[1] * 99.0f),
                      static_cast<int>(mf.bands[2] * 99.0f),
                      static_cast<int>(mf.bands[3] * 99.0f),
                      static_cast<int>(mf.bands[4] * 99.0f),
                      static_cast<int>(therm * 100.0f),
                      (audio_ != nullptr && audio_->IsExternalMusicActive()) ? "MUTED (External Music)" : "Normal");
        lv_label_set_text(music_telemetry_label_, mbuf);
    }
}

void StudioPanel::RenderToSdl(SDL_Renderer* renderer) {
    if (renderer == nullptr || tex_ == nullptr) {
        return;
    }
    if (tex_dirty_) {
        SDL_UpdateTexture(tex_, nullptr, framebuffer_.data(), kWidth * static_cast<int>(sizeof(uint16_t)));
        tex_dirty_ = false;
    }
    const SDL_Rect dst{win_x_, win_y_, kWidth, kHeight};
    SDL_RenderCopy(renderer, tex_, nullptr, &dst);
}

} // namespace deskbot_sim
