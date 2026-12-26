#include <src/misc/cache/lv_cache.h>
#include "deskbot_nemo_ui.h"
#include "deskbot_nemo_qr.h"
#include "deskbot_phone_ui.h"

#include <nvs.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace deskbot_fw {

namespace {
constexpr const char* kActPrev = "prev";
constexpr const char* kActToggle = "toggle";
constexpr const char* kActNext = "next";
constexpr const char* kActClose = "close";
constexpr const char* kActStop = "stop";

constexpr int32_t kPillCompactW = 92;
constexpr int32_t kPillCompactH = 34;
constexpr int32_t kPillCompactR = 17;
constexpr int32_t kPillTopY = 44;
constexpr int32_t kMicDotSize = 12;
constexpr int32_t kMicDotGap = 8;

constexpr int32_t kMusicPillCompactW = 68;
constexpr int32_t kMusicPillCompactH = 26;
constexpr int32_t kMusicPillCompactR = 13;
constexpr int32_t kMusicPillW = 172;
constexpr int32_t kMusicPillH = 42;
constexpr int32_t kMusicPillR = 21;

constexpr const char* kIslandNvsNs = "deskbot_ui";
constexpr const char* kIslandNvsKey = "island_cfg";
constexpr uint32_t kIslandNvsMagic = 0x44495331U; // "DIS1"

struct IslandNvsBlob {
    uint32_t magic;
    DynamicIslandConfig cfg;
};

struct IslandGeom {
    int32_t w;
    int32_t h;
    int32_t r;
    int32_t badge;
    int32_t pad_x;
    int32_t text_x;
    int32_t text_w;
    int32_t text_h;
};

IslandGeom GetIslandGeom(uint8_t size_idx) {
    switch (size_idx) {
        case 0U: // compact (1 centered line)
            return {218, 52, 26, 32, 10, 50, 156, 34};
        case 2U: // large (up to 2 centered lines)
            return {272, 68, 34, 40, 14, 64, 192, 50};
        default: // normal (1, up to 2 centered lines)
            return {246, 60, 30, 36, 12, 56, 176, 46};
    }
}

struct MusicIslandGeom {
    int32_t w;
    int32_t h;
    int32_t r;
    int32_t badge;
    int32_t pad_x;
    int32_t text_x;
    int32_t text_w;
    int32_t eq_w;
};

MusicIslandGeom GetMusicIslandGeom(uint8_t size_idx) {
    switch (size_idx) {
        case 0U: // compact
            return {156, 38, 19, 22, 7, 34, 88, 18};
        case 2U: // large
            return {208, 52, 26, 30, 10, 46, 126, 22};
        default: // normal
            return {178, 44, 22, 26, 8, 40, 104, 20};
    }
}

struct AlertIslandGeom {
    int32_t w;
    int32_t h;
    int32_t r;
    int32_t badge;
    int32_t pad_x;
    int32_t text_x;
    int32_t text_w;
};

AlertIslandGeom GetAlertIslandGeom(uint8_t size_idx) {
    switch (size_idx) {
        case 0U: // compact
            return {212, 44, 22, 28, 8, 42, 158};
        case 2U: // large
            return {268, 60, 30, 36, 12, 54, 200};
        default: // normal
            return {240, 52, 26, 32, 10, 48, 180};
    }
}

struct IslandColors {
    uint32_t bg_rgb;
    lv_opa_t bg_opa;
    lv_opa_t border_opa;
    uint32_t text_rgb;
};

IslandColors GetIslandColors(uint8_t style_idx) {
    switch (style_idx) {
        case 1U: // gray
            return {0x363B46U, LV_OPA_COVER, LV_OPA_30, 0xFFFFFFU};
        case 2U: // dark
            return {0x14171FU, LV_OPA_90, LV_OPA_20, 0xFFFFFFU};
        default: // white (0) - bright contrast on black AMOLED
            return {0xF2F4F8U, LV_OPA_COVER, LV_OPA_50, 0x111318U};
    }
}

// Crisp solid Apple Music double-eighth-note silhouette (filled noteheads, straight stems, sloped beam).
void DrawAppleMusicNote(lv_layer_t* layer, int32_t cx, int32_t cy, float scale = 1.0f) {
    if (layer == nullptr) return;
    auto px = [scale](float v) -> int32_t {
        return static_cast<int32_t>(std::lround(v * scale));
    };

    lv_draw_rect_dsc_t rdsc;
    lv_draw_rect_dsc_init(&rdsc);
    rdsc.bg_color = lv_color_white();
    rdsc.bg_opa = LV_OPA_COVER;
    rdsc.border_width = 0;
    rdsc.radius = LV_RADIUS_CIRCLE;

    // Two solid noteheads (right sits slightly higher than left)
    lv_area_t head_l{cx + px(-6.0f), cy + px(2.0f), cx + px(-0.5f), cy + px(6.5f)};
    lv_area_t head_r{cx + px(1.0f), cy + px(0.5f), cx + px(6.5f), cy + px(5.0f)};
    lv_draw_rect(layer, &rdsc, &head_l);
    lv_draw_rect(layer, &rdsc, &head_r);

    // Two crisp vertical stems
    rdsc.radius = 0;
    lv_area_t stem_l{cx + px(-2.2f), cy + px(-4.5f), cx + px(-0.5f), cy + px(4.5f)};
    lv_area_t stem_r{cx + px(4.8f), cy + px(-6.2f), cx + px(6.5f), cy + px(3.0f)};
    lv_draw_rect(layer, &rdsc, &stem_l);
    lv_draw_rect(layer, &rdsc, &stem_r);

    // Thick ascending beam connecting the tops of both stems
    lv_draw_line_dsc_t ldsc;
    lv_draw_line_dsc_init(&ldsc);
    ldsc.color = lv_color_white();
    ldsc.opa = LV_OPA_COVER;
    ldsc.width = std::max<int32_t>(2, px(2.8f));
    ldsc.round_start = 1;
    ldsc.round_end = 1;
    ldsc.p1 = {static_cast<lv_value_precise_t>(cx + px(-1.4f)),
               static_cast<lv_value_precise_t>(cy + px(-4.2f))};
    ldsc.p2 = {static_cast<lv_value_precise_t>(cx + px(5.6f)),
               static_cast<lv_value_precise_t>(cy + px(-6.0f))};
    lv_draw_line(layer, &ldsc);
}
} // namespace



void DeskbotPhoneUi::SetNotifyStateCallback(NotifyStateCallback cb) {
    notify_state_cb_ = std::move(cb);
}

void DeskbotPhoneUi::SetIslandStateCallback(IslandStateCallback cb) {
    island_state_cb_ = std::move(cb);
}

DynamicIslandConfig DeskbotPhoneUi::SanitizeIslandConfig(DynamicIslandConfig cfg) {
    cfg.enabled = (cfg.enabled != 0U) ? 1U : 0U;
    if (cfg.style > 2U) cfg.style = 0U;
    if (cfg.size > 2U) cfg.size = 1U;
    cfg.music_island = (cfg.music_island != 0U) ? 1U : 0U;
    cfg.duration_ms = static_cast<uint16_t>(std::clamp<uint16_t>(cfg.duration_ms, 2000U, 12000U));
    return cfg;
}

DynamicIslandConfig DeskbotPhoneUi::LoadIslandConfigNvs() {
    DynamicIslandConfig defaults{};
    nvs_handle_t h = 0;
    if (nvs_open(kIslandNvsNs, NVS_READONLY, &h) != ESP_OK) {
        return defaults;
    }
    IslandNvsBlob blob{};
    size_t len = sizeof(blob);
    const esp_err_t err = nvs_get_blob(h, kIslandNvsKey, &blob, &len);
    nvs_close(h);
    if (err != ESP_OK || len != sizeof(blob) || blob.magic != kIslandNvsMagic) {
        return defaults;
    }
    return SanitizeIslandConfig(blob.cfg);
}

bool DeskbotPhoneUi::SaveIslandConfigNvs(const DynamicIslandConfig& raw_cfg) {
    nvs_handle_t h = 0;
    if (nvs_open(kIslandNvsNs, NVS_READWRITE, &h) != ESP_OK) {
        return false;
    }
    IslandNvsBlob blob{kIslandNvsMagic, SanitizeIslandConfig(raw_cfg)};
    const esp_err_t err = nvs_set_blob(h, kIslandNvsKey, &blob, sizeof(blob));
    const bool ok = (err == ESP_OK && nvs_commit(h) == ESP_OK);
    nvs_close(h);
    return ok;
}

void DeskbotPhoneUi::ApplyIslandConfig(const DynamicIslandConfig& cfg) {
    island_cfg_ = SanitizeIslandConfig(cfg);
    if (!island_cfg_.enabled) {
        if (notify_visible_) {
            DismissNotification();
        }
        if (alert_visible_ && alert_state_.ringing && !alert_detail_visible_) {
            ExpandAlertDetail();
        }
    }
    ApplyIslandThemeAndGeometry();
    SyncIslandVisibility();
}

NotifySvgId DeskbotPhoneUi::MediaSourceIconFromName(const char* source) {
    const auto icon = NotifySvgIdFromAppId(source);
    switch (icon) {
        case NotifySvgId::kSpotify:
        case NotifySvgId::kSoundCloud:
        case NotifySvgId::kYouTubeMusic:
        case NotifySvgId::kYouTube:
        case NotifySvgId::kTikTok:
            return icon;
        default:
            return NotifySvgId::kMusic;
    }
}

void DeskbotPhoneUi::Init(lv_obj_t* parent,
                          const lv_font_t* font_title,
                          const lv_font_t* font_body,
                          MediaControlCallback media_cb,
                          lv_obj_t* pairing_screen_root,
                          PairingActionCallback pairing_visibility_cb) {
    if (parent == nullptr) return;
    media_cb_ = std::move(media_cb);
    pair_visibility_cb_ = std::move(pairing_visibility_cb);

    // ---------------- 1. Nemo Now Playing Screen (466x466) ----------------
    media_root_ = lv_obj_create(parent);
    lv_obj_remove_style_all(media_root_);
    lv_obj_clear_flag(media_root_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(media_root_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(media_root_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_size(media_root_, 466, 466);
    lv_obj_set_pos(media_root_, 0, 0);
    lv_obj_set_style_bg_color(media_root_, lv_color_hex(nemo_ui::canvas), 0);
    lv_obj_set_style_bg_opa(media_root_, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(media_root_, MediaRootTouchCb, LV_EVENT_PRESSED, this);
    lv_obj_add_event_cb(media_root_, MediaRootTouchCb, LV_EVENT_PRESSING, this);
    lv_obj_add_event_cb(media_root_, MediaRootTouchCb, LV_EVENT_RELEASED, this);
    lv_obj_add_event_cb(media_root_, MediaRootTouchCb, LV_EVENT_PRESS_LOST, this);

    wash_ = lv_image_create(media_root_);
    lv_obj_remove_flag(wash_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(wash_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(wash_, LV_OBJ_FLAG_HIDDEN);
    media_arc_ = lv_arc_create(media_root_);
    lv_obj_set_size(media_arc_, 454, 454);
    lv_obj_center(media_arc_);
    lv_arc_set_rotation(media_arc_, 270);
    lv_arc_set_bg_angles(media_arc_, 0, 360);
    lv_arc_set_range(media_arc_, 0, 1000);
    lv_arc_set_value(media_arc_, 0);
    lv_obj_remove_style(media_arc_, nullptr, LV_PART_KNOB);
    lv_obj_clear_flag(media_arc_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(media_arc_, 4, LV_PART_MAIN);
    lv_obj_set_style_arc_width(media_arc_, 4, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(media_arc_, true, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(media_arc_, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_arc_opa(media_arc_, LV_OPA_20, LV_PART_MAIN);
    lv_obj_set_style_arc_color(media_arc_, lv_color_hex(nemo_ui::accent), LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(media_arc_, LV_OPA_90, LV_PART_INDICATOR);

    // Subtle glassmorphic circular close button at top
    media_close_btn_ = lv_btn_create(media_root_);
    lv_obj_remove_style_all(media_close_btn_);
    lv_obj_add_flag(media_close_btn_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(media_close_btn_, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_set_size(media_close_btn_, 48, 48);
    lv_obj_align(media_close_btn_, LV_ALIGN_TOP_MID, 0, 18);
    lv_obj_set_style_radius(media_close_btn_, 24, 0);
    lv_obj_set_style_bg_color(media_close_btn_, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(media_close_btn_, LV_OPA_10, 0);
    lv_obj_set_style_bg_opa(media_close_btn_, LV_OPA_30, LV_STATE_PRESSED);
    lv_obj_set_style_border_width(media_close_btn_, 1, 0);
    lv_obj_set_style_border_color(media_close_btn_, lv_color_white(), 0);
    lv_obj_set_style_border_opa(media_close_btn_, LV_OPA_20, 0);
    lv_obj_set_user_data(media_close_btn_, const_cast<char*>(kActClose));
    lv_obj_add_event_cb(media_close_btn_, MediaCloseClickCb, LV_EVENT_CLICKED, this);
    lv_obj_add_event_cb(media_close_btn_, MediaBtnDrawCb, LV_EVENT_DRAW_MAIN, this);

    // Keep the source icon separate from the small animated equalizer.
    media_app_badge_ = lv_obj_create(media_root_);
    lv_obj_remove_style_all(media_app_badge_);
    lv_obj_clear_flag(media_app_badge_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(media_app_badge_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(media_app_badge_, 42, 42);
    lv_obj_align(media_app_badge_, LV_ALIGN_TOP_MID, 0, 83);
    lv_obj_set_style_radius(media_app_badge_, 13, 0);
    lv_obj_set_style_bg_color(media_app_badge_, lv_color_hex(nemo_ui::highlight), 0);
    lv_obj_set_style_bg_grad_color(media_app_badge_, lv_color_hex(nemo_ui::accent), 0);
    lv_obj_set_style_bg_grad_dir(media_app_badge_, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(media_app_badge_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(media_app_badge_, 1, 0);
    lv_obj_set_style_border_color(media_app_badge_, lv_color_white(), 0);
    lv_obj_set_style_border_opa(media_app_badge_, LV_OPA_20, 0);
    lv_obj_add_event_cb(media_app_badge_, MediaAppBadgeDrawCb, LV_EVENT_DRAW_MAIN, this);

    media_eq_ = lv_obj_create(media_root_);
    lv_obj_remove_style_all(media_eq_);
    lv_obj_clear_flag(media_eq_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(media_eq_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(media_eq_, 44, 18);
    lv_obj_align(media_eq_, LV_ALIGN_TOP_MID, 0, 137);
    lv_obj_add_event_cb(media_eq_, MusicIslandEqDrawCb, LV_EVENT_DRAW_MAIN, this);

    media_title_lbl_ = lv_label_create(media_root_);
    if (font_title != nullptr) lv_obj_set_style_text_font(media_title_lbl_, font_title, 0);
    lv_obj_set_width(media_title_lbl_, 336);
    lv_obj_set_style_text_align(media_title_lbl_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(media_title_lbl_, lv_color_white(), 0);
    lv_obj_set_style_text_opa(media_title_lbl_, LV_OPA_COVER, 0);
    lv_label_set_long_mode(media_title_lbl_, LV_LABEL_LONG_DOT);
    lv_label_set_text(media_title_lbl_, "Đang phát");
    lv_obj_align(media_title_lbl_, LV_ALIGN_CENTER, 0, -48);

    media_artist_lbl_ = lv_label_create(media_root_);
    if (font_body != nullptr) lv_obj_set_style_text_font(media_artist_lbl_, font_body, 0);
    lv_obj_set_width(media_artist_lbl_, 300);
    lv_obj_set_style_text_align(media_artist_lbl_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(media_artist_lbl_, lv_color_white(), 0);
    lv_obj_set_style_text_opa(media_artist_lbl_, LV_OPA_70, 0);
    lv_label_set_long_mode(media_artist_lbl_, LV_LABEL_LONG_DOT);
    lv_label_set_text(media_artist_lbl_, "");
    lv_obj_align(media_artist_lbl_, LV_ALIGN_CENTER, 0, -10);

    media_time_lbl_ = lv_label_create(media_root_);
    if (font_body != nullptr) lv_obj_set_style_text_font(media_time_lbl_, font_body, 0);
    lv_obj_set_style_text_color(media_time_lbl_, lv_color_hex(nemo_ui::highlight), 0);
    lv_obj_set_style_text_opa(media_time_lbl_, LV_OPA_80, 0);
    lv_label_set_text(media_time_lbl_, "00:00 / 00:00");
    lv_obj_align(media_time_lbl_, LV_ALIGN_CENTER, 0, 22);

    auto make_media_btn = [this](int32_t x_off, int32_t y_off, int32_t sz,
                                 lv_opa_t bg_opa, lv_opa_t press_opa, lv_opa_t border_opa,
                                 const char* action) -> lv_obj_t* {
        lv_obj_t* btn = lv_btn_create(media_root_);
        lv_obj_remove_style_all(btn);
        lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(btn, LV_OBJ_FLAG_EVENT_BUBBLE);
        lv_obj_set_size(btn, sz, sz);
        lv_obj_set_style_radius(btn, sz / 2, 0);
        lv_obj_set_style_bg_color(btn, lv_color_white(), 0);
        lv_obj_set_style_bg_opa(btn, bg_opa, 0);
        lv_obj_set_style_bg_opa(btn, press_opa, LV_STATE_PRESSED);
        lv_obj_set_style_border_width(btn, 1, 0);
        lv_obj_set_style_border_color(btn, lv_color_white(), 0);
        lv_obj_set_style_border_opa(btn, border_opa, 0);
        lv_obj_set_style_shadow_width(btn, 0, 0);
        lv_obj_align(btn, LV_ALIGN_BOTTOM_MID, x_off, y_off);
        lv_obj_set_user_data(btn, const_cast<char*>(action));
        lv_obj_add_event_cb(btn, MediaActionClickCb, LV_EVENT_CLICKED, this);
        lv_obj_add_event_cb(btn, MediaBtnDrawCb, LV_EVENT_DRAW_MAIN, this);
        return btn;
    };
    media_prev_btn_ = make_media_btn(-98, -92, 62, LV_OPA_10, LV_OPA_30, LV_OPA_20, kActPrev);
    media_play_btn_ = make_media_btn(0, -81, 84, LV_OPA_COVER, LV_OPA_COVER, LV_OPA_TRANSP, kActToggle);
    media_next_btn_ = make_media_btn(98, -92, 62, LV_OPA_10, LV_OPA_30, LV_OPA_20, kActNext);
    lv_obj_set_style_bg_color(media_play_btn_, lv_color_hex(nemo_ui::accent), 0);
    lv_obj_set_style_bg_color(media_play_btn_, lv_color_hex(nemo_ui::highlight), LV_STATE_PRESSED);
    grip_ = nemo_ui::Grip(media_root_);
    title_font_ = lyric_font_ = font_title;
    auto make_text = [&](const lv_font_t* font, int width, int y, uint32_t color) {
        auto* label = lv_label_create(media_root_);
        lv_label_set_text(label, "");
        lv_obj_set_width(label, width);
        lv_obj_set_style_text_font(label, font, 0);
        lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(label, LV_ALIGN_CENTER, 0, y-233);
        return label;
    };
    current_line_ = make_text(font_title, 362, 207, 0xFFFFFF);
    next_line_ = make_text(font_title, 312, 294, 0xABB0B9);
    lv_label_set_long_mode(next_line_, LV_LABEL_LONG_DOT);
    lv_obj_set_height(next_line_, 54);
    remaining_ = make_text(font_body, 80, 334, 0xD1D5DB);
    lv_obj_align(remaining_, LV_ALIGN_CENTER, 100, 101);
    cover_ = lv_image_create(media_root_);
    lv_obj_remove_flag(cover_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(cover_, LV_OBJ_FLAG_HIDDEN);
    lyric_toggle_ = lv_button_create(media_root_);
    nemo_ui::Button(lyric_toggle_);
    lv_obj_set_size(lyric_toggle_, 90, 46);
    lv_obj_set_style_radius(lyric_toggle_, 23, 0);
    lv_obj_align(lyric_toggle_, LV_ALIGN_TOP_MID, 36, 20);
    lv_obj_align(media_close_btn_, LV_ALIGN_TOP_MID, -42, 19);
    auto* caption = lv_label_create(lyric_toggle_);
    lv_obj_set_style_text_font(caption, font_body, 0);
    lv_label_set_text(caption, "Lời bài hát");
    lv_obj_center(caption);
    lv_obj_add_event_cb(lyric_toggle_, [](lv_event_t* e) {
        auto* ui = static_cast<DeskbotPhoneUi*>(lv_event_get_user_data(e));
        ui->SetLyricsEnabled(!ui->LyricsEnabled());
        if (ui->lyrics_changed_) ui->lyrics_changed_(ui->LyricsEnabled());
    }, LV_EVENT_SHORT_CLICKED, this);

    media_stop_btn_ = lv_button_create(media_root_);
    nemo_ui::Button(media_stop_btn_);
    lv_obj_add_flag(media_stop_btn_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_size(media_stop_btn_, 102, 46);
    lv_obj_set_style_radius(media_stop_btn_, 23, 0);
    lv_obj_set_style_bg_color(media_stop_btn_, lv_color_hex(0xFF453A), 0);
    lv_obj_set_style_bg_color(media_stop_btn_, lv_color_hex(0xFF6961), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(media_stop_btn_, LV_OPA_COVER, 0);
    lv_obj_align(media_stop_btn_, LV_ALIGN_TOP_MID, 42, 20);
    auto* stop_caption = lv_label_create(media_stop_btn_);
    if (font_body != nullptr) lv_obj_set_style_text_font(stop_caption, font_body, 0);
    lv_obj_set_style_text_color(stop_caption, lv_color_white(), 0);
    lv_label_set_text(stop_caption, "Dừng nhạc");
    lv_obj_center(stop_caption);
    lv_obj_add_event_cb(media_stop_btn_, MediaStopClickCb, LV_EVENT_CLICKED, this);

    LayoutPlayer();

    // ---------------- 2. Apple Dynamic Island Notification Pill ----------------
    island_cfg_ = LoadIslandConfigNvs();
    const IslandGeom g = GetIslandGeom(island_cfg_.size);
    const IslandColors col = GetIslandColors(island_cfg_.style);

    notify_card_ = lv_obj_create(parent);
    lv_obj_remove_style_all(notify_card_);
    lv_obj_clear_flag(notify_card_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(notify_card_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(notify_card_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_size(notify_card_, kPillCompactW, kPillCompactH);
    lv_obj_align(notify_card_, LV_ALIGN_TOP_MID, 0, kPillTopY);
    lv_obj_set_style_bg_color(notify_card_, lv_color_hex(col.bg_rgb), 0);
    lv_obj_set_style_bg_opa(notify_card_, col.bg_opa, 0);
    lv_obj_set_style_radius(notify_card_, kPillCompactR, 0);
    lv_obj_set_style_border_width(notify_card_, 1, 0);
    lv_obj_set_style_border_color(notify_card_, lv_color_white(), 0);
    lv_obj_set_style_border_opa(notify_card_, col.border_opa, 0);
    lv_obj_add_event_cb(notify_card_, NotifyCardClickCb, LV_EVENT_CLICKED, this);

    notify_content_ = lv_obj_create(notify_card_);
    lv_obj_remove_style_all(notify_content_);
    lv_obj_clear_flag(notify_content_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(notify_content_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(notify_content_, g.w, g.h);
    lv_obj_center(notify_content_);
    lv_obj_set_style_opa(notify_content_, LV_OPA_TRANSP, 0);

    notify_badge_ = lv_obj_create(notify_content_);
    lv_obj_remove_style_all(notify_badge_);
    lv_obj_clear_flag(notify_badge_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(notify_badge_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(notify_badge_, g.badge, g.badge);
    lv_obj_align(notify_badge_, LV_ALIGN_LEFT_MID, g.pad_x, 0);
    lv_obj_set_style_radius(notify_badge_, g.badge / 2, 0);
    lv_obj_set_style_bg_color(notify_badge_, lv_color_hex(0x26D9FF), 0);
    lv_obj_set_style_bg_opa(notify_badge_, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(notify_badge_, NotifyBadgeDrawCb, LV_EVENT_DRAW_MAIN, this);

    notify_body_lbl_ = lv_label_create(notify_content_);
    if (font_body != nullptr) lv_obj_set_style_text_font(notify_body_lbl_, font_body, 0);
    lv_obj_set_width(notify_body_lbl_, g.text_w);
    lv_obj_set_height(notify_body_lbl_, LV_SIZE_CONTENT);
    lv_label_set_long_mode(notify_body_lbl_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_color(notify_body_lbl_, lv_color_hex(col.text_rgb), 0);
    lv_obj_align(notify_body_lbl_, LV_ALIGN_LEFT_MID, g.text_x, 0);
    lv_label_set_text(notify_body_lbl_, "");

    // ---------------- 2b. Minimized Dynamic Island Music Pill ----------------
    const MusicIslandGeom mg = GetMusicIslandGeom(island_cfg_.size);
    const AlertIslandGeom ag = GetAlertIslandGeom(island_cfg_.size);

    music_island_ = lv_obj_create(parent);
    lv_obj_remove_style_all(music_island_);
    lv_obj_clear_flag(music_island_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(music_island_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(music_island_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_size(music_island_, kMusicPillCompactW, kMusicPillCompactH);
    lv_obj_align(music_island_, LV_ALIGN_TOP_MID, 0, kPillTopY);
    lv_obj_set_style_bg_color(music_island_, lv_color_hex(col.bg_rgb), 0);
    lv_obj_set_style_bg_opa(music_island_, col.bg_opa, 0);
    lv_obj_set_style_radius(music_island_, kMusicPillCompactR, 0);
    lv_obj_set_style_border_width(music_island_, 1, 0);
    lv_obj_set_style_border_color(music_island_, lv_color_white(), 0);
    lv_obj_set_style_border_opa(music_island_, col.border_opa, 0);
    lv_obj_add_event_cb(music_island_, MusicIslandClickCb, LV_EVENT_CLICKED, this);

    music_island_content_ = lv_obj_create(music_island_);
    lv_obj_remove_style_all(music_island_content_);
    lv_obj_clear_flag(music_island_content_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(music_island_content_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(music_island_content_, mg.w, mg.h);
    lv_obj_center(music_island_content_);
    lv_obj_set_style_opa(music_island_content_, LV_OPA_TRANSP, 0);

    music_island_badge_ = lv_obj_create(music_island_content_);
    lv_obj_remove_style_all(music_island_badge_);
    lv_obj_clear_flag(music_island_badge_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(music_island_badge_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(music_island_badge_, mg.badge, mg.badge);
    lv_obj_align(music_island_badge_, LV_ALIGN_LEFT_MID, mg.pad_x, 0);
    lv_obj_set_style_radius(music_island_badge_, mg.badge / 3, 0);
    lv_obj_set_style_bg_color(music_island_badge_, lv_color_hex(nemo_ui::highlight), 0);
    lv_obj_set_style_bg_grad_color(music_island_badge_, lv_color_hex(nemo_ui::accent), 0);
    lv_obj_set_style_bg_grad_dir(music_island_badge_, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(music_island_badge_, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(music_island_badge_, MusicIslandBadgeDrawCb, LV_EVENT_DRAW_MAIN, this);

    music_island_title_ = lv_label_create(music_island_content_);
    if (font_body != nullptr) lv_obj_set_style_text_font(music_island_title_, font_body, 0);
    lv_obj_set_width(music_island_title_, mg.text_w);
    lv_obj_set_style_text_align(music_island_title_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(music_island_title_, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_set_style_text_color(music_island_title_, lv_color_hex(col.text_rgb), 0);
    lv_obj_align(music_island_title_, LV_ALIGN_LEFT_MID, mg.text_x, 0);
    lv_label_set_text(music_island_title_, "Now Playing");

    music_island_eq_ = lv_obj_create(music_island_content_);
    lv_obj_remove_style_all(music_island_eq_);
    lv_obj_clear_flag(music_island_eq_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(music_island_eq_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(music_island_eq_, mg.eq_w, 16);
    lv_obj_align(music_island_eq_, LV_ALIGN_RIGHT_MID, -mg.pad_x, 0);
    lv_obj_add_event_cb(music_island_eq_, MusicIslandEqDrawCb, LV_EVENT_DRAW_MAIN, this);

    // ---------------- 2c. Alert Dynamic Island Pill + Detail Card ----------------
    alert_pill_ = lv_obj_create(parent);
    lv_obj_remove_style_all(alert_pill_);
    lv_obj_clear_flag(alert_pill_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(alert_pill_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(alert_pill_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_size(alert_pill_, ag.w, ag.h);
    lv_obj_align(alert_pill_, LV_ALIGN_TOP_MID, 0, kPillTopY);
    lv_obj_set_style_bg_color(alert_pill_, lv_color_hex(col.bg_rgb), 0);
    lv_obj_set_style_bg_opa(alert_pill_, col.bg_opa, 0);
    lv_obj_set_style_radius(alert_pill_, ag.r, 0);
    lv_obj_set_style_border_width(alert_pill_, 2, 0);
    lv_obj_set_style_border_color(alert_pill_, lv_color_hex(0xFF9F0A), 0);
    lv_obj_set_style_border_opa(alert_pill_, LV_OPA_80, 0);
    lv_obj_add_event_cb(alert_pill_, AlertPillClickCb, LV_EVENT_CLICKED, this);

    alert_pill_badge_ = lv_obj_create(alert_pill_);
    lv_obj_remove_style_all(alert_pill_badge_);
    lv_obj_clear_flag(alert_pill_badge_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(alert_pill_badge_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(alert_pill_badge_, ag.badge, ag.badge);
    lv_obj_align(alert_pill_badge_, LV_ALIGN_LEFT_MID, ag.pad_x, 0);
    lv_obj_set_style_radius(alert_pill_badge_, ag.badge / 2, 0);
    lv_obj_set_style_bg_color(alert_pill_badge_, lv_color_hex(0xFF9F0A), 0);
    lv_obj_set_style_bg_opa(alert_pill_badge_, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(alert_pill_badge_, AlertBadgeDrawCb, LV_EVENT_DRAW_MAIN, this);

    alert_pill_lbl_ = lv_label_create(alert_pill_);
    if (font_body != nullptr) lv_obj_set_style_text_font(alert_pill_lbl_, font_body, 0);
    lv_obj_set_width(alert_pill_lbl_, ag.text_w);
    lv_label_set_long_mode(alert_pill_lbl_, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_set_style_text_color(alert_pill_lbl_, lv_color_hex(col.text_rgb), 0);
    lv_obj_align(alert_pill_lbl_, LV_ALIGN_LEFT_MID, ag.text_x, 0);
    lv_label_set_text(alert_pill_lbl_, "");

    alert_detail_root_ = lv_obj_create(parent);
    lv_obj_remove_style_all(alert_detail_root_);
    lv_obj_clear_flag(alert_detail_root_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(alert_detail_root_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(alert_detail_root_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_size(alert_detail_root_, 466, 466);
    lv_obj_set_pos(alert_detail_root_, 0, 0);
    lv_obj_set_style_bg_color(alert_detail_root_, lv_color_hex(nemo_ui::canvas), 0);
    lv_obj_set_style_bg_opa(alert_detail_root_, LV_OPA_COVER, 0);

    lv_obj_t* alert_close_btn = lv_btn_create(alert_detail_root_);
    lv_obj_remove_style_all(alert_close_btn);
    lv_obj_add_flag(alert_close_btn, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(alert_close_btn, 48, 48);
    lv_obj_align(alert_close_btn, LV_ALIGN_TOP_MID, 0, 18);
    lv_obj_set_style_radius(alert_close_btn, 24, 0);
    lv_obj_set_style_bg_color(alert_close_btn, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(alert_close_btn, LV_OPA_10, 0);
    lv_obj_set_style_bg_opa(alert_close_btn, LV_OPA_30, LV_STATE_PRESSED);
    lv_obj_set_style_border_width(alert_close_btn, 1, 0);
    lv_obj_set_style_border_color(alert_close_btn, lv_color_white(), 0);
    lv_obj_set_style_border_opa(alert_close_btn, LV_OPA_20, 0);
    lv_obj_set_user_data(alert_close_btn, const_cast<char*>(kActClose));
    lv_obj_add_event_cb(alert_close_btn, AlertDetailCloseClickCb, LV_EVENT_CLICKED, this);
    lv_obj_add_event_cb(alert_close_btn, MediaBtnDrawCb, LV_EVENT_DRAW_MAIN, this);

    alert_detail_badge_ = lv_obj_create(alert_detail_root_);
    lv_obj_remove_style_all(alert_detail_badge_);
    lv_obj_clear_flag(alert_detail_badge_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(alert_detail_badge_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(alert_detail_badge_, 48, 48);
    lv_obj_align(alert_detail_badge_, LV_ALIGN_TOP_MID, 0, 82);
    lv_obj_set_style_radius(alert_detail_badge_, 24, 0);
    lv_obj_set_style_bg_color(alert_detail_badge_, lv_color_hex(0xFF453A), 0);
    lv_obj_set_style_bg_opa(alert_detail_badge_, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(alert_detail_badge_, AlertBadgeDrawCb, LV_EVENT_DRAW_MAIN, this);

    alert_detail_cat_lbl_ = lv_label_create(alert_detail_root_);
    if (font_body != nullptr) lv_obj_set_style_text_font(alert_detail_cat_lbl_, font_body, 0);
    lv_obj_set_style_text_color(alert_detail_cat_lbl_, lv_color_hex(0xFF9F0A), 0);
    lv_obj_set_style_text_letter_space(alert_detail_cat_lbl_, 2, 0);
    lv_label_set_text(alert_detail_cat_lbl_, "THÔNG BÁO");
    lv_obj_align(alert_detail_cat_lbl_, LV_ALIGN_TOP_MID, 0, 140);

    alert_detail_time_lbl_ = lv_label_create(alert_detail_root_);
    if (font_title != nullptr) lv_obj_set_style_text_font(alert_detail_time_lbl_, font_title, 0);
    lv_obj_set_style_text_color(alert_detail_time_lbl_, lv_color_white(), 0);
    lv_label_set_text(alert_detail_time_lbl_, "");
    lv_obj_align(alert_detail_time_lbl_, LV_ALIGN_TOP_MID, 0, 170);

    alert_detail_title_lbl_ = lv_label_create(alert_detail_root_);
    if (font_title != nullptr) lv_obj_set_style_text_font(alert_detail_title_lbl_, font_title, 0);
    lv_obj_set_width(alert_detail_title_lbl_, 328);
    lv_obj_set_style_text_align(alert_detail_title_lbl_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(alert_detail_title_lbl_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_color(alert_detail_title_lbl_, lv_color_white(), 0);
    lv_label_set_text(alert_detail_title_lbl_, "");
    lv_obj_align(alert_detail_title_lbl_, LV_ALIGN_TOP_MID, 0, 212);

    alert_detail_body_lbl_ = lv_label_create(alert_detail_root_);
    if (font_body != nullptr) lv_obj_set_style_text_font(alert_detail_body_lbl_, font_body, 0);
    lv_obj_set_width(alert_detail_body_lbl_, 316);
    lv_obj_set_style_text_align(alert_detail_body_lbl_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(alert_detail_body_lbl_, LV_LABEL_LONG_DOT);
    lv_obj_set_height(alert_detail_body_lbl_, 52);
    lv_obj_set_style_text_color(alert_detail_body_lbl_, lv_color_hex(nemo_ui::muted), 0);
    lv_label_set_text(alert_detail_body_lbl_, "");
    lv_obj_align(alert_detail_body_lbl_, LV_ALIGN_TOP_MID, 0, 256);

    alert_dismiss_btn_ = lv_button_create(alert_detail_root_);
    nemo_ui::Button(alert_dismiss_btn_);
    lv_obj_set_size(alert_dismiss_btn_, 164, 52);
    lv_obj_set_style_radius(alert_dismiss_btn_, 26, 0);
    lv_obj_set_style_bg_color(alert_dismiss_btn_, lv_color_hex(0xFF453A), 0);
    lv_obj_set_style_bg_color(alert_dismiss_btn_, lv_color_hex(0xFF6961), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(alert_dismiss_btn_, LV_OPA_COVER, 0);
    lv_obj_align(alert_dismiss_btn_, LV_ALIGN_TOP_MID, 0, 326);
    alert_dismiss_lbl_ = lv_label_create(alert_dismiss_btn_);
    if (font_body != nullptr) lv_obj_set_style_text_font(alert_dismiss_lbl_, font_body, 0);
    lv_obj_set_style_text_color(alert_dismiss_lbl_, lv_color_white(), 0);
    lv_label_set_text(alert_dismiss_lbl_, "Tắt chuông");
    lv_obj_center(alert_dismiss_lbl_);
    lv_obj_add_event_cb(alert_dismiss_btn_, AlertDismissClickCb, LV_EVENT_CLICKED, this);

    alert_snooze_btn_ = lv_button_create(alert_detail_root_);
    nemo_ui::Button(alert_snooze_btn_);
    lv_obj_add_flag(alert_snooze_btn_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_size(alert_snooze_btn_, 132, 46);
    lv_obj_set_style_radius(alert_snooze_btn_, 23, 0);
    lv_obj_set_style_bg_color(alert_snooze_btn_, lv_color_hex(nemo_ui::control), 0);
    lv_obj_set_style_border_width(alert_snooze_btn_, 1, 0);
    lv_obj_set_style_border_color(alert_snooze_btn_, lv_color_hex(nemo_ui::edge), 0);
    lv_obj_align(alert_snooze_btn_, LV_ALIGN_TOP_MID, 76, 329);
    auto* snooze_lbl = lv_label_create(alert_snooze_btn_);
    if (font_body != nullptr) lv_obj_set_style_text_font(snooze_lbl, font_body, 0);
    lv_obj_set_style_text_color(snooze_lbl, lv_color_white(), 0);
    lv_label_set_text(snooze_lbl, "Báo lại 5p");
    lv_obj_center(snooze_lbl);
    lv_obj_add_event_cb(alert_snooze_btn_, AlertSnoozeClickCb, LV_EVENT_CLICKED, this);

    ota_card_ = lv_obj_create(parent);
    lv_obj_remove_style_all(ota_card_);
    lv_obj_clear_flag(ota_card_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(ota_card_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(ota_card_, 272, 68);
    lv_obj_align(ota_card_, LV_ALIGN_TOP_MID, 0, kPillTopY);
    lv_obj_set_style_bg_color(ota_card_, lv_color_hex(0x14171F), 0);
    lv_obj_set_style_bg_opa(ota_card_, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(ota_card_, 34, 0);
    lv_obj_set_style_border_color(ota_card_, lv_color_hex(0x39404B), 0);
    lv_obj_set_style_border_width(ota_card_, 1, 0);
    ota_label_ = lv_label_create(ota_card_);
    lv_obj_set_style_text_color(ota_label_, lv_color_white(), 0);
    if (font_body) lv_obj_set_style_text_font(ota_label_, font_body, 0);
    lv_obj_align(ota_label_, LV_ALIGN_TOP_MID, 0, 10);
    ota_bar_ = lv_bar_create(ota_card_);
    lv_obj_remove_style_all(ota_bar_);
    lv_obj_set_size(ota_bar_, 210, 8);
    lv_obj_align(ota_bar_, LV_ALIGN_BOTTOM_MID, 0, -11);
    lv_obj_set_style_bg_color(ota_bar_, lv_color_hex(0x39404B), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(ota_bar_, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(ota_bar_, 4, LV_PART_MAIN);
    lv_obj_set_style_bg_color(ota_bar_, lv_color_hex(0x26D9FF), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(ota_bar_, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_radius(ota_bar_, 4, LV_PART_INDICATOR);
    lv_bar_set_range(ota_bar_, 0, 100);
    lv_obj_add_flag(ota_card_, LV_OBJ_FLAG_HIDDEN);

    // Persistent setup island. The code remains legible above the boot greeting.
    activation_card_ = lv_obj_create(parent);
    lv_obj_remove_style_all(activation_card_);
    lv_obj_clear_flag(activation_card_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(activation_card_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(activation_card_, 238, 78);
    lv_obj_align(activation_card_, LV_ALIGN_TOP_MID, 0, kPillTopY);
    lv_obj_set_style_bg_color(activation_card_, lv_color_hex(0x14171F), 0);
    lv_obj_set_style_bg_opa(activation_card_, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(activation_card_, 39, 0);
    lv_obj_set_style_border_color(activation_card_, lv_color_hex(0x26D9FF), 0);
    lv_obj_set_style_border_width(activation_card_, 1, 0);
    auto* activation_title = lv_label_create(activation_card_);
    if (font_body) lv_obj_set_style_text_font(activation_title, font_body, 0);
    lv_obj_set_style_text_color(activation_title, lv_color_white(), 0);
    lv_label_set_text(activation_title, "Kích hoạt XiaoZhi");
    lv_obj_align(activation_title, LV_ALIGN_TOP_MID, 0, 10);
    activation_code_label_ = lv_label_create(activation_card_);
    if (font_title) lv_obj_set_style_text_font(activation_code_label_, font_title, 0);
    lv_obj_set_style_text_color(activation_code_label_, lv_color_hex(0x26D9FF), 0);
    lv_obj_set_style_text_letter_space(activation_code_label_, 5, 0);
    lv_obj_align(activation_code_label_, LV_ALIGN_BOTTOM_MID, 0, -11);
    lv_obj_add_flag(activation_card_, LV_OBJ_FLAG_HIDDEN);

    // Keep the voice-chat indicator separate so it never changes capsule layout.
    voice_mic_dot_ = lv_obj_create(parent);
    lv_obj_remove_style_all(voice_mic_dot_);
    lv_obj_clear_flag(voice_mic_dot_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(voice_mic_dot_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(voice_mic_dot_, kMicDotSize, kMicDotSize);
    lv_obj_set_style_radius(voice_mic_dot_, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(voice_mic_dot_, lv_color_hex(0x30D158), 0);
    lv_obj_set_style_bg_opa(voice_mic_dot_, LV_OPA_COVER, 0);
    lv_obj_add_flag(voice_mic_dot_, LV_OBJ_FLAG_HIDDEN);

    // ---------------- 3. App Nemo QR & 6-Char Pairing Screen (466x466) ----------------
    lv_obj_t* pair_parent = pairing_screen_root ? pairing_screen_root : parent;
    pair_root_ = lv_obj_create(pair_parent);
    lv_obj_remove_style_all(pair_root_);
    lv_obj_clear_flag(pair_root_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(pair_root_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(pair_root_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_size(pair_root_, 466, 466);
    lv_obj_set_pos(pair_root_, 0, 0);
    lv_obj_set_style_bg_color(pair_root_, lv_color_hex(nemo_ui::canvas), 0);
    lv_obj_set_style_bg_opa(pair_root_, LV_OPA_COVER, 0);

    lv_obj_t* pair_title = lv_label_create(pair_root_);
    if (font_title != nullptr) lv_obj_set_style_text_font(pair_title, font_title, 0);
    lv_obj_set_style_text_color(pair_title, lv_color_white(), 0);
    lv_label_set_text(pair_title, "Ghép với Nemo");
    lv_obj_align(pair_title, LV_ALIGN_TOP_MID, 0, 24);

    pair_dev_lbl_ = lv_label_create(pair_root_);
    if (font_body != nullptr) lv_obj_set_style_text_font(pair_dev_lbl_, font_body, 0);
    lv_obj_set_style_text_color(pair_dev_lbl_, lv_color_hex(nemo_ui::highlight), 0);
    lv_obj_set_width(pair_dev_lbl_, 276);
    lv_label_set_long_mode(pair_dev_lbl_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(pair_dev_lbl_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(pair_dev_lbl_, "Thiết bị: ---");
    lv_obj_align(pair_dev_lbl_, LV_ALIGN_TOP_MID, 0, 52);

    // Mode 1: QR Card + Code subtitle
    pair_qr_box_ = lv_obj_create(pair_root_);
    lv_obj_remove_style_all(pair_qr_box_);
    lv_obj_clear_flag(pair_qr_box_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(pair_qr_box_, 200, 200);
    lv_obj_set_pos(pair_qr_box_, (466 - 200) / 2, 76);
    lv_obj_set_style_bg_color(pair_qr_box_, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(pair_qr_box_, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(pair_qr_box_, 14, 0);

    pair_qr_ = lv_obj_create(pair_qr_box_);
    lv_obj_remove_style_all(pair_qr_);
    lv_obj_clear_flag(pair_qr_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(pair_qr_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(pair_qr_, 200, 200);
    lv_obj_center(pair_qr_);
    lv_obj_add_event_cb(pair_qr_, PairQrDrawCb, LV_EVENT_DRAW_MAIN, this);

    pair_qr_code_lbl_ = lv_label_create(pair_root_);
    if (font_title != nullptr) lv_obj_set_style_text_font(pair_qr_code_lbl_, font_title, 0);
    lv_obj_set_style_text_color(pair_qr_code_lbl_, lv_color_hex(nemo_ui::highlight), 0);
    lv_obj_set_style_text_letter_space(pair_qr_code_lbl_, 2, 0);
    lv_label_set_text(pair_qr_code_lbl_, "Mã: ------");
    lv_obj_align(pair_qr_code_lbl_, LV_ALIGN_TOP_MID, 0, 282);

    pair_qr_hint_lbl_ = lv_label_create(pair_root_);
    if (font_body != nullptr) lv_obj_set_style_text_font(pair_qr_hint_lbl_, font_body, 0);
    lv_obj_set_width(pair_qr_hint_lbl_, 350);
    lv_obj_set_style_text_align(pair_qr_hint_lbl_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(pair_qr_hint_lbl_, lv_color_hex(nemo_ui::muted), 0);
    lv_label_set_text(pair_qr_hint_lbl_, "Quét QR hoặc nhập mã trong Nemo");
    lv_obj_align(pair_qr_hint_lbl_, LV_ALIGN_TOP_MID, 0, 314);

    // Mode 2: High-contrast 6-char Big Code Card
    pair_big_box_ = lv_obj_create(pair_root_);
    lv_obj_remove_style_all(pair_big_box_);
    lv_obj_clear_flag(pair_big_box_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(pair_big_box_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_size(pair_big_box_, 320, 118);
    lv_obj_set_pos(pair_big_box_, (466 - 320) / 2, 118);
    lv_obj_set_style_bg_color(pair_big_box_, lv_color_hex(nemo_ui::card), 0);
    lv_obj_set_style_bg_opa(pair_big_box_, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(pair_big_box_, 20, 0);
    lv_obj_set_style_border_width(pair_big_box_, 2, 0);
    lv_obj_set_style_border_color(pair_big_box_, lv_color_hex(nemo_ui::accent), 0);

    pair_big_code_lbl_ = lv_label_create(pair_big_box_);
    if (font_title != nullptr) lv_obj_set_style_text_font(pair_big_code_lbl_, font_title, 0);
    lv_obj_set_style_text_color(pair_big_code_lbl_, lv_color_white(), 0);
    lv_obj_set_style_text_letter_space(pair_big_code_lbl_, 5, 0);
    lv_label_set_text(pair_big_code_lbl_, "- - - - - -");
    lv_obj_center(pair_big_code_lbl_);

    pair_big_hint_lbl_ = lv_label_create(pair_root_);
    if (font_body != nullptr) lv_obj_set_style_text_font(pair_big_hint_lbl_, font_body, 0);
    lv_obj_add_flag(pair_big_hint_lbl_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_width(pair_big_hint_lbl_, 320);
    lv_obj_set_style_text_align(pair_big_hint_lbl_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(pair_big_hint_lbl_, lv_color_hex(nemo_ui::muted), 0);
    lv_label_set_text(pair_big_hint_lbl_, "Nhập mã này trong ứng dụng Nemo");
    lv_obj_align(pair_big_hint_lbl_, LV_ALIGN_TOP_MID, 0, 252);

    // Loading / Error centered label
    pair_status_lbl_ = lv_label_create(pair_root_);
    if (font_body != nullptr) lv_obj_set_style_text_font(pair_status_lbl_, font_body, 0);
    lv_obj_add_flag(pair_status_lbl_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_width(pair_status_lbl_, 320);
    lv_obj_set_style_text_align(pair_status_lbl_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(pair_status_lbl_, lv_color_hex(nemo_ui::warn), 0);
    lv_label_set_text(pair_status_lbl_, "Đang tạo mã ghép...");
    lv_obj_align(pair_status_lbl_, LV_ALIGN_CENTER, 0, -14);

    // Bottom action row (y=346..390, total width 298px centered in round screen)
    auto make_pair_btn = [this, font_body](int32_t x, int32_t w, const char* txt, uint32_t bg, uint32_t border,
                                           lv_event_cb_t cb, lv_obj_t** out_lbl) -> lv_obj_t* {
        lv_obj_t* btn = lv_btn_create(pair_root_);
        nemo_ui::Button(btn);
        lv_obj_set_size(btn, w, 48);
        lv_obj_set_pos(btn, x, 352);
        lv_obj_set_style_radius(btn, 22, 0);
        lv_obj_set_style_bg_color(btn, lv_color_hex(bg), 0);
        if (bg == nemo_ui::accent) lv_obj_set_style_bg_color(btn, lv_color_hex(nemo_ui::highlight), LV_STATE_PRESSED);
        lv_obj_set_style_border_width(btn, 1, 0);
        lv_obj_set_style_border_color(btn, lv_color_hex(border), 0);
        lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, this);
        lv_obj_t* lbl = lv_label_create(btn);
        if (font_body != nullptr) lv_obj_set_style_text_font(lbl, font_body, 0);
        lv_obj_set_style_text_color(lbl, bg == nemo_ui::accent ? lv_color_hex(nemo_ui::ink) : lv_color_white(), 0);
        lv_label_set_text(lbl, txt);
        lv_obj_center(lbl);
        if (out_lbl != nullptr) *out_lbl = lbl;
        return btn;
    };
    pair_mode_btn_ = make_pair_btn(84, 96, "Xem mã", nemo_ui::card, nemo_ui::edge, PairToggleModeClickCb, &pair_mode_lbl_);
    pair_refresh_btn_ = make_pair_btn(188, 96, "Đổi mã", nemo_ui::accent, nemo_ui::highlight, PairRefreshClickCb, nullptr);
    make_pair_btn(292, 90, "Đóng", nemo_ui::control, nemo_ui::edge, PairCloseClickCb, nullptr);

    pair_timeout_timer_ = lv_timer_create(PairTimeoutTimerCb, 600000U, this);
    if (pair_timeout_timer_ != nullptr) {
        lv_timer_pause(pair_timeout_timer_);
    }
}

DeskbotPhoneUi::~DeskbotPhoneUi() {
    if (backdrop_) lv_image_cache_drop(&backdrop_->image);
    if (pixels_) lv_image_cache_drop(&artwork_);
    std::free(backdrop_);
    std::free(lyrics_);
    std::free(pixels_);
    if (notify_card_ != nullptr) {
        lv_anim_delete(notify_card_, nullptr);
    }
    if (notify_content_ != nullptr) {
        lv_anim_delete(notify_content_, nullptr);
    }
    if (music_island_ != nullptr) {
        lv_anim_delete(music_island_, nullptr);
    }
    if (music_island_content_ != nullptr) {
        lv_anim_delete(music_island_content_, nullptr);
    }
    if (pair_timeout_timer_ != nullptr) {
        lv_timer_delete(pair_timeout_timer_);
        pair_timeout_timer_ = nullptr;
    }
}

void DeskbotPhoneUi::EnqueueNotification(const PhoneNotificationMsg& msg) {
    if (!island_cfg_.enabled) return;
    const uint32_t now_ms = lv_tick_get();
    if (!notify_visible_) {
        ShowNotificationSlot(msg, now_ms, false);
        return;
    }
    if (queue_count_ >= kNotifyQueueCapacity) {
        queue_head_ = (queue_head_ + 1U) % kNotifyQueueCapacity;
        queue_count_--;
    }
    const size_t tail = (queue_head_ + queue_count_) % kNotifyQueueCapacity;
    notify_queue_[tail] = msg;
    queue_count_++;
}

void DeskbotPhoneUi::LayoutNotifyBodyLabel() {
    if (notify_body_lbl_ == nullptr) return;
    const IslandGeom g = GetIslandGeom(island_cfg_.size);
    const lv_font_t* font = lv_obj_get_style_text_font(notify_body_lbl_, LV_PART_MAIN);
    const int32_t line_h = font ? std::max<int32_t>(1, lv_font_get_line_height(font)) : 20;
    const int32_t line_space = lv_obj_get_style_text_line_space(notify_body_lbl_, LV_PART_MAIN);
    const int32_t stride = std::max<int32_t>(1, line_h + line_space);

    int32_t max_lines = (g.text_h >= line_h) ? (1 + (g.text_h - line_h) / stride) : 1;
    max_lines = std::clamp<int32_t>(max_lines, 1, 2);
    const int32_t max_snapped_h = line_h + (max_lines - 1) * stride;

    // Measure wrapped height first, then snap box height to exact whole lines so LV_LABEL_LONG_DOT
    // leaves zero empty partial-line padding underneath (which previously pushed 1-line text upward).
    lv_obj_set_width(notify_body_lbl_, g.text_w);
    lv_obj_set_height(notify_body_lbl_, LV_SIZE_CONTENT);
    lv_obj_update_layout(notify_body_lbl_);

    const int32_t content_h = lv_obj_get_height(notify_body_lbl_);
    if (content_h > max_snapped_h) {
        lv_obj_set_height(notify_body_lbl_, max_snapped_h);
    } else if (content_h <= line_h) {
        lv_obj_set_height(notify_body_lbl_, line_h);
    }
    lv_obj_align(notify_body_lbl_, LV_ALIGN_LEFT_MID, g.text_x, 0);
}

void DeskbotPhoneUi::ApplyIslandThemeAndGeometry() {
    const IslandGeom g = GetIslandGeom(island_cfg_.size);
    const MusicIslandGeom mg = GetMusicIslandGeom(island_cfg_.size);
    const AlertIslandGeom ag = GetAlertIslandGeom(island_cfg_.size);
    const IslandColors col = GetIslandColors(island_cfg_.style);

    if (notify_card_ != nullptr) {
        lv_obj_set_style_bg_color(notify_card_, lv_color_hex(col.bg_rgb), 0);
        lv_obj_set_style_bg_opa(notify_card_, col.bg_opa, 0);
        lv_obj_set_style_border_opa(notify_card_, col.border_opa, 0);
        if (notify_visible_ && !notify_animating_out_) {
            lv_obj_set_size(notify_card_, g.w, g.h);
            lv_obj_set_style_radius(notify_card_, g.r, 0);
            lv_obj_align(notify_card_, LV_ALIGN_TOP_MID, 0, kPillTopY);
        }
    }
    if (notify_content_ != nullptr) {
        lv_obj_set_size(notify_content_, g.w, g.h);
        lv_obj_center(notify_content_);
    }
    if (notify_badge_ != nullptr) {
        lv_obj_set_size(notify_badge_, g.badge, g.badge);
        lv_obj_align(notify_badge_, LV_ALIGN_LEFT_MID, g.pad_x, 0);
        lv_obj_set_style_radius(notify_badge_, g.badge / 2, 0);
        lv_obj_invalidate(notify_badge_);
    }
    if (notify_body_lbl_ != nullptr) {
        lv_obj_set_style_text_color(notify_body_lbl_, lv_color_hex(col.text_rgb), 0);
        LayoutNotifyBodyLabel();
    }

    if (music_island_ != nullptr) {
        lv_obj_set_style_bg_color(music_island_, lv_color_hex(col.bg_rgb), 0);
        lv_obj_set_style_bg_opa(music_island_, col.bg_opa, 0);
        lv_obj_set_style_border_opa(music_island_, col.border_opa, 0);
        if (music_island_visible_ && !music_island_animating_out_) {
            lv_obj_set_size(music_island_, mg.w, mg.h);
            lv_obj_set_style_radius(music_island_, mg.r, 0);
            lv_obj_align(music_island_, LV_ALIGN_TOP_MID, 0, kPillTopY);
        }
    }
    if (music_island_content_ != nullptr) {
        lv_obj_set_size(music_island_content_, mg.w, mg.h);
        lv_obj_center(music_island_content_);
    }
    if (music_island_badge_ != nullptr) {
        lv_obj_set_size(music_island_badge_, mg.badge, mg.badge);
        lv_obj_align(music_island_badge_, LV_ALIGN_LEFT_MID, mg.pad_x, 0);
        lv_obj_set_style_radius(music_island_badge_, mg.badge / 3, 0);
        lv_obj_invalidate(music_island_badge_);
    }
    if (music_island_title_ != nullptr) {
        lv_obj_set_width(music_island_title_, mg.text_w);
        lv_obj_set_style_text_color(music_island_title_, lv_color_hex(col.text_rgb), 0);
        lv_obj_align(music_island_title_, LV_ALIGN_LEFT_MID, mg.text_x, 0);
    }
    if (music_island_eq_ != nullptr) {
        lv_obj_set_size(music_island_eq_, mg.eq_w, 16);
        lv_obj_align(music_island_eq_, LV_ALIGN_RIGHT_MID, -mg.pad_x, 0);
        lv_obj_invalidate(music_island_eq_);
    }

    if (alert_pill_ != nullptr) {
        lv_obj_set_style_bg_color(alert_pill_, lv_color_hex(col.bg_rgb), 0);
        lv_obj_set_style_bg_opa(alert_pill_, col.bg_opa, 0);
        lv_obj_set_style_border_color(
            alert_pill_,
            lv_color_hex(alert_visible_ ? AlertAccentColor(alert_state_.kind) : 0xFF9F0AU),
            0);
        lv_obj_set_style_border_opa(alert_pill_, LV_OPA_80, 0);
        lv_obj_set_size(alert_pill_, ag.w, ag.h);
        lv_obj_set_style_radius(alert_pill_, ag.r, 0);
        lv_obj_align(alert_pill_, LV_ALIGN_TOP_MID, 0, kPillTopY);
    }
    if (alert_pill_badge_ != nullptr) {
        lv_obj_set_size(alert_pill_badge_, ag.badge, ag.badge);
        lv_obj_align(alert_pill_badge_, LV_ALIGN_LEFT_MID, ag.pad_x, 0);
        lv_obj_set_style_radius(alert_pill_badge_, ag.badge / 2, 0);
        lv_obj_invalidate(alert_pill_badge_);
    }
    if (alert_pill_lbl_ != nullptr) {
        lv_obj_set_width(alert_pill_lbl_, ag.text_w);
        lv_obj_set_style_text_color(alert_pill_lbl_, lv_color_hex(col.text_rgb), 0);
        lv_obj_align(alert_pill_lbl_, LV_ALIGN_LEFT_MID, ag.text_x, 0);
    }
}

void DeskbotPhoneUi::MusicIslandCollapseDoneCb(lv_anim_t* a) {
    auto* self = static_cast<DeskbotPhoneUi*>(lv_anim_get_user_data(a));
    if (self != nullptr && !self->music_island_visible_ && self->music_island_animating_out_) {
        self->music_island_animating_out_ = false;
        if (self->music_island_ != nullptr) {
            lv_obj_add_flag(self->music_island_, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

void DeskbotPhoneUi::StartMusicIslandExpand() {
    if (music_island_ == nullptr) return;
    lv_anim_delete(music_island_, nullptr);
    if (music_island_content_ != nullptr) {
        lv_anim_delete(music_island_content_, nullptr);
    }

    const int32_t start_w = music_island_animating_out_ ? lv_obj_get_width(music_island_) : kMusicPillCompactW;
    const int32_t start_h = music_island_animating_out_ ? lv_obj_get_height(music_island_) : kMusicPillCompactH;
    const int32_t start_r = music_island_animating_out_
                                ? static_cast<int32_t>(lv_obj_get_style_radius(music_island_, LV_PART_MAIN))
                                : kMusicPillCompactR;
    music_island_animating_out_ = false;
    music_island_visible_ = true;

    lv_obj_set_size(music_island_, start_w, start_h);
    lv_obj_set_style_radius(music_island_, start_r, 0);
    lv_obj_align(music_island_, LV_ALIGN_TOP_MID, 0, kPillTopY);
    if (music_island_content_ != nullptr) {
        lv_obj_set_style_opa(music_island_content_, LV_OPA_TRANSP, 0);
    }
    lv_obj_clear_flag(music_island_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(music_island_);

    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, music_island_);
    lv_anim_set_duration(&a, 320);
    lv_anim_set_path_cb(&a, lv_anim_path_overshoot);

    const MusicIslandGeom mg = GetMusicIslandGeom(island_cfg_.size);
    lv_anim_set_values(&a, start_w, mg.w);
    lv_anim_set_exec_cb(&a, NotifyPillAnimWidthCb);
    lv_anim_start(&a);

    lv_anim_set_values(&a, start_h, mg.h);
    lv_anim_set_exec_cb(&a, NotifyPillAnimHeightCb);
    lv_anim_start(&a);

    lv_anim_set_values(&a, start_r, mg.r);
    lv_anim_set_exec_cb(&a, NotifyPillAnimRadiusCb);
    lv_anim_start(&a);

    if (music_island_content_ != nullptr) {
        lv_anim_t ao;
        lv_anim_init(&ao);
        lv_anim_set_var(&ao, music_island_content_);
        lv_anim_set_values(&ao, LV_OPA_TRANSP, LV_OPA_COVER);
        lv_anim_set_delay(&ao, 70);
        lv_anim_set_duration(&ao, 180);
        lv_anim_set_path_cb(&ao, lv_anim_path_ease_out);
        lv_anim_set_exec_cb(&ao, NotifyPillAnimOpaCb);
        lv_anim_start(&ao);
    }
}

void DeskbotPhoneUi::StartMusicIslandCollapse(bool immediate) {
    if (music_island_ == nullptr) return;
    lv_anim_delete(music_island_, nullptr);
    if (music_island_content_ != nullptr) {
        lv_anim_delete(music_island_content_, nullptr);
    }
    if (immediate) {
        music_island_visible_ = false;
        music_island_animating_out_ = false;
        lv_obj_add_flag(music_island_, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    if (!music_island_visible_ && !music_island_animating_out_) {
        lv_obj_add_flag(music_island_, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    music_island_visible_ = false;
    music_island_animating_out_ = true;

    const int32_t cur_w = lv_obj_get_width(music_island_);
    const int32_t cur_h = lv_obj_get_height(music_island_);
    const int32_t cur_r = static_cast<int32_t>(lv_obj_get_style_radius(music_island_, LV_PART_MAIN));

    if (music_island_content_ != nullptr) {
        lv_anim_t ao;
        lv_anim_init(&ao);
        lv_anim_set_var(&ao, music_island_content_);
        lv_anim_set_values(&ao,
                           static_cast<int32_t>(lv_obj_get_style_opa(music_island_content_, LV_PART_MAIN)),
                           LV_OPA_TRANSP);
        lv_anim_set_duration(&ao, 90);
        lv_anim_set_path_cb(&ao, lv_anim_path_ease_in);
        lv_anim_set_exec_cb(&ao, NotifyPillAnimOpaCb);
        lv_anim_start(&ao);
    }

    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, music_island_);
    lv_anim_set_duration(&a, 210);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in);

    lv_anim_set_values(&a, cur_h, kMusicPillCompactH);
    lv_anim_set_exec_cb(&a, NotifyPillAnimHeightCb);
    lv_anim_start(&a);

    lv_anim_set_values(&a, cur_r, kMusicPillCompactR);
    lv_anim_set_exec_cb(&a, NotifyPillAnimRadiusCb);
    lv_anim_start(&a);

    lv_anim_set_values(&a, cur_w, kMusicPillCompactW);
    lv_anim_set_exec_cb(&a, NotifyPillAnimWidthCb);
    lv_anim_set_user_data(&a, this);
    lv_anim_set_completed_cb(&a, MusicIslandCollapseDoneCb);
    lv_anim_start(&a);
}

void DeskbotPhoneUi::SyncIslandVisibility() {
    uint8_t mode = 0U;
    const bool show_alert_pill = alert_visible_ && !alert_detail_visible_ &&
                                 island_cfg_.enabled != 0U &&
                                 !ota_visible_ && !activation_visible_ && !pair_visible_;
    if (alert_pill_ != nullptr) {
        lv_obj_set_flag(alert_pill_, LV_OBJ_FLAG_HIDDEN, !show_alert_pill);
        if (show_alert_pill) {
            lv_obj_move_foreground(alert_pill_);
        }
    }
    const bool show_music_pill = (!activation_visible_ && !ota_visible_ && !show_alert_pill &&
                                  !alert_detail_visible_ && !notify_visible_ && !notify_animating_out_) &&
                                 media_state_.active && (media_state_.playing || media_state_.local_sd) &&
                                 !media_fullscreen_ && island_cfg_.enabled && island_cfg_.music_island &&
                                 !pair_visible_;
    if (show_music_pill) {
        if (!music_island_visible_ || music_island_animating_out_) {
            StartMusicIslandExpand();
        } else if (music_island_ != nullptr) {
            lv_obj_move_foreground(music_island_);
        }
    } else {
        const bool immediate = (activation_visible_ || ota_visible_ || show_alert_pill ||
                                alert_detail_visible_ || notify_visible_ || media_fullscreen_ || pair_visible_);
        StartMusicIslandCollapse(immediate);
    }
    if (ota_visible_ || activation_visible_ || show_alert_pill || notify_visible_) {
        mode = 2U;
    } else if (show_music_pill) {
        mode = 1U;
    }
    if (island_state_cb_) {
        island_state_cb_(mode);
    } else if (notify_state_cb_) {
        notify_state_cb_(notify_visible_ || show_alert_pill);
    }
}

void DeskbotPhoneUi::NotifyPillAnimWidthCb(void* var, int32_t v) {
    auto* obj = static_cast<lv_obj_t*>(var);
    if (obj != nullptr) {
        lv_obj_set_width(obj, v);
        lv_obj_align(obj, LV_ALIGN_TOP_MID, 0, kPillTopY);
    }
}

void DeskbotPhoneUi::NotifyPillAnimHeightCb(void* var, int32_t v) {
    auto* obj = static_cast<lv_obj_t*>(var);
    if (obj != nullptr) {
        lv_obj_set_height(obj, v);
    }
}

void DeskbotPhoneUi::NotifyPillAnimRadiusCb(void* var, int32_t v) {
    auto* obj = static_cast<lv_obj_t*>(var);
    if (obj != nullptr) {
        lv_obj_set_style_radius(obj, v, 0);
    }
}

void DeskbotPhoneUi::NotifyPillAnimOpaCb(void* var, int32_t v) {
    auto* obj = static_cast<lv_obj_t*>(var);
    if (obj != nullptr) {
        lv_obj_set_style_opa(obj, static_cast<lv_opa_t>(std::clamp<int32_t>(v, 0, 255)), 0);
    }
}

void DeskbotPhoneUi::NotifyCollapseDoneCb(lv_anim_t* a) {
    auto* self = static_cast<DeskbotPhoneUi*>(lv_anim_get_user_data(a));
    if (self != nullptr && !self->notify_visible_ && self->notify_animating_out_) {
        self->notify_animating_out_ = false;
        if (self->notify_card_ != nullptr) {
            lv_obj_add_flag(self->notify_card_, LV_OBJ_FLAG_HIDDEN);
        }
        self->SyncIslandVisibility();
    }
}

void DeskbotPhoneUi::StartDynamicIslandExpand(bool pulse_only) {
    if (notify_card_ == nullptr) return;
    lv_anim_delete(notify_card_, nullptr);
    if (notify_content_ != nullptr) {
        lv_anim_delete(notify_content_, nullptr);
    }

    const IslandGeom g = GetIslandGeom(island_cfg_.size);
    if (pulse_only) {
        lv_anim_t aw;
        lv_anim_init(&aw);
        lv_anim_set_var(&aw, notify_card_);
        lv_anim_set_values(&aw, g.w - 14, g.w);
        lv_anim_set_duration(&aw, 200);
        lv_anim_set_path_cb(&aw, lv_anim_path_overshoot);
        lv_anim_set_exec_cb(&aw, NotifyPillAnimWidthCb);
        lv_anim_start(&aw);
        if (notify_content_ != nullptr) {
            lv_obj_set_style_opa(notify_content_, LV_OPA_COVER, 0);
        }
        return;
    }

    const int32_t start_w = notify_animating_out_ ? lv_obj_get_width(notify_card_) : kPillCompactW;
    const int32_t start_h = notify_animating_out_ ? lv_obj_get_height(notify_card_) : kPillCompactH;
    const int32_t start_r = notify_animating_out_
                                ? static_cast<int32_t>(lv_obj_get_style_radius(notify_card_, LV_PART_MAIN))
                                : kPillCompactR;
    notify_animating_out_ = false;

    lv_obj_set_size(notify_card_, start_w, start_h);
    lv_obj_set_style_radius(notify_card_, start_r, 0);
    lv_obj_align(notify_card_, LV_ALIGN_TOP_MID, 0, kPillTopY);
    if (notify_content_ != nullptr) {
        lv_obj_set_style_opa(notify_content_, LV_OPA_TRANSP, 0);
    }
    lv_obj_clear_flag(notify_card_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(notify_card_);

    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, notify_card_);
    lv_anim_set_duration(&a, 340);
    lv_anim_set_path_cb(&a, lv_anim_path_overshoot);

    lv_anim_set_values(&a, start_w, g.w);
    lv_anim_set_exec_cb(&a, NotifyPillAnimWidthCb);
    lv_anim_start(&a);

    lv_anim_set_values(&a, start_h, g.h);
    lv_anim_set_exec_cb(&a, NotifyPillAnimHeightCb);
    lv_anim_start(&a);

    lv_anim_set_values(&a, start_r, g.r);
    lv_anim_set_exec_cb(&a, NotifyPillAnimRadiusCb);
    lv_anim_start(&a);

    if (notify_content_ != nullptr) {
        lv_anim_t ao;
        lv_anim_init(&ao);
        lv_anim_set_var(&ao, notify_content_);
        lv_anim_set_values(&ao, LV_OPA_TRANSP, LV_OPA_COVER);
        lv_anim_set_delay(&ao, 80);
        lv_anim_set_duration(&ao, 200);
        lv_anim_set_path_cb(&ao, lv_anim_path_ease_out);
        lv_anim_set_exec_cb(&ao, NotifyPillAnimOpaCb);
        lv_anim_start(&ao);
    }
}

void DeskbotPhoneUi::StartDynamicIslandCollapse() {
    if (notify_card_ == nullptr) return;
    lv_anim_delete(notify_card_, nullptr);
    if (notify_content_ != nullptr) {
        lv_anim_delete(notify_content_, nullptr);
    }
    notify_animating_out_ = true;

    const int32_t cur_w = lv_obj_get_width(notify_card_);
    const int32_t cur_h = lv_obj_get_height(notify_card_);
    const int32_t cur_r = static_cast<int32_t>(lv_obj_get_style_radius(notify_card_, LV_PART_MAIN));

    if (notify_content_ != nullptr) {
        lv_anim_t ao;
        lv_anim_init(&ao);
        lv_anim_set_var(&ao, notify_content_);
        lv_anim_set_values(&ao, static_cast<int32_t>(lv_obj_get_style_opa(notify_content_, LV_PART_MAIN)), LV_OPA_TRANSP);
        lv_anim_set_duration(&ao, 100);
        lv_anim_set_path_cb(&ao, lv_anim_path_ease_in);
        lv_anim_set_exec_cb(&ao, NotifyPillAnimOpaCb);
        lv_anim_start(&ao);
    }

    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, notify_card_);
    lv_anim_set_duration(&a, 220);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in);

    lv_anim_set_values(&a, cur_h, kPillCompactH);
    lv_anim_set_exec_cb(&a, NotifyPillAnimHeightCb);
    lv_anim_start(&a);

    lv_anim_set_values(&a, cur_r, kPillCompactR);
    lv_anim_set_exec_cb(&a, NotifyPillAnimRadiusCb);
    lv_anim_start(&a);

    lv_anim_set_values(&a, cur_w, kPillCompactW);
    lv_anim_set_exec_cb(&a, NotifyPillAnimWidthCb);
    lv_anim_set_user_data(&a, this);
    lv_anim_set_completed_cb(&a, NotifyCollapseDoneCb);
    lv_anim_start(&a);
}

void DeskbotPhoneUi::ShowNotificationSlot(const PhoneNotificationMsg& msg, uint32_t now_ms, bool from_queue) {
    if (notify_card_ == nullptr) return;
    active_notify_icon_ = msg.app_icon;
    const auto& icon = GetNotifySvgIcon(msg.app_icon);
    const uint32_t accent = icon.accent_rgb;

    lv_obj_set_style_bg_color(notify_badge_, lv_color_hex(accent), 0);

    // Only show app icon + notification message content (no app-name header).
    const char* text = (msg.body[0] != '\0') ? msg.body : msg.sender;
    if (text[0] == '\0') {
        text = "Thông báo mới";
    }
    lv_label_set_text(notify_body_lbl_, text);
    LayoutNotifyBodyLabel();
    lv_obj_invalidate(notify_badge_);

    notify_visible_ = true;
    const uint32_t dur = std::clamp<uint32_t>(
        island_cfg_.duration_ms > 0U ? island_cfg_.duration_ms : msg.duration_ms,
        2000U, 12000U);
    notify_hide_at_ms_ = now_ms + dur;

    SyncIslandVisibility();
    StartDynamicIslandExpand(from_queue);
}

void DeskbotPhoneUi::DismissNotification() {
    if (notify_card_ == nullptr) return;
    if (queue_count_ > 0U) {
        const PhoneNotificationMsg next = notify_queue_[queue_head_];
        queue_head_ = (queue_head_ + 1U) % kNotifyQueueCapacity;
        queue_count_--;
        ShowNotificationSlot(next, lv_tick_get(), true);
        return;
    }
    const bool was_visible = notify_visible_;
    notify_visible_ = false;
    if (was_visible) {
        SyncIslandVisibility();
        StartDynamicIslandCollapse();
    } else if (!notify_animating_out_) {
        lv_obj_add_flag(notify_card_, LV_OBJ_FLAG_HIDDEN);
        SyncIslandVisibility();
    }
}

void DeskbotPhoneUi::UpdateMedia(const PhoneMediaState& state) {
    const bool was_active = media_state_.active;
    const bool was_playing = media_state_.playing;
    const auto now = lv_tick_get();
    // AMS rounds fractional seconds differently on successive notifications.
    const auto duration_delta = std::max(state.duration_ms, media_state_.duration_ms) -
                                std::min(state.duration_ms, media_state_.duration_ms);
    const bool changed = !was_active || state.ams != media_state_.ams ||
        std::strcmp(state.title,media_state_.title) || std::strcmp(state.artist,media_state_.artist) ||
        std::strcmp(state.album, media_state_.album) ||
        std::strcmp(state.source,media_state_.source) || duration_delta > 250U;
    const uint32_t before = Position(now);
    if (changed && state.active) ResetSong();
    const auto previous_pos = media_state_.position_ms;
    media_state_ = state;
    if (state.fresh_position) {
        if (state.position_ms > before+500 || before > state.position_ms+500) cue_ = -2;
        media_updated_tick_ms_ = now;
    } else {
        media_state_.position_ms = previous_pos;
    }
    if (changed || cue_ == -2 || was_playing != state.playing) redraw_at_ = 0;
    media_last_ui_refresh_ms_ = 0U;

    if (media_root_ == nullptr) return;
    if (!state.active) {
        HideMedia();
        return;
    }

    if (changed || was_active != state.active || state.local_sd != (media_stop_btn_ && !lv_obj_has_flag(media_stop_btn_, LV_OBJ_FLAG_HIDDEN))) {
        if (media_state_.local_sd && lyrics_enabled_) {
            lyrics_enabled_ = false;
        }
        LayoutPlayer();
    }
    if (!was_active || (!was_playing && state.playing && lv_obj_has_flag(media_root_, LV_OBJ_FLAG_HIDDEN))) {
        media_fullscreen_ = !(island_cfg_.enabled && island_cfg_.music_island);
    }

    const auto icon = MediaSourceIconFromName(state.source);
    if (!was_active || icon != media_source_icon_) {
        media_source_icon_ = icon;
        const auto badge_color = lv_color_hex(GetNotifySvgIcon(icon).accent_rgb);
        for (auto* badge : {media_app_badge_, music_island_badge_}) {
            lv_obj_set_style_bg_color(badge, badge_color, 0);
            lv_obj_set_style_bg_grad_color(badge, badge_color, 0);
        }
        lv_obj_invalidate(media_app_badge_);
        lv_obj_invalidate(music_island_badge_);
    }
    const char* title = state.title[0] ? state.title : "Đang phát";
    if (media_fullscreen_ && changed && !lyrics_enabled_) {
        nemo_ui::Enter(media_title_lbl_);
    }
    if (changed) {
        nemo_ui::Text(media_title_lbl_, title);
        nemo_ui::Text(media_artist_lbl_, state.artist);
    }
    nemo_ui::Text(music_island_title_, title);
    if (!was_active || was_playing != state.playing) {
        lv_obj_invalidate(music_island_eq_);
        lv_obj_invalidate(media_eq_);
        lv_obj_invalidate(media_play_btn_);
    }

    if (media_fullscreen_) {
        if (!backdrop_) RebuildBackdrop();
        lv_obj_clear_flag(media_root_, LV_OBJ_FLAG_HIDDEN);
        RefreshMediaProgressUi(now);
    } else {
        ReleaseBackdrop();
        lv_obj_add_flag(media_root_, LV_OBJ_FLAG_HIDDEN);
    }

    SyncIslandVisibility();
    if ((notify_visible_ || notify_animating_out_) && notify_card_ != nullptr) {
        lv_obj_move_foreground(notify_card_);
    }
}

void DeskbotPhoneUi::MinimizeMediaToIsland() {
    if (!media_state_.active) {
        HideMedia();
        return;
    }
    media_fullscreen_ = false;
    ReleaseBackdrop();
    if (media_root_ != nullptr) {
        lv_obj_add_flag(media_root_, LV_OBJ_FLAG_HIDDEN);
    }
    SyncIslandVisibility();
}

void DeskbotPhoneUi::ExpandMediaFromIsland() {
    if (!media_state_.active) {
        SyncIslandVisibility();
        return;
    }
    media_fullscreen_ = true;
    if (!backdrop_) RebuildBackdrop();
    if (media_root_ != nullptr) {
        lv_obj_clear_flag(media_root_, LV_OBJ_FLAG_HIDDEN);
        nemo_ui::Enter(media_title_lbl_);
    }
    if (media_play_btn_ != nullptr) {
        lv_obj_invalidate(media_play_btn_);
    }
    RefreshMediaProgressUi(lv_tick_get());
    SyncIslandVisibility();
    if ((notify_visible_ || notify_animating_out_) && notify_card_ != nullptr) {
        lv_obj_move_foreground(notify_card_);
    }
}

void DeskbotPhoneUi::HideMedia() {
    if (pixels_ || lyrics_) ResetSong();
    media_state_.active = false;
    media_fullscreen_ = false;
    ReleaseBackdrop();
    if (media_root_ != nullptr) {
        lv_obj_add_flag(media_root_, LV_OBJ_FLAG_HIDDEN);
    }
    SyncIslandVisibility();
}

void DeskbotPhoneUi::SetActivationCode(uint32_t encoded_code) {
    if (activation_card_ == nullptr) return;
    if (encoded_code > 1000000U) encoded_code = 0;
    const bool visible = encoded_code != 0 && !ota_visible_;
    if (encoded_code != activation_code_) {
        activation_code_ = encoded_code;
        char text[7]{};
        if (encoded_code != 0) {
            std::snprintf(text, sizeof(text), "%06u", static_cast<unsigned>(encoded_code - 1U));
        }
        lv_label_set_text(activation_code_label_, text);
        lv_obj_align(activation_code_label_, LV_ALIGN_BOTTOM_MID, 0, -11);
    }
    if (visible != activation_visible_) {
        activation_visible_ = visible;
        lv_obj_set_flag(activation_card_, LV_OBJ_FLAG_HIDDEN, !visible);
        SyncIslandVisibility();
    }
}

void DeskbotPhoneUi::SetOtaProgress(OtaUiPhase phase, uint8_t progress) {
    const uint32_t status = PackOtaUi(phase,progress);
    if (status == ota_status_ || ota_card_ == nullptr) return;
    ota_status_ = status;
    const bool visible = phase != OtaUiPhase::kIdle;
    const bool visibility_changed = visible != ota_visible_;
    ota_visible_ = visible;
    lv_obj_set_flag(ota_card_, LV_OBJ_FLAG_HIDDEN, !visible);
    if (visibility_changed) SyncIslandVisibility();
    if (!visible) return;

    const char* label = "Cập nhật FW";
    switch (phase) {
        case OtaUiPhase::kPreparing: label = "Chuẩn bị cập nhật"; break;
        case OtaUiPhase::kDownloading: label = "Đang tải FW"; break;
        case OtaUiPhase::kVerifying: label = "Xác minh FW"; break;
        case OtaUiPhase::kRebooting: label = "Khởi động lại"; break;
        case OtaUiPhase::kChecking: label = "Tự kiểm tra FW"; break;
        case OtaUiPhase::kSuccess: label = "Cập nhật thành công"; break;
        case OtaUiPhase::kFailed: label = "Cập nhật thất bại"; break;
        default: break;
    }
    char text[64];
    if (phase == OtaUiPhase::kDownloading || phase == OtaUiPhase::kVerifying ||
        phase == OtaUiPhase::kRebooting) {
        std::snprintf(text,sizeof(text),"%s %u%%",label,static_cast<unsigned>(progress));
    } else {
        std::snprintf(text,sizeof(text),"%s",label);
    }
    lv_label_set_text(ota_label_, text);
    const uint32_t color = phase == OtaUiPhase::kSuccess ? 0x30D158 :
                           phase == OtaUiPhase::kFailed ? 0xFF453A : 0x26D9FF;
    lv_obj_set_style_bg_color(ota_bar_, lv_color_hex(color), LV_PART_INDICATOR);
    lv_bar_set_value(ota_bar_,progress,LV_ANIM_OFF);
    ota_hide_at_ = (phase == OtaUiPhase::kSuccess || phase == OtaUiPhase::kFailed)
        ? lv_tick_get()+5000U : 0U;
    lv_obj_move_foreground(ota_card_);
}

void DeskbotPhoneUi::SetVoiceMicActive(bool active) {
    if (voice_mic_active_ == active) return;
    voice_mic_active_ = active;
    if (voice_mic_dot_ == nullptr) return;
    lv_obj_set_flag(voice_mic_dot_, LV_OBJ_FLAG_HIDDEN, !active);
    if (active) RefreshMicIndicator();
}

void DeskbotPhoneUi::RefreshMicIndicator() {
    if (!voice_mic_active_ || voice_mic_dot_ == nullptr) return;

    // Follow the visible island, including its expand/collapse animation.
    // Without an active island, use the usual compact pill position.
    lv_obj_t* island = nullptr;
    if (alert_pill_ && !lv_obj_has_flag(alert_pill_, LV_OBJ_FLAG_HIDDEN)) {
        island = alert_pill_;
    } else if (notify_card_ && !lv_obj_has_flag(notify_card_, LV_OBJ_FLAG_HIDDEN)) {
        island = notify_card_;
    } else if (music_island_ && !lv_obj_has_flag(music_island_, LV_OBJ_FLAG_HIDDEN)) {
        island = music_island_;
    }
    const int32_t width = island ? lv_obj_get_style_width(island, LV_PART_MAIN) : kPillCompactW;
    const int32_t height = island ? lv_obj_get_style_height(island, LV_PART_MAIN) : kPillCompactH;
    const int32_t x = width / 2 + kMicDotGap + kMicDotSize / 2;
    const int32_t y = kPillTopY + (height - kMicDotSize) / 2;
    if (x != mic_dot_x_ || y != mic_dot_y_) {
        mic_dot_x_ = x;
        mic_dot_y_ = y;
        lv_obj_align(voice_mic_dot_, LV_ALIGN_TOP_MID, x, y);
    }
    if (lv_obj_get_index(voice_mic_dot_) + 1 != lv_obj_get_child_count(lv_obj_get_parent(voice_mic_dot_))) {
        lv_obj_move_foreground(voice_mic_dot_);
    }
}

void DeskbotPhoneUi::Tick(uint32_t now_ms) {
    if (ota_visible_) {
        if (ota_hide_at_ && static_cast<int32_t>(now_ms-ota_hide_at_)>=0) {
            ota_visible_=false;
            ota_hide_at_=0;
            lv_obj_add_flag(ota_card_,LV_OBJ_FLAG_HIDDEN);
            SyncIslandVisibility();
        } else if (lv_obj_get_index(ota_card_)+1 != lv_obj_get_child_count(lv_obj_get_parent(ota_card_))) {
            lv_obj_move_foreground(ota_card_);
        }
    }
    if (notify_visible_ && static_cast<int32_t>(now_ms - notify_hide_at_ms_) >= 0) {
        DismissNotification();
    }
    if (alert_visible_ && !alert_state_.persistent && !alert_detail_visible_ &&
        static_cast<int32_t>(now_ms - alert_hide_at_ms_) >= 0) {
        ClearAlertIsland();
    }
    if (activation_visible_ && !ota_visible_ &&
        lv_obj_get_index(activation_card_) + 1 != lv_obj_get_child_count(lv_obj_get_parent(activation_card_))) {
        lv_obj_move_foreground(activation_card_);
    }
    RefreshMicIndicator();
    if (!media_state_.active || !media_state_.playing || pair_visible_) return;
    if (media_state_.timed_stream && now_ms-media_updated_tick_ms_ >= 5000 && !stale_) {
        RefreshMediaProgressUi(now_ms);
    }
    if (media_fullscreen_ && lyrics_enabled_) {
        const auto pos = Position(now_ms);
        const bool stale = media_state_.timed_stream && now_ms-media_updated_tick_ms_ >= 5000;
        if (pos >= redraw_at_ || pos < last_pos_ || stale != stale_) RenderLyrics(pos,stale);
    }
    if (media_fullscreen_ && now_ms - media_last_ui_refresh_ms_ >= 250U) {
        RefreshMediaProgressUi(now_ms);
    }
    if (media_fullscreen_ && lyrics_enabled_) return;
    auto* eq = media_fullscreen_ ? media_eq_ : music_island_eq_;
    if (!media_fullscreen_ && (notify_visible_ || !island_cfg_.enabled || !island_cfg_.music_island)) return;
    if (eq && now_ms - music_eq_last_refresh_ms_ >= 80U) {
        music_eq_last_refresh_ms_ = now_ms;
        music_eq_phase_ += 0.36f;
        if (music_eq_phase_ > 628.3185f) music_eq_phase_ -= 628.3185f;
        lv_obj_invalidate(eq);
    }
}

void DeskbotPhoneUi::RefreshMediaProgressUi(uint32_t now_ms) {
    media_last_ui_refresh_ms_ = now_ms;
    const auto pos = Position(now_ms);
    const bool stale = media_state_.playing && media_state_.timed_stream && now_ms-media_updated_tick_ms_ >= 5000;
    if (stale != stale_) {
        for (auto* button : {media_prev_btn_,media_play_btn_,media_next_btn_}) {
            lv_obj_set_state(button,LV_STATE_DISABLED,stale);
            lv_obj_set_style_opa(button,stale ? LV_OPA_40 : LV_OPA_COVER,0);
        }
        redraw_at_ = 0;
        if (!lyrics_enabled_) stale_ = stale;
    }
    if (lyrics_enabled_ && (pos >= redraw_at_ || pos < last_pos_ || stale != stale_)) RenderLyrics(pos,stale);
    lv_obj_set_flag(media_arc_, LV_OBJ_FLAG_HIDDEN, !media_state_.duration_ms);
    if (media_arc_ != nullptr) {
        const int32_t permille = (media_state_.duration_ms > 0U)
                                     ? static_cast<int32_t>((static_cast<uint64_t>(pos) * 1000ULL) /
                                                            media_state_.duration_ms)
                                     : 0;
        lv_arc_set_value(media_arc_, std::clamp<int32_t>(permille, 0, 1000));
    }
    if (media_time_lbl_ != nullptr) {
        char cur_buf[12]{};
        char tot_buf[12]{};
        char out[32]{};
        FormatMmSs(pos, cur_buf, sizeof(cur_buf));
        FormatMmSs(media_state_.duration_ms, tot_buf, sizeof(tot_buf));
        if (lyrics_enabled_ || !media_state_.duration_ms) {
            std::snprintf(out, sizeof(out), "%s", cur_buf);
            FormatMmSs(media_state_.duration_ms ? media_state_.duration_ms-pos : 0, tot_buf, sizeof(tot_buf));
            char left[18];
            std::snprintf(left, sizeof(left), "-%s", tot_buf);
            nemo_ui::Text(remaining_, media_state_.duration_ms ? left : "");
        } else {
            std::snprintf(out, sizeof(out), "%s / %s", cur_buf, tot_buf);
        }
        nemo_ui::Text(media_time_lbl_, out);
    }
}

void DeskbotPhoneUi::FormatMmSs(uint32_t ms, char* out, size_t out_sz) {
    const uint32_t sec = ms / 1000U;
    std::snprintf(out, out_sz, "%02lu:%02lu",
                  static_cast<unsigned long>(sec / 60U),
                  static_cast<unsigned long>(sec % 60U));
}

bool DeskbotPhoneUi::IsNotificationVisible() const {
    return notify_visible_;
}

bool DeskbotPhoneUi::IsMediaVisible() const {
    return media_state_.active && media_fullscreen_;
}

bool DeskbotPhoneUi::IsPairingVisible() const {
    return pair_visible_;
}

void DeskbotPhoneUi::ResetPairingTimeoutTimer() {
    if (pair_timeout_timer_ != nullptr) {
        lv_timer_reset(pair_timeout_timer_);
        lv_timer_resume(pair_timeout_timer_);
    }
}

void DeskbotPhoneUi::ShowPairingLoading(const char* device_id,
                                        PairingActionCallback refresh_cb,
                                        PairingActionCallback close_cb) {
    if (pair_root_ == nullptr) return;
    if (refresh_cb) pair_refresh_cb_ = std::move(refresh_cb);
    if (close_cb) pair_close_cb_ = std::move(close_cb);
    if (device_id != nullptr && device_id[0] != '\0') {
        std::snprintf(pair_device_id_, sizeof(pair_device_id_), "%.27s", device_id);
    } else if (pair_device_id_[0] == '\0') {
        std::snprintf(pair_device_id_, sizeof(pair_device_id_), "---");
    }

    pair_visible_ = true;
    pair_loading_ = true;
    pair_has_error_ = false;
    pair_code_[0] = '\0';

    if (pair_dev_lbl_ != nullptr) {
        char buf[48]{};
        std::snprintf(buf, sizeof(buf), "Thiết bị: %s", pair_device_id_);
        lv_label_set_text(pair_dev_lbl_, buf);
    }
    if (pair_status_lbl_ != nullptr) {
        lv_obj_set_style_text_color(pair_status_lbl_, lv_color_hex(nemo_ui::warn), 0);
        lv_label_set_text(pair_status_lbl_, "Đang tạo mã ghép...");
    }

    lv_obj_clear_flag(pair_root_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(pair_root_);
    RefreshPairingModeUi();
    ResetPairingTimeoutTimer();
    if (pair_visibility_cb_) pair_visibility_cb_();
}

void DeskbotPhoneUi::ShowPairingCode(const char* code,
                                     const char* device_id,
                                     PairingActionCallback refresh_cb,
                                     PairingActionCallback close_cb) {
    if (pair_root_ == nullptr) return;
    if (refresh_cb) pair_refresh_cb_ = std::move(refresh_cb);
    if (close_cb) pair_close_cb_ = std::move(close_cb);
    if (device_id != nullptr && device_id[0] != '\0') {
        std::snprintf(pair_device_id_, sizeof(pair_device_id_), "%.27s", device_id);
    }
    std::snprintf(pair_code_, sizeof(pair_code_), "%.11s", code != nullptr ? code : "------");

    pair_visible_ = true;
    pair_loading_ = false;
    pair_has_error_ = false;

    if (pair_dev_lbl_ != nullptr && pair_device_id_[0] != '\0') {
        char buf[48]{};
        std::snprintf(buf, sizeof(buf), "Thiết bị: %s", pair_device_id_);
        lv_label_set_text(pair_dev_lbl_, buf);
    }

    char spaced[24]{};
    size_t si = 0U;
    for (size_t i = 0U; pair_code_[i] != '\0' && si + 2U < sizeof(spaced); ++i) {
        if (i > 0U) spaced[si++] = ' ';
        spaced[si++] = pair_code_[i];
    }
    spaced[si] = '\0';

    if (pair_qr_code_lbl_ != nullptr) {
        char qr_lbl[36]{};
        std::snprintf(qr_lbl, sizeof(qr_lbl), "Mã: %s", spaced);
        lv_label_set_text(pair_qr_code_lbl_, qr_lbl);
    }
    if (pair_big_code_lbl_ != nullptr) {
        lv_label_set_text(pair_big_code_lbl_, spaced);
    }

    if (pair_qr_ != nullptr) {
        char url[96]{};
        std::snprintf(url, sizeof(url), "https://deskbot.chotdiy.store/pair?code=%s", pair_code_);
        if (qrcodegen_encodeText(url, pair_qr_tmp_, pair_qr_buf_, 1 /* MEDIUM */, 1, 6, -1 /* AUTO */, true)) {
            pair_qr_size_ = qrcodegen_getSize(pair_qr_buf_);
        } else {
            pair_qr_size_ = 0;
        }
        lv_obj_invalidate(pair_qr_);
    }

    lv_obj_clear_flag(pair_root_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(pair_root_);
    RefreshPairingModeUi();
    ResetPairingTimeoutTimer();
    if (pair_visibility_cb_) pair_visibility_cb_();
}

void DeskbotPhoneUi::ShowPairingError(const char* err_msg) {
    if (pair_root_ == nullptr) return;
    pair_visible_ = true;
    pair_loading_ = false;
    pair_has_error_ = true;
    if (pair_status_lbl_ != nullptr) {
        lv_obj_set_style_text_color(pair_status_lbl_, lv_color_hex(nemo_ui::error), 0);
        lv_label_set_text(pair_status_lbl_,
                          (err_msg != nullptr && err_msg[0] != '\0') ? err_msg : "Không lấy được mã ghép nối");
    }
    lv_obj_clear_flag(pair_root_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(pair_root_);
    RefreshPairingModeUi();
    ResetPairingTimeoutTimer();
    if (pair_visibility_cb_) pair_visibility_cb_();
}

void DeskbotPhoneUi::HidePairing() {
    if (pair_timeout_timer_ != nullptr) {
        lv_timer_pause(pair_timeout_timer_);
    }
    const bool was_visible = pair_visible_;
    pair_visible_ = false;
    pair_loading_ = false;
    pair_has_error_ = false;
    if (pair_root_ != nullptr) {
        lv_obj_add_flag(pair_root_, LV_OBJ_FLAG_HIDDEN);
    }
    if (was_visible) {
        if (pair_visibility_cb_) pair_visibility_cb_();
        if (pair_close_cb_) {
            auto cb = std::move(pair_close_cb_);
            pair_close_cb_ = nullptr;
            cb();
        }
    }
}

void DeskbotPhoneUi::RefreshPairingModeUi() {
    const bool show_status = pair_loading_ || pair_has_error_;
    const bool has_qr_widget = (pair_qr_ != nullptr) && (pair_qr_size_ > 0);
    const bool show_qr = !show_status && pair_qr_mode_ && has_qr_widget;
    const bool show_big = !show_status && !show_qr;

    auto set_vis = [](lv_obj_t* obj, bool visible) {
        if (obj == nullptr) return;
        if (visible) lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    };

    set_vis(pair_status_lbl_, show_status);
    set_vis(pair_qr_box_, show_qr);
    set_vis(pair_qr_code_lbl_, show_qr);
    set_vis(pair_qr_hint_lbl_, show_qr);
    set_vis(pair_big_box_, show_big);
    if (show_big) nemo_ui::Enter(pair_big_code_lbl_);
    if (show_qr) nemo_ui::Enter(pair_qr_code_lbl_, 5);
    set_vis(pair_big_hint_lbl_, show_big);
    set_vis(pair_mode_btn_, !show_status && has_qr_widget);
    if (pair_mode_lbl_ != nullptr) {
        lv_label_set_text(pair_mode_lbl_, pair_qr_mode_ ? "Xem mã" : "Xem QR");
    }
    set_vis(pair_refresh_btn_, !pair_loading_);
}

void DeskbotPhoneUi::PairToggleModeClickCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotPhoneUi*>(lv_event_get_user_data(e));
    if (self == nullptr || self->pair_loading_ || self->pair_has_error_) return;
    self->pair_qr_mode_ = !self->pair_qr_mode_;
    self->RefreshPairingModeUi();
    self->ResetPairingTimeoutTimer();
}

void DeskbotPhoneUi::PairRefreshClickCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotPhoneUi*>(lv_event_get_user_data(e));
    if (self != nullptr && !self->pair_loading_ && self->pair_refresh_cb_) {
        self->pair_refresh_cb_();
    }
}

void DeskbotPhoneUi::PairCloseClickCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotPhoneUi*>(lv_event_get_user_data(e));
    if (self != nullptr) {
        self->HidePairing();
    }
}

void DeskbotPhoneUi::PairQrDrawCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotPhoneUi*>(lv_event_get_user_data(e));
    if (self == nullptr || self->pair_qr_ == nullptr || self->pair_qr_size_ <= 0) return;

    nemo_ui::DrawQr(e, self->pair_qr_buf_);
}

void DeskbotPhoneUi::PairTimeoutTimerCb(lv_timer_t* timer) {
    auto* self = static_cast<DeskbotPhoneUi*>(lv_timer_get_user_data(timer));
    if (self != nullptr) {
        self->HidePairing();
    }
}

void DeskbotPhoneUi::NotifyBadgeDrawCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotPhoneUi*>(lv_event_get_user_data(e));
    if (self == nullptr || self->notify_badge_ == nullptr) return;
    lv_layer_t* layer = lv_event_get_layer(e);
    lv_area_t coords{};
    lv_obj_get_coords(self->notify_badge_, &coords);
    const int32_t cx = (coords.x1 + coords.x2) / 2;
    const int32_t cy = (coords.y1 + coords.y2) / 2;
    const int32_t r = std::min(lv_area_get_width(&coords), lv_area_get_height(&coords)) / 2 - 4;
    DrawNotifySvgIcon(layer, self->active_notify_icon_, cx, cy, r);
}

void DeskbotPhoneUi::MusicIslandClickCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotPhoneUi*>(lv_event_get_user_data(e));
    if (self != nullptr) {
        self->ExpandMediaFromIsland();
    }
}

void DeskbotPhoneUi::MusicIslandBadgeDrawCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotPhoneUi*>(lv_event_get_user_data(e));
    if (self == nullptr || self->music_island_badge_ == nullptr) return;
    lv_layer_t* layer = lv_event_get_layer(e);
    if (layer == nullptr) return;
    lv_area_t coords{};
    lv_obj_get_coords(self->music_island_badge_, &coords);
    const int32_t cx = (coords.x1 + coords.x2) / 2;
    const int32_t cy = (coords.y1 + coords.y2) / 2;
    if (self->media_source_icon_ == NotifySvgId::kMusic) {
        DrawAppleMusicNote(layer, cx, cy, 1.05f);
    } else {
        DrawNotifySvgIcon(layer, self->media_source_icon_, cx, cy, 8, 0xFFFFFFU);
    }
}

void DeskbotPhoneUi::MusicIslandEqDrawCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotPhoneUi*>(lv_event_get_user_data(e));
    if (self == nullptr || self->music_island_eq_ == nullptr) return;
    lv_layer_t* layer = lv_event_get_layer(e);
    if (layer == nullptr) return;

    lv_area_t coords{};
    auto* eq = static_cast<lv_obj_t*>(lv_event_get_current_target(e));
    lv_obj_get_coords(eq, &coords);
    const int step = lv_area_get_width(&coords) / 4;
    const int32_t h_max = lv_area_get_height(&coords);
    const int32_t x0 = coords.x1 + 1;
    const int32_t y_bot = coords.y2;

    lv_draw_rect_dsc_t rdsc;
    lv_draw_rect_dsc_init(&rdsc);
    const uint32_t eq_color = (eq == self->music_island_eq_ && self->island_cfg_.style == 0U)
                                  ? 0x0088CCU
                                  : nemo_ui::highlight;
    rdsc.bg_color = lv_color_hex(eq_color);
    rdsc.bg_opa = LV_OPA_COVER;
    rdsc.radius = 1;

    static constexpr float kPhaseOffsets[4] = {0.0f, 1.5f, 0.7f, 2.3f};
    for (int i = 0; i < 4; ++i) {
        int32_t bar_h = 4;
        if (self->media_state_.playing) {
            const float s = 0.5f + 0.5f * std::sin(self->music_eq_phase_ + kPhaseOffsets[i]);
            bar_h = 4 + static_cast<int32_t>(s * static_cast<float>(h_max - 4));
        }
        lv_area_t bar{x0 + i * step, y_bot - bar_h + 1, x0 + (i + 1)*step - 3, y_bot};
        lv_draw_rect(layer, &rdsc, &bar);
    }
}

void DeskbotPhoneUi::MediaRootTouchCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotPhoneUi*>(lv_event_get_user_data(e));
    if (self == nullptr || !self->media_fullscreen_) return;
    const lv_event_code_t code = lv_event_get_code(e);
    lv_indev_t* indev = lv_indev_active();
    lv_point_t pt{233, 233};
    if (indev != nullptr) {
        lv_indev_get_point(indev, &pt);
    }
    if (code == LV_EVENT_PRESSED) {
        self->media_swipe_tracking_ = true;
        self->media_swipe_triggered_ = false;
        self->media_swipe_start_x_ = pt.x;
        self->media_swipe_start_y_ = pt.y;
    } else if (code == LV_EVENT_PRESSING && self->media_swipe_tracking_) {
        const int32_t dy = pt.y - self->media_swipe_start_y_;
        const int32_t dx = pt.x - self->media_swipe_start_x_;
        if (nemo_ui::Vertical(dx, -dy, 64)) {
            self->media_swipe_tracking_ = false;
            self->media_swipe_triggered_ = true;
            if (self->island_cfg_.enabled && self->island_cfg_.music_island && self->media_state_.active) {
                self->MinimizeMediaToIsland();
            } else {
                self->HideMedia();
            }
        }
    } else if (code == LV_EVENT_PRESS_LOST) {
        self->media_swipe_tracking_ = false;
    } else if (code == LV_EVENT_RELEASED && self->media_swipe_tracking_) {
        self->media_swipe_tracking_ = false;
        const int32_t dy = pt.y - self->media_swipe_start_y_;
        const int32_t dx = pt.x - self->media_swipe_start_x_;
        if (self->media_swipe_start_y_ <= 64 && nemo_ui::Vertical(dx, dy, 48) && self->drawer_cb_) {
            self->media_swipe_triggered_ = true;
            self->drawer_cb_();
        } else if (std::abs(dx) >= 74 && std::abs(dx) > 2 * std::abs(dy) && self->media_cb_ && !self->stale_) {
            self->media_swipe_triggered_ = true;
            self->media_cb_(dx < 0 ? kActNext : kActPrev);
        } else if (nemo_ui::Vertical(dx, -dy, 48)) {
            self->media_swipe_triggered_ = true;
            if (self->island_cfg_.enabled && self->island_cfg_.music_island && self->media_state_.active) {
                self->MinimizeMediaToIsland();
            } else {
                self->HideMedia();
            }
        }
    }
}

void DeskbotPhoneUi::MediaAppBadgeDrawCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotPhoneUi*>(lv_event_get_user_data(e));
    if (self == nullptr || self->media_app_badge_ == nullptr) return;
    lv_layer_t* layer = lv_event_get_layer(e);
    if (layer == nullptr) return;
    lv_area_t coords{};
    lv_obj_get_coords(self->media_app_badge_, &coords);
    const int32_t cx = (coords.x1 + coords.x2) / 2;
    const int32_t cy = (coords.y1 + coords.y2) / 2;
    if (self->media_source_icon_ == NotifySvgId::kMusic) {
        DrawAppleMusicNote(layer, cx, cy, 1.15f);
    } else {
        DrawNotifySvgIcon(layer, self->media_source_icon_, cx, cy, 9, 0xFFFFFFU);
    }
}

void DeskbotPhoneUi::MediaBtnDrawCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotPhoneUi*>(lv_event_get_user_data(e));
    auto* btn = static_cast<lv_obj_t*>(lv_event_get_target(e));
    lv_layer_t* layer = lv_event_get_layer(e);
    if (self == nullptr || btn == nullptr || layer == nullptr) return;

    const char* action = static_cast<const char*>(lv_obj_get_user_data(btn));
    if (action == nullptr) return;

    lv_area_t coords{};
    lv_obj_get_coords(btn, &coords);
    const int32_t cx = (coords.x1 + coords.x2) / 2;
    const int32_t cy = (coords.y1 + coords.y2) / 2;

    if (std::strcmp(action, kActClose) == 0) {
        lv_draw_line_dsc_t ldsc;
        lv_draw_line_dsc_init(&ldsc);
        ldsc.color = lv_color_white();
        ldsc.opa = LV_OPA_90;
        ldsc.width = 2;
        ldsc.round_start = 1;
        ldsc.round_end = 1;
        ldsc.p1 = {static_cast<lv_value_precise_t>(cx - 5), static_cast<lv_value_precise_t>(cy - 5)};
        ldsc.p2 = {static_cast<lv_value_precise_t>(cx + 5), static_cast<lv_value_precise_t>(cy + 5)};
        lv_draw_line(layer, &ldsc);
        ldsc.p1 = {static_cast<lv_value_precise_t>(cx - 5), static_cast<lv_value_precise_t>(cy + 5)};
        ldsc.p2 = {static_cast<lv_value_precise_t>(cx + 5), static_cast<lv_value_precise_t>(cy - 5)};
        lv_draw_line(layer, &ldsc);
        return;
    }

    if (std::strcmp(action, kActToggle) == 0) {
        if (self->media_state_.playing) {
            lv_draw_rect_dsc_t rdsc;
            lv_draw_rect_dsc_init(&rdsc);
            rdsc.bg_color = lv_color_hex(nemo_ui::ink);
            rdsc.bg_opa = LV_OPA_COVER;
            rdsc.radius = 3;
            lv_area_t bar_l{cx - 9, cy - 11, cx - 3, cy + 11};
            lv_area_t bar_r{cx + 3, cy - 11, cx + 9, cy + 11};
            lv_draw_rect(layer, &rdsc, &bar_l);
            lv_draw_rect(layer, &rdsc, &bar_r);
        } else {
            lv_draw_triangle_dsc_t tdsc;
            lv_draw_triangle_dsc_init(&tdsc);
            tdsc.color = lv_color_hex(nemo_ui::ink);
            tdsc.opa = LV_OPA_COVER;
            tdsc.p[0] = {static_cast<lv_value_precise_t>(cx - 7), static_cast<lv_value_precise_t>(cy - 13)};
            tdsc.p[1] = {static_cast<lv_value_precise_t>(cx - 7), static_cast<lv_value_precise_t>(cy + 13)};
            tdsc.p[2] = {static_cast<lv_value_precise_t>(cx + 13), static_cast<lv_value_precise_t>(cy)};
            lv_draw_triangle(layer, &tdsc);
        }
        return;
    }

    lv_draw_triangle_dsc_t tdsc;
    lv_draw_triangle_dsc_init(&tdsc);
    tdsc.color = lv_color_white();
    tdsc.opa = LV_OPA_90;
    if (std::strcmp(action, kActPrev) == 0) {
        tdsc.p[0] = {static_cast<lv_value_precise_t>(cx), static_cast<lv_value_precise_t>(cy - 8)};
        tdsc.p[1] = {static_cast<lv_value_precise_t>(cx), static_cast<lv_value_precise_t>(cy + 8)};
        tdsc.p[2] = {static_cast<lv_value_precise_t>(cx - 11), static_cast<lv_value_precise_t>(cy)};
        lv_draw_triangle(layer, &tdsc);

        tdsc.p[0] = {static_cast<lv_value_precise_t>(cx + 11), static_cast<lv_value_precise_t>(cy - 8)};
        tdsc.p[1] = {static_cast<lv_value_precise_t>(cx + 11), static_cast<lv_value_precise_t>(cy + 8)};
        tdsc.p[2] = {static_cast<lv_value_precise_t>(cx), static_cast<lv_value_precise_t>(cy)};
        lv_draw_triangle(layer, &tdsc);
    } else if (std::strcmp(action, kActNext) == 0) {
        tdsc.p[0] = {static_cast<lv_value_precise_t>(cx - 11), static_cast<lv_value_precise_t>(cy - 8)};
        tdsc.p[1] = {static_cast<lv_value_precise_t>(cx - 11), static_cast<lv_value_precise_t>(cy + 8)};
        tdsc.p[2] = {static_cast<lv_value_precise_t>(cx), static_cast<lv_value_precise_t>(cy)};
        lv_draw_triangle(layer, &tdsc);

        tdsc.p[0] = {static_cast<lv_value_precise_t>(cx), static_cast<lv_value_precise_t>(cy - 8)};
        tdsc.p[1] = {static_cast<lv_value_precise_t>(cx), static_cast<lv_value_precise_t>(cy + 8)};
        tdsc.p[2] = {static_cast<lv_value_precise_t>(cx + 11), static_cast<lv_value_precise_t>(cy)};
        lv_draw_triangle(layer, &tdsc);
    }
}

void DeskbotPhoneUi::NotifyCardClickCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotPhoneUi*>(lv_event_get_user_data(e));
    if (self != nullptr) {
        self->DismissNotification();
    }
}

void DeskbotPhoneUi::MediaActionClickCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotPhoneUi*>(lv_event_get_user_data(e));
    if (self != nullptr && self->media_swipe_triggered_) {
        self->media_swipe_triggered_ = false;
        return;
    }
    lv_obj_t* target = static_cast<lv_obj_t*>(lv_event_get_current_target(e));
    const char* action = target ? static_cast<const char*>(lv_obj_get_user_data(target)) : nullptr;
    if (self != nullptr && action != nullptr && self->media_cb_) {
        // Wait for the player to confirm state rather than starting a second clock.
        if (self->media_state_.timed_stream && self->media_state_.playing &&
            lv_tick_get()-self->media_updated_tick_ms_ >= 5000) return;
        self->media_cb_(action);
    }
}

void DeskbotPhoneUi::MediaCloseClickCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotPhoneUi*>(lv_event_get_user_data(e));
    if (self && !self->media_swipe_triggered_) {
        if (self->island_cfg_.enabled && self->island_cfg_.music_island && self->media_state_.active) {
            self->MinimizeMediaToIsland();
        } else {
            self->HideMedia();
        }
    }
}

void DeskbotPhoneUi::MediaStopClickCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotPhoneUi*>(lv_event_get_user_data(e));
    if (self == nullptr) return;
    if (self->media_cb_) {
        self->media_cb_(kActStop);
    }
    self->HideMedia();
}

uint32_t DeskbotPhoneUi::AlertAccentColor(IslandAlertKind kind) {
    switch (kind) {
        case IslandAlertKind::kAlarm:    return 0xFF453AU;
        case IslandAlertKind::kReminder: return 0xFF9F0AU;
        case IslandAlertKind::kSchedule: return 0x0A84FFU;
        case IslandAlertKind::kTimer:    return 0xFF9F0AU;
        case IslandAlertKind::kRelax:    return 0x30D158U;
        default:                         return 0x26D9FFU;
    }
}

const char* DeskbotPhoneUi::AlertCategoryLabel(IslandAlertKind kind) {
    switch (kind) {
        case IslandAlertKind::kAlarm:    return "BÁO THỨC";
        case IslandAlertKind::kReminder: return "NHẮC NHỞ";
        case IslandAlertKind::kSchedule: return "LỊCH TRÌNH";
        case IslandAlertKind::kTimer:    return "HẸN GIỜ";
        case IslandAlertKind::kRelax:    return "THƯ GIÃN";
        default:                         return "THÔNG BÁO";
    }
}

void DeskbotPhoneUi::RefreshAlertDetailUi() {
    const uint32_t accent = AlertAccentColor(alert_state_.kind);
    const char* cat = AlertCategoryLabel(alert_state_.kind);
    if (alert_pill_ != nullptr) {
        lv_obj_set_style_border_color(alert_pill_, lv_color_hex(accent), 0);
    }
    if (alert_pill_badge_ != nullptr) {
        lv_obj_set_style_bg_color(alert_pill_badge_, lv_color_hex(accent), 0);
        lv_obj_invalidate(alert_pill_badge_);
    }
    if (alert_detail_badge_ != nullptr) {
        lv_obj_set_style_bg_color(alert_detail_badge_, lv_color_hex(accent), 0);
        lv_obj_invalidate(alert_detail_badge_);
    }
    if (alert_detail_cat_lbl_ != nullptr) {
        lv_obj_set_style_text_color(alert_detail_cat_lbl_, lv_color_hex(accent), 0);
        lv_label_set_text(alert_detail_cat_lbl_, cat);
    }
    if (alert_detail_time_lbl_ != nullptr) {
        lv_label_set_text(alert_detail_time_lbl_, alert_state_.time_text);
    }
    if (alert_detail_title_lbl_ != nullptr) {
        lv_label_set_text(alert_detail_title_lbl_, alert_state_.title[0] ? alert_state_.title : cat);
    }
    if (alert_detail_body_lbl_ != nullptr) {
        lv_label_set_text(alert_detail_body_lbl_, alert_state_.detail);
    }
    if (alert_pill_lbl_ != nullptr) {
        char pill[96]{};
        if (alert_state_.time_text[0] && alert_state_.title[0]) {
            std::snprintf(pill, sizeof(pill), "%s · %s", alert_state_.time_text, alert_state_.title);
        } else if (alert_state_.title[0]) {
            std::snprintf(pill, sizeof(pill), "%s", alert_state_.title);
        } else {
            std::snprintf(pill, sizeof(pill), "%s", cat);
        }
        nemo_ui::Text(alert_pill_lbl_, pill);
    }
    const bool show_snooze = (alert_state_.kind == IslandAlertKind::kAlarm && alert_state_.ringing);
    if (alert_dismiss_btn_ != nullptr && alert_dismiss_lbl_ != nullptr) {
        const char* btn_txt = (alert_state_.kind == IslandAlertKind::kTimer && !alert_state_.ringing)
                                  ? "Hủy hẹn giờ"
                                  : (alert_state_.ringing ? "Tắt chuông" : "Đóng");
        lv_label_set_text(alert_dismiss_lbl_, btn_txt);
        if (show_snooze) {
            lv_obj_set_size(alert_dismiss_btn_, 138, 46);
            lv_obj_align(alert_dismiss_btn_, LV_ALIGN_TOP_MID, -76, 329);
        } else {
            lv_obj_set_size(alert_dismiss_btn_, 172, 50);
            lv_obj_align(alert_dismiss_btn_, LV_ALIGN_TOP_MID, 0, 326);
        }
    }
    if (alert_snooze_btn_ != nullptr) {
        lv_obj_set_flag(alert_snooze_btn_, LV_OBJ_FLAG_HIDDEN, !show_snooze);
    }
}

void DeskbotPhoneUi::ShowAlertIsland(const IslandAlertState& state) {
    if (!state.active) {
        ClearAlertIsland();
        return;
    }
    if (!island_cfg_.enabled && !state.ringing && !state.persistent) {
        return;
    }
    alert_state_ = state;
    alert_visible_ = true;
    const uint32_t dur_ms = (!state.persistent && island_cfg_.duration_ms > 0U)
                                ? std::clamp<uint32_t>(island_cfg_.duration_ms, 2000U, 15000U)
                                : std::clamp<uint32_t>(state.duration_ms, 5000U, 60000U);
    alert_hide_at_ms_ = lv_tick_get() + dur_ms;
    RefreshAlertDetailUi();
    if (!island_cfg_.enabled && state.ringing) {
        alert_detail_visible_ = true;
    }
    if (alert_detail_visible_ && alert_detail_root_ != nullptr) {
        lv_obj_clear_flag(alert_detail_root_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(alert_detail_root_);
    }
    SyncIslandVisibility();
}

void DeskbotPhoneUi::UpdateAlertTimeText(const char* time_text, const char* pill_text) {
    if (!alert_visible_) return;
    if (time_text != nullptr) {
        std::snprintf(alert_state_.time_text, sizeof(alert_state_.time_text), "%.23s", time_text);
        if (alert_detail_time_lbl_ != nullptr) {
            nemo_ui::Text(alert_detail_time_lbl_, alert_state_.time_text);
        }
    }
    if (pill_text != nullptr && alert_pill_lbl_ != nullptr) {
        nemo_ui::Text(alert_pill_lbl_, pill_text);
    }
}

void DeskbotPhoneUi::ExpandAlertDetail() {
    if (!alert_visible_ || alert_detail_root_ == nullptr) return;
    alert_detail_visible_ = true;
    RefreshAlertDetailUi();
    lv_obj_clear_flag(alert_detail_root_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(alert_detail_root_);
    SyncIslandVisibility();
    if (pair_visibility_cb_) pair_visibility_cb_();
}

void DeskbotPhoneUi::MinimizeAlertDetail() {
    alert_detail_visible_ = false;
    if (alert_detail_root_ != nullptr) {
        lv_obj_add_flag(alert_detail_root_, LV_OBJ_FLAG_HIDDEN);
    }
    if (!alert_state_.persistent) {
        alert_visible_ = false;
    }
    SyncIslandVisibility();
    if (pair_visibility_cb_) pair_visibility_cb_();
}

void DeskbotPhoneUi::ClearAlertIsland() {
    const bool was_detail = alert_detail_visible_;
    alert_state_ = IslandAlertState{};
    alert_visible_ = false;
    alert_detail_visible_ = false;
    if (alert_pill_ != nullptr) {
        lv_obj_add_flag(alert_pill_, LV_OBJ_FLAG_HIDDEN);
    }
    if (alert_detail_root_ != nullptr) {
        lv_obj_add_flag(alert_detail_root_, LV_OBJ_FLAG_HIDDEN);
    }
    SyncIslandVisibility();
    if (was_detail && pair_visibility_cb_) pair_visibility_cb_();
}

void DeskbotPhoneUi::AlertPillClickCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotPhoneUi*>(lv_event_get_user_data(e));
    if (self != nullptr) {
        self->ExpandAlertDetail();
    }
}

void DeskbotPhoneUi::AlertBadgeDrawCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotPhoneUi*>(lv_event_get_user_data(e));
    auto* badge = static_cast<lv_obj_t*>(lv_event_get_target(e));
    lv_layer_t* layer = lv_event_get_layer(e);
    if (self == nullptr || badge == nullptr || layer == nullptr) return;
    lv_area_t coords{};
    lv_obj_get_coords(badge, &coords);
    const int32_t cx = (coords.x1 + coords.x2) / 2;
    const int32_t cy = (coords.y1 + coords.y2) / 2;
    const int32_t r = std::min(lv_area_get_width(&coords), lv_area_get_height(&coords)) / 2 - 4;
    const NotifySvgId icon = (self->alert_state_.kind == IslandAlertKind::kSchedule)
                                 ? NotifySvgId::kCalendar
                                 : (self->alert_state_.kind == IslandAlertKind::kRelax
                                        ? NotifySvgId::kMusic
                                        : NotifySvgId::kGeneric);
    DrawNotifySvgIcon(layer, icon, cx, cy, r);
}

void DeskbotPhoneUi::AlertDetailCloseClickCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotPhoneUi*>(lv_event_get_user_data(e));
    if (self == nullptr) return;
    self->MinimizeAlertDetail();
}

void DeskbotPhoneUi::AlertDismissClickCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotPhoneUi*>(lv_event_get_user_data(e));
    if (self == nullptr) return;
    const bool is_ringing_or_timer = self->alert_state_.ringing || self->alert_state_.kind == IslandAlertKind::kTimer;
    auto cb = self->alert_cb_;
    self->ClearAlertIsland();
    if (cb) {
        cb(is_ringing_or_timer ? "dismiss" : "close");
    }
}

void DeskbotPhoneUi::AlertSnoozeClickCb(lv_event_t* e) {
    auto* self = static_cast<DeskbotPhoneUi*>(lv_event_get_user_data(e));
    if (self == nullptr) return;
    auto cb = self->alert_cb_;
    self->ClearAlertIsland();
    if (cb) {
        cb("snooze");
    }
}

} // namespace deskbot_fw

namespace deskbot_fw {
uint32_t DeskbotPhoneUi::Position(uint32_t now) const {
    const uint32_t delta = now-media_updated_tick_ms_;
    const bool lost = media_state_.timed_stream && delta >= 5000;
    return Playhead(media_state_.position_ms, media_state_.playing ? (lost ? 5000 : delta) : 0,
                    media_state_.rate,media_state_.duration_ms);
}

void DeskbotPhoneUi::ConfigureLyrics(const lv_font_t* font, bool enabled, std::function<void(bool)> changed) {
    lyric_font_ = font ? font : title_font_;
    lyrics_changed_ = std::move(changed);
    SetLyricsEnabled(enabled);
}

void DeskbotPhoneUi::SetLyricsEnabled(bool enabled) {
    lyrics_enabled_ = enabled;
    LayoutPlayer();
    if (media_fullscreen_) RefreshMediaProgressUi(lv_tick_get());
}

void DeskbotPhoneUi::LayoutPlayer() {
    const bool local = media_state_.local_sd;
    const bool on = lyrics_enabled_ && !local;
    cue_ = -2;
    redraw_at_ = 0;
    if (lyric_toggle_ != nullptr) {
        lv_obj_set_flag(lyric_toggle_, LV_OBJ_FLAG_HIDDEN, local);
    }
    if (media_stop_btn_ != nullptr) {
        lv_obj_set_flag(media_stop_btn_, LV_OBJ_FLAG_HIDDEN, !local);
    }
    lv_obj_set_style_bg_color(lyric_toggle_,lv_color_hex(on ? 0xFFFFFF : 0x35363D),0);
    lv_obj_set_style_text_color(lv_obj_get_child(lyric_toggle_,0),lv_color_hex(on ? 0x17171B : 0xFFFFFF),0);
    for (auto* obj : {remaining_,current_line_,next_line_}) lv_obj_set_flag(obj,LV_OBJ_FLAG_HIDDEN,!on);
    for (auto* obj : {grip_,media_eq_}) lv_obj_set_flag(obj,LV_OBJ_FLAG_HIDDEN,on);
    lv_obj_set_flag(media_app_badge_,LV_OBJ_FLAG_HIDDEN,pixels_ != nullptr);
    lv_obj_set_flag(cover_,LV_OBJ_FLAG_HIDDEN,!pixels_);
    for (auto* obj : {media_app_badge_,cover_}) {
        lv_obj_align(obj,LV_ALIGN_TOP_MID,on ? -116 : 0,on ? 74 : 78);
    }
    lv_obj_set_size(media_app_badge_,52,52);
    for (auto* obj : {media_title_lbl_,media_artist_lbl_}) {
        lv_obj_set_style_text_align(obj,on ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_CENTER,0);
        lv_obj_set_width(obj,on ? 228 : 328);
        lv_obj_set_height(obj, obj == media_title_lbl_ ? (on ? 28 : 54) : 22);
        lv_label_set_long_mode(obj, LV_LABEL_LONG_DOT);
    }
    lv_obj_align(media_title_lbl_,LV_ALIGN_CENTER,on ? 32 : 0,on ? -145 : -48);
    lv_obj_align(media_artist_lbl_,LV_ALIGN_CENTER,on ? 32 : 0,on ? -118 : -5);
    lv_obj_align(media_time_lbl_,LV_ALIGN_CENTER,on ? -100 : 0,on ? 101 : 22);
    lv_obj_set_style_text_color(media_time_lbl_, lv_color_hex(on ? 0xFFFFFF : nemo_ui::highlight),0);
    lv_obj_set_size(media_arc_,on ? 424 : 454,on ? 424 : 454);
    lv_arc_set_mode(media_arc_,on ? LV_ARC_MODE_REVERSE : LV_ARC_MODE_NORMAL);
    lv_arc_set_rotation(media_arc_,on ? 41 : 270);
    lv_arc_set_bg_angles(media_arc_,0,on ? 98 : 360);
    lv_obj_set_style_arc_color(media_arc_,lv_color_hex(on ? 0xFFFFFF : nemo_ui::accent),LV_PART_INDICATOR);
    for (auto* obj : {media_prev_btn_,media_next_btn_,media_play_btn_}) {
        const bool toggle = obj == media_play_btn_;
        const int size = toggle ? (on ? 64 : 84) : (on ? 56 : 62);
        lv_obj_set_size(obj,size,size);
        lv_obj_set_style_radius(obj,size/2,0);
        lv_obj_align(obj,LV_ALIGN_CENTER,toggle ? 0 : (obj == media_prev_btn_ ? -1 : 1)*(on ? 78 : 98),
                     on ? 150 : 110);
    }
    lv_obj_set_style_bg_color(media_play_btn_,lv_color_hex(on ? 0xFFFFFF : nemo_ui::accent),0);
}

void DeskbotPhoneUi::ReleaseBackdrop() {
    if (backdrop_ != nullptr) {
        if (wash_ != nullptr) {
            lv_obj_add_flag(wash_, LV_OBJ_FLAG_HIDDEN);
            lv_image_set_src(wash_, nullptr);
        }
        lv_image_cache_drop(&backdrop_->image);
        std::free(backdrop_);
        backdrop_ = nullptr;
    }
    if (media_root_ != nullptr) {
        lv_obj_set_style_bg_color(media_root_, lv_color_hex(media_bg_top_), 0);
        lv_obj_set_style_bg_grad_color(media_root_, lv_color_hex(media_bg_bottom_), 0);
        lv_obj_set_style_bg_grad_dir(media_root_, LV_GRAD_DIR_VER, 0);
    }
}

void DeskbotPhoneUi::RebuildBackdrop() {
    if (!media_root_ || !media_fullscreen_) return;
    if (!backdrop_) backdrop_ = NewMediaAsset<Backdrop>();
    if (backdrop_) {
        // Sample four broad colour fields once per cover. Keep text contrast
        // in the centre and diffuse quantisation error with non-periodic noise.
        auto& image = backdrop_->image;
        if (image.data) lv_image_cache_drop(&image);
        image.header.magic = LV_IMAGE_HEADER_MAGIC;
        image.header.cf = LV_COLOR_FORMAT_RGB565;
        image.header.w = image.header.h = 233;
        image.header.stride = 466;
        image.data = reinterpret_cast<const uint8_t*>(backdrop_->strip);
        image.data_size = sizeof(backdrop_->strip);
        unsigned palette[4][3]={{53,80,106},{103,54,93},{42,27,59},{10,41,50}};
        if (pixels_) {
            for (int q=0;q<4;++q) {
                unsigned sum[3]={}, weight=0;
                for (int y=0;y<26;y+=2) for (int x=0;x<26;x+=2) {
                    const auto v=pixels_[(y+26*(q/2))*52+x+26*(q%2)];
                    const unsigned rgb[]={unsigned(v>>11)*255/31,unsigned((v>>5)&63)*255/63,unsigned(v&31)*255/31};
                    const unsigned w=12+*std::max_element(rgb,rgb+3)-*std::min_element(rgb,rgb+3);
                    for(int c=0;c<3;++c) sum[c]+=rgb[c]*w;
                    weight+=w;
                }
                for(int c=0;c<3;++c) palette[q][c]=10+sum[c]*(q<2?42:23)/(100*weight);
            }
        }
        uint32_t seed=173;
        for (unsigned y=0;y<233;++y) {
            const unsigned v=y*256/232;
            unsigned l[3],r[3];
            for(unsigned c=0;c<3;++c) {
                l[c]=palette[0][c]*(256-v)+palette[2][c]*v;
                r[c]=palette[1][c]*(256-v)+palette[3][c]*v;
            }
            for (unsigned x=0;x<233;++x) {
                seed=1664525U*seed+1013904223U;
                const unsigned noise=seed>>16;
                const unsigned u=x*256/232;
                const unsigned light=174+((x>116?x-116:116-x)*46+(y>116?y-116:116-y )*36)/116;
                auto channel=[&](unsigned c,unsigned shift){
                    const unsigned value=((l[c]*(256-u)+r[c]*u)*light)>>(8+shift);
                    return (value+noise)>>16;
                };
                backdrop_->strip[y*233+x]=(channel(0,3)<<11)|(channel(1,2)<<5)|channel(2,3);
            }
        }
        lv_image_set_src(wash_, &image);
        lv_image_set_pivot(wash_,0,0);
        lv_image_set_scale(wash_,512);
        lv_image_set_antialias(wash_,false);
        lv_obj_remove_flag(wash_,LV_OBJ_FLAG_HIDDEN);
        // Mask the four corners against the exact background without a layer.
        if (pixels_) {
            for (int y=0;y<52;++y) for (int x=0;x<52;++x) {
                const int dx=std::max(0, std::abs(2*x-51)-28);
                const int dy=std::max(0, std::abs(2*y-51)-28);
                if (dx*dx+dy*dy>24*24) pixels_[y*52+x]=backdrop_->strip[((74+y)/2)*233+(91+x)/2];
            }
        }
        lv_obj_invalidate(media_root_);
    }
    lv_obj_set_style_bg_color(media_root_,lv_color_hex(media_bg_top_),0);
    lv_obj_set_style_bg_grad_color(media_root_,lv_color_hex(media_bg_bottom_),0);
    lv_obj_set_style_bg_grad_dir(media_root_,backdrop_ ? LV_GRAD_DIR_NONE : LV_GRAD_DIR_VER,0);
}

void DeskbotPhoneUi::ReplaceCover(uint16_t* data) {
    if (pixels_) {
        if (cover_) {
            lv_obj_add_flag(cover_, LV_OBJ_FLAG_HIDDEN);
            lv_image_set_src(cover_, nullptr);
        }
        lv_image_cache_drop(&artwork_);
        artwork_.data = nullptr;
        std::free(pixels_);
    }
    pixels_ = data;
    media_bg_top_ = 0x47494DU;
    media_bg_bottom_ = 0x111215U;
    if (pixels_) {
        artwork_ = {};
        artwork_.header.magic = LV_IMAGE_HEADER_MAGIC;
        artwork_.header.cf = LV_COLOR_FORMAT_RGB565;
        artwork_.header.w = artwork_.header.h = 52;
        artwork_.header.stride = 104;
        artwork_.data_size = 5408;
        artwork_.data = reinterpret_cast<const uint8_t*>(pixels_);
        lv_image_set_src(cover_,&artwork_);
        // Weight saturated pixels more than the white/black border and type.
        unsigned r=0,g=0,b=0,total=0;
        for (int i=0;i<52*52;i+=3) {
            const unsigned v=pixels_[i];
            const unsigned x=(v>>11)*255/31, y=((v>>5)&63)*255/63, z=(v&31)*255/31;
            const auto weight=16+std::max({x,y,z})-std::min({x,y,z});
            r+=x*weight; g+=y*weight; b+=z*weight; total+=weight;
        }
        auto shade=[&](unsigned floor,unsigned gain) {
            auto c=[&](unsigned v) { return floor+v/total*gain/255; };
            return (c(r)<<16)|(c(g)<<8)|c(b);
        };
        media_bg_top_=shade(28,89);
        media_bg_bottom_=shade(8,20);
    }
    if (!media_root_) return;
    if (media_fullscreen_) {
        RebuildBackdrop();
    } else {
        // Music Island mode: keep the 108.6 KiB 233x233 RGB565 backdrop freed until fullscreen expand.
        ReleaseBackdrop();
    }
    lv_obj_set_flag(cover_,LV_OBJ_FLAG_HIDDEN,!data);
    lv_obj_set_flag(media_app_badge_,LV_OBJ_FLAG_HIDDEN,data != nullptr);
}

void DeskbotPhoneUi::ReplaceLyrics(Lyrics* data) {
    std::free(lyrics_);
    lyrics_ = data;
    cue_ = -2;
    redraw_at_ = 0;
    if (lyrics_enabled_ && media_fullscreen_) RefreshMediaProgressUi(lv_tick_get());
}

void DeskbotPhoneUi::ResetSong() {
    ++generation_;
    ReplaceLyrics(nullptr);
    ReplaceCover(nullptr);
}

void DeskbotPhoneUi::RenderLyrics(uint32_t pos, bool stale) {
    const int i = lyrics_ ? lyrics_->Find(pos) : -1;
    const bool animate = !stale && !stale_ && cue_ >= 0 && i == cue_+1;
    cue_ = i;
    last_pos_ = pos;
    stale_ = stale;
    redraw_at_ = UINT32_MAX;
    std::string active, preview;
    size_t split = std::string::npos;
    if (stale) active = "Đang kết nối lại…";
    else if (!lyrics_) active = "Chưa có lời đồng bộ";
    else {
        if (i+1 < lyrics_->count) redraw_at_ = lyrics_->cues[i+1].ms;
        const auto end = redraw_at_ == UINT32_MAX ? media_state_.duration_ms : redraw_at_;
        if (i >= 0 && (!end || pos < end)) active = lyrics_->Line(i,pos,split,redraw_at_);
        size_t unused = 0;
        uint32_t ignore = UINT32_MAX;
        for (int j=i+1;j<lyrics_->count && preview.empty();++j)
            preview = lyrics_->Line(j,UINT32_MAX,unused,ignore);
        if (active.empty()) active="·  ·  ·";
        // Paginate at whitespace; a page transition does not imply word timing.
        lv_point_t size{};
        auto fits = [&](const std::string& s) {
            lv_text_get_size(&size,s.c_str(),lyric_font_,0,-3,362,LV_TEXT_FLAG_NONE);
            return size.y <= 116;
        };
        if (i>=0 && end>lyrics_->cues[i].ms && !fits(active)) {
            const uint32_t start = lyrics_->cues[i].ms;
            const size_t target = split != std::string::npos ? (split ? split-1 : 0) :
                size_t(uint64_t(pos-start)*active.size()/(end-start));
            size_t first=0, last=0;
            while (last < active.size()) {
                const auto space = active.find(' ',last);
                const auto next = space==active.npos ? active.size() : space+1;
                if (last>first && !fits(active.substr(first,next-first))) {
                    if (target<last) break;
                    first=last;
                }
                last=next;
            }
            if (last < active.size() && split==std::string::npos)
                redraw_at_=std::min(redraw_at_,start+uint32_t((uint64_t(end-start)*last+active.size()-1)/active.size()));
            active=active.substr(first,last-first);
            if (split!=std::string::npos) split=split>first ? split-first : 0;
        }
    }
    const bool highlight = split<active.size() && active.find('#')==active.npos;
    if (highlight) {
        active.insert(split,"#ACADB5 ");
        active+='#';
    }
    lv_label_set_recolor(current_line_,highlight);
    lv_obj_set_style_text_font(current_line_,lyrics_ && !stale ? lyric_font_ : title_font_,0);
    lv_obj_set_style_text_line_space(current_line_,-3,0);
    nemo_ui::Text(current_line_,active.c_str());
    nemo_ui::Text(next_line_,preview.c_str());
    if (animate) {
        nemo_ui::Enter(current_line_,12);
        nemo_ui::Enter(next_line_,8);
    }
}
} // namespace deskbot_fw
